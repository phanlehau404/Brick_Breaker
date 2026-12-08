#ifndef BREAKER_RUNTIME_H
#define BREAKER_RUNTIME_H

#include "breaker_model.h"

void breaker_poll_buttons(BreakerState *state);
void breaker_update(BreakerState *state, float dt);
void paddle_drive(BreakerState *state, int8_t direction, float dt);

float paddle_pot_position(uint16_t sample, float width);
void breaker_set_pot_sample(BreakerState *state, uint16_t sample);

#endif
