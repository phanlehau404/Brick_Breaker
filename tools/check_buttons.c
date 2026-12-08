/* Exercise the actual SPI mapping, edge events, and held-key debounce. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "button.h"
#include "spi.h"

SPI_HandleTypeDef hspi1 = {0};
static uint16_t held;
static int spi_failure;

void HAL_GPIO_WritePin(void *port, uint16_t pin, int state) {
    (void)port; (void)pin; (void)state;
}

int HAL_SPI_Receive(SPI_HandleTypeDef *spi, uint8_t *data, uint16_t size, uint32_t timeout) {
    (void)spi; (void)timeout;
    assert(size == 2);
    if (spi_failure) return 1;
    /* Board wiring: serial bits 15..0 correspond to these button IDs. */
    const uint8_t physical_ids[16] = {4, 5, 6, 7, 3, 2, 1, 0, 12, 13, 14, 15, 11, 10, 9, 8};
    uint16_t serial = UINT16_MAX;
    for (int bit = 0; bit < 16; ++bit)
        if (held & (1u << physical_ids[bit])) serial &= ~(1u << (15 - bit));
    memcpy(data, &serial, sizeof(serial));
    return HAL_OK;
}

static void scan(unsigned samples) {
    while (samples--) button_scan();
}

int main(void) {
    assert(BUTTON_SCAN_MS == 5 && BUTTON_DEBOUNCE_SAMPLES == 3);
    for (uint8_t id = 0; id < 16; ++id) {
        held = 0; scan(3);
        for (uint8_t other = 0; other < 16; ++other) button_clicked(other);
        held = 1u << id;
        scan(2); assert(!button_is_down(id) && !button_clicked(id));
        scan(1); assert(button_is_down(id) && button_clicked(id));
        for (uint8_t other = 0; other < 16; ++other)
            assert(button_is_down(other) == (other == id));
        scan(100); assert(button_is_down(id) && !button_clicked(id));
        held = 0; scan(2); assert(button_is_down(id));
        held = 1u << id; scan(1); assert(button_is_down(id));
        held = 0; scan(2); assert(button_is_down(id));
        scan(1); assert(!button_is_down(id));
    }
    held = (1u << 8) | (1u << 10); scan(3);
    assert(button_is_down(8) && button_is_down(10));
    assert(button_clicked(8) && button_clicked(10));
    held = 1u << 10; scan(3);
    assert(!button_is_down(8) && button_is_down(10));
    assert(!button_clicked(8) && !button_clicked(10));
    held = 0; scan(3);
    spi_failure = 1; held = UINT16_MAX; scan(5);
    for (uint8_t id = 0; id < 16; ++id) assert(!button_is_down(id));
    assert(!button_is_down(16) && !button_clicked(16));
    assert(!button_is_down(255) && !button_clicked(255));
    /* Verify every 16-key combination against the independently encoded wiring
     * in HAL_SPI_Receive, including event consumption and simultaneous keys. */
    held = 0; spi_failure = 0; scan(BUTTON_DEBOUNCE_SAMPLES);
    for (uint8_t id = 0; id < BUTTON_COUNT; ++id) button_clicked(id);
    uint16_t previous = 0;
    for (uint32_t combination = 0; combination <= UINT16_MAX; ++combination) {
        held = (uint16_t)combination;
        scan(BUTTON_DEBOUNCE_SAMPLES);
        for (uint8_t id = 0; id < BUTTON_COUNT; ++id) {
            uint16_t key = (uint16_t)(1u << id);
            assert(button_is_down(id) == ((held & key) != 0));
            assert(button_clicked(id) == ((held & key) && !(previous & key)));
            assert(button_clicked(id) == 0);
        }
        previous = held;
    }
    puts("Exhaustive input checks passed: all 65,536 button combinations and edge events.");
    puts("Button checks passed: wiring, BTN 9/11 IDs, 15 ms debounce, held keys,");
    puts("no repeated click events, release bounce, simultaneous keys, SPI failures.");
    return 0;
}
