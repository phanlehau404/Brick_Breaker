#include "buzzer.h"
#include "tim.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static BuzzerRegisters pwm;
TIM_HandleTypeDef htim13 = {&pwm, {839}};
static uint32_t irq_mask, pclk = 42000000, apb_divider = 4;
uint32_t __get_PRIMASK(void) { return irq_mask; }
void __disable_irq(void) { irq_mask = 1; }
void __set_PRIMASK(uint32_t value) { irq_mask = value; }
void HAL_RCC_GetClockConfig(RCC_ClkInitTypeDef *clocks, uint32_t *latency) {
    clocks->APB1CLKDivider = apb_divider; *latency = 0;
}
uint32_t HAL_RCC_GetPCLK1Freq(void) { return pclk; }
int HAL_TIM_PWM_Start(TIM_HandleTypeDef *timer, uint32_t channel) {
    assert(timer == &htim13 && channel == TIM_CHANNEL_1 && pwm.CCR1 == 0); return 0;
}

typedef struct { uint32_t period, compare; } Sample;
static Sample reference[650];
static const char *names[BUZZER_CUE_COUNT] = {
    "none", "start", "launch", "paddle", "brick_hit", "brick_break", "powerup",
    "level_up", "life_lost", "game_over", "end_run", "pause", "resume"
};

static Sample tick(void) {
    buzzer_tick_ms();
    assert(pwm.ARR <= 65535 && pwm.CCR1 <= (pwm.ARR + 1) * 30 / 100);
    return (Sample){pwm.ARR + 1, pwm.CCR1};
}

int main(int argc, char **argv) {
    FILE *trace = argc > 1 ? fopen(argv[1], "w") : NULL;
    if (argc > 1) assert(trace);
    if (trace) fprintf(trace, "cue,ms,period,compare\n");
    for (BuzzerCue cue = BUZZER_START; cue < BUZZER_CUE_COUNT; ++cue) {
        buzzer_init(); buzzer_play(cue);
        assert(pwm.CCR1 == 0); /* Requesting a sound never waits or writes PWM. */
        unsigned audible = 0;
        for (int ms = 0; ms < 650; ++ms) {
            Sample sample = tick();
            audible += sample.compare != 0;
            if (ms > 550) assert(sample.compare == 0);
            if (trace) fprintf(trace, "%s,%d,%lu,%lu\n", names[cue], ms,
                (unsigned long)sample.period, (unsigned long)sample.compare);
        }
        assert(audible > 10);
    }
    if (trace) fclose(trace);

    buzzer_init(); buzzer_play(BUZZER_START);
    for (int ms = 0; ms < 650; ++ms) reference[ms] = tick();
    assert(reference[0].compare < reference[3].compare); /* Soft attack. */
    buzzer_init(); buzzer_play(BUZZER_START);
    for (int ms = 0; ms < 650; ++ms) {
        if (ms < 200) buzzer_play(BUZZER_PADDLE);
        Sample sample = tick();
        assert(memcmp(&sample, &reference[ms], sizeof(sample)) == 0);
    }
    buzzer_init(); buzzer_play(BUZZER_BRICK_BREAK);
    for (int ms = 0; ms < 650; ++ms) reference[ms] = tick();
    buzzer_init(); buzzer_play(BUZZER_BRICK_BREAK);
    for (int ms = 0; ms < 650; ++ms) {
        if (ms < 40) buzzer_play(BUZZER_BRICK_BREAK);
        Sample sample = tick();
        assert(memcmp(&sample, &reference[ms], sizeof(sample)) == 0);
    }
    buzzer_init();
    buzzer_play(BUZZER_PADDLE); tick();
    buzzer_play(BUZZER_GAME_OVER); Sample ending = tick();
    assert(ending.period == (100000U + 494U / 2) / 494U);
    buzzer_play(BUZZER_START); Sample fresh = tick(); /* Fast new-run reset. */
    assert(fresh.period == (100000U + 587U / 2) / 587U);
    buzzer_play(BUZZER_PAUSE); tick();
    buzzer_play(BUZZER_RESUME); Sample resume = tick();
    assert(resume.period == (100000U + 440U / 2) / 440U);

    irq_mask = 1; buzzer_play(BUZZER_START); assert(irq_mask == 1);
    irq_mask = 0; buzzer_play(BUZZER_START); assert(irq_mask == 0);
    /* APB x2 and the configured timer prescaler both affect note tuning. */
    apb_divider = RCC_HCLK_DIV1; pclk = 84000000; htim13.Init.Prescaler = 419;
    buzzer_init(); buzzer_play(BUZZER_START); Sample retuned = tick();
    assert(retuned.period == (200000U + 587U / 2) / 587U);
    buzzer_init(); buzzer_play(BUZZER_NONE); buzzer_play(BUZZER_CUE_COUNT);
    buzzer_play((BuzzerCue)-1); tick(); assert(pwm.CCR1 == 0);
    puts("Sound checks passed: all 12 finite motifs, silence on completion, soft envelope,");
    puts("bounded duty, clock/prescaler tuning, priorities, restart protection, IRQ mask preservation.");
    return 0;
}
