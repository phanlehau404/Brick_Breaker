/* Render the production UI with the production font into an RGB565 buffer.
 * All LCD writes are checked so clipped balls and incoming bricks can be
 * exercised on a PC without a board. See render_preview.py. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "breaker_runtime.h"
#include "breaker_session.h"
#include "breaker_motion.h"
#include "breaker_contacts.h"
#include "breaker_render.h"
#include "lcd.h"
#include "breaker_palette.h"
#include "lcd_font.h"
#include "software_timer.h"
#include "tim.h"
#include "sensor.h"
#include "buzzer.h"

void check_collisions(void);

static uint16_t pixels[SCREEN_HEIGHT][SCREEN_WIDTH];
static uint8_t button_events[16];
static uint16_t held_buttons;
static struct {
    uint16_t *pixels;
    uint16_t x, y, width, height;
} host_tile;
static uint32_t flushed_pixels, flushed_grid_pixels, tile_flushes, direct_pixels, direct_clears;
static const uint16_t (*expected_tile_pixels)[SCREEN_WIDTH];

uint8_t lcd_tile_intersects(int x1, int y1, int x2, int y2) {
    return !host_tile.pixels || (x1 < host_tile.x + host_tile.width && x2 > host_tile.x &&
        y1 < host_tile.y + host_tile.height && y2 > host_tile.y);
}
void lcd_begin_tile(uint16_t x, uint16_t y, uint16_t width, uint16_t height, uint16_t *buffer) {
    assert(!host_tile.pixels && width && height && width <= SCREEN_WIDTH && height <= 16);
    assert(x + width <= SCREEN_WIDTH && y + height <= SCREEN_HEIGHT);
    host_tile.x = x; host_tile.y = y;
    host_tile.width = width; host_tile.height = height; host_tile.pixels = buffer;
    // Poison reused RAM: every pixel must be composed for this tile.
    for (unsigned i = 0; i < (unsigned)width * height; ++i) buffer[i] = 0x1234;
}
void lcd_end_tile(void) {
    assert(host_tile.pixels);
    for (int row = 0; row < host_tile.height; ++row) {
        for (int col = 0; col < host_tile.width; ++col) {
            uint16_t pixel = host_tile.pixels[row * host_tile.width + col];
            assert(pixel != 0x1234); /* No uncomposed, reused tile RAM. */
            if (expected_tile_pixels)
                assert(pixel == expected_tile_pixels[host_tile.y + row][host_tile.x + col]);
            pixels[host_tile.y + row][host_tile.x + col] = pixel;
        }
        if (host_tile.y + row >= 50 && host_tile.y + row < 156)
            flushed_grid_pixels += host_tile.width;
    }
    flushed_pixels += (uint32_t)host_tile.width * host_tile.height;
    ++tile_flushes;
    host_tile.pixels = 0;
}
_lcd_dev lcddev = {SCREEN_WIDTH, SCREEN_HEIGHT, 0};
TIM_HandleTypeDef htim2 = {TIM2}, htim3 = {TIM3}, htim4 = {TIM4}, htim13 = {0};

static uint32_t host_ms = 1234;
uint32_t HAL_GetTick(void) { return host_ms; }

ADC_HandleTypeDef hadc1;
static uint32_t *adc_destination;
static uint8_t adc_inflight;
static int adc_start_result;
static unsigned adc_start_calls, adc_stop_calls;

int HAL_ADC_Start_DMA(ADC_HandleTypeDef *adc, uint32_t *buffer, uint32_t length) {
    assert(adc == &hadc1 && length == 1 && (uintptr_t)buffer % 4 == 0);
    ++adc_start_calls;
    if (adc_start_result) {
        int result = adc_start_result; adc_start_result = HAL_OK; return result;
    }
    assert(!adc_inflight); /* A pending DMA transfer must never be restarted. */
    adc_destination = buffer;
    adc_inflight = 1;
    return HAL_OK;
}

int HAL_ADC_Stop_DMA(ADC_HandleTypeDef *adc) {
    assert(adc == &hadc1);
    ++adc_stop_calls;
    adc_inflight = 0;
    return HAL_OK;
}

static void adc_complete(uint16_t sample) {
    assert(adc_inflight);
    *adc_destination = sample;
    adc_inflight = 0;
    HAL_ADC_ConvCpltCallback(&hadc1);
}

static void sensor_fixture_init(void) {
    adc_inflight = 0;
    adc_start_result = HAL_OK;
    adc_start_calls = adc_stop_calls = 0;
    sensor_init();
}

static void knob_sample(BreakerState *state, uint16_t sample) {
    ++host_ms;
    adc_complete(sample);
    sensor_read();
    assert(sensor_potentiometer_ready());
    breaker_set_pot_sample(state, sensor_get_potentiometer());
}

static void check_sensor_acquisition(void) {
    uint32_t saved_ms = host_ms;
    sensor_fixture_init();
    assert(adc_start_calls == 1 && !sensor_potentiometer_ready());
    sensor_read(); assert(adc_start_calls == 1);
    ADC_HandleTypeDef unrelated = {0};
    HAL_ADC_ConvCpltCallback(&unrelated);
    sensor_read(); assert(adc_start_calls == 1 && !sensor_potentiometer_ready());
    adc_complete(0); sensor_read();
    assert(sensor_potentiometer_ready() && sensor_get_potentiometer() == 0);
    adc_complete(2048); sensor_read();
    assert(sensor_get_potentiometer() == 2048); /* No artificial startup ramp. */
    adc_complete(4095); sensor_read();
    assert(sensor_get_potentiometer() == 4095);
    unsigned starts = adc_start_calls;
    sensor_read(); assert(adc_start_calls == starts);
    HAL_ADC_ErrorCallback(&hadc1); sensor_read();
    assert(adc_stop_calls == 1 && adc_start_calls == starts + 1);
    assert(sensor_get_potentiometer() == 4095);
    host_ms += 10; sensor_read(); /* A stalled conversion is retried. */
    assert(adc_stop_calls == 2 && adc_start_calls == starts + 2);
    adc_complete(819); sensor_read();
    assert(sensor_get_potentiometer() == 819);
    adc_complete(3276); adc_start_result = HAL_BUSY; sensor_read();
    assert(sensor_get_potentiometer() == 3276);
    sensor_read(); assert(adc_stop_calls == 3 && adc_inflight);
    adc_complete(0); sensor_read(); assert(sensor_get_potentiometer() == 0);
    /* Unsigned elapsed-time arithmetic also recovers across HAL tick wrap. */
    host_ms = UINT32_MAX - 5; sensor_fixture_init();
    host_ms += 10; sensor_read(); assert(adc_stop_calls == 1);
    host_ms = saved_ms;
    puts("Sensor DMA passed: real sensor.c acquisition, valid zero/full scale,");
    puts("no busy-transfer restart, delayed samples, DMA errors/start failure/timeout recovery.");
}
void HAL_Delay(uint32_t ms) { (void)ms; }
uint8_t button_clicked(uint8_t id) {
    assert(id < 16);
    uint8_t event = button_events[id];
    button_events[id] = 0;
    return event;
}
uint8_t button_is_down(uint8_t id) {
    return id < 16 && (held_buttons & (1u << id)) != 0;
}
void HAL_TIM_Base_Start_IT(TIM_HandleTypeDef *timer) { (void)timer; }
void buzzer_tick_ms(void) {}
static unsigned sound_calls[BUZZER_CUE_COUNT];
void buzzer_play(BuzzerCue cue) {
    assert(cue > BUZZER_NONE && cue < BUZZER_CUE_COUNT);
    ++sound_calls[cue];
}

void lcd_draw_point(uint16_t x, uint16_t y, uint16_t color) {
    assert(x < SCREEN_WIDTH && y < SCREEN_HEIGHT);
    if (host_tile.pixels) {
        if (lcd_tile_intersects(x, y, x + 1, y + 1))
            host_tile.pixels[(y - host_tile.y) * host_tile.width + x - host_tile.x] = color;
    } else { pixels[y][x] = color; ++direct_pixels; }
}

void lcd_fill(uint16_t x1, uint16_t y1, uint16_t x2, uint16_t y2, uint16_t color) {
    assert(x1 < x2 && y1 < y2 && x2 <= SCREEN_WIDTH && y2 <= SCREEN_HEIGHT);
    int left = x1, top = y1, right = x2, bottom = y2;
    if (host_tile.pixels) {
        if (left < host_tile.x) left = host_tile.x;
        if (top < host_tile.y) top = host_tile.y;
        if (right > host_tile.x + host_tile.width) right = host_tile.x + host_tile.width;
        if (bottom > host_tile.y + host_tile.height) bottom = host_tile.y + host_tile.height;
    }
    for (int y = top; y < bottom; ++y)
        for (int x = left; x < right; ++x) lcd_draw_point(x, y, color);
}

void lcd_clear(uint16_t color) {
    if (!host_tile.pixels) ++direct_clears;
    lcd_fill(0, 0, SCREEN_WIDTH, SCREEN_HEIGHT, color);
}

void lcd_draw_line(uint16_t x1, uint16_t y1, uint16_t x2, uint16_t y2, uint16_t color) {
    int x = x1, y = y1;
    int dx = abs((int)x2 - x), sx = x < x2 ? 1 : -1;
    int dy = -abs((int)y2 - y), sy = y < y2 ? 1 : -1;
    int error = dx + dy;
    for (;;) {
        lcd_draw_point(x, y, color);
        if (x == x2 && y == y2) break;
        int twice = 2 * error;
        if (twice >= dy) { error += dy; x += sx; }
        if (twice <= dx) { error += dx; y += sy; }
    }
}

void lcd_draw_rectangle(uint16_t x1, uint16_t y1, uint16_t x2, uint16_t y2, uint16_t color) {
    lcd_draw_line(x1, y1, x2, y1, color);
    lcd_draw_line(x2, y1, x2, y2, color);
    lcd_draw_line(x2, y2, x1, y2, color);
    lcd_draw_line(x1, y2, x1, y1, color);
}

void lcd_show_string(uint16_t x, uint16_t y, char *str, uint16_t fc, uint16_t bc,
                     uint8_t size, uint8_t mode) {
    int width = size / 2, stride = (width + 7) / 8;
    assert(size == 12 || size == 16 || size == 24 || size == 32);
    for (; *str; ++str, x += width) {
        if (!lcd_tile_intersects(x, y, x + width, y + size)) continue;
        assert(*str >= ' ' && *str <= '~');
        assert(x + width <= SCREEN_WIDTH && y + size <= SCREEN_HEIGHT);
        const unsigned char *glyph = size == 12 ? ascii_1206[*str - ' '] :
            size == 16 ? ascii_1608[*str - ' '] :
            size == 24 ? ascii_2412[*str - ' '] : ascii_3216[*str - ' '];
        for (int row = 0; row < size; ++row) {
            for (int col = 0; col < width; ++col) {
                int on = glyph[row * stride + col / 8] & (1 << (col % 8));
                if (on || !mode) lcd_draw_point(x + col, y + row, on ? fc : bc);
            }
        }
    }
}

static void save(const char *directory, const char *name) {
    char path[1024];
    snprintf(path, sizeof(path), "%s/%s.ppm", directory, name);
    FILE *file = fopen(path, "wb");
    assert(file);
    fprintf(file, "P6\n%d %d\n255\n", SCREEN_WIDTH, SCREEN_HEIGHT);
    for (int y = 0; y < SCREEN_HEIGHT; ++y) {
        for (int x = 0; x < SCREEN_WIDTH; ++x) {
            uint16_t c = pixels[y][x];
            unsigned char rgb[3] = {
                ((c >> 11) & 31) * 255 / 31,
                ((c >> 5) & 63) * 255 / 63,
                (c & 31) * 255 / 31
            };
            fwrite(rgb, 1, 3, file);
        }
    }
    fclose(file);
}

/* Existing gameplay fixtures begin after the presentation animation. */
static void game_init_ready(BreakerState *state) {
    round_reset(state);
    round_reveal_step(state, BRICK_ROWS * BRICK_ROW_REVEAL_SECONDS);
    assert(!state->brick_dropping);
    for (int r = 0; r < BRICK_ROWS; ++r)
        for (int c = 0; c < BRICK_COLS; ++c) state->bricks[r][c].hits_left = 1;
}

static void check_controls(void) {
    BreakerState state = {0};
    state.status = GAME_START_SCREEN;
    button_events[GAME_BUTTON_END] = button_events[GAME_BUTTON_NEW] = 1;
    breaker_poll_buttons(&state);
    assert(state.status == GAME_START_SCREEN);
    button_events[GAME_BUTTON_PAUSE] = 1;
    breaker_poll_buttons(&state);
    assert(state.status == GAME_PLAYING && state.show_new_game_screen);
    assert(state.waiting_for_launch && state.launch_armed);
    assert(state.score == 0 && state.lives == INITIAL_LIVES && state.level == 1);

    state.show_new_game_screen = state.waiting_for_launch = 0;
    state.score = 860; state.level = 7; state.lives = 2;
    state.ball_count = 3;
    state.balls[1] = state.balls[2] = state.balls[0];
    state.bricks[2][3].state = BRICK_STATE_DESTROYED;
    button_events[GAME_BUTTON_PAUSE] = 1;
    breaker_poll_buttons(&state);
    assert(state.status == GAME_PAUSED);
    BreakerState paused = state;
    timer2_flag = 1; /* A frame arriving during pause must not advance gameplay. */
    button_events[GAME_BUTTON_END] = button_events[GAME_BUTTON_NEW] = 1;
    breaker_poll_buttons(&state);
    breaker_poll_buttons(&state);
    assert(memcmp(&state, &paused, sizeof(state)) == 0);
    assert(timer2_flag == 1);
    button_events[GAME_BUTTON_PAUSE] = 1;
    breaker_poll_buttons(&state);
    paused.status = GAME_PLAYING;
    assert(memcmp(&state, &paused, sizeof(state)) == 0);
    assert(timer2_flag == 0); /* Resume starts a fresh frame interval. */

    /* A restart press during play is consumed, not queued for the results. */
    button_events[GAME_BUTTON_NEW] = 1;
    breaker_poll_buttons(&state);
    assert(state.status == GAME_PLAYING && state.score == 860);
    button_events[GAME_BUTTON_END] = 1;
    breaker_poll_buttons(&state);
    assert(state.status == GAME_OVER && state.end_reason == GAME_END_BY_PLAYER);
    assert(state.score == 860 && state.level == 7 && state.lives == 2);
    button_events[GAME_BUTTON_PAUSE] = button_events[GAME_BUTTON_END] = 1;
    breaker_poll_buttons(&state);
    breaker_poll_buttons(&state);
    assert(state.status == GAME_OVER && state.score == 860);
    button_events[GAME_BUTTON_NEW] = 1;
    breaker_poll_buttons(&state);
    assert(state.status == GAME_PLAYING && state.show_new_game_screen);
    assert(state.score == 0 && state.lives == INITIAL_LIVES && state.level == 1);
    assert(state.ball_count == 1 && state.paddle.x == 85.0f);
    assert(state.waiting_for_launch && state.end_reason == GAME_END_NO_LIVES);
    for (int row = 0; row < BRICK_ROWS; ++row)
        for (int col = 0; col < BRICK_COLS; ++col) {
            assert(state.bricks[row][col].state == BRICK_STATE_INCOMING);
            assert(state.bricks[row][col].reveal_height == 0);
        }
    assert(state.balls[0].prev_x == state.balls[0].x);
    assert(state.balls[0].prev_y == state.balls[0].y);

    /* Pausing the fresh-run screen retains its waiting-for-launch state. */
    button_events[GAME_BUTTON_PAUSE] = 1;
    breaker_poll_buttons(&state);
    button_events[GAME_BUTTON_PAUSE] = 1;
    breaker_poll_buttons(&state);
    assert(state.status == GAME_PLAYING && state.show_new_game_screen);
    assert(state.waiting_for_launch && state.launch_armed);

    state.waiting_for_launch = state.show_new_game_screen = 0;
    button_events[GAME_BUTTON_END] = button_events[GAME_BUTTON_PAUSE] = 1;
    breaker_poll_buttons(&state);
    assert(state.status == GAME_OVER); /* End wins over a simultaneous pause. */

    /* Natural loss uses a different result caption and the same BTN 3 reset. */
    button_events[GAME_BUTTON_NEW] = 1;
    breaker_poll_buttons(&state);
    state.waiting_for_launch = state.show_new_game_screen = 0;
    state.lives = 1; state.score = 90; state.balls[0].y = 320;
    motion_step(&state, GAME_FRAME_DT);
    assert(state.status == GAME_OVER && state.end_reason == GAME_END_NO_LIVES);
    button_events[GAME_BUTTON_NEW] = 1;
    breaker_poll_buttons(&state);
    assert(state.status == GAME_PLAYING && state.score == 0);
    assert(state.lives == INITIAL_LIVES && state.level == 1);
}

static void near(float actual, float expected) {
    if (fabsf(actual - expected) >= 0.001f)
        fprintf(stderr, "Balance check: expected %.6f, got %.6f\n", expected, actual);
    assert(fabsf(actual - expected) < 0.001f);
}

static void check_modes_and_durability(void) {
    BreakerState state = {0};
    memset(button_events, 0, sizeof(button_events)); held_buttons = 0;
    state.status = GAME_START_SCREEN;
    sensor_fixture_init();
    button_events[3] = 1; breaker_poll_buttons(&state);
    assert(state.status == GAME_START_SCREEN); /* Former logic BTN 4 is inactive. */
    assert(GAME_BUTTON_POT_MODE == 4);
    button_events[GAME_BUTTON_POT_MODE] = 1; breaker_poll_buttons(&state);
    assert(state.control == CONTROL_POTENTIOMETER && state.waiting_for_launch);
    breaker_update(&state, GAME_FRAME_DT);
    assert(state.waiting_for_launch && !state.pot_valid);
    knob_sample(&state, 2048);
    near(paddle_pot_position(0, 70), 0); near(paddle_pot_position(819, 70), 0);
    near(paddle_pot_position(4095, 70), 170); near(paddle_pot_position(3276, 70), 170);
    assert(fabsf(paddle_pot_position(2048, 70) - 85) < 0.04f);
    breaker_update(&state, GAME_FRAME_DT); assert(state.waiting_for_launch);
    knob_sample(&state, 3276); breaker_update(&state, GAME_FRAME_DT);
    assert(!state.waiting_for_launch && state.paddle.x > 85);
    /* Reach both endpoints without physics/life-loss changing the fixture. */
    for (int i = 0; i < 30; ++i) {
        state.balls[0].x = 120; state.balls[0].y = 220;
        state.balls[0].dx = state.balls[0].dy = 0;
        breaker_update(&state, GAME_FRAME_DT);
    }
    near(state.paddle.x, 170);
    static uint16_t knob_frame[SCREEN_HEIGHT][SCREEN_WIDTH];
    memcpy(knob_frame, pixels, sizeof(pixels));
    button_events[GAME_BUTTON_PAUSE] = 1; breaker_poll_buttons(&state);
    assert(state.status == GAME_PAUSED);
    assert(memcmp(knob_frame, pixels, sizeof(pixels)) != 0);
    button_events[GAME_BUTTON_LEFT] = 1; breaker_poll_buttons(&state);
    assert(state.status == GAME_PAUSED); /* Buttons do not steer in knob mode. */
    knob_sample(&state, 819); breaker_poll_buttons(&state);
    assert(state.status == GAME_PLAYING);
    assert(memcmp(knob_frame, pixels, sizeof(pixels)) == 0);
    for (int i = 0; i < 30; ++i) breaker_update(&state, GAME_FRAME_DT);
    near(state.paddle.x, 0);
    button_events[GAME_BUTTON_END] = 1; breaker_poll_buttons(&state);
    button_events[GAME_BUTTON_NEW] = 1; breaker_poll_buttons(&state);
    assert(state.control == CONTROL_POTENTIOMETER && state.score == 0 && state.pot_valid);
    unsigned distribution[4] = {0};
    for (int roll = 0; roll < 1000; ++roll) ++distribution[round_pick_durability(roll)];
    assert(distribution[1] == 600 && distribution[2] == 200 && distribution[3] == 200);
    round_reset(&state); round_reveal_step(&state, 1);
    for (int row = 0; row < BRICK_ROWS; ++row)
        for (int col = 0; col < BRICK_COLS; ++col) {
            BreakerBrick *b = &state.bricks[row][col];
            assert(b->hits_left >= 1 && b->hits_left <= 3);
            assert(b->color == (b->hits_left == 3 ? UI_PURPLE : b->hits_left == 2 ? UI_AMBER : UI_CYAN));
            b->state = BRICK_STATE_DESTROYED;
        }
    BreakerBrick *brick = &state.bricks[0][0];
    brick->state = BRICK_STATE_ACTIVE; brick->hits_left = 3;
    brick->color = UI_PURPLE; brick->special = BRICK_SPECIAL_PLUS;
    state.bricks[5][6].state = BRICK_STATE_INCOMING;
    state.lives = 2;
    /* Every hit changes durability; reward only on destruction. */
    state.ball_count = 1;
    for (int hit = 0; hit < 3; ++hit) {
        for (int i = 0; i < state.ball_count; ++i) {
            state.balls[i].x = brick->x + 16; state.balls[i].y = brick->y + 26;
            state.balls[i].dx = 0; state.balls[i].dy = -500;
        }
        motion_step(&state, GAME_FRAME_DT);
        assert(brick->hits_left == 2 - hit);
        if (hit < 2) {
            assert(state.score == 0 && state.lives == 2 && brick->hit_flash > 0);
            assert(brick->color == (hit == 0 ? UI_AMBER : UI_CYAN));
            scene_present(&state);
            assert(pixels[brick->y][brick->x] == UI_TEXT);
            round_tick_hits(&state, 0.2f); scene_present(&state);
            assert(pixels[brick->y][brick->x] != UI_TEXT);
            assert(brick->hit_flash == 0);
        }
    }
    assert(state.score == 10 && state.lives == 3 && brick->state == BRICK_STATE_DESTROYED);
    brick->state = BRICK_STATE_ACTIVE; brick->hits_left = 2;
    state.ball_count = 2; state.balls[1] = state.balls[0]; state.score = 0; state.lives = 2;
    for (int i = 0; i < 2; ++i) {
        state.balls[i].x = brick->x + 16; state.balls[i].y = brick->y + 26;
        state.balls[i].dx = 0; state.balls[i].dy = -500;
    }
    motion_step(&state, GAME_FRAME_DT);
    assert(brick->state == BRICK_STATE_DESTROYED && state.score == 10 && state.lives == 3);
    puts("New modes passed: logic BTN5 / UI BTN4 knob selection, 20-80% mapping, smoothing/endpoints,");
    puts("knob resume and restart persistence; 60/20/20 durability, colors and delayed rewards.");
}

static void sound_world(BreakerState *state) {
    held_buttons = 0;
    memset(button_events, 0, sizeof(button_events));
    game_init_ready(state);
    for (int row = 0; row < BRICK_ROWS; ++row)
        for (int col = 0; col < BRICK_COLS; ++col)
            state->bricks[row][col].state = BRICK_STATE_DESTROYED;
    state->bricks[5][6].state = BRICK_STATE_INCOMING; /* Keep the same level. */
    memset(sound_calls, 0, sizeof(sound_calls));
}

static void check_sound_events(void) {
    BreakerState state = {0};
    memset(sound_calls, 0, sizeof(sound_calls));
    memset(button_events, 0, sizeof(button_events)); held_buttons = 0;
    state.status = GAME_START_SCREEN;
    button_events[GAME_BUTTON_PAUSE] = 1; breaker_poll_buttons(&state);
    assert(sound_calls[BUZZER_START] == 1);
    button_events[GAME_BUTTON_RIGHT] = 1; breaker_update(&state, GAME_FRAME_DT);
    assert(sound_calls[BUZZER_LAUNCH] == 1);
    button_events[GAME_BUTTON_PAUSE] = 1; breaker_poll_buttons(&state);
    assert(sound_calls[BUZZER_PAUSE] == 1);
    button_events[GAME_BUTTON_RIGHT] = 1; breaker_poll_buttons(&state);
    assert(sound_calls[BUZZER_RESUME] == 1);
    button_events[GAME_BUTTON_END] = 1; breaker_poll_buttons(&state);
    assert(sound_calls[BUZZER_END_RUN] == 1);
    button_events[GAME_BUTTON_NEW] = 1; breaker_poll_buttons(&state);
    assert(sound_calls[BUZZER_START] == 2);

    const BuzzerCue hits[] = {BUZZER_BRICK_HIT, BUZZER_BRICK_BREAK, BUZZER_POWERUP};
    for (unsigned kind = 0; kind < 3; ++kind) {
        sound_world(&state);
        BreakerBrick *brick = &state.bricks[0][0];
        brick->x = 100; brick->y = 120; brick->state = BRICK_STATE_ACTIVE;
        brick->hits_left = kind == 0 ? 2 : 1;
        brick->special = kind == 2 ? BRICK_SPECIAL_SPEED : BRICK_SPECIAL_NONE;
        state.ball_count = 2; state.balls[1] = state.balls[0];
        if (kind == 0) state.ball_count = 1;
        for (int i = 0; i < state.ball_count; ++i) {
            state.balls[i].x = 116; state.balls[i].y = 160;
            state.balls[i].dx = 0; state.balls[i].dy = -1000;
        }
        motion_step(&state, GAME_FRAME_DT);
        assert(sound_calls[hits[kind]] == 1); /* Multiball emits one cue per frame. */
        unsigned total = 0;
        for (int cue = BUZZER_START; cue < BUZZER_CUE_COUNT; ++cue) total += sound_calls[cue];
        assert(total == 1);
    }
    sound_world(&state);
    state.balls[0].x = 120; state.balls[0].y = 280;
    state.balls[0].dx = 0; state.balls[0].dy = 1000;
    motion_step(&state, GAME_FRAME_DT); assert(sound_calls[BUZZER_PADDLE] == 1);
    sound_world(&state);
    state.balls[0].y = 320; motion_step(&state, GAME_FRAME_DT);
    assert(sound_calls[BUZZER_LIFE_LOST] == 1 && state.lives == 2);
    sound_world(&state);
    state.lives = 1; state.balls[0].y = 320; motion_step(&state, GAME_FRAME_DT);
    assert(sound_calls[BUZZER_GAME_OVER] == 1 && state.status == GAME_OVER);
    sound_world(&state);
    state.bricks[5][6].state = BRICK_STATE_DESTROYED;
    motion_step(&state, GAME_FRAME_DT);
    assert(sound_calls[BUZZER_LEVEL_UP] == 1 && state.level == 2);
    puts("Sound routing passed: start/restart, launch, paddle, tough-hit/break/reward,");
    puts("level-up, life loss, both result reasons, pause/resume, multiball batching.");
}

static void check_pause_controls(void) {
    static uint16_t frozen_pixels[SCREEN_HEIGHT][SCREEN_WIDTH];
    const uint8_t resume_keys[] = {GAME_BUTTON_PAUSE, GAME_BUTTON_LEFT, GAME_BUTTON_RIGHT};
    BreakerState state;
    for (unsigned key = 0; key < 3; ++key)
        for (int held = 0; held < 2; ++held) {
            held_buttons = 0;
            memset(button_events, 0, sizeof(button_events));
            game_init_ready(&state);
            state.score = 730; state.lives = 2; state.level = 4;
            state.ball_count = 2;
            state.balls[0].x = state.balls[0].prev_x = 100;
            state.balls[0].y = state.balls[0].prev_y = 220;
            state.balls[1] = state.balls[0]; state.balls[1].x = state.balls[1].prev_x = 160;
            round_grow_ball(&state.balls[1]);
            scene_present(&state);
            memcpy(frozen_pixels, pixels, sizeof(pixels));
            flushed_pixels = tile_flushes = direct_pixels = direct_clears = 0;
            button_events[GAME_BUTTON_PAUSE] = 1;
            breaker_poll_buttons(&state);
            assert(state.status == GAME_PAUSED);
            BreakerState expected = state;
            button_events[resume_keys[key]] = 1;
            if (held && key) held_buttons = 1u << resume_keys[key];
            timer2_flag = 1;
            breaker_poll_buttons(&state);
            expected.status = GAME_PLAYING;
            expected.resume_direction = key == 1 ? -1 : key == 2 ? 1 : 0;
            assert(memcmp(&state, &expected, sizeof(state)) == 0);
            assert(!timer2_flag && flushed_pixels > 0 && flushed_pixels < SCREEN_WIDTH * SCREEN_HEIGHT / 2);
            assert(!direct_pixels && !direct_clears);
            assert(memcmp(frozen_pixels, pixels, sizeof(pixels)) == 0);
            /* Polling again before the next frame must preserve a short tap. */
            breaker_poll_buttons(&state);
            breaker_update(&state, GAME_FRAME_DT);
            assert(state.resume_direction == 0 && state.balls[0].y < expected.balls[0].y);
            assert(state.score == 730 && state.lives == 2 && state.level == 4 && state.ball_count == 2);
            near(state.balls[1].radius, expected.balls[1].radius);
            if (key == 1) assert(state.paddle.x < expected.paddle.x);
            else if (key == 2) assert(state.paddle.x > expected.paddle.x);
            else near(state.paddle.x, expected.paddle.x);
            held_buttons = 0;
            breaker_update(&state, GAME_FRAME_DT);
            breaker_update(&state, GAME_FRAME_DT);
            near(state.paddle.velocity, 0);
            float stopped_x = state.paddle.x;
            breaker_update(&state, GAME_FRAME_DT);
            near(state.paddle.x, stopped_x);
        }

    /* A held key and a pre-pause buffered tap cannot immediately unpause. */
    game_init_ready(&state);
    held_buttons = 1u << GAME_BUTTON_LEFT;
    button_events[GAME_BUTTON_LEFT] = button_events[GAME_BUTTON_PAUSE] = 1;
    breaker_poll_buttons(&state);
    for (int i = 0; i < 10; ++i) breaker_poll_buttons(&state);
    assert(state.status == GAME_PAUSED);
    held_buttons = 0; breaker_poll_buttons(&state);
    assert(state.status == GAME_PAUSED);
    held_buttons = 1u << GAME_BUTTON_LEFT;
    button_events[GAME_BUTTON_LEFT] = 1;
    breaker_poll_buttons(&state);
    assert(state.status == GAME_PLAYING && state.resume_direction == -1);

    /* Two directions cancel; BTN 1 still explicitly resumes in that case. */
    button_events[GAME_BUTTON_PAUSE] = 1; breaker_poll_buttons(&state);
    held_buttons = (1u << GAME_BUTTON_LEFT) | (1u << GAME_BUTTON_RIGHT);
    button_events[GAME_BUTTON_LEFT] = button_events[GAME_BUTTON_RIGHT] = 1;
    breaker_poll_buttons(&state);
    assert(state.status == GAME_PAUSED);
    button_events[GAME_BUTTON_PAUSE] = 1; breaker_poll_buttons(&state);
    assert(state.status == GAME_PLAYING && state.resume_direction == 0);

    /* A fresh resume tap also launches a paused ready/checklist screen. */
    for (int checklist = 0; checklist < 2; ++checklist) {
        held_buttons = 0;
        game_init_ready(&state);
        state.waiting_for_launch = 1; state.show_new_game_screen = checklist;
        scene_draw_playfield(&state);
        memcpy(frozen_pixels, pixels, sizeof(pixels));
        flushed_pixels = 0;
        button_events[GAME_BUTTON_PAUSE] = 1; breaker_poll_buttons(&state);
        assert(flushed_pixels > 0 && flushed_pixels < SCREEN_WIDTH * SCREEN_HEIGHT / 4);
        assert(memcmp(frozen_pixels, pixels, sizeof(pixels)) != 0);
        button_events[GAME_BUTTON_RIGHT] = 1; breaker_poll_buttons(&state);
        assert(state.status == GAME_PLAYING && state.waiting_for_launch && state.launch_armed);
        assert(memcmp(frozen_pixels, pixels, sizeof(pixels)) == 0);
        breaker_update(&state, GAME_FRAME_DT);
        assert(!state.waiting_for_launch && !state.show_new_game_screen && state.paddle.x > 85);
    }
    held_buttons = 0;
    memset(button_events, 0, sizeof(button_events));
    puts("Pause controls passed: BTN 1 and either paddle key resume without resetting,");
    puts("pause overlay restoration, held-key protection, buffered taps, two-key stop, ready launch.");
}

static void stationary_ball(BreakerState *state) {
    state->waiting_for_launch = state->show_new_game_screen = 0;
    state->balls[0].x = state->balls[0].prev_x = 120;
    state->balls[0].y = state->balls[0].prev_y = 230;
    state->balls[0].dx = state->balls[0].dy = 0;
}

static void check_paddle_controls(void) {
    BreakerState state, other;
    assert(GAME_BUTTON_LEFT == 8 && GAME_BUTTON_RIGHT == 10);
    held_buttons = 0;
    memset(button_events, 0, sizeof(button_events));
    game_init_ready(&state);
    stationary_ball(&state);
    held_buttons = 1u << GAME_BUTTON_LEFT;
    breaker_update(&state, GAME_FRAME_DT);
    near(state.paddle.x, 83.8f);
    near(state.paddle.velocity, -120);
    for (int frame = 0; frame < 2; ++frame) breaker_update(&state, GAME_FRAME_DT);
    near(state.paddle.x, 75.4f); near(state.paddle.velocity, -240);
    float before = state.paddle.x;
    held_buttons = 1u << GAME_BUTTON_RIGHT;
    breaker_update(&state, GAME_FRAME_DT);
    assert(state.paddle.x > before); near(state.paddle.velocity, 120);
    held_buttons = 0;
    before = state.paddle.x;
    breaker_update(&state, GAME_FRAME_DT);
    near(state.paddle.velocity, 0);
    assert(state.paddle.x - before < 1.0f);
    before = state.paddle.x;
    breaker_update(&state, GAME_FRAME_DT); near(state.paddle.x, before);

    held_buttons = 1u << GAME_BUTTON_RIGHT;
    for (int frame = 0; frame < GAME_TARGET_FPS; ++frame) breaker_update(&state, GAME_FRAME_DT);
    near(state.paddle.x, 170); near(state.paddle.velocity, 0);
    held_buttons = 1u << GAME_BUTTON_LEFT;
    for (int frame = 0; frame < GAME_TARGET_FPS; ++frame) breaker_update(&state, GAME_FRAME_DT);
    near(state.paddle.x, 0); near(state.paddle.velocity, 0);
    held_buttons = 1u << GAME_BUTTON_RIGHT;
    breaker_update(&state, GAME_FRAME_DT); assert(state.paddle.x > 0);
    held_buttons |= 1u << GAME_BUTTON_LEFT;
    before = state.paddle.x;
    breaker_update(&state, GAME_FRAME_DT);
    near(state.paddle.x, before); near(state.paddle.velocity, 0);
    held_buttons = 0;

    /* The same elapsed time gives the same motion at different frame sizes. */
    game_init_ready(&state); other = state;
    for (int i = 0; i < 3; ++i) paddle_drive(&state, 1, 1.0f / 60);
    for (int i = 0; i < 6; ++i) paddle_drive(&other, 1, 1.0f / 120);
    near(state.paddle.x, 92.2f); near(state.paddle.velocity, 240);
    near(state.paddle.x, other.paddle.x); near(state.paddle.velocity, other.paddle.velocity);
    for (int i = 0; i < 2; ++i) paddle_drive(&state, 0, 1.0f / 60);
    for (int i = 0; i < 4; ++i) paddle_drive(&other, 0, 1.0f / 120);
    near(state.paddle.x, other.paddle.x); near(state.paddle.velocity, 0);

    /* Buffered taps still nudge the paddle after release between frames. */
    game_init_ready(&state); stationary_ball(&state);
    button_events[GAME_BUTTON_RIGHT] = 1;
    breaker_update(&state, GAME_FRAME_DT); assert(state.paddle.x > 85);
    breaker_update(&state, GAME_FRAME_DT); near(state.paddle.velocity, 0);
    before = state.paddle.x;
    button_events[6] = 1; /* The old BTN 7 mapping must not move anything. */
    breaker_update(&state, GAME_FRAME_DT); near(state.paddle.x, before);
    button_events[6] = 0;

    /* A key held through entering a ready screen must be released first. */
    held_buttons = 1u << GAME_BUTTON_LEFT;
    game_init_ready(&state);
    state.waiting_for_launch = state.show_new_game_screen = 1;
    breaker_update(&state, GAME_FRAME_DT); assert(state.waiting_for_launch);
    held_buttons = 0;
    breaker_update(&state, GAME_FRAME_DT); assert(state.waiting_for_launch && state.launch_armed);
    held_buttons = 1u << GAME_BUTTON_RIGHT;
    breaker_update(&state, GAME_FRAME_DT);
    assert(!state.waiting_for_launch && !state.show_new_game_screen);
    near(state.balls[0].x, state.paddle.x + state.paddle.width / 2.0f);
    assert(state.balls[0].dy < 0);
    state.balls[0].y = 320;
    breaker_update(&state, GAME_FRAME_DT);
    assert(state.waiting_for_launch && state.lives == 2 && !state.launch_armed);
    breaker_update(&state, GAME_FRAME_DT); assert(state.waiting_for_launch);
    held_buttons = 0; breaker_update(&state, GAME_FRAME_DT);
    button_events[GAME_BUTTON_LEFT] = 1;
    breaker_update(&state, GAME_FRAME_DT); assert(!state.waiting_for_launch);

    stationary_ball(&state);
    held_buttons = 1u << GAME_BUTTON_LEFT;
    breaker_update(&state, GAME_FRAME_DT);
    button_events[GAME_BUTTON_PAUSE] = 1;
    breaker_poll_buttons(&state);
    assert(state.status == GAME_PAUSED && state.paddle.velocity == 0);
    other = state;
    breaker_update(&state, GAME_FRAME_DT);
    assert(memcmp(&state, &other, sizeof(state)) == 0);
    button_events[GAME_BUTTON_PAUSE] = 1;
    breaker_poll_buttons(&state);
    held_buttons = 1u << GAME_BUTTON_RIGHT;
    breaker_update(&state, GAME_FRAME_DT); assert(state.paddle.x > other.paddle.x);

    /* Collision must use this frame's moved paddle, before rendering. */
    held_buttons = 0; game_init_ready(&state);
    state.balls[0].x = 164;
    state.balls[0].y = 300;
    state.balls[0].dx = 0; state.balls[0].dy = 100;
    held_buttons = 1u << GAME_BUTTON_RIGHT;
    breaker_update(&state, GAME_FRAME_DT);
    assert(state.balls[0].dy < 0);
    assert(state.balls[0].y > 300 && state.balls[0].y < 302);
    assert(!contact_circle_intersects_rect(state.balls[0].x, state.balls[0].y, state.balls[0].radius,
        state.paddle.x, state.paddle.y, state.paddle.width, state.paddle.height));
    held_buttons = 0;

    game_init_ready(&state); stationary_ball(&state);
    state.paddle.x = state.paddle.prev_x = 85.25f;
    scene_draw_playfield(&state);
    state.paddle.x = 85.75f;
    scene_present(&state);
    static uint16_t restored[SCREEN_HEIGHT][SCREEN_WIDTH];
    memcpy(restored, pixels, sizeof(pixels));
    scene_invalidate();
    scene_draw_playfield(&state);
    assert(memcmp(restored, pixels, sizeof(pixels)) == 0);
}

static void check_balance(void) {
    BreakerState state;
    game_init_ready(&state);
    assert(state.lives == 3 && state.ball_count == 1 && state.score == 0 && state.level == 1);
    assert(BRICK_ROWS == 6 && BRICK_COLS == 7);
    int bricks = 0;
    for (int row = 0; row < BRICK_ROWS; ++row) {
        for (int col = 0; col < BRICK_COLS; ++col) {
            const BreakerBrick *brick = &state.bricks[row][col];
            assert(brick->state == BRICK_STATE_ACTIVE);
            assert(brick->x + brick->width <= SCREEN_WIDTH);
            assert(brick->y >= UI_BAR_HEIGHT && brick->y + brick->height <= 156);
            assert(brick->color != UI_BG && brick->color != 0);
            ++bricks;
        }
    }
    assert(bricks == 42);
    near(state.balls[0].radius, 8.4f);
    near(state.paddle.x, 85.0f);
    near(state.balls[0].dx, 0.0f);
    state.paddle.x = 0;
    round_prepare_ball(&state);
    near(state.balls[0].dx, 74.52f);
    near(state.balls[0].dy, -130.0f);
    game_init_ready(&state);
    state.paddle.x = SCREEN_WIDTH - state.paddle.width;
    round_prepare_ball(&state);
    near(state.balls[0].dx, -74.52f);
    ball_set_launch_velocity(&state.balls[0], &state.paddle);
    near(state.balls[0].dx, -74.52f);
    near(state.balls[0].dy, -130.0f);

    /* Ten 50 Hz frames retain fractional motion over 0.2 seconds. */
    game_init_ready(&state);
    BreakerBall *ball = &state.balls[0];
    ball->x = ball->prev_x = 100.0f;
    ball->y = ball->prev_y = 230.0f;
    ball->dx = 74.52f; ball->dy = -130.0f;
    for (int frame = 0; frame < 10; ++frame) motion_step(&state, GAME_FRAME_DT);
    near(ball->x, 114.904f); near(ball->y, 204.0f);

    ball->x = 1.0f; ball->y = 220.0f;
    ball->dx = -74.52f; ball->dy = -130.0f;
    assert(motion_resolve_boundary(ball) == 1);
    near(ball->dx, 74.52f); near(ball->dy, -130.0f);

    /* An 8.2-pixel gap must hit the new 8.4-pixel radius, but missed the old 7. */
    BreakerBrick brick = {.x = 40, .y = 60, .width = 32, .height = 16,
                   .state = BRICK_STATE_ACTIVE};
    ball->x = 80.2f; ball->y = 68.0f; ball->dx = -74.52f;
    assert(!contact_circle_intersects_rect(ball->x, ball->y, 7.0f, 40, 60, 32, 16));
    assert(motion_resolve_brick(ball, &brick));
    assert(brick.state == BRICK_STATE_DESTROYED);
    near(ball->dx, 74.52f);

    for (int side = 0; side < 3; ++side) {
        ball->x = state.paddle.x + side * state.paddle.width / 2.0f;
        ball->y = state.paddle.y - ball->radius + 1.0f;
        ball->dx = 0; ball->dy = 130.0f;
        assert(motion_resolve_paddle(ball, &state.paddle));
        near(ball->dx, (side - 1) * 175.56f);
        near(hypotf(ball->dx, ball->dy), side == 1 ? 130.0f : 186.827087f);
        assert(ball->dy < 0);
    }

    ball->dx = 74.52f; ball->dy = -130.0f;
    round_split_ball(&state, ball);
    assert(state.ball_count == 2);
    near(hypotf(state.balls[1].dx, state.balls[1].dy), hypotf(ball->dx, ball->dy));
    assert(state.balls[1].dx > 0 && state.balls[1].dy < 0);
    near(state.balls[1].radius, 8.4f);
    round_next_level(&state);
    near(ball->dx, 85.698f); near(ball->dy, -149.5f);
    assert(state.level == 2 && state.bricks[0][0].reveal_height == 0);
    for (int i = 0; i < state.ball_count; ++i) {
        state.balls[i].x = 120.0f; state.balls[i].y = 250.0f;
    }
    motion_step(&state, GAME_FRAME_DT);
    assert(state.level == 2); /* Incoming bricks must not skip a level. */
    for (int frame = 0; frame < 50; ++frame) {
        round_reveal_step(&state, GAME_FRAME_DT);
        scene_present(&state);
    }
    for (int row = 0; row < BRICK_ROWS; ++row)
        for (int col = 0; col < BRICK_COLS; ++col)
            assert(state.bricks[row][col].state == BRICK_STATE_ACTIVE);

    game_init_ready(&state);
    state.balls[0].y = 320.0f;
    motion_step(&state, GAME_FRAME_DT);
    assert(state.lives == 2 && state.ball_count == 1 && state.waiting_for_launch);
    near(state.balls[0].dy, -130.0f);
    near(state.balls[0].radius, 8.4f);
    /* Both initial lives and the power-up cap are three. */
    round_add_life(&state); assert(state.lives == 3);
    round_add_life(&state); assert(state.lives == 3);
    assert(state.score == 0);
}

static void check_frame_rate(void) {
    unsigned frames = 0, previous = 0;
    timer2_set_rate(GAME_TARGET_FPS);
    for (unsigned ms = 1; ms <= 10000; ++ms) {
        HAL_TIM_PeriodElapsedCallback(&htim2);
        if (timer2_flag) {
            assert(ms - previous == 20);
            previous = ms;
            ++frames;
            timer2_flag = 0;
        }
    }
    assert(frames == 500 && previous == 10000);
    timer2_set_rate(GAME_TARGET_FPS);
    assert(!timer2_flag);
    for (int ms = 0; ms < 19; ++ms) HAL_TIM_PeriodElapsedCallback(&htim2);
    assert(!timer2_flag);
    HAL_TIM_PeriodElapsedCallback(&htim2);
    assert(timer2_flag);
    timer2_set(20); /* Legacy duration timers must still work. */
    for (int ms = 0; ms < 19; ++ms) HAL_TIM_PeriodElapsedCallback(&htim2);
    assert(!timer2_flag);
    HAL_TIM_PeriodElapsedCallback(&htim2);
    assert(timer2_flag);
    timer2_set_rate(0);
    for (int ms = 0; ms < 100; ++ms) HAL_TIM_PeriodElapsedCallback(&htim2);
    assert(!timer2_flag);
}

static void check_powerups(void) {
    unsigned counts[5] = {0};
    for (uint16_t roll = 0; roll < 1000; ++roll) ++counts[round_pick_brick_effect(roll)];
    assert(counts[BRICK_SPECIAL_NONE] == 650);
    assert(counts[BRICK_SPECIAL_BALL] == 75 && counts[BRICK_SPECIAL_PLUS] == 75);
    assert(counts[BRICK_SPECIAL_GROW] == 100 && counts[BRICK_SPECIAL_SPEED] == 100);

    BreakerState state;
    game_init_ready(&state);
    round_split_ball(&state, &state.balls[0]);
    BreakerBall *first = &state.balls[0], *second = &state.balls[1];
    first->x = 70; first->y = 220;
    second->x = 160; second->y = 220;
    round_award_brick(&state, second, BRICK_SPECIAL_GROW);
    near(first->radius, 8.4f); near(second->radius, 10.08f);
    assert(first->size_stacks == 0 && second->size_stacks == 1);
    round_award_brick(&state, second, BRICK_SPECIAL_GROW);
    round_award_brick(&state, second, BRICK_SPECIAL_GROW);
    near(second->radius, 12.096f);
    assert(second->size_stacks == 2 && first->size_stacks == 0);
    assert(state.score == 30);

    first->dx = 74.52f; first->dy = -124.2f;
    second->dx = -40; second->dy = 80;
    round_award_brick(&state, first, BRICK_SPECIAL_SPEED);
    near(first->dx, 81.972f); near(first->dy, -136.62f);
    near(second->dx, -44); near(second->dy, 88);
    round_award_brick(&state, second, BRICK_SPECIAL_SPEED);
    round_award_brick(&state, first, BRICK_SPECIAL_SPEED);
    assert(state.speed_stacks == 2 && state.score == 60);
    near(first->speed_scale, 1.21f); near(second->speed_scale, 1.21f);
    near(first->dx, 90.1692f); near(first->dy, -150.282f);
    near(second->dx, -48.4f); near(second->dy, 96.8f);

    /* New balls inherit the run's speed but never inherit local size rewards. */
    round_award_brick(&state, second, BRICK_SPECIAL_BALL);
    assert(state.ball_count == 3 && state.score == 70);
    near(state.balls[2].radius, 8.4f); near(state.balls[2].speed_scale, 1.21f);
    assert(state.balls[2].size_stacks == 0);
    round_award_brick(&state, first, BRICK_SPECIAL_BALL);
    assert(state.ball_count == 3 && state.score == 80);
    state.lives = 2;
    round_award_brick(&state, first, BRICK_SPECIAL_PLUS);
    round_award_brick(&state, first, BRICK_SPECIAL_PLUS);
    assert(state.lives == 3 && state.score == 100); /* No old +50 bonus. */

    first->x = state.paddle.x + state.paddle.width;
    first->y = state.paddle.y - first->radius + 1;
    first->dy = 150.282f;
    assert(motion_resolve_paddle(first, &state.paddle));
    near(first->dx, 212.4276f);
    near(hypotf(first->dx, first->dy), 226.060775f);
    assert(first->dy < 0);
    ball_set_launch_velocity(first, &state.paddle);
    near(first->dy, -157.3f); /* Launch does not remove or reapply the buff. */

    round_next_level(&state);
    near(first->speed_scale, 1.3915f);
    near(second->radius, 12.096f);
    assert(state.speed_stacks == 2 && second->size_stacks == 2);
    round_prepare_ball(&state);
    near(first->radius, 8.4f); near(first->speed_scale, 1.3915f);
    near(first->dy, -180.895f);
    assert(first->size_stacks == 0 && state.speed_stacks == 2);
    state.status = GAME_OVER;
    button_events[GAME_BUTTON_NEW] = 1;
    breaker_poll_buttons(&state);
    assert(state.speed_stacks == 0 && state.balls[0].size_stacks == 0);
    near(state.balls[0].speed_scale, 1.0f);
    near(state.balls[0].dy, -130.0f);

    /* Exercise the actual collision/reward path, not only reward helpers. */
    const BrickEffect specials[] = {BRICK_SPECIAL_NONE, BRICK_SPECIAL_BALL,
        BRICK_SPECIAL_PLUS, BRICK_SPECIAL_GROW, BRICK_SPECIAL_SPEED};
    for (int test = 0; test < 5; ++test) {
        game_init_ready(&state);
        for (int row = 0; row < BRICK_ROWS; ++row)
            for (int col = 0; col < BRICK_COLS; ++col)
                state.bricks[row][col].state = BRICK_STATE_DESTROYED;
        BreakerBrick *target = &state.bricks[0][0];
        target->x = 100; target->y = 120; target->special = specials[test];
        target->state = BRICK_STATE_ACTIVE;
        state.bricks[0][6].state = BRICK_STATE_ACTIVE; /* Prevent level advance. */
        state.lives = 2;
        round_split_ball(&state, &state.balls[0]);
        first = &state.balls[0]; second = &state.balls[1];
        first->x = 116; first->y = 144; first->dx = 0; first->dy = -124.2f;
        second->x = 180; second->y = 220; second->dx = 0; second->dy = -80;
        motion_step(&state, GAME_FRAME_DT);
        assert(target->state == BRICK_STATE_DESTROYED && state.score == 10);
        if (specials[test] == BRICK_SPECIAL_BALL) assert(state.ball_count == 3);
        if (specials[test] == BRICK_SPECIAL_PLUS) assert(state.lives == 3);
        if (specials[test] == BRICK_SPECIAL_GROW) {
            near(first->radius, 10.08f); near(second->radius, 8.4f);
        }
        if (specials[test] == BRICK_SPECIAL_SPEED) {
            near(first->dy, 136.62f); near(second->dy, -88.0f);
            assert(state.speed_stacks == 1);
        }
    }

    /* Erase using the previous radius when sizes change between frames. */
    game_init_ready(&state);
    first = &state.balls[0];
    first->x = first->prev_x = 110.25f;
    first->y = first->prev_y = 220.5f;
    round_grow_ball(first); round_grow_ball(first);
    first->prev_radius = first->radius;
    scene_draw_playfield(&state);
    first->x += 3.2f; first->radius = BALL_RADIUS;
    scene_present(&state);
    static uint16_t restored[SCREEN_HEIGHT][SCREEN_WIDTH];
    memcpy(restored, pixels, sizeof(pixels));
    scene_invalidate();
    scene_draw_playfield(&state);
    assert(memcmp(restored, pixels, sizeof(pixels)) == 0);

    /* Losing the last enlarged ball clears its size but keeps global speed. */
    round_grow_ball(first); round_accelerate(&state); round_accelerate(&state);
    first->y = 320;
    motion_step(&state, GAME_FRAME_DT);
    assert(state.lives == 2 && state.ball_count == 1 && state.speed_stacks == 2);
    near(state.balls[0].radius, 8.4f); near(state.balls[0].dy, -157.3f);
}

static void check_brick_reveal(const char *out) {
    BreakerState state, other;
    held_buttons = 0;
    memset(button_events, 0, sizeof(button_events));
    round_reset(&state);
    assert(state.brick_dropping && state.brick_reveal_elapsed == 0);
    for (int row = 0; row < BRICK_ROWS; ++row)
        for (int col = 0; col < BRICK_COLS; ++col) {
            assert(state.bricks[row][col].state == BRICK_STATE_INCOMING);
            assert(state.bricks[row][col].reveal_height == 0);
        }
    round_reveal_step(&state, 0.06f);
    for (int col = 0; col < BRICK_COLS; ++col) {
        assert(state.bricks[0][col].reveal_height == 8);
        assert(state.bricks[1][col].reveal_height == 0);
    }
    scene_draw_playfield(&state);
    for (int row = 0; row < BRICK_ROWS; ++row) {
        for (int col = 0; col < BRICK_COLS; ++col) {
            const BreakerBrick *brick = &state.bricks[row][col];
            for (int y = brick->y + brick->reveal_height; y < brick->y + brick->height; ++y)
                for (int x = brick->x; x < brick->x + brick->width; ++x)
                    assert(pixels[y][x] == UI_BG);
            if (row > 0) assert(brick->reveal_height == 0);
        }
    }
    BreakerBall probe = state.balls[0];
    probe.x = state.bricks[0][0].x + 16;
    probe.y = state.bricks[0][0].y + 1;
    assert(!motion_resolve_brick(&probe, &state.bricks[0][0]));
    probe.y = state.bricks[1][0].y + 1;
    assert(!motion_resolve_brick(&probe, &state.bricks[1][0]));
    other = state;
    scene_draw_playfield(&state);
    scene_present(&state);
    near(state.brick_reveal_elapsed, other.brick_reveal_elapsed);
    assert(state.bricks[0][0].reveal_height == 8); /* Drawing alone cannot advance. */
    button_events[GAME_BUTTON_PAUSE] = 1;
    breaker_poll_buttons(&state);
    assert(state.status == GAME_PAUSED);
    other = state;
    breaker_update(&state, 1.0f);
    assert(memcmp(&state, &other, sizeof(state)) == 0);
    button_events[GAME_BUTTON_PAUSE] = 1;
    breaker_poll_buttons(&state);
    near(state.brick_reveal_elapsed, 0.06f);

    for (int row = 0; row < BRICK_ROWS; ++row) {
        round_reveal_step(&state, row == 0 ? 0.06f : 0.12f);
        for (int r = 0; r < BRICK_ROWS; ++r)
            for (int col = 0; col < BRICK_COLS; ++col) {
                const BreakerBrick *brick = &state.bricks[r][col];
                if (r <= row) {
                    assert(brick->state == BRICK_STATE_ACTIVE && brick->reveal_height == BRICK_HEIGHT);
                } else {
                    assert(brick->state == BRICK_STATE_INCOMING && brick->reveal_height == 0);
                }
            }
    }
    assert(!state.brick_dropping);
    near(state.brick_reveal_elapsed, 0.72f);
    BreakerBrick solid = state.bricks[0][0];
    probe.y = solid.y + 1;
    probe.dy = 124.2f;
    assert(motion_resolve_brick(&probe, &solid));

    round_reset(&state); round_reset(&other);
    for (int i = 0; i < 9; ++i) round_reveal_step(&state, 1.0f / 60);
    for (int i = 0; i < 18; ++i) round_reveal_step(&other, 1.0f / 120);
    for (int row = 0; row < BRICK_ROWS; ++row)
        for (int col = 0; col < BRICK_COLS; ++col) {
            assert(state.bricks[row][col].reveal_height == other.bricks[row][col].reveal_height);
            assert(state.bricks[row][col].state == other.bricks[row][col].state);
        }

    state.status = GAME_START_SCREEN;
    button_events[GAME_BUTTON_PAUSE] = 1;
    breaker_poll_buttons(&state);
    assert(state.show_new_game_screen && state.brick_dropping);
    for (int i = 0; i < 20; ++i) breaker_update(&state, GAME_FRAME_DT);
    near(state.brick_reveal_elapsed, 0);
    button_events[GAME_BUTTON_RIGHT] = 1;
    breaker_update(&state, GAME_FRAME_DT);
    assert(!state.show_new_game_screen && !state.waiting_for_launch);
    near(state.brick_reveal_elapsed, 0);
    breaker_update(&state, GAME_FRAME_DT);
    assert(state.bricks[0][0].reveal_height > 0 && state.bricks[1][0].reveal_height == 0);
    button_events[GAME_BUTTON_END] = 1; breaker_poll_buttons(&state);
    button_events[GAME_BUTTON_NEW] = 1; breaker_poll_buttons(&state);
    assert(state.show_new_game_screen && state.brick_dropping);
    near(state.brick_reveal_elapsed, 0);

    game_init_ready(&state);
    stationary_ball(&state);
    round_next_level(&state);
    assert(state.level == 2 && state.brick_dropping && state.bricks[0][0].reveal_height == 0);
    motion_step(&state, GAME_FRAME_DT);
    assert(state.level == 2); /* Hidden rows must still count as remaining bricks. */

    /* Capture the real game loop's reveal for a reviewable animated preview. */
    round_reset(&state);
    stationary_ball(&state);
    scene_draw_playfield(&state);
    save(out, "reveal-00");
    for (int frame = 1; frame <= 36; ++frame) {
        breaker_update(&state, GAME_FRAME_DT);
        if (frame % 2 == 0) {
            char name[24];
            snprintf(name, sizeof(name), "reveal-%02d", frame / 2);
            save(out, name);
        }
    }
    assert(!state.brick_dropping);
    near(state.brick_reveal_elapsed, 0.72f);
    static uint16_t restored[SCREEN_HEIGHT][SCREEN_WIDTH];
    memcpy(restored, pixels, sizeof(pixels));
    scene_invalidate();
    scene_draw_playfield(&state);
    assert(memcmp(restored, pixels, sizeof(pixels)) == 0);
}

static void reset_render_counts(void) {
    flushed_pixels = flushed_grid_pixels = tile_flushes = direct_pixels = direct_clears = 0;
}

static void assert_full_reference(const BreakerState *state) {
    static uint16_t incremental[SCREEN_HEIGHT][SCREEN_WIDTH];
    memcpy(incremental, pixels, sizeof(pixels));
    scene_invalidate();
    scene_draw_playfield(state);
    assert(memcmp(incremental, pixels, sizeof(pixels)) == 0);
}

static void check_rendering(void) {
    BreakerState state, before_level;
    static uint16_t target[SCREEN_HEIGHT][SCREEN_WIDTH];
    assert(direct_pixels == 0 && direct_clears == 0);
    game_init_ready(&state);
    stationary_ball(&state);
    scene_invalidate(); reset_render_counts();
    scene_draw_playfield(&state);
    assert(flushed_pixels == SCREEN_WIDTH * SCREEN_HEIGHT && tile_flushes == 20);
    assert(!direct_pixels && !direct_clears);

    reset_render_counts();
    scene_present(&state);
    assert(flushed_pixels == 0 && tile_flushes == 0); /* Static scene: no writes. */
    state.balls[0].x += 2.07f; state.balls[0].y -= 2.07f;
    state.paddle.x += 4.8f;
    scene_present(&state);
    uint32_t moving_pixels = flushed_pixels;
    assert(moving_pixels < 2000 && moving_pixels > 0 && flushed_grid_pixels == 0);
    assert(!direct_pixels && !direct_clears);
    assert_full_reference(&state);

    // A brick disappears in one final region write; no visible erase stage.
    reset_render_counts();
    BreakerBrick *brick = &state.bricks[2][3];
    brick->state = BRICK_STATE_DESTROYED;
    scene_mark_brick(brick);
    assert(flushed_pixels == 0 && direct_pixels == 0);
    scene_present(&state);
    assert(flushed_pixels == BRICK_WIDTH * BRICK_HEIGHT);
    assert_full_reference(&state);

    reset_render_counts(); state.score = 10;
    scene_present_hud(state.score, state.lives, state.level);
    assert(flushed_pixels == 80 * 16 && flushed_grid_pixels == 0);
    assert_full_reference(&state);

    // A small card overlays the frozen game. The surrounding pixels stay exact,
    // and resuming restores sprites/background hidden by the card.
    state.balls[0].dy = -BALL_MIN_PLAY_SPEED;
    state.bricks[0][0].hit_flash = 0.08f;
    scene_present(&state);
    memcpy(target, pixels, sizeof(pixels));
    reset_render_counts();
    held_buttons = 1u << GAME_BUTTON_RIGHT;
    button_events[GAME_BUTTON_RIGHT] = 1; /* This press precedes pause. */
    button_events[GAME_BUTTON_PAUSE] = 1;
    breaker_poll_buttons(&state);
    assert(state.status == GAME_PAUSED);
    BreakerState frozen = state;
    static uint16_t paused_frame[SCREEN_HEIGHT][SCREEN_WIDTH];
    memcpy(paused_frame, pixels, sizeof(pixels));
    assert(memcmp(target, pixels, sizeof(pixels)) != 0);
    for (int y = 0; y < SCREEN_HEIGHT; ++y)
        for (int x = 0; x < SCREEN_WIDTH; ++x)
            if (x < 32 || x >= 212 || y < 158 || y >= 238)
                assert(pixels[y][x] == target[y][x]);
    uint32_t pause_pixels = flushed_pixels;
    assert(pause_pixels > 0 && pause_pixels < SCREEN_WIDTH * SCREEN_HEIGHT / 4);
    for (int frame = 0; frame < 100; ++frame) {
        breaker_poll_buttons(&state);
        breaker_update(&state, GAME_FRAME_DT);
    }
    assert(memcmp(&state, &frozen, sizeof(state)) == 0);
    assert(memcmp(paused_frame, pixels, sizeof(pixels)) == 0);
    assert(flushed_pixels == pause_pixels && !direct_pixels && !direct_clears);
    held_buttons = 0;
    button_events[GAME_BUTTON_PAUSE] = 1;
    breaker_poll_buttons(&state);
    assert(state.status == GAME_PLAYING);
    assert(flushed_pixels == 2 * pause_pixels && !direct_pixels && !direct_clears);
    assert(memcmp(target, pixels, sizeof(pixels)) == 0);
    float resume_y = state.balls[0].y;
    breaker_update(&state, GAME_FRAME_DT);
    assert(state.balls[0].y < resume_y && flushed_pixels > 0);
    assert_full_reference(&state);

    state.end_reason = GAME_END_BY_PLAYER;
    scene_show_results(&state); memcpy(target, pixels, sizeof(pixels));
    scene_draw_playfield(&state);
    reset_render_counts(); expected_tile_pixels = target;
    scene_show_results(&state); expected_tile_pixels = 0;
    assert(!direct_pixels && !direct_clears && memcmp(target, pixels, sizeof(pixels)) == 0);

    scene_show_round_setup(&state); memcpy(target, pixels, sizeof(pixels));
    scene_show_menu();
    reset_render_counts(); expected_tile_pixels = target;
    scene_show_round_setup(&state); expected_tile_pixels = 0;
    assert(!direct_pixels && !direct_clears && memcmp(target, pixels, sizeof(pixels)) == 0);

    // Level change retains the playfield background and replaces only the
    // old grid and level value, instead of clearing all 76,800 screen pixels.
    game_init_ready(&state); stationary_ball(&state);
    before_level = state;
    round_next_level(&state);
    scene_invalidate(); scene_draw_playfield(&state);
    memcpy(target, pixels, sizeof(pixels));
    scene_invalidate(); scene_draw_playfield(&before_level);
    reset_render_counts(); expected_tile_pixels = target;
    scene_draw_playfield(&state); expected_tile_pixels = 0;
    assert(flushed_pixels < 30000 && !direct_pixels && !direct_clears);
    assert(memcmp(target, pixels, sizeof(pixels)) == 0);
    reset_render_counts();
    round_reveal_step(&state, GAME_FRAME_DT);
    scene_present(&state);
    assert(flushed_pixels <= SCREEN_WIDTH * BRICK_HEIGHT && !direct_clears);
    assert_full_reference(&state);

    // A ball passing over a brick restores its covered pixels correctly.
    game_init_ready(&state); stationary_ball(&state);
    state.balls[0].x = 110; state.balls[0].y = 100;
    scene_draw_playfield(&state);
    state.balls[0].x += 4.2f;
    scene_present(&state); assert_full_reference(&state);
    state.ball_count = 2; state.balls[1] = state.balls[0];
    state.balls[1].x = 150; state.balls[1].y = 230;
    state.balls[0].x = 100; state.balls[0].y = 220;
    state.balls[0].dx = state.balls[0].dy = 0;
    state.balls[1].dx = state.balls[1].dy = 0;
    scene_draw_playfield(&state);
    state.balls[0].y = 320;
    motion_step(&state, GAME_FRAME_DT);
    scene_present(&state);
    assert(state.ball_count == 1 && state.lives == 3);
    assert_full_reference(&state);
    assert(!direct_pixels && !direct_clears);
    printf("Render checks passed: moving ball + paddle = %lu flushed pixels; stationary frame = 0.\n",
        (unsigned long)moving_pixels);
    puts("No static-grid redraws, no live clear/erase, composed tile transitions,");
    puts("HUD regions, level changes, reveal, sprite overlap/loss, full-image equivalence.");
}

int main(int argc, char **argv) {
    assert(argc == 2);
    const char *out = argv[1];
    BreakerState state;
    scene_show_menu(); save(out, "01-start");
    round_reset(&state); round_reveal_step(&state, BRICK_ROWS * BRICK_ROW_REVEAL_SECONDS);
    state.bricks[1][3].special = BRICK_SPECIAL_BALL;
    state.bricks[2][4].special = BRICK_SPECIAL_PLUS;
    state.bricks[3][2].special = BRICK_SPECIAL_GROW;
    state.bricks[4][5].special = BRICK_SPECIAL_SPEED;
    state.score = 120;
    state.waiting_for_launch = 1;
    scene_draw_playfield(&state); save(out, "02-ready");
    state.waiting_for_launch = 0;
    state.balls[0].x = state.balls[0].prev_x = 149;
    state.balls[0].y = state.balls[0].prev_y = 208;
    scene_draw_playfield(&state); save(out, "03-playing");
    button_events[GAME_BUTTON_PAUSE] = 1;
    breaker_poll_buttons(&state); save(out, "04-paused");
    button_events[GAME_BUTTON_PAUSE] = 1;
    breaker_poll_buttons(&state);
    state.end_reason = GAME_END_BY_PLAYER;
    scene_show_results(&state); save(out, "05-results");
    state.end_reason = GAME_END_NO_LIVES; state.lives = 0;
    scene_show_results(&state); save(out, "06-no-lives");
    round_reset(&state); round_reveal_step(&state, BRICK_ROWS * BRICK_ROW_REVEAL_SECONDS);
    state.show_new_game_screen = state.waiting_for_launch = 1;
    scene_draw_playfield(&state); save(out, "07-new-game");

    round_reset(&state); round_reveal_step(&state, BRICK_ROWS * BRICK_ROW_REVEAL_SECONDS);
    for (int col = 0; col < 5; ++col) state.bricks[0][col].special = (BrickEffect)col;
    round_split_ball(&state, &state.balls[0]);
    round_split_ball(&state, &state.balls[0]);
    for (int i = 0; i < 3; ++i) {
        state.balls[i].x = state.balls[i].prev_x = 65 + 55 * i;
        state.balls[i].y = state.balls[i].prev_y = 220;
        for (int stack = 0; stack < i; ++stack) round_grow_ball(&state.balls[i]);
        state.balls[i].prev_radius = state.balls[i].radius;
    }
    round_accelerate(&state); round_accelerate(&state);
    scene_draw_playfield(&state); save(out, "08-powerups");

    /* Erasing overlapping multiball sprites must equal a fresh scene. */
    game_init_ready(&state);
    state.ball_count = 2;
    state.balls[1] = state.balls[0];
    state.balls[0].x = state.balls[0].prev_x = 90.25f;
    state.balls[1].x = state.balls[1].prev_x = 96.1f;
    state.balls[0].y = state.balls[0].prev_y = 200.5f;
    state.balls[1].y = state.balls[1].prev_y = 200.25f;
    scene_draw_playfield(&state);
    state.balls[0].x = 95.65f; state.balls[1].x = 101.1f;
    state.paddle.x += 6;
    scene_present(&state);
    static uint16_t updated[SCREEN_HEIGHT][SCREEN_WIDTH];
    memcpy(updated, pixels, sizeof(pixels));
    scene_invalidate();
    scene_draw_playfield(&state);
    assert(memcmp(updated, pixels, sizeof(pixels)) == 0);

    /* Exercise clipping at every corner, incoming bricks, and max HUD values. */
    const int xs[] = {-3, 0, 239, 244};
    const int ys[] = {28, 31, 319, 326};
    for (unsigned i = 0; i < sizeof(xs) / sizeof(xs[0]); ++i) {
        state.balls[0].x = state.balls[0].prev_x = xs[i];
        state.balls[0].y = state.balls[0].prev_y = ys[i];
        scene_mark_ball(&state.balls[0]);
        scene_mark_removed_ball(&state.balls[0]);
    }
    scene_present_hud(UINT32_MAX, MAX_LIVES, UINT8_MAX);
    state.score = UINT32_MAX;
    state.level = UINT8_MAX;
    scene_show_results(&state);
    scene_show_round_setup(&state);
    round_build_board(&state, 2, 1);
    for (int frame = 0; frame < 50; ++frame) {
        round_reveal_step(&state, GAME_FRAME_DT);
        scene_present(&state);
    }

    /* Verify a life loss preserves score and updates the lives indicator. */
    game_init_ready(&state);
    state.score = 120;
    state.balls[0].y = 320;
    motion_step(&state, GAME_FRAME_DT);
    assert(state.lives == INITIAL_LIVES - 1 && state.score == 120);
    assert(pixels[20][176 + (INITIAL_LIVES - 1) * 14] == UI_EDGE);
    state.lives = 1;
    state.waiting_for_launch = 0;
    state.balls[0].y = 320;
    motion_step(&state, GAME_FRAME_DT);
    assert(state.status == GAME_OVER && state.score == 120);
    check_controls();
    check_paddle_controls();
    check_pause_controls();
    check_sensor_acquisition();
    check_modes_and_durability();
    check_sound_events();
    check_balance();
    check_frame_rate();
    check_powerups();
    check_brick_reveal(out);
    check_collisions();
    check_rendering();
    puts("Checks passed: BTN 1/2/3 state transitions, pause preservation, stale events,");
    puts("new-game reset, both end reasons, screens, sprite restoration, clipping, HUD.");
    puts("Balance passed: 3 starting lives, 42 bricks, 130 px/s minimum speed, 8.4px radius,");
    puts("fractional motion, paddle/wall/brick hits, multiball, respawn, level transition.");
    puts("Power-ups passed: exact 65/7.5/7.5/10/10 distribution, 3-ball/3-life caps,");
    puts("local growth, global speed, 2-stack caps, collision rewards, buff lifecycle,");
    puts("size restoration, and production timer cadence: 500 frames / 10 seconds.");
    puts("Paddle passed: BTN 9/11 held motion, acceleration, braking, reversal, edges,");
    puts("both-key stop, short taps, fresh launches, life loss, pause, collision order,");
    puts("frame-rate independence, fractional rendering, centered reset without ADC.");
    puts("Brick reveal passed: top-to-bottom row order, partial-height clipping,");
    puts("hidden-brick collision gating, 720 ms duration, pause/resume, new runs,");
    puts("restarts, level transitions, redraw stability, and frame-rate independence.");
    return 0;
}
