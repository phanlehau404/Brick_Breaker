#include "breaker_render.h"
#include "breaker_palette.h"
#include "lcd.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

static void paint_playfield_border(void);
static void draw_ui_bar(uint8_t lives, uint32_t score, uint8_t level);
static void draw_bricks(const BreakerState *state);
static void draw_paddle(const BreakerPaddle *paddle);
static void draw_ball(const BreakerBall *ball);

/* Text is centered using the actual 8/12/16-pixel glyph width. */
static void text_center(uint16_t y, const char *text, uint16_t color,
                        uint16_t background, uint8_t size) {
    int width = (int)strlen(text) * (size / 2);
    int x = (SCREEN_WIDTH - width) / 2;
    if (x < 0) x = 0;
    lcd_show_string((uint16_t)x, y, (char *)text, color, background, size, 0);
}

/* lcd_fill uses exclusive end coordinates. Clip moving objects before
 * passing coordinates to the LCD's unsigned-address interface. */
static void fill_field(int x1, int y1, int x2, int y2, uint16_t color) {
    if (x1 < 0) x1 = 0;
    if (y1 < UI_BAR_HEIGHT) y1 = UI_BAR_HEIGHT;
    if (x2 > SCREEN_WIDTH) x2 = SCREEN_WIDTH;
    if (y2 > SCREEN_HEIGHT) y2 = SCREEN_HEIGHT;
    if (x1 < x2 && y1 < y2) lcd_fill(x1, y1, x2, y2, color);
}

static void fill_brick_part(int x1, int y1, int x2, int y2,
                            uint16_t color, int visible_bottom) {
    if (y2 > visible_bottom) y2 = visible_bottom;
    fill_field(x1, y1, x2, y2, color);
}

/* Scanline circles avoid sending off-screen pixels during ball loss. */
static void field_disc(float cx, float cy, float radius, uint16_t color) {
    if (!lcd_tile_intersects((int)floorf(cx - radius), (int)floorf(cy - radius),
        (int)ceilf(cx + radius) + 1, (int)ceilf(cy + radius) + 1)) return;
    int first_y = (int)ceilf(cy - radius);
    int last_y = (int)floorf(cy + radius);
    if (first_y < UI_BAR_HEIGHT) first_y = UI_BAR_HEIGHT;
    if (last_y >= SCREEN_HEIGHT) last_y = SCREEN_HEIGHT - 1;
    for (int y = first_y; y <= last_y; ++y) {
        float offset_y = y - cy;
        float extent = sqrtf(fmaxf(0.0f, radius * radius - offset_y * offset_y));
        int first_x = (int)ceilf(cx - extent);
        int end_x = (int)floorf(cx + extent) + 1;
        fill_field(first_x, y, end_x, y + 1, color);
    }
}

static void draw_action(uint16_t y, const char *label, uint16_t accent) {
    lcd_fill(20, y, 220, y + 34, accent);
    text_center(y + 9, label, UI_BG, accent, 16);
}

static void draw_card(uint16_t top, uint16_t bottom, uint16_t accent) {
    lcd_fill(20, top + 4, 224, bottom + 4, UI_BG);
    lcd_fill(16, top, 220, bottom, UI_PANEL);
    lcd_draw_rectangle(16, top, 219, bottom - 1, UI_EDGE);
    lcd_fill(16, top, 220, top + 3, accent);
}

static void draw_menu_background(void) {
    lcd_clear(UI_BG);
    lcd_draw_rectangle(7, 7, 232, 312, UI_EDGE);
    lcd_fill(7, 7, 65, 10, UI_CYAN);
    lcd_fill(175, 310, 233, 313, UI_PURPLE);
    for (int y = 24; y < 300; y += 24) {
        lcd_draw_point(15, y, UI_EDGE);
        lcd_draw_point(224, y, UI_EDGE);
    }
}

static void paint_pause_overlay(const BreakerState *state) {
    lcd_fill(36, 162, 212, 238, UI_BG); /* Small offset shadow. */
    lcd_fill(32, 158, 208, 234, UI_PANEL);
    lcd_draw_rectangle(32, 158, 207, 233, UI_CYAN);
    lcd_fill(32, 158, 208, 161, UI_CYAN);
    text_center(166, "PAUSED", UI_CYAN, UI_PANEL, 24);
    lcd_draw_line(48, 195, 191, 195, UI_EDGE);
    text_center(200, "BTN 1: RESUME", UI_TEXT, UI_PANEL, 16);
    text_center(219, state->control == CONTROL_POTENTIOMETER ?
                "OR TURN THE KNOB" : "OR PRESS 7 / 9", UI_MUTED, UI_PANEL, 12);
}

static void paint_start_screen(const void *context) {
    (void)context;
    draw_menu_background();
    text_center(22, "B R I C K  /  0 1", UI_MUTED, UI_BG, 16);
    text_center(45, "NEON", UI_CYAN, UI_BG, 32);
    text_center(77, "BREAKER", UI_TEXT, UI_BG, 32);
    text_center(115, "A NEW ARCADE RUN", UI_MUTED, UI_BG, 16);

    const uint16_t colors[3] = {UI_PURPLE, UI_PINK, UI_CYAN};
    for (int row = 0; row < 3; ++row) {
        for (int col = 0; col < 5; ++col) {
            if ((row == 2 && col == 2) || (row == 1 && col == 3)) continue;
            int x = 28 + col * 38, y = 145 + row * 16;
            lcd_fill(x, y, x + 32, y + 11, colors[row]);
            lcd_fill(x + 3, y + 2, x + 28, y + 3, UI_TEXT);
        }
    }
    for (int i = 0; i < 4; ++i) {
        field_disc(136 - i * 8, 190 + i * 7, 1, UI_EDGE);
    }
    field_disc(141, 185, 5, UI_AMBER);
    field_disc(140, 183, 2, UI_TEXT);
    lcd_fill(86, 221, 154, 229, UI_CYAN);
    lcd_fill(96, 222, 144, 224, UI_TEXT);

    draw_action(232, "BTN 1 / BUTTON", UI_LIME);
    draw_action(276, "BTN 4 / KNOB", UI_CYAN);
}

static void paint_new_game_screen(const void *context) {
    const BreakerState *state = context;
    char value[16];
    /* A fresh-run checklist makes the reset visible before launch. */
    lcd_clear(UI_BG);
    lcd_fill(0, 0, SCREEN_WIDTH, 88, UI_CYAN);
    lcd_show_string(16, 12, "03 / FRESH START", UI_BG, UI_CYAN, 16, 0);
    text_center(39, "NEW GAME", UI_BG, UI_CYAN, 32);
    const char *labels[3] = {"SCORE", "LIVES", "LEVEL"};
    const uint32_t values[3] = {state->score, state->lives, state->level};
    for (int row = 0; row < 3; ++row) {
        int y = 106 + row * 32;
        lcd_fill(16, y, 224, y + 27, UI_PANEL);
        lcd_fill(16, y, 20, y + 27, UI_CYAN);
        lcd_show_string(32, y + 5, (char *)labels[row], UI_MUTED, UI_PANEL, 16, 0);
        snprintf(value, sizeof(value), "%lu", (unsigned long)values[row]);
        lcd_show_string(128, y + 5, value, UI_TEXT, UI_PANEL, 16, 0);
    }
    text_center(219, state->control == CONTROL_POTENTIOMETER ? "TURN THE KNOB" : "PRESS 7 OR 9", UI_CYAN, UI_BG, 24);
    text_center(249, "TO LAUNCH THE BALL", UI_MUTED, UI_BG, 16);
    lcd_fill(16, 285, 224, 286, UI_EDGE);
    text_center(296, "BTN 1:PAUSE  2:END", UI_TEXT, UI_BG, 16);
    if (state->status == GAME_PAUSED) paint_pause_overlay(state);
}

/**
 * @brief Draws the launch instruction card.
 */
static void paint_launch_prompt(const BreakerState *state) {
    draw_card(169, 259, UI_CYAN);
    text_center(182, "READY TO LAUNCH", UI_TEXT, UI_PANEL, 16);
    lcd_draw_line(40, 206, 196, 206, UI_EDGE);
    text_center(216, state->control == CONTROL_POTENTIOMETER ? "TURN THE KNOB" : "PRESS 7 OR 9", UI_CYAN, UI_PANEL, 16);
    text_center(237, "TO RELEASE THE BALL", UI_MUTED, UI_PANEL, 16);
}

/**
 * @brief Paint the complete scene into the currently selected RAM tile.
 */
static void paint_playfield(const void *context) {
    const BreakerState *state = context;
    lcd_clear(UI_BG); /* Clears RAM for this tile, never the live display. */
    draw_ui_bar(state->lives, state->score, state->level);
    draw_bricks(state);
    draw_paddle(&state->paddle);
    for (int i = 0; i < state->ball_count; ++i) draw_ball(&state->balls[i]);
    if (state->waiting_for_launch) paint_launch_prompt(state);
    paint_playfield_border();
    if (state->status == GAME_PAUSED) paint_pause_overlay(state);
}

static void paint_current_scene(const void *context) {
    const BreakerState *state = context;
    if (state->show_new_game_screen && state->waiting_for_launch) paint_new_game_screen(context);
    else paint_playfield(context);
}

/**
 * @brief Displays the game over screen.
 */
static void paint_game_over_screen(const void *context) {
    const BreakerState *state = context;
    char value[24];
    /* Results card with score, level and restart controls. */
    lcd_clear(UI_BG);
    lcd_fill(0, 0, SCREEN_WIDTH, 90, UI_RED_PANEL);
    lcd_fill(0, 0, 8, 90, UI_PINK);
    text_center(14, "02 / RESULTS", UI_PINK, UI_RED_PANEL, 16);
    text_center(39, state->end_reason == GAME_END_BY_PLAYER ? "RUN ENDED" : "GAME OVER",
                UI_PAPER, UI_RED_PANEL, 24);
    text_center(69, state->end_reason == GAME_END_BY_PLAYER ? "STOPPED WITH BTN 2" : "NO LIVES REMAINING",
                UI_PAPER, UI_RED_PANEL, 16);

    text_center(108, "FINAL SCORE", UI_MUTED, UI_BG, 16);
    snprintf(value, sizeof(value), "%05lu", (unsigned long)state->score);
    text_center(130, value, UI_PAPER, UI_BG, 32);
    for (int x = 16; x < 224; x += 12)
        lcd_fill(x, 177, x + 6, 179, UI_EDGE);
    snprintf(value, sizeof(value), "LEVEL %u  /  LIVES %u", state->level, state->lives);
    text_center(190, value, UI_MUTED, UI_BG, 16);

    lcd_fill(16, 231, 224, 294, UI_CYAN);
    lcd_fill(16, 231, 66, 294, UI_PANEL);
    lcd_show_string(33, 244, "3", UI_CYAN, UI_PANEL, 32, 0);
    lcd_show_string(80, 239, "NEW GAME", UI_BG, UI_CYAN, 24, 0);
    lcd_show_string(80, 270, "RESET + PLAY", UI_BG, UI_CYAN, 16, 0);
    text_center(301, "BTN 3 / FRESH START", UI_MUTED, UI_BG, 16);
}

// --- Private Drawing Functions ---

static void draw_ui_bar(uint8_t lives, uint32_t score, uint8_t level) {
    char value[16];
    lcd_fill(0, 0, SCREEN_WIDTH, UI_BAR_HEIGHT, UI_PANEL);
    lcd_show_string(7, 0, "SCORE", UI_MUTED, UI_PANEL, 16, 0);
    snprintf(value, sizeof(value), "%05lu", (unsigned long)score);
    lcd_show_string(7, 14, value, UI_TEXT, UI_PANEL, 16, 0);
    lcd_show_string(63, 0, "1:PAUSE", UI_CYAN, UI_PANEL, 16, 0);
    lcd_show_string(127, 0, "2:END", UI_PINK, UI_PANEL, 16, 0);
    snprintf(value, sizeof(value), "L%02u", level);
    lcd_show_string(111, 14, value, UI_CYAN, UI_PANEL, 16, 0);
    lcd_show_string(176, 0, "LIVES", UI_MUTED, UI_PANEL, 16, 0);
    for (int i = 0; i < MAX_LIVES; ++i) {
        uint16_t color = i < lives ? UI_LIME : UI_EDGE;
        lcd_fill(176 + i * 14, 20, 186 + i * 14, 26, color);
    }
    lcd_draw_line(0, UI_BAR_HEIGHT - 1, SCREEN_WIDTH - 1, UI_BAR_HEIGHT - 1, UI_EDGE);
}

static void paint_playfield_border(void) {
    lcd_draw_rectangle(0, UI_BAR_HEIGHT, SCREEN_WIDTH - 1, SCREEN_HEIGHT - 1, UI_EDGE);
    lcd_draw_line(0, UI_BAR_HEIGHT, 35, UI_BAR_HEIGHT, UI_CYAN);
    lcd_draw_line(SCREEN_WIDTH - 36, UI_BAR_HEIGHT, SCREEN_WIDTH - 1, UI_BAR_HEIGHT, UI_PURPLE);
    lcd_draw_line(0, SCREEN_HEIGHT - 1, 24, SCREEN_HEIGHT - 1, UI_CYAN);
    lcd_draw_line(SCREEN_WIDTH - 25, SCREEN_HEIGHT - 1, SCREEN_WIDTH - 1, SCREEN_HEIGHT - 1, UI_PURPLE);
}

static void draw_bricks(const BreakerState *state) {
    for (int row = 0; row < BRICK_ROWS; ++row) {
        for (int col = 0; col < BRICK_COLS; ++col) {
            const BreakerBrick *brick = &state->bricks[row][col];
            if (brick->state == BRICK_STATE_DESTROYED) continue;
            int x = brick->x, y = (int16_t)brick->y;
            int w = brick->width, h = brick->height;
            int visible_height = brick->state == BRICK_STATE_INCOMING ? brick->reveal_height : h;
            if (visible_height == 0) continue;
            int visible_bottom = y + visible_height;
            if (!lcd_tile_intersects(x, y, x + w, visible_bottom)) continue;
            if (y + h <= UI_BAR_HEIGHT || y >= SCREEN_HEIGHT) continue;
            fill_brick_part(x, y, x + w, y + h, UI_EDGE, visible_bottom);
            fill_brick_part(x + 1, y + 1, x + w - 1, y + h - 2, brick->color, visible_bottom);
            fill_brick_part(x + 3, y + 2, x + w - 3, y + 3, UI_TEXT, visible_bottom);
            fill_brick_part(x + 2, y + h - 3, x + w - 2, y + h - 1, UI_PANEL, visible_bottom);
            if (visible_height < h || y < UI_BAR_HEIGHT || y + h > SCREEN_HEIGHT) continue;
            if (brick->hit_flash > 0) {
                fill_brick_part(x, y, x + w, y + 2, UI_TEXT, visible_bottom);
                fill_brick_part(x, y, x + 2, y + h, UI_TEXT, visible_bottom);
                fill_brick_part(x + w - 2, y, x + w, y + h, UI_TEXT, visible_bottom);
                fill_brick_part(x, y + h - 2, x + w, y + h, UI_TEXT, visible_bottom);
            }
            int cx = x + w / 2, cy = y + h / 2;
            if (brick->special == BRICK_SPECIAL_BALL) {
                field_disc(cx, cy, 4, UI_BG);
                field_disc(cx, cy, 2, UI_TEXT);
            } else if (brick->special == BRICK_SPECIAL_PLUS) {
                fill_field(cx - 1, cy - 4, cx + 2, cy + 5, UI_BG);
                fill_field(cx - 4, cy - 1, cx + 5, cy + 2, UI_BG);
            } else if (brick->special == BRICK_SPECIAL_GROW || brick->special == BRICK_SPECIAL_SPEED) {
                field_disc(cx, cy, 6, UI_BG);
                field_disc(cx, cy, 5, brick->color);
                if (brick->special == BRICK_SPECIAL_GROW) {
                    fill_field(cx - 1, cy - 3, cx + 2, cy + 4, UI_BG);
                    fill_field(cx - 3, cy - 1, cx + 4, cy + 2, UI_BG);
                } else {
                    lcd_draw_line(cx + 2, cy - 4, cx - 2, cy, UI_BG);
                    lcd_draw_line(cx - 2, cy, cx + 2, cy, UI_BG);
                    lcd_draw_line(cx + 2, cy, cx - 2, cy + 4, UI_BG);
                    lcd_draw_line(cx + 3, cy - 4, cx - 1, cy, UI_BG);
                    lcd_draw_line(cx + 3, cy, cx - 1, cy + 4, UI_BG);
                }
            }
        }
    }
}

static void draw_paddle(const BreakerPaddle *paddle) {
    int x = (int)lroundf(paddle->x), y = paddle->y;
    int w = paddle->width, h = paddle->height;
    fill_field(x, y, x + w, y + h, UI_EDGE);
    fill_field(x + 1, y + 1, x + w - 1, y + h - 1, paddle->color);
    fill_field(x + 9, y + 2, x + w - 9, y + 4, UI_TEXT);
    fill_field(x + 5, y + h - 3, x + w - 5, y + h - 1, UI_PANEL);
    fill_field(x + w / 2 - 6, y + 5, x + w / 2 + 6, y + 7, UI_BG);
}

static void draw_ball(const BreakerBall *ball) {
    field_disc(ball->x, ball->y, ball->radius, ball->color);
    if (ball->radius > 2) {
        field_disc(ball->x - 2, ball->y - 2, 2, UI_TEXT);
    }
}

/* Retained scene + bounded dirty rectangles. Each tile is fully composed in
 * RAM before one GRAM burst, including background and every overlapping sprite. */
#define UI_TILE_ROWS 16
#define UI_MAX_DIRTY 16

typedef struct { int16_t x1, y1, x2, y2; } UiRect;
static const UiRect pause_region = {32, 158, 212, 238};
typedef void (*UiPainter)(const void *context);
typedef struct { float x, y, radius; uint16_t color; } BallStamp;
typedef struct { UiRect rect; uint16_t color; uint8_t special, visible, flash; } BrickStamp;
static uint16_t ui_tile_pixels[SCREEN_WIDTH * UI_TILE_ROWS];
static UiRect dirty_rects[UI_MAX_DIRTY];
static uint8_t dirty_count;
static struct {
    uint8_t valid, playfield, ball_count, waiting, paused;
    uint32_t score;
    uint8_t lives, level;
    UiRect paddle;
    uint16_t paddle_color;
    BallStamp balls[MAX_BALLS];
    BrickStamp bricks[BRICK_ROWS][BRICK_COLS];
} ui_cache;

static uint8_t same_rect(UiRect a, UiRect b) {
    return a.x1 == b.x1 && a.y1 == b.y1 && a.x2 == b.x2 && a.y2 == b.y2;
}

static UiRect ball_rect(float x, float y, float radius) {
    UiRect rect = {(int16_t)floorf(x - radius), (int16_t)floorf(y - radius),
        (int16_t)ceilf(x + radius + 1), (int16_t)ceilf(y + radius + 1)};
    return rect;
}

static UiRect paddle_rect(const BreakerPaddle *paddle) {
    int x = (int)lroundf(paddle->x);
    UiRect rect = {x, paddle->y, x + paddle->width, paddle->y + paddle->height};
    return rect;
}

static BrickStamp brick_stamp(const BreakerBrick *brick) {
    uint8_t visible = brick->state == BRICK_STATE_DESTROYED ? 0 :
        brick->state == BRICK_STATE_INCOMING ? brick->reveal_height : brick->height;
    BrickStamp stamp = {{brick->x, brick->y, brick->x + brick->width,
        brick->y + visible}, brick->color, (uint8_t)brick->special, visible, brick->hit_flash > 0};
    return stamp;
}

static void add_dirty(UiRect rect) {
    if (rect.x1 < 0) rect.x1 = 0;
    if (rect.y1 < 0) rect.y1 = 0;
    if (rect.x2 > SCREEN_WIDTH) rect.x2 = SCREEN_WIDTH;
    if (rect.y2 > SCREEN_HEIGHT) rect.y2 = SCREEN_HEIGHT;
    if (rect.x1 >= rect.x2 || rect.y1 >= rect.y2) return;
    for (int i = 0; i < dirty_count; ) {
        UiRect old = dirty_rects[i];
        if (rect.x1 <= old.x2 + BRICK_GAP && rect.x2 + BRICK_GAP >= old.x1 &&
            rect.y1 <= old.y2 + BRICK_GAP && rect.y2 + BRICK_GAP >= old.y1) {
            if (old.x1 < rect.x1) rect.x1 = old.x1;
            if (old.y1 < rect.y1) rect.y1 = old.y1;
            if (old.x2 > rect.x2) rect.x2 = old.x2;
            if (old.y2 > rect.y2) rect.y2 = old.y2;
            dirty_rects[i] = dirty_rects[--dirty_count];
            i = 0;
        } else ++i;
    }
    if (dirty_count == UI_MAX_DIRTY) {
        for (int i = 0; i < dirty_count; ++i) {
            UiRect old = dirty_rects[i];
            if (old.x1 < rect.x1) rect.x1 = old.x1;
            if (old.y1 < rect.y1) rect.y1 = old.y1;
            if (old.x2 > rect.x2) rect.x2 = old.x2;
            if (old.y2 > rect.y2) rect.y2 = old.y2;
        }
        dirty_count = 0;
    }
    dirty_rects[dirty_count++] = rect;
}

static void render_area(UiRect rect, UiPainter painter, const void *context) {
    for (int y = rect.y1; y < rect.y2; y += UI_TILE_ROWS) {
        int height = rect.y2 - y;
        if (height > UI_TILE_ROWS) height = UI_TILE_ROWS;
        lcd_begin_tile(rect.x1, y, rect.x2 - rect.x1, height, ui_tile_pixels);
        painter(context);
        lcd_end_tile();
    }
}

static void remember_playfield(const BreakerState *state) {
    ui_cache.valid = ui_cache.playfield = 1;
    ui_cache.score = state->score; ui_cache.lives = state->lives; ui_cache.level = state->level;
    ui_cache.waiting = state->waiting_for_launch;
    ui_cache.paused = state->status == GAME_PAUSED;
    ui_cache.paddle = paddle_rect(&state->paddle);
    ui_cache.paddle_color = state->paddle.color;
    ui_cache.ball_count = state->ball_count;
    for (int i = 0; i < state->ball_count; ++i) {
        const BreakerBall *ball = &state->balls[i];
        ui_cache.balls[i] = (BallStamp){ball->x, ball->y, ball->radius, ball->color};
    }
    for (int row = 0; row < BRICK_ROWS; ++row)
        for (int col = 0; col < BRICK_COLS; ++col)
            ui_cache.bricks[row][col] = brick_stamp(&state->bricks[row][col]);
    dirty_count = 0;
}

static void full_screen(UiPainter painter, const BreakerState *state, uint8_t playfield) {
    render_area((UiRect){0, 0, SCREEN_WIDTH, SCREEN_HEIGHT}, painter, state);
    dirty_count = 0;
    if (playfield) remember_playfield(state);
    else ui_cache.valid = ui_cache.playfield = 0;
}

static void dirty_playfield(const BreakerState *state) {
    if (!ui_cache.valid || !ui_cache.playfield) {
        full_screen(paint_playfield, state, 1);
        return;
    }
    if (ui_cache.score != state->score) add_dirty((UiRect){7, 14, 87, 30});
    if (ui_cache.level != state->level) add_dirty((UiRect){111, 14, 143, 30});
    if (ui_cache.lives != state->lives) add_dirty((UiRect){176, 20, 218, 26});
    if (ui_cache.waiting != state->waiting_for_launch) add_dirty((UiRect){16, 169, 224, 263});
    if (ui_cache.paused != (state->status == GAME_PAUSED)) add_dirty(pause_region);
    UiRect paddle = paddle_rect(&state->paddle);
    if (!same_rect(ui_cache.paddle, paddle) || ui_cache.paddle_color != state->paddle.color) {
        add_dirty(ui_cache.paddle); add_dirty(paddle);
    }
    for (int i = 0; i < MAX_BALLS; ++i) {
        uint8_t old_exists = i < ui_cache.ball_count, new_exists = i < state->ball_count;
        BallStamp old = old_exists ? ui_cache.balls[i] : (BallStamp){0};
        const BreakerBall *ball = new_exists ? &state->balls[i] : 0;
        if (old_exists && new_exists && old.x == ball->x && old.y == ball->y &&
            old.radius == ball->radius && old.color == ball->color) continue;
        if (old_exists) add_dirty(ball_rect(old.x, old.y, old.radius));
        if (new_exists) add_dirty(ball_rect(ball->x, ball->y, ball->radius));
    }
    for (int row = 0; row < BRICK_ROWS; ++row)
        for (int col = 0; col < BRICK_COLS; ++col) {
            BrickStamp old = ui_cache.bricks[row][col];
            BrickStamp next = brick_stamp(&state->bricks[row][col]);
            if ((old.visible || next.visible) && (!same_rect(old.rect, next.rect) ||
                old.visible != next.visible || old.color != next.color || old.special != next.special || old.flash != next.flash)) {
                add_dirty(old.rect); add_dirty(next.rect);
            }
        }
    for (int i = 0; i < dirty_count; ++i) render_area(dirty_rects[i], paint_playfield, state);
    remember_playfield(state);
}

void scene_invalidate(void) {
    ui_cache.valid = 0;
    dirty_count = 0;
}

void scene_show_menu(void) { full_screen(paint_start_screen, 0, 0); }
void scene_show_round_setup(const BreakerState *state) { full_screen(paint_new_game_screen, state, 0); }
void scene_show_results(const BreakerState *state) { full_screen(paint_game_over_screen, state, 0); }

void scene_refresh_pause(const BreakerState *state) {
    /* Both insertion and removal are fully composed in RAM tiles. Rendering
     * the original scene here also restores any balls/bricks under the card. */
    render_area(pause_region, paint_current_scene, state);
    ui_cache.paused = state->status == GAME_PAUSED;
}

void scene_draw_playfield(const BreakerState *state) {
    if (state->show_new_game_screen && state->waiting_for_launch) scene_show_round_setup(state);
    else dirty_playfield(state);
}

void scene_present(BreakerState *state) {
    scene_draw_playfield(state);
    state->paddle.prev_x = state->paddle.x;
    for (int i = 0; i < state->ball_count; ++i) {
        state->balls[i].prev_x = state->balls[i].x;
        state->balls[i].prev_y = state->balls[i].y;
        state->balls[i].prev_radius = state->balls[i].radius;
    }
}

/* Physics only invalidates old/new areas. No intermediate erase is displayed. */

void scene_mark_ball(BreakerBall *ball) {
    add_dirty(ball_rect(ball->prev_x, ball->prev_y, ball->prev_radius));
    add_dirty(ball_rect(ball->x, ball->y, ball->radius));
}
void scene_mark_removed_ball(const BreakerBall *ball) { add_dirty(ball_rect(ball->x, ball->y, ball->radius)); }
void scene_mark_brick(const BreakerBrick *brick) {
    add_dirty((UiRect){brick->x, brick->y, brick->x + brick->width, brick->y + brick->height});
}

typedef struct { uint32_t score; uint8_t lives, level; } HudPaint;
static void paint_hud(const void *context) {
    const HudPaint *hud = context;
    draw_ui_bar(hud->lives, hud->score, hud->level);
}
void scene_present_hud(uint32_t score, uint8_t lives, uint8_t level) {
    HudPaint hud = {score, lives, level};
    if (!ui_cache.valid || !ui_cache.playfield) {
        render_area((UiRect){0, 0, SCREEN_WIDTH, UI_BAR_HEIGHT}, paint_hud, &hud);
        ui_cache.valid = 0;
        return;
    }
    if (score != ui_cache.score) render_area((UiRect){7, 14, 87, 30}, paint_hud, &hud);
    if (level != ui_cache.level) render_area((UiRect){111, 14, 143, 30}, paint_hud, &hud);
    if (lives != ui_cache.lives) render_area((UiRect){176, 20, 218, 26}, paint_hud, &hud);
    ui_cache.score = score; ui_cache.lives = lives; ui_cache.level = level;
}
