/* Host HAL boundary for exercising the production sensor.c DMA path. */
#ifndef SENSOR_HOST_H
#define SENSOR_HOST_H
#include "ui_host.h"
#define __ADC_H__
typedef struct { unsigned instance; } ADC_HandleTypeDef;
extern ADC_HandleTypeDef hadc1;
#define HAL_OK 0
#define HAL_ERROR 1
#define HAL_BUSY 2
int HAL_ADC_Start_DMA(ADC_HandleTypeDef *adc, uint32_t *buffer, uint32_t length);
int HAL_ADC_Stop_DMA(ADC_HandleTypeDef *adc);
void HAL_ADC_ConvCpltCallback(ADC_HandleTypeDef *adc);
void HAL_ADC_ErrorCallback(ADC_HandleTypeDef *adc);
#endif
