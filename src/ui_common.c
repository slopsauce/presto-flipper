// Widgets shared by ui.c and gallery.c.
#include "ui_common.h"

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

