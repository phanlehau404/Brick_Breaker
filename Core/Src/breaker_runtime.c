#include "breaker_runtime.h"
#include "breaker_session.h"
#include "breaker_motion.h"
#include "breaker_render.h"
#include "button.h"
#include "buzzer.h"
#include "software_timer.h"
#include <math.h>

static void enter_fresh_round(BreakerState *state) {
    PaddleControl control = state->control;
    uint16_t sample = state->pot_sample;
    uint8_t valid = state->pot_valid;
    round_reset(state);
    state->control = control;
    state->pot_sample = sample;
    state->pot_valid = valid;
    state->pot_anchor = paddle_pot_position(sample, state->paddle.width);
    state->waiting_for_launch = 1;
    state->show_new_game_screen = 1;
    timer2_set_rate(GAME_TARGET_FPS);
    scene_draw_playfield(state);
    buzzer_play(BUZZER_START);
}

void breaker_poll_buttons(BreakerState *state) {
    /* Consume all three events once, even when inactive in this state.
     * A BTN 3 press during play must never restart a later results screen. */
    uint8_t pot_mode = button_clicked(GAME_BUTTON_POT_MODE);
    uint8_t pause = button_clicked(GAME_BUTTON_PAUSE);
    uint8_t end = button_clicked(GAME_BUTTON_END);
    uint8_t new_game = button_clicked(GAME_BUTTON_NEW);

    uint8_t left_tap = 0, right_tap = 0;
    if (state->status != GAME_PLAYING) {
        left_tap = button_clicked(GAME_BUTTON_LEFT);
        right_tap = button_clicked(GAME_BUTTON_RIGHT);
    }

    switch (state->status) {
    case GAME_START_SCREEN:
        if (pause || pot_mode) {
            state->control = pause ? CONTROL_BUTTONS : CONTROL_POTENTIOMETER;
            enter_fresh_round(state);
        }
        break;
    case GAME_PLAYING:
        if (end) {
            state->end_reason = GAME_END_BY_PLAYER;
            state->status = GAME_OVER;
            state->paddle.velocity = 0;
            timer2_set_rate(GAME_TARGET_FPS);
            scene_show_results(state);
            buzzer_play(BUZZER_END_RUN);
        } else if (pause) {
            state->pot_anchor = paddle_pot_position(state->pot_sample, state->paddle.width);
            state->status = GAME_PAUSED;
            state->paddle.velocity = 0;
            state->resume_direction = 0;
            /* Discard movement queued before/simultaneously with pause. A
             * direction held through pause must be released and pressed anew. */
            button_clicked(GAME_BUTTON_LEFT);
            button_clicked(GAME_BUTTON_RIGHT);
            timer2_set_rate(GAME_TARGET_FPS);
            scene_refresh_pause(state);
            buzzer_play(BUZZER_PAUSE);
        }
        break;
    case GAME_PAUSED: {
        uint8_t left_down = button_is_down(GAME_BUTTON_LEFT);
        uint8_t right_down = button_is_down(GAME_BUTTON_RIGHT);
        int8_t direction = (int8_t)(right_down || right_tap) - (int8_t)(left_down || left_tap);
        uint8_t direction_resume = direction != 0 && (left_tap || right_tap);
        if (state->control == CONTROL_POTENTIOMETER)
            direction_resume = state->pot_valid && fabsf(paddle_pot_position(state->pot_sample, state->paddle.width) - state->pot_anchor) > 3.0f;
        if (pause || direction_resume) {
            state->status = GAME_PLAYING;
            state->paddle.velocity = 0;
            state->resume_direction = direction_resume && state->control == CONTROL_BUTTONS ? direction : 0;
            if (state->waiting_for_launch) {
                state->launch_armed = direction_resume || (!left_down && !right_down);
            }
            timer2_set_rate(GAME_TARGET_FPS);
            scene_refresh_pause(state);
            buzzer_play(BUZZER_RESUME);
        }
        break;
    }
    case GAME_OVER:
        if (new_game) enter_fresh_round(state);
        break;
    default:
        break;
    }
}

float paddle_pot_position(uint16_t sample, float width) {
    float fraction = CLAMP(((float)sample / 4095.0f - 0.20f) / 0.60f, 0.0f, 1.0f);
    return fraction * (SCREEN_WIDTH - width);
}

void breaker_set_pot_sample(BreakerState *state, uint16_t sample) {
    if (sample > 4095) sample = 4095;
    if (!state->pot_valid &&
        (state->status == GAME_PAUSED || state->waiting_for_launch))
        state->pot_anchor = paddle_pot_position(sample, state->paddle.width);
    state->pot_sample = sample;
    state->pot_valid = 1;
}

static void drive_selected_control(BreakerState *state, int8_t direction, float dt) {
    if (state->control == CONTROL_BUTTONS) { paddle_drive(state, direction, dt); return; }
    float target = paddle_pot_position(state->pot_sample, state->paddle.width);
    float start = state->paddle.x;
    if (fabsf(target - start) > 0.35f) {
        state->paddle.x += (target - start) * dt / (0.03f + dt);
        if (fabsf(target - state->paddle.x) < 0.35f) state->paddle.x = target;
    }
    state->paddle.velocity = (state->paddle.x - start) / dt;
}

void paddle_drive(BreakerState *state, int8_t direction, float dt) {
    if (dt <= 0) return;
    BreakerPaddle *paddle = &state->paddle;
    direction = direction > 0 ? 1 : direction < 0 ? -1 : 0;
    float target = direction * PADDLE_MAX_SPEED;
    float velocity = paddle->velocity;
    if (velocity * direction < 0) velocity = 0;
    float change = target - velocity;
    float rate = direction ? PADDLE_ACCELERATION : PADDLE_BRAKING;
    float ramp_time = fminf(dt, fabsf(change) / rate);
    float acceleration = change > 0 ? rate : change < 0 ? -rate : 0;
    paddle->x += velocity * ramp_time + 0.5f * acceleration * ramp_time * ramp_time
                 + target * (dt - ramp_time);
    paddle->velocity = fabsf(change) <= rate * dt ? target : velocity + acceleration * ramp_time;
    float max_x = SCREEN_WIDTH - paddle->width;
    if (paddle->x <= 0) {
        paddle->x = 0;
        if (paddle->velocity < 0) paddle->velocity = 0;
    } else if (paddle->x >= max_x) {
        paddle->x = max_x;
        if (paddle->velocity > 0) paddle->velocity = 0;
    }
}

void breaker_update(BreakerState *state, float dt) {
    if (state->status != GAME_PLAYING || dt <= 0) return;
    round_tick_hits(state, dt);
    uint8_t was_revealing = state->brick_dropping;
    // The fresh-start checklist hides the field; begin when it is opened.
    if (!state->show_new_game_screen) round_reveal_step(state, dt);
    uint8_t left_down = button_is_down(GAME_BUTTON_LEFT);
    uint8_t right_down = button_is_down(GAME_BUTTON_RIGHT);
    /* Keep brief taps that began and ended between two rendered frames. */
    uint8_t left_tap = button_clicked(GAME_BUTTON_LEFT);
    uint8_t right_tap = button_clicked(GAME_BUTTON_RIGHT);
    int8_t direction = (int8_t)(right_down || right_tap) - (int8_t)(left_down || left_tap);
    if (!left_down && !right_down && !left_tap && !right_tap)
        direction = state->resume_direction;
    state->resume_direction = 0;
    if (left_down && right_down) state->paddle.velocity = 0;

    if (state->control == CONTROL_POTENTIOMETER) {
        direction = state->pot_valid && fabsf(paddle_pot_position(state->pot_sample, state->paddle.width) - state->pot_anchor) > 3.0f ? 1 : 0;
        if (direction) state->launch_armed = 1;
    }
    if (state->waiting_for_launch) {
        if (!left_down && !right_down) state->launch_armed = 1;
        if (!state->launch_armed || !direction) {
            if (was_revealing && !state->show_new_game_screen) scene_present(state);
            return;
        }
        state->waiting_for_launch = state->show_new_game_screen = 0;
        drive_selected_control(state, direction, dt);
        BreakerBall *ball = &state->balls[0];
        ball->x = ball->prev_x = state->paddle.x + state->paddle.width / 2.0f;
        ball->y = ball->prev_y = state->paddle.y - ball->radius - 1;
        ball_set_launch_velocity(ball, &state->paddle);
        buzzer_play(BUZZER_LAUNCH);
        timer2_set_rate(GAME_TARGET_FPS);
        scene_draw_playfield(state);
        return;
    }
    float paddle_start_x = state->paddle.x;
    drive_selected_control(state, direction, dt);
    motion_step_with_paddle(state, dt, paddle_start_x);
    if (state->status == GAME_PLAYING && !state->waiting_for_launch)
        scene_present(state);
}
