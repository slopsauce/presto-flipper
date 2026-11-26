#include "gfx.h"

#include <string.h>

#include "display.h"
#include "font.h"

void gfx_fill(int x, int y, int w, int h, uint8_t c) {
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > DISP_W) w = DISP_W - x;
    if (y + h > DISP_H) h = DISP_H - y;
    if (w <= 0 || h <= 0) return;
    uint8_t *p = display_fb() + y * DISP_W + x;
    for (int j = 0; j < h; j++, p += DISP_W) memset(p, c, w);
}

void gfx_frame(int x, int y, int w, int h, int t, uint8_t c) {
    gfx_fill(x, y, w, t, c);
    gfx_fill(x, y + h - t, w, t, c);
    gfx_fill(x, y, t, h, c);
    gfx_fill(x + w - t, y, t, h, c);
}

// Decodes one UTF-8 code point and returns its glyph index (or '?').
static int next_glyph(const char **ps) {
    const unsigned char *s = (const unsigned char *)*ps;
    uint32_t cp;
    int n;
    if (s[0] < 0x80) { cp = s[0]; n = 1; }
    else if ((s[0] & 0xe0) == 0xc0 && s[1]) { cp = ((s[0] & 0x1f) << 6) | (s[1] & 0x3f); n = 2; }
    else if ((s[0] & 0xf0) == 0xe0 && s[1] && s[2]) { cp = ((s[0] & 0x0f) << 12) | ((s[1] & 0x3f) << 6) | (s[2] & 0x3f); n = 3; }
    else { cp = '?'; n = 1; }
    *ps += n;
    if (cp >= 0x20 && cp < 0x7f) return cp - 0x20;
    // Extra glyphs (all 2-byte UTF-8)
    const unsigned char *e = (const unsigned char *)font_extra_utf8;
    for (int i = 0; e[0]; i++, e += 2) {
        uint32_t ecp = ((e[0] & 0x1f) << 6) | (e[1] & 0x3f);
        if (ecp == cp) return 95 + i;
    }
    return '?' - 0x20;
}

void gfx_text(int x, int y, const char *s, int scale, uint8_t fg, int bg) {
    uint8_t *fb = display_fb();
    while (*s) {
        const uint8_t *g = font8x16[next_glyph(&s)];
        for (int row = 0; row < FONT_H * scale; row++) {
            int py = y + row;
            if (py < 0 || py >= DISP_H) continue;
            uint8_t bits = g[row / scale];
            for (int col = 0; col < FONT_W * scale; col++) {
                int px = x + col;
                if (px < 0 || px >= DISP_W) continue;
                if (bits & (0x80 >> (col / scale))) fb[py * DISP_W + px] = fg;
                else if (bg >= 0) fb[py * DISP_W + px] = (uint8_t)bg;
            }
        }
        x += FONT_W * scale;
    }
}

int gfx_text_width(const char *s, int scale) {
    int n = 0;
    while (*s) { next_glyph(&s); n++; }
    return n * FONT_W * scale;
}

void gfx_text_centered(int x, int y, int w, const char *s, int scale, uint8_t fg, int bg) {
    gfx_text(x + (w - gfx_text_width(s, scale)) / 2, y, s, scale, fg, bg);
}
