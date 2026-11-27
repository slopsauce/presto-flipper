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

// Text styles. The fonts are the Flipper's own, scaled up like the mirror:
//   scale 1: HaxrCorp 4089 x2 (Flipper FontSecondary), body text;
//   scale 2: helvB08 x3 (Flipper FontPrimary, bold), titles and buttons;
//   scale 3+: helvB08 x(scale + 2) (passkey digits).
// A style keeps the old 16 * scale px cell: caps are centred in it, so the
// layouts written for the 8x16 font still hold. Descenders and accents on
// capitals may spill a few pixels outside the cell.
typedef struct {
    const font_t *f;
    int m;
} style_t;

static style_t style_for(int scale) {
    if (scale <= 1) return (style_t){&font_secondary, 2};
    if (scale == 2) return (style_t){&font_primary, 3};
    return (style_t){&font_primary, scale + 2};
}

static int baseline_off(style_t st, int scale) {
    return (16 * scale - st.f->cap * st.m) / 2 + st.f->cap * st.m;
}

void gfx_text_box(int scale, int *top, int *height) {
    style_t st = style_for(scale);
    int b = baseline_off(st, scale);
    int t = b - st.f->ascent * st.m, bottom = b + st.f->descent * st.m;
    if (t > 0) t = 0;
    if (bottom < 16 * scale) bottom = 16 * scale;
    *top = t;
    *height = bottom - t;
}

// Decodes one UTF-8 code point and returns its glyph (or '?').
static const font_glyph_t *next_glyph(const font_t *f, const char **ps) {
    const unsigned char *s = (const unsigned char *)*ps;
    uint32_t cp;
    int n;
    if (s[0] < 0x80) { cp = s[0]; n = 1; }
    else if ((s[0] & 0xe0) == 0xc0 && s[1]) { cp = ((s[0] & 0x1f) << 6) | (s[1] & 0x3f); n = 2; }
    else if ((s[0] & 0xf0) == 0xe0 && s[1] && s[2]) { cp = ((s[0] & 0x0f) << 12) | ((s[1] & 0x3f) << 6) | (s[2] & 0x3f); n = 3; }
    else { cp = '?'; n = 1; }
    *ps += n;
    if (cp >= 0x20 && cp < 0x7f && f->glyphs[cp - 0x20].cp == cp) return &f->glyphs[cp - 0x20];
    for (int i = 0; i < f->n; i++)
        if (f->glyphs[i].cp == cp) return &f->glyphs[i];
    return &f->glyphs['?' - 0x20];
}

static inline int glyph_ink(const font_t *f, const font_glyph_t *g, int gx, int gy) {
    // gx from the pen position, gy above the baseline.
    int c = gx - g->xo, r = g->h - 1 - (gy - g->yo);
    if (c < 0 || c >= g->w || r < 0 || r >= g->h) return 0;
    return (f->bits[g->off + r * ((g->w + 7) / 8) + c / 8] >> (7 - c % 8)) & 1;
}

void gfx_text(int x, int y, const char *s, int scale, uint8_t fg, int bg) {
    style_t st = style_for(scale);
    const font_t *f = st.f;
    int m = st.m, base = y + baseline_off(st, scale);
    uint8_t *fb = display_fb();
    int top, height;
    gfx_text_box(scale, &top, &height);
    while (*s) {
        const font_glyph_t *g = next_glyph(f, &s);
        if (bg >= 0) {
            // Opaque: every pixel of the advance box is written once, with its
            // final colour (no clear-then-draw flash).
            for (int py = y + top; py < y + top + height; py++) {
                if (py < 0 || py >= DISP_H) continue;
                int d = base - 1 - py; // font row above the baseline: floor(d / m)
                int gy = d >= 0 ? d / m : -((-d + m - 1) / m);
                for (int px = x; px < x + g->adv * m; px++) {
                    if (px < 0 || px >= DISP_W) continue;
                    fb[py * DISP_W + px] = glyph_ink(f, g, (px - x) / m, gy) ? fg : (uint8_t)bg;
                }
            }
        } else {
            for (int r = 0; r < g->h; r++) {
                int gy = g->yo + g->h - 1 - r;
                for (int c = 0; c < g->w; c++) {
                    if (!((f->bits[g->off + r * ((g->w + 7) / 8) + c / 8] >> (7 - c % 8)) & 1)) continue;
                    int px0 = x + (g->xo + c) * m, py0 = base - (gy + 1) * m;
                    for (int dy = 0; dy < m; dy++) {
                        int py = py0 + dy;
                        if (py < 0 || py >= DISP_H) continue;
                        for (int dx = 0; dx < m; dx++) {
                            int px = px0 + dx;
                            if (px >= 0 && px < DISP_W) fb[py * DISP_W + px] = fg;
                        }
                    }
                }
            }
        }
        x += g->adv * m;
    }
}

int gfx_text_width(const char *s, int scale) {
    style_t st = style_for(scale);
    int w = 0;
    while (*s) w += next_glyph(st.f, &s)->adv * st.m;
    return w;
}

void gfx_text_centered(int x, int y, int w, const char *s, int scale, uint8_t fg, int bg) {
    gfx_text(x + (w - gfx_text_width(s, scale)) / 2, y, s, scale, fg, bg);
}

int gfx_text_right(int x_right, int y, const char *s, int scale, uint8_t fg, int bg) {
    int x = x_right - gfx_text_width(s, scale);
    gfx_text(x, y, s, scale, fg, bg);
    return x;
}
