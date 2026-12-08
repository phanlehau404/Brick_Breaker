#include "breaker_motion.h"
#include "breaker_session.h"
#include "breaker_render.h"
#include "breaker_contacts.h"
#include "buzzer.h"
#include <math.h>
#include <string.h>

_Static_assert(BRICK_ROWS * BRICK_COLS <= 64, "BreakerBrick contact masks require at most 64 bricks");

typedef struct {
    float nx, ny, depth;
    uint8_t paddle;
} ContactNormal;

typedef struct {
    float time;
    float tolerance;
    uint64_t bricks;       /* Reward once, only for approaching contacts. */
    uint64_t touching;     /* Includes separating penetrations for recovery. */
    ContactNormal normals[COLLISION_MAX_NORMALS];
    uint8_t found, count, paddle, bottom;
} BallContact;

void motion_ensure_speed(BreakerBall *ball, float minimum_speed) {
    float speed = hypotf(ball->dx, ball->dy);
    if (speed >= minimum_speed) return;
    if (speed > COLLISION_VELOCITY_EPS) {
        ball->dx *= minimum_speed / speed;
        ball->dy *= minimum_speed / speed;
    } else {
        ball->dx = 0;
        ball->dy = -minimum_speed;
    }
}

/* Steering is a gameplay rule, separate from the geometric reflection. A
 * candidate must leave every simultaneous surface, including moving paddles.
 * If a narrow wedge admits neither direction, defer until the next contact. */
static void stabilize_rebound(BreakerBall *ball, const ContactNormal *normals,
                              int count, float paddle_vx) {
    float speed = hypotf(ball->dx, ball->dy);
    float minimum_y = speed * BALL_MIN_VERTICAL_RATIO;
    if (speed <= COLLISION_VELOCITY_EPS || fabsf(ball->dy) >= minimum_y) return;
    float vx = copysignf(speed * sqrtf(1.0f - BALL_MIN_VERTICAL_RATIO *
                                     BALL_MIN_VERTICAL_RATIO), ball->dx);
    float vy = copysignf(minimum_y, ball->dy == 0 ? 1.0f : ball->dy);
    for (int candidate = 0; candidate < 2; ++candidate, vy = -vy) {
        uint8_t safe = 1;
        for (int i = 0; i < count; ++i) {
            float relative_x = vx - (normals[i].paddle ? paddle_vx : 0);
            if (relative_x * normals[i].nx + vy * normals[i].ny < -COLLISION_VELOCITY_EPS) {
                safe = 0;
                break;
            }
        }
        if (safe) { ball->dx = vx; ball->dy = vy; return; }
    }
}

void motion_limit_shallow_angle(BreakerBall *ball) {
    stabilize_rebound(ball, NULL, 0, 0);
}



static void separate(BreakerBall *ball, const SweepHit *hit) {
    ball->x += hit->nx * (hit->depth + COLLISION_SEPARATION);
    ball->y += hit->ny * (hit->depth + COLLISION_SEPARATION);
}

static float paddle_aim(const BreakerBall *ball, float paddle_x, float width) {
    float position = CLAMP((ball->x - paddle_x) / width, 0.0f, 1.0f);
    return (position - 0.5f) * 2.0f * BALL_PADDLE_X_LIMIT * ball->speed_scale;
}

static float paddle_rebound_y(const BreakerBall *ball, float aim) {
    float speed = fmaxf(hypotf(ball->dx, ball->dy),
                       BALL_MIN_PLAY_SPEED * ball->speed_scale);
    /* A low speed floor must still allow the requested edge aim to leave
     * at 20 degrees or more, rather than producing a horizontal rebound. */
    float minimum_for_aim = fabsf(aim) / sqrtf(1.0f - BALL_MIN_VERTICAL_RATIO *
                                            BALL_MIN_VERTICAL_RATIO);
    speed = fmaxf(speed, minimum_for_aim);
    float ratio = aim / speed;
    return -speed * sqrtf(fmaxf(1.0f - ratio * ratio, 0));
}

static uint8_t paddle_contact(const BreakerBall *ball, const BreakerPaddle *paddle,
                              float paddle_x, float paddle_vx, float limit,
                              SweepHit *hit) {
    if (ball->dy <= COLLISION_VELOCITY_EPS) return 0;
    if (!contact_sweep_circle_rect(ball->x, ball->y, ball->dx - paddle_vx,
            ball->dy, ball->radius, paddle_x, paddle->y, paddle->width,
            paddle->height, limit, hit)) return 0;
    float impact_y = ball->y + ball->dy * hit->time;
    if (hit->ny >= -COLLISION_VELOCITY_EPS || impact_y > paddle->y) return 0;
    BreakerBall impact = *ball;
    impact.x += ball->dx * hit->time;
    float aim = paddle_aim(&impact, paddle_x + paddle_vx * hit->time, paddle->width);
    /* A sideward graze that the capped arcade rebound cannot leave is not
     * a catch. This avoids dragging/teleporting a ball above a moving paddle. */
    return (aim - paddle_vx) * hit->nx + paddle_rebound_y(ball, aim) * hit->ny > COLLISION_VELOCITY_EPS;
}

uint8_t motion_resolve_brick(BreakerBall *ball, BreakerBrick *brick) {
    SweepHit hit;
    if (brick->state != BRICK_STATE_ACTIVE ||
        !contact_overlap_circle_rect(ball->x, ball->y, ball->dx, ball->dy,
            ball->radius, brick->x, brick->y, brick->width, brick->height, &hit)) return 0;
    uint8_t approaching = ball->dx * hit.nx + ball->dy * hit.ny < -COLLISION_VELOCITY_EPS;
    separate(ball, &hit);
    if (!approaching) return 0;
    contact_reflect(&ball->dx, &ball->dy, hit.nx, hit.ny);
    ContactNormal normal = {hit.nx, hit.ny, 0, 0};
    stabilize_rebound(ball, &normal, 1, 0);
    round_damage_brick(brick);
    return 1;
}

uint8_t motion_resolve_paddle(BreakerBall *ball, const BreakerPaddle *paddle) {
    SweepHit hit;
    if (!paddle_contact(ball, paddle, paddle->x, 0, 0, &hit)) return 0;
    float aim = paddle_aim(ball, paddle->x, paddle->width);
    float rebound_y = paddle_rebound_y(ball, aim);
    separate(ball, &hit);
    ball->dx = aim;
    ball->dy = rebound_y;
    return 1;
}

uint8_t motion_resolve_boundary(BreakerBall *ball) {
    if (ball->y + ball->radius >= SCREEN_HEIGHT - 1) return 2;
    uint8_t collided = 0;
    ContactNormal normals[3];
    if (ball->x <= ball->radius && (ball->x < ball->radius || ball->dx < 0)) {
        ball->x = ball->radius + COLLISION_SEPARATION;
        contact_reflect(&ball->dx, &ball->dy, 1, 0);
        normals[collided++] = (ContactNormal){1, 0, 0, 0};
    }
    if (ball->x >= SCREEN_WIDTH - 1 - ball->radius &&
        (ball->x > SCREEN_WIDTH - 1 - ball->radius || ball->dx > 0)) {
        ball->x = SCREEN_WIDTH - 1 - ball->radius - COLLISION_SEPARATION;
        contact_reflect(&ball->dx, &ball->dy, -1, 0);
        normals[collided++] = (ContactNormal){-1, 0, 0, 0};
    }
    if (ball->y <= UI_BAR_HEIGHT + ball->radius &&
        (ball->y < UI_BAR_HEIGHT + ball->radius || ball->dy < 0)) {
        ball->y = UI_BAR_HEIGHT + ball->radius + COLLISION_SEPARATION;
        contact_reflect(&ball->dx, &ball->dy, 0, 1);
        normals[collided++] = (ContactNormal){0, 1, 0, 0};
    }
    if (collided) stabilize_rebound(ball, normals, collided, 0);
    return collided != 0;
}

/* kind: 0=wall, 1=paddle top, 2=bottom loss, 3=brick. */
static void collect(BallContact *contact, const SweepHit *hit, int kind,
                    int brick_index, const BreakerBall *ball) {
    if (!contact->found || hit->time < contact->time - contact->tolerance) {
        float tolerance = contact->tolerance;
        memset(contact, 0, sizeof(*contact));
        contact->tolerance = tolerance;
        contact->found = 1;
        contact->time = hit->time;
    } else if (hit->time > contact->time + contact->tolerance) return;
    contact->time = fminf(contact->time, hit->time);
    if (kind == 2) { contact->bottom = 1; return; }
    if (kind == 1) contact->paddle = 1;
    if (kind == 3) {
        uint64_t bit = UINT64_C(1) << brick_index;
        contact->touching |= bit;
        if (ball->dx * hit->nx + ball->dy * hit->ny < -COLLISION_VELOCITY_EPS)
            contact->bricks |= bit;
    }
    for (int i = 0; i < contact->count; ++i) {
        ContactNormal *normal = &contact->normals[i];
        if (normal->paddle == (kind == 1) && normal->nx * hit->nx + normal->ny * hit->ny > 0.9999f) {
            normal->depth = fmaxf(normal->depth, hit->depth);
            return;
        }
    }
    if (contact->count < COLLISION_MAX_NORMALS) {
        ContactNormal *normal = &contact->normals[contact->count++];
        normal->nx = hit->nx; normal->ny = hit->ny;
        normal->depth = hit->depth; normal->paddle = kind == 1;
    }
}

static void wall_plane(BallContact *contact, const BreakerBall *ball, float distance,
                        float inward_speed, float nx, float ny, float limit, int kind) {
    SweepHit hit = {0, nx, ny, 0};
    if (distance < 0) hit.depth = -distance;
    else if (inward_speed < -COLLISION_VELOCITY_EPS) hit.time = -distance / inward_speed;
    else return;
    if (hit.time <= limit + contact->tolerance) {
        hit.time = CLAMP(hit.time, 0, limit);
        collect(contact, &hit, kind, 0, ball);
    }
}

static void find_contacts(const BreakerState *state, const BreakerBall *ball, float paddle_x,
                          float paddle_vx, float limit, BallContact *contact) {
    memset(contact, 0, sizeof(*contact));
    contact->tolerance = contact_time_slop(fabsf(ball->dx) + fabsf(paddle_vx), ball->dy);
    wall_plane(contact, ball, ball->x - ball->radius, ball->dx, 1, 0, limit, 0);
    wall_plane(contact, ball, SCREEN_WIDTH - 1 - ball->radius - ball->x,
               -ball->dx, -1, 0, limit, 0);
    wall_plane(contact, ball, ball->y - UI_BAR_HEIGHT - ball->radius,
               ball->dy, 0, 1, limit, 0);
    wall_plane(contact, ball, SCREEN_HEIGHT - 1 - ball->radius - ball->y,
               -ball->dy, 0, -1, limit, 2);
    SweepHit hit;
    if (paddle_contact(ball, &state->paddle, paddle_x, paddle_vx, limit, &hit))
        collect(contact, &hit, 1, 0, ball);
    /* Bound the whole sweep once per ball. Distant bricks need no overlap
     * test or rounded-corner sweep. Padding includes contact tolerances. */
    float end_x = ball->x + ball->dx * limit;
    float end_y = ball->y + ball->dy * limit;
    float margin = ball->radius + COLLISION_SEPARATION;
    float left = fminf(ball->x, end_x) - margin;
    float right = fmaxf(ball->x, end_x) + margin;
    float top = fminf(ball->y, end_y) - margin;
    float bottom = fmaxf(ball->y, end_y) + margin;
    for (int row = 0; row < BRICK_ROWS; ++row) {
        for (int col = 0; col < BRICK_COLS; ++col) {
            const BreakerBrick *brick = &state->bricks[row][col];
            if (brick->state != BRICK_STATE_ACTIVE) continue;
            if (right < brick->x || left > brick->x + brick->width ||
                bottom < brick->y || top > brick->y + brick->height) continue;
            if (contact_sweep_circle_rect(ball->x, ball->y, ball->dx, ball->dy,
                    ball->radius, brick->x, brick->y, brick->width, brick->height,
                    limit, &hit)) collect(contact, &hit, 3, row * BRICK_COLS + col, ball);
        }
    }
}

static uint8_t free_position(const BreakerState *state, const BreakerBall *ball, float x, float y) {
    float r = ball->radius;
    if (x < r || x > SCREEN_WIDTH - 1 - r || y < UI_BAR_HEIGHT + r || y > SCREEN_HEIGHT - 1 - r)
        return 0;
    for (int row = 0; row < BRICK_ROWS; ++row)
        for (int col = 0; col < BRICK_COLS; ++col) {
            const BreakerBrick *b = &state->bricks[row][col];
            if (b->state == BRICK_STATE_ACTIVE &&
                contact_circle_intersects_rect(x, y, r, b->x, b->y, b->width, b->height)) return 0;
        }
    return 1;
}

/* Recovery for an impossible starting overlap, e.g. a grown ball between
 * two solid bricks. Find the shortest free axis exit instead of oscillating
 * between opposed penetration corrections. Normal swept contacts skip this. */
static void recover_opposed_overlap(const BreakerState *state, BreakerBall *ball, BallContact *contact) {
    uint8_t opposed = 0;
    for (int i = 0; i < contact->count; ++i)
        for (int j = i + 1; j < contact->count; ++j)
            if (contact->normals[i].depth > COLLISION_SEPARATION &&
                contact->normals[j].depth > COLLISION_SEPARATION &&
                contact->normals[i].nx * contact->normals[j].nx +
                contact->normals[i].ny * contact->normals[j].ny < -0.8f) opposed = 1;
    if (!opposed || !contact->touching) return;
    float best = INFINITY, best_x = ball->x, best_y = ball->y;
    for (int row = 0; row < BRICK_ROWS; ++row)
        for (int col = 0; col < BRICK_COLS; ++col) {
            const BreakerBrick *b = &state->bricks[row][col];
            if (b->state != BRICK_STATE_ACTIVE) continue;
            float gap = ball->radius + COLLISION_SEPARATION;
            const float xs[4] = {b->x - gap, b->x + b->width + gap, ball->x, ball->x};
            const float ys[4] = {ball->y, ball->y, b->y - gap, b->y + b->height + gap};
            for (int i = 0; i < 4; ++i) {
                float distance = fabsf(xs[i] - ball->x) + fabsf(ys[i] - ball->y);
                if (distance < best && free_position(state, ball, xs[i], ys[i])) {
                    best = distance; best_x = xs[i]; best_y = ys[i];
                }
            }
        }
    if (!isfinite(best) || best < COLLISION_SEPARATION) return;
    ContactNormal *normal = &contact->normals[0];
    normal->nx = (best_x - ball->x) / best;
    normal->ny = (best_y - ball->y) / best;
    normal->depth = 0; normal->paddle = 0;
    ball->x = best_x; ball->y = best_y;
    contact->count = 1;
}

static void respond(BreakerState *state, BreakerBall *ball, BallContact *contact, float paddle_x,
                    float paddle_vx) {
    recover_opposed_overlap(state, ball, contact);
    if (contact->paddle) {
        float aim = paddle_aim(ball, paddle_x, state->paddle.width);
        ball->dy = paddle_rebound_y(ball, aim);
        ball->dx = aim;
    }
    float nx = 0, ny = 0;
    for (int i = 0; i < contact->count; ++i) {
        ContactNormal *normal = &contact->normals[i];
        ball->x += normal->nx * (normal->depth + COLLISION_SEPARATION);
        ball->y += normal->ny * (normal->depth + COLLISION_SEPARATION);
        if (!normal->paddle) {
            float weight = fmaxf(-(ball->dx * normal->nx + ball->dy * normal->ny), 0);
            nx += weight * normal->nx; ny += weight * normal->ny;
        }
    }
    float length = sqrtf(nx * nx + ny * ny);
    if (length > COLLISION_VELOCITY_EPS)
        contact_reflect(&ball->dx, &ball->dy, nx / length, ny / length);
    /* Parallel faces were merged above. This bounded constraint pass handles
     * any remaining acute wedge without a second bounce on a flat seam. */
    for (int pass = 0; pass < 2; ++pass)
        for (int i = 0; i < contact->count; ++i) {
            ContactNormal *normal = &contact->normals[i];
            if (!normal->paddle) contact_reflect(&ball->dx, &ball->dy, normal->nx, normal->ny);
        }
    stabilize_rebound(ball, contact->normals, contact->count, paddle_vx);
}

void motion_step_with_paddle(BreakerState *state, float dt, float paddle_start_x) {
    if (dt <= 0 || !isfinite(dt)) return;
    float remaining = dt, elapsed = 0;
    float paddle_vx = (state->paddle.x - paddle_start_x) / dt;
    uint8_t hud_changed = 0, paddle_sound = 0, brick_sound = 0;
    uint8_t break_sound = 0, reward_sound = 0;
    for (int event = 0; event < COLLISION_MAX_EVENTS && remaining > 0; ++event) {
        BallContact contacts[MAX_BALLS];
        float first = remaining;
        float tolerance = COLLISION_TIME_EPS;
        uint8_t found = 0;
        for (int i = 0; i < state->ball_count; ++i) {
            find_contacts(state, &state->balls[i], paddle_start_x + paddle_vx * elapsed,
                           paddle_vx, remaining, &contacts[i]);
            tolerance = fminf(tolerance, contacts[i].tolerance);
            if (contacts[i].found) { first = fminf(first, contacts[i].time); found = 1; }
        }
        for (int i = 0; i < state->ball_count; ++i) {
            state->balls[i].x += state->balls[i].dx * first;
            state->balls[i].y += state->balls[i].dy * first;
        }
        elapsed += first; remaining = fmaxf(remaining - first, 0);
        if (!found) break;

        uint8_t lost[MAX_BALLS] = {0};
        int8_t owner[BRICK_ROWS * BRICK_COLS];
        uint8_t hit_count[BRICK_ROWS * BRICK_COLS] = {0};
        memset(owner, -1, sizeof(owner));
        for (int i = 0; i < state->ball_count; ++i) {
            BallContact *contact = &contacts[i];
            if (!contact->found || fabsf(contact->time - first) > tolerance) continue;
            if (contact->bottom) { lost[i] = 1; continue; }
            respond(state, &state->balls[i], contact, paddle_start_x + paddle_vx * elapsed, paddle_vx);
            if (contact->paddle) paddle_sound = 1;
            if (contact->bricks) brick_sound = 1;
            for (int brick = 0; brick < BRICK_ROWS * BRICK_COLS; ++brick)
                if (contact->bricks & (UINT64_C(1) << brick)) {
                    ++hit_count[brick];
                    if (owner[brick] < 0) owner[brick] = i;
                }
        }
        int8_t relocated[MAX_BALLS];
        int count = 0;
        for (int i = 0; i < state->ball_count; ++i) {
            relocated[i] = -1;
            if (lost[i]) { scene_mark_ball(&state->balls[i]); scene_mark_removed_ball(&state->balls[i]); }
            else { relocated[i] = count; state->balls[count++] = state->balls[i]; }
        }
        state->ball_count = count;
        for (int index = 0; index < BRICK_ROWS * BRICK_COLS; ++index) {
            if (owner[index] < 0 || relocated[owner[index]] < 0) continue;
            BreakerBrick *brick = &state->bricks[index / BRICK_COLS][index % BRICK_COLS];
            if (brick->state != BRICK_STATE_ACTIVE) continue;
            uint8_t destroyed = 0;
            for (int hit = 0; hit < hit_count[index] && !destroyed; ++hit)
                destroyed = round_damage_brick(brick);
            scene_mark_brick(brick);
            if (destroyed) {
                break_sound = 1;
                if (brick->special != BRICK_SPECIAL_NONE) reward_sound = 1;
                round_award_brick(state, &state->balls[relocated[owner[index]]], brick->special);
                hud_changed = 1;
            }
        }
        if (!state->ball_count) break;
    }
    /* At the iteration budget, retain the last safe position rather than
     * advancing unchecked through an obstacle. Reflections retain total speed;
     * paddle catches and new balls enforce the gameplay speed floor. */
    if (reward_sound) buzzer_play(BUZZER_POWERUP);
    else if (break_sound) buzzer_play(BUZZER_BRICK_BREAK);
    else if (brick_sound) buzzer_play(BUZZER_BRICK_HIT);
    else if (paddle_sound) buzzer_play(BUZZER_PADDLE);
    int remaining_bricks = 0;
    for (int row = 0; row < BRICK_ROWS; ++row)
        for (int col = 0; col < BRICK_COLS; ++col)
            if (state->bricks[row][col].state != BRICK_STATE_DESTROYED) ++remaining_bricks;
    if (!state->ball_count) {
        if (state->lives) --state->lives;
        if (!state->lives) {
            state->end_reason = GAME_END_NO_LIVES;
            state->status = GAME_OVER;
            buzzer_play(BUZZER_GAME_OVER);
            scene_show_results(state);
            return;
        }
        buzzer_play(BUZZER_LIFE_LOST);
        round_prepare_ball(state);
        state->show_new_game_screen = 0;
        state->waiting_for_launch = 1;
        if (!remaining_bricks) {
            round_next_level(state);
            buzzer_play(BUZZER_LEVEL_UP);
        }
        scene_draw_playfield(state);
    } else if (!remaining_bricks) {
        round_next_level(state);
        buzzer_play(BUZZER_LEVEL_UP);
        scene_draw_playfield(state);
    } else if (hud_changed) {
        scene_present_hud(state->score, state->lives, state->level);
    }
}

void motion_step(BreakerState *state, float dt) {
    motion_step_with_paddle(state, dt, state->paddle.x);
}
