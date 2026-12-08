#ifndef BREAKER_PALETTE_H
#define BREAKER_PALETTE_H

/* RGB565 palette shared by all LCD screens. */
#define UI_RGB(r, g, b) ((((r) & 0xF8) << 8) | (((g) & 0xFC) << 3) | ((b) >> 3))
#define UI_BG        UI_RGB(8, 12, 24)
#define UI_PANEL     UI_RGB(16, 24, 42)
#define UI_EDGE      UI_RGB(40, 56, 78)
#define UI_TEXT      UI_RGB(232, 244, 255)
#define UI_MUTED     UI_RGB(136, 160, 184)
#define UI_CYAN      UI_RGB(56, 224, 240)
#define UI_PURPLE    UI_RGB(160, 112, 248)
#define UI_PINK      UI_RGB(248, 96, 168)
#define UI_LIME      UI_RGB(200, 248, 104)
#define UI_AMBER     UI_RGB(248, 192, 88)
#define UI_PAPER     UI_RGB(240, 236, 220)
#define UI_RED_PANEL UI_RGB(88, 24, 48)

#endif /* BREAKER_PALETTE_H */
