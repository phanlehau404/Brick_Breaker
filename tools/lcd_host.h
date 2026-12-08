#ifndef LCD_HOST_H
#define LCD_HOST_H
#include "ui_host.h"
typedef struct { void *Instance; } SRAM_HandleTypeDef;
#define FSMC_RES_GPIO_Port ((void *)1)
#define FSMC_RES_Pin 1
#define FSMC_BLK_GPIO_Port ((void *)1)
#define FSMC_BLK_Pin 2
#define GPIO_PIN_RESET 0
#define GPIO_PIN_SET 1
void HAL_GPIO_WritePin(void *port, uint16_t pin, int state);
void *lcd_host_registers(void);
#define LCD ((LCD_TypeDef *)lcd_host_registers())
#endif
