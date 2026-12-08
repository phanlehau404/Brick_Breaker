#include "breaker_session.h"
#include "breaker_motion.h"
#include "breaker_runtime.h"
#include "breaker_palette.h"
#include "button.h"
#include "main.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

#define GRID_PADDING_X ((SCREEN_WIDTH - BRICK_COLS * BRICK_WIDTH - (BRICK_COLS - 1) * BRICK_GAP) / 2)
#define GRID_START_Y (UI_BAR_HEIGHT + 20)

static uint16_t durability_color(uint8_t hits) {
    return hits >= 3 ? UI_PURPLE : hits == 2 ? UI_AMBER : UI_CYAN;
}

uint8_t round_pick_durability(uint16_t roll) {
    return roll < 600 ? 1 : roll < 800 ? 2 : 3;
}

uint8_t round_damage_brick(BreakerBrick *brick) {
    if (brick->hits_left > 1) {
        --brick->hits_left;
        brick->color = durability_color(brick->hits_left);
        brick->hit_flash = 0.10f;
        return 0;
    }
    brick->hits_left = 0;
    brick->hit_flash = 0;
    brick->state = BRICK_STATE_DESTROYED;
    return 1;
}

void round_tick_hits(BreakerState *state, float dt) {
    for (int row = 0; row < BRICK_ROWS; ++row)
        for (int col = 0; col < BRICK_COLS; ++col) {
            BreakerBrick *brick = &state->bricks[row][col];
            brick->hit_flash = fmaxf(0, brick->hit_flash - dt);
        }
}

static uint16_t random_roll(void) {
    const int limit = RAND_MAX - RAND_MAX % 1000;
    int value;
    do { value = rand(); } while (value >= limit);
    return (uint16_t)(value % 1000);
}

static void scale_round_balls(BreakerState *state, float multiplier) {
    for (int i = 0; i < state->ball_count; ++i) {
        BreakerBall *ball = &state->balls[i];
        ball->dx *= multiplier;
        ball->dy *= multiplier;
        ball->speed_scale *= multiplier;
    }
}

/* Rejection sampling keeps each of the 1000 reward rolls equally likely. */
static BrickEffect roll_brick_effect(void) {
    return round_pick_brick_effect(random_roll());
}

void round_reset(BreakerState *state) {
    memset(state, 0, sizeof(*state));
    state->paddle.width = PADDLE_WIDTH;
    state->paddle.height = PADDLE_HEIGHT;

    // Start centered; movement comes only from BTN 9 and BTN 11.
    state->paddle.x = (SCREEN_WIDTH - state->paddle.width) / 2.0f;
    state->paddle.prev_x = state->paddle.x;
    state->paddle.y = SCREEN_HEIGHT - state->paddle.height - 5;
    state->paddle.color = UI_CYAN;
    state->lives = INITIAL_LIVES;
    state->level = 1;
    state->status = GAME_PLAYING;

    round_prepare_ball(state);

    // Reveal every fresh board row by row, starting with the top row.
    round_build_board(state, state->level, 1);
}

void round_split_ball(BreakerState *state, const BreakerBall *template_ball) {
    if (state->ball_count >= MAX_BALLS) return;
    // Copy template ball to new slot
    BreakerBall *new_ball = &state->balls[state->ball_count++];
    *new_ball = *template_ball;
    // Size rewards belong only to the ball that actually collected them.
    new_ball->radius = new_ball->prev_radius = BALL_RADIUS;
    new_ball->size_stacks = 0;
    // Offset new ball slightly to avoid immediate overlap
    new_ball->x += 8;
    new_ball->y -= 5;
    // Give slightly different velocity to spread apart
    new_ball->dx = template_ball->dx * 0.9f - (template_ball->dx > 0 ? BALL_SPLIT_X_OFFSET : -BALL_SPLIT_X_OFFSET) * template_ball->speed_scale;
    new_ball->dy = template_ball->dy * 0.95f;
    /* Spread the direction without inheriting a cumulative speed penalty. */
    motion_ensure_speed(new_ball, fmaxf(hypotf(template_ball->dx, template_ball->dy),
                                      BALL_MIN_PLAY_SPEED * new_ball->speed_scale));
    motion_limit_shallow_angle(new_ball);
    new_ball->prev_x = new_ball->x;
    new_ball->prev_y = new_ball->y;
}

void round_add_life(BreakerState *state) {
    // At the cap, the brick still gives only its normal 10 points.
    if (state->lives < MAX_LIVES) {
        state->lives++;
    }
}

void round_build_board(BreakerState *state, uint8_t level, uint8_t animate) {
    state->brick_reveal_elapsed = 0;
    state->brick_dropping = animate != 0;
    
    srand((unsigned int)HAL_GetTick() + level);
    for (int row = 0; row < BRICK_ROWS; row++) {
        for (int col = 0; col < BRICK_COLS; col++) {
            BreakerBrick *brick = &state->bricks[row][col];
            brick->width = BRICK_WIDTH;
            brick->height = BRICK_HEIGHT;
            brick->x = GRID_PADDING_X + col * (BRICK_WIDTH + BRICK_GAP);
            
            brick->y = GRID_START_Y + row * (BRICK_HEIGHT + BRICK_GAP);
            brick->state = animate ? BRICK_STATE_INCOMING : BRICK_STATE_ACTIVE;
            brick->reveal_height = animate ? 0 : brick->height;
            brick->hits_left = round_pick_durability(random_roll());
            brick->hit_flash = 0;
            brick->color = durability_color(brick->hits_left);
            brick->special = roll_brick_effect();
        }
    }
}

void round_next_level(BreakerState *state) {
    state->level++;
    // Retain the existing 15% level progression on top of the faster base.
    scale_round_balls(state, BALL_LEVEL_SPEED_MULT);
    // Reveal the next board from the top row down.
    round_build_board(state, state->level, 1);
}

void round_reveal_step(BreakerState *state, float dt) {
    if (!state->brick_dropping || dt <= 0) return;
    state->brick_reveal_elapsed = fminf(state->brick_reveal_elapsed + dt,
                                      BRICK_ROWS * BRICK_ROW_REVEAL_SECONDS);
    uint8_t pending = 0;
    for (int row = 0; row < BRICK_ROWS; ++row) {
        float progress = state->brick_reveal_elapsed / BRICK_ROW_REVEAL_SECONDS - row;
        progress = CLAMP(progress, 0.0f, 1.0f);
        for (int col = 0; col < BRICK_COLS; ++col) {
            BreakerBrick *brick = &state->bricks[row][col];
            if (brick->state != BRICK_STATE_INCOMING) continue;
            brick->reveal_height = (uint8_t)(progress * brick->height + 0.0001f);
            if (brick->reveal_height >= brick->height) {
                brick->reveal_height = brick->height;
                brick->state = BRICK_STATE_ACTIVE;
            } else {
                pending = 1;
            }
        }
    }
    state->brick_dropping = pending;
}

void ball_set_launch_velocity(BreakerBall *ball, const BreakerPaddle *paddle) {
    /* Launch upward; paddle position supplies the horizontal aim. */
    float paddle_center = paddle->x + paddle->width / 2.0f;
    float screen_center = SCREEN_WIDTH / 2.0f;
    float max_offset = (SCREEN_WIDTH - paddle->width) / 2.0f;
    float normalized_offset = (paddle_center - screen_center) / max_offset; // Range: -1.0 to 1.0
    ball->dx = -normalized_offset * BALL_LAUNCH_X_MAX * ball->speed_scale;
    ball->dy = -BALL_MIN_PLAY_SPEED * ball->speed_scale;
}

BrickEffect round_pick_brick_effect(uint16_t roll) {
    if (roll < 650) return BRICK_SPECIAL_NONE;
    if (roll < 725) return BRICK_SPECIAL_BALL;
    if (roll < 800) return BRICK_SPECIAL_PLUS;
    if (roll < 900) return BRICK_SPECIAL_GROW;
    return BRICK_SPECIAL_SPEED;
}

void round_prepare_ball(BreakerState *state) {
    BreakerBall *ball = &state->balls[0];
    memset(ball, 0, sizeof(*ball));
    ball->radius = ball->prev_radius = BALL_RADIUS;
    ball->color = UI_AMBER;
    float global_bonus = 1.0f;
    for (int i = 0; i < state->speed_stacks; ++i) global_bonus *= BALL_POWER_SPEED_MULT;
    ball->speed_scale = powf(BALL_LEVEL_SPEED_MULT, state->level - 1) * global_bonus;
    ball->x = ball->prev_x = state->paddle.x + state->paddle.width / 2.0f;
    ball->y = ball->prev_y = state->paddle.y - ball->radius - 1.0f;
    ball_set_launch_velocity(ball, &state->paddle);
    state->pot_anchor = paddle_pot_position(state->pot_sample, state->paddle.width);
    state->ball_count = 1;
    state->paddle.velocity = 0;
    state->launch_armed = !button_is_down(GAME_BUTTON_LEFT) && !button_is_down(GAME_BUTTON_RIGHT);
}

void round_grow_ball(BreakerBall *ball) {
    if (ball->size_stacks >= MAX_SIZE_STACKS) return;
    ++ball->size_stacks;
    ball->radius *= BALL_GROW_MULT;
    ball->x = CLAMP(ball->x, ball->radius + 1.0f,
                   SCREEN_WIDTH - ball->radius - 2.0f);
    ball->y = CLAMP(ball->y, UI_BAR_HEIGHT + ball->radius + 1.0f,
                   SCREEN_HEIGHT - ball->radius - 2.0f);
}

void round_accelerate(BreakerState *state) {
    if (state->speed_stacks >= MAX_SPEED_STACKS) return;
    ++state->speed_stacks;
    scale_round_balls(state, BALL_POWER_SPEED_MULT);
}

void round_award_brick(BreakerState *state, BreakerBall *ball, BrickEffect special) {
    state->score += 10;
    switch (special) {
    case BRICK_SPECIAL_BALL: round_split_ball(state, ball); break;
    case BRICK_SPECIAL_PLUS: round_add_life(state); break;
    case BRICK_SPECIAL_GROW: round_grow_ball(ball); break;
    case BRICK_SPECIAL_SPEED: round_accelerate(state); break;
    default: break;
    }
}
