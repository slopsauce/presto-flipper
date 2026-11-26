#pragma once
#include <stdint.h>
#define FONT_W 8
#define FONT_H 16
#define FONT_GLYPHS 107 // ASCII 0x20..0x7E (95) + extra glyphs
extern const uint8_t font8x16[FONT_GLYPHS][16];
extern const char font_extra_utf8[];
