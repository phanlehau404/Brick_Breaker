/* Host-only declarations; never included in the STM32 firmware build. */
#ifndef UI_HOST_H
#define UI_HOST_H
#include <stdint.h>
#define __MAIN_H
#define __IO volatile
uint32_t HAL_GetTick(void);
void HAL_Delay(uint32_t ms);
/* Minimal timer peripherals for running the production software timer. */
typedef struct { void *Instance; } TIM_HandleTypeDef;
#define TIM2 ((void *)2)
#define TIM3 ((void *)3)
#define TIM4 ((void *)4)
void HAL_TIM_Base_Start_IT(TIM_HandleTypeDef *timer);
void HAL_TIM_PeriodElapsedCallback(TIM_HandleTypeDef *timer);
#endif
