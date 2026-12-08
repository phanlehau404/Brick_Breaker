#ifndef BREAKER_RENDER_H
#define BREAKER_RENDER_H

#include "breaker_model.h"

void scene_show_menu(void);
void scene_show_round_setup(const BreakerState *state);
void scene_show_results(const BreakerState *state);
void scene_draw_playfield(const BreakerState *state);
void scene_present(BreakerState *state);
/* Recompose only the small pause card, preserving the surrounding scene. */
void scene_refresh_pause(const BreakerState *state);
/* Invalidate after LCD writes made outside the scene renderer. */
void scene_invalidate(void);
void scene_mark_ball(BreakerBall *ball);
void scene_mark_removed_ball(const BreakerBall *ball);
void scene_mark_brick(const BreakerBrick *brick);
void scene_present_hud(uint32_t score, uint8_t lives, uint8_t level);

#endif
