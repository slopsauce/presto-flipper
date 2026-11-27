// Shared between ui.c and gallery.c: palette entries, buttons, geometry.
#pragma once
#include <stdbool.h>
#include <stdint.h>

#include "display.h"
#include "util.h"

enum {
    C_BG, C_FG, C_DIM, C_PANEL, C_BTN, C_BTN_HI, C_ACCENT, C_LCD_OFF, C_LCD_ON, C_RED, C_GREEN, C_BEZEL,
    C_IMG0, C_IMG1, // colours of the image shown by the gallery (from the file)
};

typedef struct {
    int16_t x, y, w, h;
    int16_t id;
    const char *label;
} button_t;

// Mirrored Flipper screen / gallery image box, and the bezel around it.
#define LCD_X 48
#define LCD_Y 34
#define LCD_W 384
#define LCD_H 192
#define BEZEL_X (LCD_X - 8)
#define BEZEL_Y (LCD_Y - 6)
#define BEZEL_W (LCD_W + 16)
#define BEZEL_H (LCD_H + 12)
#define TITLE_BAR_H 28 // status bar (remote) / file name bar (viewer)

// List rows (Flipper list, gallery): full width minus 16 px margins.
#define ROW_X 16
#define ROW_W (DISP_W - 2 * ROW_X)

void ui_draw_button(const button_t *b, bool down);
void ui_draw_button_colored(const button_t *b, bool down, uint8_t fg);
static inline bool rect_hit(int rx, int ry, int rw, int rh, int x, int y) {
    return x >= rx && x < rx + rw && y >= ry && y < ry + rh;
}
static inline bool button_hit(const button_t *b, int x, int y) { return rect_hit(b->x, b->y, b->w, b->h, x, y); }
static inline bool row_hit(int row_y, int row_h, int x, int y) { return rect_hit(ROW_X, row_y, ROW_W, row_h, x, y); }

// A list row of height h at y: title (large, left), one or two lines of
// small text on the right (right2 may be NULL). Inverted when pressed.
void ui_draw_row(int y, int h, bool down, const char *title, const char *right, uint8_t right_fg,
                 const char *right2, uint8_t right2_fg);

// Nearest-neighbour blit of a 1-bit source (sw x sh, pixel_fn_t) into the
// tw x th box at (ox, oy), centred sampling. Each source row is expanded
// once and copied to its screen rows (~1 ms for the mirror): call it right
// after display_wait_scan_outside() for a tear-free update.
void ui_blit_scaled(int ox, int oy, int tw, int th, int sw, int sh, pixel_fn_t pixel, void *ctx, uint8_t c0,
                    uint8_t c1);
