#ifndef BUZZER_HOST_H
#define BUZZER_HOST_H
#include <stdint.h>
#define __MAIN_H
typedef struct { uint32_t ARR, CCR1, CNT; } BuzzerRegisters;
typedef struct {
    BuzzerRegisters *Instance;
    struct { uint32_t Prescaler; } Init;
} TIM_HandleTypeDef;
typedef struct { uint32_t APB1CLKDivider; } RCC_ClkInitTypeDef;
#define RCC_HCLK_DIV1 1U
#define TIM_CHANNEL_1 0U
#define __HAL_TIM_SET_COMPARE(timer, channel, value) ((timer)->Instance->CCR1 = (value))
#define __HAL_TIM_SET_COUNTER(timer, value) ((timer)->Instance->CNT = (value))
uint32_t __get_PRIMASK(void);
void __disable_irq(void);
void __set_PRIMASK(uint32_t value);
void HAL_RCC_GetClockConfig(RCC_ClkInitTypeDef *clocks, uint32_t *latency);
uint32_t HAL_RCC_GetPCLK1Freq(void);
int HAL_TIM_PWM_Start(TIM_HandleTypeDef *timer, uint32_t channel);
#endif
