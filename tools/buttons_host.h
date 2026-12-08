#ifndef BUTTONS_HOST_H
#define BUTTONS_HOST_H
#include "ui_host.h"
typedef struct { void *Instance; } SPI_HandleTypeDef;
#define HAL_OK 0
#define BTN_LOAD_GPIO_Port ((void *)1)
#define BTN_LOAD_Pin 1
void HAL_GPIO_WritePin(void *port, uint16_t pin, int state);
int HAL_SPI_Receive(SPI_HandleTypeDef *spi, uint8_t *data, uint16_t size, uint32_t timeout);
#endif
