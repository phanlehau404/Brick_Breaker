/* BKIT-ARM4 input: SPI frame decoding, debounced state and buffered clicks. */
#include "button.h"
#include "spi.h"
#include "gpio.h"

/* Index = logical button ID; value = its active-low bit in the SPI word. */
static const uint8_t serial_bit_for_button[BUTTON_COUNT] = {
    8, 9, 10, 11, 15, 14, 13, 12, 0, 1, 2, 3, 7, 6, 5, 4
};

static uint16_t stable_pressed;
static uint16_t pending_clicks;
static uint8_t changing_samples[BUTTON_COUNT];

static void accept_sample(uint8_t id, uint8_t pressed)
{
    const uint16_t key = (uint16_t)(1u << id);
    const uint8_t previous = (stable_pressed & key) != 0;
    if (pressed == previous) {
        changing_samples[id] = 0;
        return;
    }
    if (++changing_samples[id] < BUTTON_DEBOUNCE_SAMPLES) return;
    changing_samples[id] = 0;
    if (pressed) {
        stable_pressed |= key;
        pending_clicks |= key;
    } else {
        stable_pressed &= (uint16_t)~key;
    }
}

void button_scan(void)
{
    uint16_t frame = UINT16_MAX;
    HAL_GPIO_WritePin(BTN_LOAD_GPIO_Port, BTN_LOAD_Pin, 0);
    HAL_GPIO_WritePin(BTN_LOAD_GPIO_Port, BTN_LOAD_Pin, 1);
    /* A failed transfer must not advance debounce state or create events. */
    if (HAL_SPI_Receive(&hspi1, (uint8_t *)&frame, sizeof(frame), 2) != HAL_OK) return;
    for (uint8_t id = 0; id < BUTTON_COUNT; ++id) {
        const uint8_t pressed = ((frame >> serial_bit_for_button[id]) & 1u) == 0;
        accept_sample(id, pressed);
    }
}

uint8_t button_is_down(uint8_t id)
{
    return id < BUTTON_COUNT && (stable_pressed & (uint16_t)(1u << id)) != 0;
}

uint8_t button_clicked(uint8_t id)
{
    if (id >= BUTTON_COUNT) return 0;
    const uint16_t key = (uint16_t)(1u << id);
    const uint8_t clicked = (pending_clicks & key) != 0;
    pending_clicks &= (uint16_t)~key;
    return clicked;
}
