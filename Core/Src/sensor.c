/* Potentiometer acquisition: one ADC1/PC1 conversion via DMA per service tick.
 * Paddle smoothing remains in breaker_runtime.c, after the 20%-80% mapping.
 */
#include "sensor.h"
#include "adc.h"

#define POT_CONVERSION_TIMEOUT_MS 10U

/* ADC transfers a halfword into this word-aligned, DMA-visible buffer. */
static volatile uint32_t dma_sample;
static volatile uint8_t conversion_done, conversion_busy, conversion_failed;
static uint32_t conversion_started;
static uint16_t latest_sample;
static uint8_t sample_valid;

void sensor_init(void) {
    dma_sample = 0;
    latest_sample = 0;
    sample_valid = 0;
    conversion_done = conversion_busy = conversion_failed = 0;
    sensor_read();
}

void sensor_read(void) {
    uint32_t now = HAL_GetTick();
    if (conversion_done) {
        latest_sample = (uint16_t)(dma_sample & 0x0FFFU);
        sample_valid = 1; /* Zero is a valid ADC result, not "no sample". */
        conversion_done = 0;
    }
    if (conversion_busy && (uint32_t)(now - conversion_started) >= POT_CONVERSION_TIMEOUT_MS)
        conversion_failed = 1;
    if (conversion_failed) {
        /* Recover without blocking buttons/UI if a transfer fails. */
        if (HAL_ADC_Stop_DMA(&hadc1) != HAL_OK) return;
        conversion_failed = conversion_busy = conversion_done = 0;
    }
    /* A completion can arrive after the ready check above. Acknowledge that
     * sample on the next service tick before reusing its DMA buffer. */
    if (!conversion_busy && !conversion_done) {
        conversion_started = now;
        conversion_busy = 1;
        if (HAL_ADC_Start_DMA(&hadc1, (uint32_t *)&dma_sample, 1) != HAL_OK) {
            conversion_busy = 0;
            conversion_failed = 1;
        }
    }
}

void HAL_ADC_ConvCpltCallback(ADC_HandleTypeDef *adc) {
    if (adc != &hadc1) return;
    conversion_done = 1;
    conversion_busy = 0;
}

void HAL_ADC_ErrorCallback(ADC_HandleTypeDef *adc) {
    if (adc != &hadc1) return;
    conversion_failed = 1;
    conversion_done = conversion_busy = 0;
}

uint8_t sensor_potentiometer_ready(void) { return sample_valid; }
uint16_t sensor_get_potentiometer(void) { return latest_sample; }
