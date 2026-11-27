// Flipper screen frame (RPC gui_screen_frame): 128x64, 1 bpp, u8g2 page
// layout (8 pages of 128 bytes, LSB = top row of the page).
#pragma once
#include <stdbool.h>
#include <stdint.h>

#include "rpc.h"

#define FLIPPER_LCD_OFF_RGB 0xfe8a2c // backlit pixel
#define FLIPPER_LCD_ON_RGB 0x000000

static inline bool flipper_vertical(int orientation) {
    return orientation == RPC_OR_VERTICAL || orientation == RPC_OR_VERTICAL_FLIP;
}

// Logical pixel (lx, ly), as the user sees it, following the u8g2 rotation set
// by canvas_set_orientation(): R0 / R2 (horizontal flip) / R3 (vertical) /
// R1 (vertical flip).
static inline int flipper_pixel(const uint8_t *buf, int lx, int ly, int orientation) {
    int px, py;
    switch (orientation) {
    case RPC_OR_HORIZONTAL_FLIP: px = 127 - lx; py = 63 - ly; break;
    case RPC_OR_VERTICAL: px = ly; py = 63 - lx; break;
    case RPC_OR_VERTICAL_FLIP: px = 127 - ly; py = lx; break;
    default: px = lx; py = ly; break;
    }
    return (buf[px + (py >> 3) * 128] >> (py & 7)) & 1;
}

// Logical size as the user sees it: 128x64, or 64x128 when vertical.
static inline void flipper_size(int orientation, int *w, int *h) {
    bool v = flipper_vertical(orientation);
    *w = v ? 64 : 128;
    *h = v ? 128 : 64;
}

// A frame as a pixel_fn_t source, enlarged `scale` times (nearest neighbour).
typedef struct {
    const uint8_t *frame;
    int orientation, scale;
} flipper_src_t;

static inline int flipper_src_pixel(int x, int y, void *ctx) {
    const flipper_src_t *s = (const flipper_src_t *)ctx;
    return flipper_pixel(s->frame, x / s->scale, y / s->scale, s->orientation);
}
