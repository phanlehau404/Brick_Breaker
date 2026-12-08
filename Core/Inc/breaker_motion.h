#ifndef BREAKER_MOTION_H
#define BREAKER_MOTION_H

#include "breaker_model.h"

void motion_step(BreakerState *state, float dt);
void motion_step_with_paddle(BreakerState *state, float dt, float paddle_start_x);
uint8_t motion_resolve_brick(BreakerBall *ball, BreakerBrick *brick);
uint8_t motion_resolve_paddle(BreakerBall *ball, const BreakerPaddle *paddle);
uint8_t motion_resolve_boundary(BreakerBall *ball);
void motion_ensure_speed(BreakerBall *ball, float minimum_speed);
void motion_limit_shallow_angle(BreakerBall *ball);

#endif
