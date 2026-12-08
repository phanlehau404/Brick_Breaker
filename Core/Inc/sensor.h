/*
 * sensor.h
 */

#ifndef INC_SENSOR_H_
#define INC_SENSOR_H_

/* Includes */
#include <stdint.h>

/* Functions */
void sensor_init(void);
/* Service every 1 ms from main, not from the timer interrupt. */
void sensor_read(void);
uint8_t sensor_potentiometer_ready(void);

uint16_t sensor_get_potentiometer(void);

#endif /* INC_SENSOR_H_ */
