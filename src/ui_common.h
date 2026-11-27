// Shared between ui.c and gallery.c: palette entries, buttons, geometry.
#pragma once
#include <stdbool.h>
#include <stdint.h>

enum {
    C_BG, C_FG, C_DIM, C_PANEL, C_BTN, C_BTN_HI, C_ACCENT, C_LCD_OFF, C_LCD_ON, C_RED, C_GREEN, C_BEZEL,
    C_IMG0, C_IMG1, // colours of the image shown by the gallery (from the file)
};

typedef struct {
    int16_t x, y, w, h;
    int16_t id;
    const char *label;
} button_t;

// Mirrored Flipper screen / gallery image box
#define LCD_X 48
#define LCD_Y 34
#define LCD_W 384
#define LCD_H 192

void ui_draw_button(const button_t *b, bool down);
void ui_draw_button_colored(const button_t *b, bool down, uint8_t fg);
static inline bool button_hit(const button_t *b, int x, int y) {
    return x >= b->x && x < b->x + b->w && y >= b->y && y < b->y + b->h;
}
