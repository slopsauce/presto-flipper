#include "gif1.h"

#include <string.h>

#define MIN_CODE_SIZE 2 // minimum allowed by GIF, even for 2 colours
#define CLEAR_CODE (1 << MIN_CODE_SIZE)
#define EOI_CODE (CLEAR_CODE + 1)
#define MAX_CODES 4096

static uint16_t child[MAX_CODES][2]; // 0 = no entry (codes 0..5 are never children)

// Output: 255-byte sub-blocks, flushed through a small buffer.
static uint8_t out[512];
static uint32_t out_n;
static uint8_t blk[256];
static uint32_t blk_n;
static uint32_t bit_acc;
static int bit_n;

static void raw(gif1_t *g, const uint8_t *d, uint32_t n) {
    while (n) {
        uint32_t k = sizeof out - out_n;
        if (k > n) k = n;
        memcpy(out + out_n, d, k);
        out_n += k;
        d += k;
        n -= k;
        if (out_n == sizeof out) {
            if (g->ok) g->ok = g->write(out, out_n, g->ctx);
            g->bytes += out_n;
            out_n = 0;
        }
    }
}

static void flush_out(gif1_t *g) {
    if (out_n) {
        if (g->ok) g->ok = g->write(out, out_n, g->ctx);
        g->bytes += out_n;
        out_n = 0;
    }
}

static void put_u16(gif1_t *g, uint16_t v) {
    uint8_t b[2] = {(uint8_t)v, (uint8_t)(v >> 8)};
    raw(g, b, 2);
}

static void blk_byte(gif1_t *g, uint8_t b) {
    blk[1 + blk_n++] = b;
    if (blk_n == 255) {
        blk[0] = 255;
        raw(g, blk, 256);
        blk_n = 0;
    }
}

static void emit(gif1_t *g, uint32_t code, int width) {
    bit_acc |= code << bit_n;
    bit_n += width;
    while (bit_n >= 8) {
        blk_byte(g, (uint8_t)bit_acc);
        bit_acc >>= 8;
        bit_n -= 8;
    }
}

bool gif1_begin(gif1_t *g, int w, int h, uint32_t rgb0, uint32_t rgb1, gif1_write_fn write, void *ctx) {
    g->write = write;
    g->ctx = ctx;
    g->ok = true;
    g->bytes = 0;
    out_n = 0;
    raw(g, (const uint8_t *)"GIF89a", 6);
    put_u16(g, (uint16_t)w);
    put_u16(g, (uint16_t)h);
    const uint8_t lsd[3] = {0x80, 0, 0}; // global colour table of 2 entries
    raw(g, lsd, 3);
    const uint8_t gct[6] = {(uint8_t)(rgb0 >> 16), (uint8_t)(rgb0 >> 8), (uint8_t)rgb0,
                            (uint8_t)(rgb1 >> 16), (uint8_t)(rgb1 >> 8), (uint8_t)rgb1};
    raw(g, gct, 6);
    // NETSCAPE2.0: loop forever
    static const uint8_t loop[19] = {0x21, 0xff, 11, 'N', 'E', 'T', 'S', 'C', 'A', 'P', 'E', '2', '.', '0',
                                     3, 1, 0, 0, 0};
    raw(g, loop, sizeof loop);
    flush_out(g);
    return g->ok;
}

bool gif1_frame(gif1_t *g, int x, int y, int w, int h, uint16_t delay_cs, gif1_pixel_fn pixel, void *pctx) {
    // Graphic Control Extension: disposal 1 (keep), no transparency
    const uint8_t gce[8] = {0x21, 0xf9, 4, 1 << 2, (uint8_t)delay_cs, (uint8_t)(delay_cs >> 8), 0, 0};
    raw(g, gce, 8);
    // Image descriptor, no local colour table
    const uint8_t sep = 0x2c;
    raw(g, &sep, 1);
    put_u16(g, (uint16_t)x);
    put_u16(g, (uint16_t)y);
    put_u16(g, (uint16_t)w);
    put_u16(g, (uint16_t)h);
    const uint8_t flags = 0, mcs = MIN_CODE_SIZE;
    raw(g, &flags, 1);
    raw(g, &mcs, 1);

    // LZW, same code-width rules as the classic compress/ppmtogif encoder.
    blk_n = 0;
    bit_acc = 0;
    bit_n = 0;
    memset(child, 0, sizeof child);
    int width = MIN_CODE_SIZE + 1;
    uint32_t next = EOI_CODE + 1;
    emit(g, CLEAR_CODE, width);
    int32_t prefix = -1;
    for (int j = 0; j < h; j++) {
        for (int i = 0; i < w; i++) {
            int k = pixel(x + i, y + j, pctx) & 1;
            if (prefix < 0) {
                prefix = k;
                continue;
            }
            uint16_t c = child[prefix][k];
            if (c) {
                prefix = c;
                continue;
            }
            emit(g, (uint32_t)prefix, width);
            if (next > (1u << width) - 1 && width < 12) width++;
            if (next < MAX_CODES) {
                child[prefix][k] = (uint16_t)next++;
            } else { // table full: clear and restart
                emit(g, CLEAR_CODE, width);
                memset(child, 0, sizeof child);
                width = MIN_CODE_SIZE + 1;
                next = EOI_CODE + 1;
            }
            prefix = k;
        }
    }
    emit(g, (uint32_t)prefix, width);
    if (next > (1u << width) - 1 && width < 12) width++;
    emit(g, EOI_CODE, width);
    if (bit_n > 0) blk_byte(g, (uint8_t)bit_acc);
    if (blk_n) {
        blk[0] = (uint8_t)blk_n;
        raw(g, blk, blk_n + 1);
    }
    const uint8_t term = 0;
    raw(g, &term, 1);
    flush_out(g);
    return g->ok;
}

bool gif1_end(gif1_t *g) {
    const uint8_t trailer = 0x3b;
    raw(g, &trailer, 1);
    flush_out(g);
    return g->ok;
}
