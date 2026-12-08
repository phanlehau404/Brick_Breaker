/* BKIT-ARM4 input interface for NeonBreaker. */
#ifndef INC_BUTTON_H_
#define INC_BUTTON_H_

#include "main.h"

#define BUTTON_COUNT 16u
#define BUTTON_SCAN_MS 5
#define BUTTON_DEBOUNCE_SAMPLES 3

/* Call at BUTTON_SCAN_MS intervals; unsuccessful SPI reads leave state unchanged. */
void button_scan(void);
/* Read a debounced held state without consuming a click. IDs are zero-based. */
uint8_t button_is_down(uint8_t id);
/* Consume one buffered rising-edge event. Out-of-range IDs return zero. */
uint8_t button_clicked(uint8_t id);

#endif /* INC_BUTTON_H_ */
