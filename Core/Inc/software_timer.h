/*
 * software_timer.h
 */

#ifndef INC_SOFTWARE_TIMER_H_
#define INC_SOFTWARE_TIMER_H_

/* Includes */
#include "stdint.h"

/* Includes */
#define TIMER_CYCLE_2 1
#define TIMER_CYCLE_3 1
#define TIMER_CYCLE_4 1

/* Variables */
extern volatile uint8_t timer2_flag;
extern volatile uint8_t timer3_flag;
extern volatile uint8_t timer4_flag;

/* Functions */
extern void timer2_init(void);
extern void timer3_init(void);
extern void timer4_init(void);

extern void timer2_set(int ms);
/* Rate scheduling: 50 Hz uses an exact 20 ms interval. */
extern void timer2_set_rate(uint16_t hz);
extern void timer3_set(int ms);
extern void timer4_set(int ms);

#endif /* INC_SOFTWARE_TIMER_H_ */
