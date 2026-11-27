// Widgets shared by ui.c and gallery.c.
#include "ui_common.h"

#include <string.h>

#include "display.h"
#include "gfx.h"
#include "rpc.h"

static void draw_triangle(int cx, int cy, int size, int dir, uint8_t c) {
    // dir: 0 up, 1 down, 2 right, 3 left (InputKey order). Filled isoceles.
    for (int i = 0; i < size; i++) {
        int half = i; // width grows 2 px per row
        switch (dir) {
        case RPC_KEY_UP: gfx_fill(cx - half, cy - size / 2 + i, 2 * half + 1, 1, c); break;
        case RPC_KEY_DOWN: gfx_fill(cx - half, cy + size / 2 - i, 2 * half + 1, 1, c); break;
        case RPC_KEY_LEFT: gfx_fill(cx - size / 2 + i, cy - half, 1, 2 * half + 1, c); break;
        case RPC_KEY_RIGHT: gfx_fill(cx + size / 2 - i, cy - half, 1, 2 * half + 1, c); break;
        }
    }
}

void ui_draw_button_colored(const button_t *b, bool down, uint8_t fg_up) {
    uint8_t bg = down ? C_BTN_HI : C_BTN;
    uint8_t fg = down ? C_BG : fg_up;
    gfx_fill(b->x, b->y, b->w, b->h, bg);
    gfx_frame(b->x, b->y, b->w, b->h, 2, down ? C_BTN_HI : C_BEZEL);
    int cx = b->x + b->w / 2, cy = b->y + b->h / 2;
    if (b->id >= RPC_KEY_UP && b->id <= RPC_KEY_LEFT) {
        draw_triangle(cx, cy, 22, b->id, fg);
    } else if (b->id == RPC_KEY_OK) {
        gfx_fill(cx - 14, cy - 14, 28, 28, fg);
        gfx_fill(cx - 10, cy - 10, 20, 20, bg);
    } else if (b->label) {
        int scale = (gfx_text_width(b->label, 2) <= b->w - 8) ? 2 : 1;
        gfx_text_centered(b->x, cy - 8 * scale, b->w, b->label, scale, fg, -1);
    }
}

void ui_draw_button(const button_t *b, bool down) { ui_draw_button_colored(b, down, C_FG); }


void ui_draw_row(int y, int h, bool down, const char *title, const char *right, uint8_t right_fg,
                 const char *right2, uint8_t right2_fg) {
    gfx_fill(ROW_X, y, ROW_W, h, down ? C_BTN_HI : C_PANEL);
    gfx_text(ROW_X + 12, y + (h - 32) / 2, title, 2, down ? C_BG : C_FG, -1);
    int xr = ROW_X + ROW_W - 12;
    if (right && right2) {
        gfx_text_right(xr, y + 8, right, 1, down ? C_BG : right_fg, -1);
        gfx_text_right(xr, y + h - 26, right2, 1, down ? C_BG : right2_fg, -1);
    } else if (right) {
        gfx_text_right(xr, y + (h - 16) / 2, right, 1, down ? C_BG : right_fg, -1);
    }
}

void ui_blit_scaled(int ox, int oy, int tw, int th, int sw, int sh, pixel_fn_t pixel, void *ctx, uint8_t c0,
                    uint8_t c1) {
    static uint16_t xmap[DISP_W];
    static uint8_t line[DISP_W];
    if (tw > DISP_W) tw = DISP_W;
    for (int tx = 0; tx < tw; tx++) xmap[tx] = (uint16_t)((2 * tx + 1) * sw / (2 * tw));
    uint8_t *fb = display_fb();
    int built = -1;
    for (int ty = 0; ty < th; ty++) {
        int sy = (2 * ty + 1) * sh / (2 * th);
        if (sy != built) {
            for (int tx = 0; tx < tw; tx++) line[tx] = pixel(xmap[tx], sy, ctx) ? c1 : c0;
            built = sy;
        }
        memcpy(fb + (oy + ty) * DISP_W + ox, line, (size_t)tw);
    }
}
