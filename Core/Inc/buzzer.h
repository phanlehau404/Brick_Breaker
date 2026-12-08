/*
 * buzzer.h
 */

#ifndef INC_BUZZER_H_
#define INC_BUZZER_H_

#include <stdint.h>

typedef enum {
    BUZZER_NONE,
    BUZZER_START,
    BUZZER_LAUNCH,
    BUZZER_PADDLE,
    BUZZER_BRICK_HIT,
    BUZZER_BRICK_BREAK,
    BUZZER_POWERUP,
    BUZZER_LEVEL_UP,
    BUZZER_LIFE_LOST,
    BUZZER_GAME_OVER,
    BUZZER_END_RUN,
    BUZZER_PAUSE,
    BUZZER_RESUME,
    BUZZER_CUE_COUNT
} BuzzerCue;

void buzzer_init(void);
/* Queue one cue; important cues take priority over collision sounds. */
void buzzer_play(BuzzerCue cue);
/* The sole playback clock, called by TIM4 once per millisecond. */
void buzzer_tick_ms(void);

#endif /* INC_BUZZER_H_ */
