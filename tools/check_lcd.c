/* Runs production lcd.c against fake registers. Painting must touch RAM only;
 * hardware register writes are permitted only when the completed tile flushes. */
#include "lcd.h"
#include <assert.h>
#include <stdio.h>

extern const unsigned char ascii_1206[][12];
extern const unsigned char ascii_1608[][16];
extern const unsigned char ascii_2412[][48];
extern const unsigned char ascii_3216[][64];
static LCD_TypeDef registers;
static uint16_t storage[240 * 16 + 2];
void *lcd_host_registers(void) { return &registers; }
void HAL_Delay(uint32_t ms) { (void)ms; }
void HAL_GPIO_WritePin(void *port, uint16_t pin, int state) { (void)port; (void)pin; (void)state; }

static void begin(unsigned x, unsigned y, unsigned width, unsigned height) {
    for (unsigned i = 0; i < sizeof(storage) / sizeof(storage[0]); ++i) storage[i] = 0xDEAD;
    registers.LCD_REG = 0xABCD; registers.LCD_RAM = 0xABCD;
    lcd_begin_tile(x, y, width, height, storage + 1);
}
static void finish(unsigned count) {
    assert(registers.LCD_REG == 0xABCD && registers.LCD_RAM == 0xABCD);
    assert(storage[0] == 0xDEAD && storage[count + 1] == 0xDEAD);
    lcd_end_tile();
    assert(registers.LCD_REG == 0x2C && registers.LCD_RAM == storage[count]);
}

int main(void) {
    lcddev.width = 240; lcddev.height = 320;
    begin(20, 30, 12, 10);
    lcd_clear(0x1111);
    lcd_fill(24, 33, 28, 37, 0x2222);
    lcd_draw_point(19, 30, 0xFFFF); /* Outside the tile. */
    lcd_draw_rectangle(19, 29, 33, 41, 0xFFFF); /* Surrounds, never enters it. */
    lcd_draw_line(22, 35, 29, 35, 0xFFFF);
    for (int y = 0; y < 10; ++y)
        for (int x = 0; x < 12; ++x) {
            uint16_t expected = x >= 4 && x < 8 && y >= 3 && y < 7 ? 0x2222 : 0x1111;
            if (y == 5 && x >= 2 && x <= 9) expected = 0xFFFF;
            assert(storage[1 + y * 12 + x] == expected);
        }
    finish(120);
    const unsigned sizes[] = {12, 16, 24, 32};
    for (unsigned i = 0; i < 4; ++i) {
        unsigned size = sizes[i], glyph_width = size / 2, stride = (glyph_width + 7) / 8;
        unsigned width = glyph_width - 2, height = size - 4;
        if (height > 16) height = 16;
        const unsigned char *glyph = size == 12 ? ascii_1206['A' - ' '] :
            size == 16 ? ascii_1608['A' - ' '] : size == 24 ? ascii_2412['A' - ' '] : ascii_3216['A' - ' '];
        for (int mode = 0; mode <= 1; ++mode) {
            begin(5, 7, width, height);
            lcd_clear(0x3333);
            lcd_show_char(3, 3, 'A', 0xFFFF, 0x2222, size, mode);
            for (unsigned y = 0; y < height; ++y)
                for (unsigned x = 0; x < width; ++x) {
                    unsigned bit = glyph[(y + 4) * stride + (x + 2) / 8] & (1u << ((x + 2) % 8));
                    assert(storage[1 + y * width + x] == (bit ? 0xFFFF : mode ? 0x3333 : 0x2222));
                }
            finish(width * height);
        }
    }
    begin(20, 30, 2, 2);
    const uint8_t picture[] = {0xF8, 0, 0x07, 0xE0, 0, 0x1F, 0xFF, 0xFF};
    lcd_show_picture(20, 30, 2, 2, picture);
    assert(storage[1] == 0xF800 && storage[2] == 0x07E0 && storage[3] == 0x001F && storage[4] == 0xFFFF);
    finish(4);
    puts("LCD checks passed: production driver clips RAM tiles, fonts 12/16/24/32,");
    puts("opaque/transparent glyphs, line endpoints, RGB565 images, memory guards;");
    puts("no hardware writes before the final tile flush.");
}
