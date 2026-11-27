// Tiny drawing helpers on the P8 framebuffer.
#pragma once
#include <stdbool.h>
#include <stdint.h>

void gfx_fill(int x, int y, int w, int h, uint8_t c);
void gfx_frame(int x, int y, int w, int h, int t, uint8_t c);
// UTF-8 text in the Flipper's fonts (see gfx.c), laid out in a 16 * scale px
// cell. bg < 0 = transparent; otherwise the whole box of gfx_text_box() is
// painted, each pixel once.
void gfx_text(int x, int y, const char *s, int scale, uint8_t fg, int bg);
int gfx_text_width(const char *s, int scale);
void gfx_text_centered(int x, int y, int w, const char *s, int scale, uint8_t fg, int bg);
// Right-aligned: the text ends at x_right. Returns its left x.
int gfx_text_right(int x_right, int y, const char *s, int scale, uint8_t fg, int bg);
// Rows painted by opaque text, relative to its y: [y + top, y + top + height).
void gfx_text_box(int scale, int *top, int *height);
