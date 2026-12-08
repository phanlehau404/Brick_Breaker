#include "breaker_runtime.h"
#include "breaker_session.h"
#include "breaker_motion.h"
#include "breaker_contacts.h"
#include "breaker_render.h"
#include "lcd.h"
#include "breaker_contacts.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>

static void close_to(float actual, float expected) {
    if (fabsf(actual - expected) >= 0.01f)
        fprintf(stderr, "Collision check: expected %.6f, got %.6f\n", expected, actual);
    assert(fabsf(actual - expected) < 0.01f);
}

static void empty_world(BreakerState *state) {
    round_reset(state);
    state->brick_dropping = state->waiting_for_launch = state->show_new_game_screen = 0;
    for (int row = 0; row < BRICK_ROWS; ++row)
        for (int col = 0; col < BRICK_COLS; ++col)
            state->bricks[row][col].state = BRICK_STATE_DESTROYED;
    /* A hidden brick keeps these tests on the same level. */
    state->bricks[BRICK_ROWS - 1][BRICK_COLS - 1].state = BRICK_STATE_INCOMING;
}

static void set_ball(BreakerBall *ball, float x, float y, float vx, float vy) {
    ball->x = ball->prev_x = x;
    ball->y = ball->prev_y = y;
    ball->dx = vx; ball->dy = vy;
}

static void set_brick(BreakerState *state, int index, int x, int y, BrickEffect special) {
    BreakerBrick *brick = &state->bricks[index / BRICK_COLS][index % BRICK_COLS];
    brick->x = x; brick->y = y; brick->width = 32; brick->height = 16;
    brick->state = BRICK_STATE_ACTIVE; brick->hits_left = 1; brick->special = special;
    brick->reveal_height = brick->height;
}

static void compare_balls(const BreakerBall *first, const BreakerBall *second) {
    close_to(first->x, second->x); close_to(first->y, second->y);
    close_to(first->dx, second->dx); close_to(first->dy, second->dy);
}

static void check_speed_and_angles(void) {
    BreakerState state;
    empty_world(&state);
    close_to(state.balls[0].dy, -130.0f); /* Base launch uses the configured minimum. */
    state.balls[0].x = 120; state.balls[0].y = 220;
    state.balls[0].dx = 74.52f;
    float speed = hypotf(state.balls[0].dx, state.balls[0].dy);
    round_split_ball(&state, &state.balls[0]);
    round_split_ball(&state, &state.balls[1]);
    for (int i = 1; i < 3; ++i) {
        close_to(hypotf(state.balls[i].dx, state.balls[i].dy), speed);
        assert(state.balls[i].dy < 0 && state.balls[i].size_stacks == 0);
    }

    /* A center catch must retain the incoming total speed, even with almost
     * no vertical motion. A second catch must not double it again. */
    empty_world(&state);
    BreakerBall *ball = &state.balls[0];
    for (int catch = 0; catch < 2; ++catch) {
        set_ball(ball, state.paddle.x + state.paddle.width / 2.0f,
                 state.paddle.y - ball->radius + 1, catch ? 0 : 300,
                 catch ? hypotf(300, 1) : 1);
        assert(motion_resolve_paddle(ball, &state.paddle));
        close_to(ball->dx, 0); close_to(ball->dy, -hypotf(300, 1));
    }
    for (int side = 0; side < 3; ++side) {
        set_ball(ball, state.paddle.x + side * state.paddle.width / 2.0f,
                 state.paddle.y - ball->radius + 1, 0, 1);
        assert(motion_resolve_paddle(ball, &state.paddle));
        close_to(hypotf(ball->dx, ball->dy), side == 1 ? 130.0f : 186.827087f);
        close_to(ball->dx, (side - 1) * 175.56f);
        assert(ball->dy < 0);
    }

    /* Either side wall, rising/falling/exactly horizontal: preserve speed
     * and vertical sign, but leave at least 20 degrees above/below horizontal. */
    for (int side = 0; side < 2; ++side)
        for (int vertical = -1; vertical <= 1; ++vertical) {
            empty_world(&state); ball = &state.balls[0];
            float x = side ? SCREEN_WIDTH - 2 - ball->radius : ball->radius + 1;
            set_ball(ball, x, 200, side ? 300 : -300, vertical * 0.01f);
            motion_step(&state, GAME_FRAME_DT);
            close_to(hypotf(ball->dx, ball->dy), 300);
            assert(side ? ball->dx < 0 : ball->dx > 0);
            assert(vertical < 0 ? ball->dy < 0 : ball->dy > 0);
            assert(fabsf(ball->dy) >= 300 * sinf(20 * 3.1415926536f / 180) - 0.001f);
        }

    /* This corner's raw reflection is (300, 3). Increasing positive dy
     * would point back inside the corner, so the safe correction goes up. */
    empty_world(&state); ball = &state.balls[0];
    BreakerBrick brick = {.x = 100, .y = 100, .width = 32, .height = 16,
                   .state = BRICK_STATE_ACTIVE};
    float nx = 0.2f, ny = -sqrtf(0.96f), dot = 300 * nx + 3 * ny;
    set_ball(ball, 132 + (ball->radius - 0.01f) * nx,
             100 + (ball->radius - 0.01f) * ny, 300 - 2 * dot * nx, 3 - 2 * dot * ny);
    assert(motion_resolve_brick(ball, &brick));
    close_to(hypotf(ball->dx, ball->dy), hypotf(300, 3));
    assert(ball->dx > 0 && ball->dy < 0 && ball->dx * nx + ball->dy * ny > 0);

    /* The same corner correction must be used by the real swept solver. */
    empty_world(&state); ball = &state.balls[0];
    set_brick(&state, 0, 100, 100, BRICK_SPECIAL_NONE);
    set_ball(ball, 132 + ball->radius * nx - (300 - 2 * dot * nx) * 0.005f,
             100 + ball->radius * ny - (3 - 2 * dot * ny) * 0.005f,
             300 - 2 * dot * nx, 3 - 2 * dot * ny);
    motion_step(&state, GAME_FRAME_DT);
    assert(state.score == 10 && ball->dx > 0 && ball->dy < 0);
    close_to(hypotf(ball->dx, ball->dy), hypotf(300, 3));
    assert(!contact_circle_intersects_rect(ball->x, ball->y, ball->radius, 100, 100, 32, 16));

    /* A previously endless horizontal rally must now reach the bottom in
     * under two seconds, with only a few side bounces and no paddle catch. */
    empty_world(&state); ball = &state.balls[0]; state.paddle.x = 0;
    set_ball(ball, 120, 170, 300, 0.01f);
    int side_bounces = 0;
    for (int frame = 0; frame < 100 && !state.waiting_for_launch; ++frame) {
        float previous_dx = ball->dx;
        motion_step(&state, GAME_FRAME_DT);
        if (!state.waiting_for_launch && previous_dx * ball->dx < 0) ++side_bounces;
    }
    assert(state.waiting_for_launch && state.lives == 2 && side_bounces <= 3);
    puts("Speed checks passed: 130 px/s launch floor, constant-speed paddle catches,");
    puts("no multiball slowdown, safe 20-degree corner/wall exits, bounded side-wall rally.");
}

void check_collisions(void) {
    check_speed_and_angles();
    SweepHit hit;
    assert(contact_sweep_circle_rect(50, 130, 1000, 0, 8.4f, 100, 120, 32, 16, 0.1f, &hit));
    close_to(hit.time, 0.0416f); close_to(hit.nx, -1); close_to(hit.ny, 0);
    assert(!contact_sweep_circle_rect(91.7f, 80, 0, 1000, 8.4f, 100, 100, 32, 16, 0.015f, &hit));
    assert(!contact_sweep_circle_rect(92, 80, 0, 1000, 8, 100, 100, 32, 16, 0.04f, &hit));
    assert(contact_sweep_circle_rect(80, 90, 1000, 200, 8.4f, 100, 100, 32, 16, 0.02f, &hit));
    float vx = 1000, vy = 200;
    contact_reflect(&vx, &vy, hit.nx, hit.ny);
    assert(vx > 0 && vy < 0); /* A corner graze does not reverse both axes. */
    close_to(hypotf(vx, vy), hypotf(1000, 200));

    BreakerState state, other;
    empty_world(&state);
    set_brick(&state, 0, 100, 100, BRICK_SPECIAL_NONE);
    set_brick(&state, 1, 100, 150, BRICK_SPECIAL_NONE);
    state.bricks[0][1].height = 4;
    set_ball(&state.balls[0], 116, 220, 0, -6000);
    empty_world(&other);
    set_brick(&other, 0, 100, 150, BRICK_SPECIAL_NONE);
    other.bricks[0][0].height = 4;
    set_brick(&other, 1, 100, 100, BRICK_SPECIAL_NONE);
    other.balls[0] = state.balls[0];
    motion_step(&state, GAME_FRAME_DT); motion_step(&other, GAME_FRAME_DT);
    assert(state.bricks[0][1].state == BRICK_STATE_DESTROYED);
    assert(state.bricks[0][0].state == BRICK_STATE_ACTIVE && state.score == 10);
    assert(state.balls[0].dy == 6000 && state.balls[0].y > 220);
    compare_balls(&state.balls[0], &other.balls[0]);
    assert(other.score == 10);

    const float radii[] = {8.4f, 10.08f, 12.096f};
    for (int size = 0; size < 3; ++size) {
        empty_world(&state);
        set_brick(&state, 0, 100, 150, BRICK_SPECIAL_NONE);
        state.bricks[0][0].height = 4;
        state.balls[0].radius = radii[size];
        state.balls[0].size_stacks = size;
        set_ball(&state.balls[0], 116, 220, 0, -6000);
        other = state;
        motion_step(&state, GAME_FRAME_DT);
        motion_step(&other, GAME_FRAME_DT / 2);
        motion_step(&other, GAME_FRAME_DT / 2);
        assert(state.score == 10 && other.score == 10);
        close_to(state.balls[0].y, 208 + 2 * radii[size] + COLLISION_SEPARATION);
        compare_balls(&state.balls[0], &other.balls[0]);
    }
    empty_world(&state);
    set_brick(&state, 0, 100, 100, BRICK_SPECIAL_NONE);
    set_ball(&state.balls[0], 80, 90, 1000, 200);
    motion_step(&state, GAME_FRAME_DT);
    assert(state.score == 10 && state.balls[0].dx > 0 && state.balls[0].dy < 0);
    close_to(hypotf(state.balls[0].dx, state.balls[0].dy), hypotf(1000, 200));

    /* Two rounded corners at a 2-pixel brick gap form a shared contact. */
    empty_world(&state); empty_world(&other);
    set_brick(&state, 0, 80, 120, BRICK_SPECIAL_NONE);
    set_brick(&state, 1, 114, 120, BRICK_SPECIAL_NONE);
    set_brick(&other, 0, 114, 120, BRICK_SPECIAL_NONE);
    set_brick(&other, 1, 80, 120, BRICK_SPECIAL_NONE);
    set_ball(&state.balls[0], 113, 160, 0, -1200);
    other.balls[0] = state.balls[0];
    motion_step(&state, GAME_FRAME_DT); motion_step(&other, GAME_FRAME_DT);
    assert(state.score == 20 && other.score == 20);
    close_to(state.balls[0].dx, 0); close_to(state.balls[0].dy, 1200);
    compare_balls(&state.balls[0], &other.balls[0]);
    motion_step(&state, GAME_FRAME_DT); assert(state.score == 20);

    /* Same brick, same instant: both balls bounce, only one gets the reward. */
    empty_world(&state);
    set_brick(&state, 0, 100, 120, BRICK_SPECIAL_GROW);
    state.ball_count = 2; state.balls[1] = state.balls[0];
    set_ball(&state.balls[0], 114, 160, 0, -1000);
    set_ball(&state.balls[1], 118, 160, 0, -1000);
    motion_step(&state, GAME_FRAME_DT);
    assert(state.score == 10 && state.ball_count == 2);
    assert(state.balls[0].dy > 0 && state.balls[1].dy > 0);
    close_to(state.balls[0].radius, 10.08f); close_to(state.balls[1].radius, 8.4f);

    /* A global speed reward begins at its actual time of contact for every
     * ball, independent of which array slot the collecting ball occupies. */
    empty_world(&state);
    set_brick(&state, 0, 100, 120, BRICK_SPECIAL_SPEED);
    state.ball_count = 2; state.balls[1] = state.balls[0];
    set_ball(&state.balls[0], 180, 200, 0, -100);
    set_ball(&state.balls[1], 116, 160, 0, -1000);
    other = state;
    BreakerBall swapped = other.balls[0]; other.balls[0] = other.balls[1]; other.balls[1] = swapped;
    motion_step(&state, GAME_FRAME_DT); motion_step(&other, GAME_FRAME_DT);
    close_to(state.balls[0].y, 197.956f); close_to(state.balls[0].dy, -110);
    compare_balls(&state.balls[0], &other.balls[1]);
    compare_balls(&state.balls[1], &other.balls[0]);
    assert(state.speed_stacks == 1 && other.speed_stacks == 1);

    empty_world(&state);
    set_brick(&state, 0, 100, 120, BRICK_SPECIAL_BALL);
    set_ball(&state.balls[0], 116, 160, 0, -1000);
    motion_step(&state, GAME_FRAME_DT);
    assert(state.ball_count == 2 && state.score == 10);
    /* New ball keeps its parent's speed and gets only the remaining 4.4 ms. */
    close_to(hypotf(state.balls[1].dx, state.balls[1].dy), 1000);
    close_to(state.balls[1].y, 143.81915f);
    close_to(state.balls[1].x, 124.08627f);

    empty_world(&state);
    set_ball(&state.balls[0], 120, 260, 0, 5000);
    motion_step(&state, GAME_FRAME_DT);
    assert(state.ball_count == 1 && state.lives == 3 && state.balls[0].dy < 0);
    close_to(state.balls[0].y, 233.18f);

    /* Already separating, side, and underside contacts must never pop upward. */
    empty_world(&state);
    BreakerBall probe = state.balls[0];
    set_ball(&probe, 120, state.paddle.y - probe.radius + 1, 0, -103.5f);
    float old_y = probe.y;
    assert(!motion_resolve_paddle(&probe, &state.paddle)); close_to(probe.y, old_y);
    set_ball(&probe, 120, state.paddle.y + state.paddle.height + probe.radius - 1, 0, -100);
    old_y = probe.y;
    assert(!motion_resolve_paddle(&probe, &state.paddle)); close_to(probe.y, old_y);
    set_ball(&state.balls[0], 162, 307, 0, 100);
    motion_step(&state, GAME_FRAME_DT);
    close_to(state.balls[0].y, 309); close_to(state.balls[0].dy, 100);

    empty_world(&state);
    probe = state.balls[0];
    set_ball(&probe, state.paddle.x - probe.radius + 1, 304, 100, 100);
    assert(motion_resolve_paddle(&probe, &state.paddle));
    close_to(probe.dx, -175.56f);
    close_to(hypotf(probe.dx, probe.dy), 186.827087f);
    assert(probe.dy < 0);
    assert(probe.y > 303); /* Corner separation does not snap to the top plane. */

    /* The paddle was under this ball at frame start, but has moved away by
     * the time the ball reaches it. There must be no stale-position catch. */
    empty_world(&state);
    state.paddle.x = 0;
    set_ball(&state.balls[0], 120, 280, 0, 1000);
    motion_step_with_paddle(&state, GAME_FRAME_DT, 100);
    close_to(state.balls[0].y, 300); close_to(state.balls[0].dy, 1000);

    empty_world(&state);
    float radius = state.balls[0].radius;
    set_ball(&state.balls[0], radius + 10, UI_BAR_HEIGHT + radius + 5, -1000, -500);
    motion_step(&state, GAME_FRAME_DT);
    close_to(state.balls[0].dx, 1000); close_to(state.balls[0].dy, 500);
    close_to(state.balls[0].x, radius + 10 + COLLISION_SEPARATION);
    close_to(state.balls[0].y, UI_BAR_HEIGHT + radius + 5 + COLLISION_SEPARATION);

    empty_world(&state);
    set_ball(&state.balls[0], 120, 100, 20000, 0);
    motion_step(&state, GAME_FRAME_DT);
    assert(state.balls[0].dx > 0); /* Right wall then left wall in one frame. */
    close_to(hypotf(state.balls[0].dx, state.balls[0].dy), 20000);
    assert(state.balls[0].dy > 0); /* A horizontal shot gains a safe angle. */
    assert(state.balls[0].x > 50 && state.balls[0].x < 70);

    /* Recovery after an enlarged ball is embedded in a gap narrower than its
     * diameter: escape once, without oscillation or undeserved brick rewards. */
    empty_world(&state);
    set_brick(&state, 0, 100, 100, BRICK_SPECIAL_NONE);
    set_brick(&state, 1, 134, 100, BRICK_SPECIAL_NONE);
    state.balls[0].radius = 12.096f;
    set_ball(&state.balls[0], 133, 108, 0, 0);
    motion_step(&state, GAME_FRAME_DT);
    assert(state.score == 0);
    for (int col = 0; col < 2; ++col) {
        BreakerBrick *brick = &state.bricks[0][col];
        assert(!contact_circle_intersects_rect(state.balls[0].x, state.balls[0].y, state.balls[0].radius,
            brick->x, brick->y, brick->width, brick->height));
    }
    other = state;
    motion_step(&state, GAME_FRAME_DT);
    compare_balls(&state.balls[0], &other.balls[0]);

    empty_world(&state);
    set_ball(&state.balls[0], 120, 220, 1000000, 0);
    motion_step(&state, GAME_FRAME_DT);
    assert(isfinite(state.balls[0].x) && state.balls[0].x >= radius &&
           state.balls[0].x <= SCREEN_WIDTH - 1 - radius);
    /* Even an extreme horizontal shot now leaves the side-wall rally and
     * reaches the bottom, then respawns at the new minimum speed. */
    assert(state.lives == 2 && state.waiting_for_launch);
    close_to(hypotf(state.balls[0].dx, state.balls[0].dy), 130.0f);

    assert(contact_sweep_circle_rect(80, 80, 1.0e17f, 1.0e17f, 8.4f,
        100, 100, 32, 16, GAME_FRAME_DT, &hit));
    assert(isfinite(hit.time) && isfinite(hit.nx) && isfinite(hit.ny));
    close_to(hypotf(hit.nx, hit.ny), 1.0f);
    empty_world(&state);
    set_brick(&state, 0, 100, 100, BRICK_SPECIAL_NONE);
    set_brick(&state, 1, 100, 150, BRICK_SPECIAL_NONE);
    state.bricks[0][1].height = 4;
    set_ball(&state.balls[0], 116, 220, 0, -1.0e17f);
    state.paddle.x = 0; /* Miss the paddle after the first brick rebound. */
    motion_step(&state, GAME_FRAME_DT);
    assert(state.score == 10 && state.lives == 2);
    assert(state.bricks[0][0].state == BRICK_STATE_ACTIVE);
    assert(isfinite(state.balls[0].x) && isfinite(state.balls[0].y));

    puts("Collision checks passed: swept fast/thin hits, rounded corners, tangency,");
    puts("seams, nearest-hit order, simultaneous balls/rewards, remaining spawn time,");
    puts("moving paddle, top-only catches, rebound caps, overlap recovery, event budget.");
}
