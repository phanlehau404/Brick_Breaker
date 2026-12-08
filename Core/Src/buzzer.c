/* Single-voice arcade sound bank. Requests are nonblocking; TIM4 owns PWM. */
#include "buzzer.h"
#include "tim.h"

typedef struct {
    uint16_t frequency, duration_ms;
    uint8_t strength, gap_ms;
} SoundNote;

typedef struct {
    const SoundNote *notes;
    uint8_t count, priority;
} SoundPattern;

/* Original short motifs in D major, with quieter collision punctuation. */
static const SoundNote start[] = {
    {587,55,65,7}, {880,45,62,7}, {988,55,65,7},
    {740,40,60,7}, {880,40,65,7}, {1175,100,72,15}
};
static const SoundNote launch[] = {{740,25,65,4}, {988,40,68,8}};
static const SoundNote paddle[] = {{659,14,62,1}, {880,18,52,5}};
static const SoundNote brick_hit[] = {{294,18,70,3}, {392,24,48,6}};
static const SoundNote brick_break[] = {{1175,18,60,3}, {1568,24,52,8}};
static const SoundNote powerup[] = {{1175,35,65,6}, {1480,35,65,6}, {1760,70,70,18}};
static const SoundNote level_up[] = {{740,45,68,6}, {880,45,68,6}, {1175,70,72,6}, {1480,100,72,18}};
static const SoundNote life_lost[] = {{587,55,65,8}, {440,70,62,8}, {294,110,58,20}};
static const SoundNote game_over[] = {{494,70,62,8}, {392,90,60,8}, {330,90,58,8}, {220,200,52,30}};
static const SoundNote end_run[] = {{587,60,55,12}, {440,100,45,20}};
static const SoundNote pause_notes[] = {{659,35,45,6}, {440,55,40,10}};
static const SoundNote resume_notes[] = {{440,35,45,6}, {659,55,50,10}};

#define PATTERN(notes_, priority_) {notes_, sizeof(notes_) / sizeof((notes_)[0]), priority_}
static const SoundPattern bank[BUZZER_CUE_COUNT] = {
    [BUZZER_START] = PATTERN(start, 4),
    [BUZZER_LAUNCH] = PATTERN(launch, 3),
    [BUZZER_PADDLE] = PATTERN(paddle, 1),
    [BUZZER_BRICK_HIT] = PATTERN(brick_hit, 1),
    [BUZZER_BRICK_BREAK] = PATTERN(brick_break, 2),
    [BUZZER_POWERUP] = PATTERN(powerup, 3),
    [BUZZER_LEVEL_UP] = PATTERN(level_up, 5),
    [BUZZER_LIFE_LOST] = PATTERN(life_lost, 7),
    [BUZZER_GAME_OVER] = PATTERN(game_over, 8),
    [BUZZER_END_RUN] = PATTERN(end_run, 8),
    [BUZZER_PAUSE] = PATTERN(pause_notes, 6),
    [BUZZER_RESUME] = PATTERN(resume_notes, 6)
};

static volatile BuzzerCue requested, active;
static uint8_t note_index;
static uint16_t elapsed_ms;
static uint32_t timer_ticks, note_period;

void buzzer_init(void) {
    RCC_ClkInitTypeDef clocks;
    uint32_t latency;
    HAL_RCC_GetClockConfig(&clocks, &latency);
    uint32_t timer_hz = HAL_RCC_GetPCLK1Freq();
    if (clocks.APB1CLKDivider != RCC_HCLK_DIV1) timer_hz *= 2U;
    timer_ticks = timer_hz / (htim13.Init.Prescaler + 1U);
    requested = active = BUZZER_NONE;
    note_index = 0;
    elapsed_ms = 0;
    __HAL_TIM_SET_COMPARE(&htim13, TIM_CHANNEL_1, 0);
    HAL_TIM_PWM_Start(&htim13, TIM_CHANNEL_1);
}

void buzzer_play(BuzzerCue cue) {
    if (cue <= BUZZER_NONE || cue >= BUZZER_CUE_COUNT) return;
    uint32_t mask = __get_PRIMASK();
    __disable_irq();
    /* New runs and explicit pause/resume always replace obsolete audio.
     * Other equal/lower-priority events cannot repeatedly restart a motif. */
    uint8_t force = cue == BUZZER_START || cue == BUZZER_PAUSE || cue == BUZZER_RESUME;
    if (force || (bank[cue].priority > bank[active].priority &&
                  bank[cue].priority > bank[requested].priority)) requested = cue;
    __set_PRIMASK(mask);
}

static void begin_note(uint16_t frequency) {
    __HAL_TIM_SET_COMPARE(&htim13, TIM_CHANNEL_1, 0);
    if (!frequency) return;
    note_period = (timer_ticks + frequency / 2U) / frequency;
    if (note_period < 2U) note_period = 2U;
    if (note_period > 65536U) note_period = 65536U;
    htim13.Instance->ARR = note_period - 1U;
    __HAL_TIM_SET_COUNTER(&htim13, 0);
}

void buzzer_tick_ms(void) {
    if (requested != BUZZER_NONE) {
        active = requested;
        requested = BUZZER_NONE;
        note_index = 0;
        elapsed_ms = 0;
    }
    if (active == BUZZER_NONE) return;
    const SoundPattern *pattern = &bank[active];
    const SoundNote *note = &pattern->notes[note_index];
    if (!elapsed_ms) begin_note(note->frequency);
    ++elapsed_ms;
    uint32_t strength = 0;
    if (note->frequency && elapsed_ms <= note->duration_ms) {
        strength = note->strength;
        if (elapsed_ms < 3U) strength = strength * elapsed_ms / 3U;
        uint16_t tail = note->duration_ms - elapsed_ms;
        if (tail < 8U) strength = strength * tail / 8U;
    }
    /* Normalize loudness to the note period, capped at 30% PWM duty. Short
     * attack/release envelopes soften the beginning and end of each note. */
    __HAL_TIM_SET_COMPARE(&htim13, TIM_CHANNEL_1, note_period * strength * 30U / 10000U);
    if (elapsed_ms >= note->duration_ms + note->gap_ms) {
        elapsed_ms = 0;
        if (++note_index >= pattern->count) {
            active = BUZZER_NONE;
            __HAL_TIM_SET_COMPARE(&htim13, TIM_CHANNEL_1, 0);
        }
    }
}
