// Tiny drawing helpers on the P8 framebuffer.
#pragma once
#include <stdbool.h>
#include <stdint.h>

void gfx_fill(int x, int y, int w, int h, uint8_t c);
void gfx_frame(int x, int y, int w, int h, int t, uint8_t c);
// UTF-8 text, 8x16 glyphs scaled by `scale`. bg < 0 = transparent.
void gfx_text(int x, int y, const char *s, int scale, uint8_t fg, int bg);
int gfx_text_width(const char *s, int scale);
void gfx_text_centered(int x, int y, int w, const char *s, int scale, uint8_t fg, int bg);
