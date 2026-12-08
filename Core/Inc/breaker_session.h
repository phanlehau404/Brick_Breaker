#ifndef BREAKER_SESSION_H
#define BREAKER_SESSION_H

#include "breaker_model.h"

void round_reset(BreakerState *state);
void round_prepare_ball(BreakerState *state);
void ball_set_launch_velocity(BreakerBall *ball, const BreakerPaddle *paddle);
void round_build_board(BreakerState *state, uint8_t level, uint8_t animate);
void round_reveal_step(BreakerState *state, float dt);
void round_next_level(BreakerState *state);
BrickEffect round_pick_brick_effect(uint16_t roll);
void round_award_brick(BreakerState *state, BreakerBall *ball, BrickEffect special);
void round_split_ball(BreakerState *state, const BreakerBall *source);
void round_add_life(BreakerState *state);
void round_grow_ball(BreakerBall *ball);
void round_accelerate(BreakerState *state);

uint8_t round_pick_durability(uint16_t roll);
uint8_t round_damage_brick(BreakerBrick *brick);
void round_tick_hits(BreakerState *state, float dt);

#endif
