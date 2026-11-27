#include "png1.h"

#include <string.h>

typedef struct {
    png1_write_fn write;
    void *ctx;
    uint32_t crc;
    bool ok;
    uint8_t buf[256];
    uint32_t n;
} out_t;

static uint32_t crc32_update(uint32_t crc, const uint8_t *p, uint32_t len) {
    static const uint32_t t[16] = {0x00000000, 0x1db71064, 0x3b6e20c8, 0x26d930ac, 0x76dc4190, 0x6b6b51f4,
                                   0x4db26158, 0x5005713c, 0xedb88320, 0xf00f9344, 0xd6d6a3e8, 0xcb61b38c,
                                   0x9b64c2b0, 0x86d3d2d4, 0xa00ae278, 0xbdbdf21c};
    while (len--) {
        crc ^= *p++;
        crc = (crc >> 4) ^ t[crc & 15];
        crc = (crc >> 4) ^ t[crc & 15];
    }
    return crc;
}

static void flush(out_t *o) {
    if (o->n && o->ok) o->ok = o->write(o->buf, o->n, o->ctx);
    o->n = 0;
}

static void put(out_t *o, const uint8_t *d, uint32_t len, bool crc) {
    if (crc) o->crc = crc32_update(o->crc, d, len);
    while (len) {
        uint32_t k = sizeof o->buf - o->n;
        if (k > len) k = len;
        memcpy(o->buf + o->n, d, k);
        o->n += k;
        d += k;
        len -= k;
        if (o->n == sizeof o->buf) flush(o);
    }
}

static void put_u32(out_t *o, uint32_t v, bool crc) {
    uint8_t b[4] = {(uint8_t)(v >> 24), (uint8_t)(v >> 16), (uint8_t)(v >> 8), (uint8_t)v};
    put(o, b, 4, crc);
}

static void chunk_begin(out_t *o, const char *type, uint32_t len) {
    put_u32(o, len, false);
    o->crc = 0xffffffff;
    put(o, (const uint8_t *)type, 4, true);
}

static void chunk_end(out_t *o) { put_u32(o, o->crc ^ 0xffffffff, false); }

bool png1_write(int w, int h, uint32_t rgb0, uint32_t rgb1, png1_pixel_fn pixel, void *pctx,
                png1_write_fn write, void *wctx) {
    out_t o = {.write = write, .ctx = wctx, .ok = true};
    static const uint8_t sig[8] = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n'};
    put(&o, sig, 8, false);

    chunk_begin(&o, "IHDR", 13);
    put_u32(&o, (uint32_t)w, true);
    put_u32(&o, (uint32_t)h, true);
    const uint8_t ihdr[5] = {1, 3, 0, 0, 0}; // 1 bit, indexed, deflate, filter 0, no interlace
    put(&o, ihdr, 5, true);
    chunk_end(&o);

    chunk_begin(&o, "PLTE", 6);
    const uint8_t plte[6] = {(uint8_t)(rgb0 >> 16), (uint8_t)(rgb0 >> 8), (uint8_t)rgb0,
                             (uint8_t)(rgb1 >> 16), (uint8_t)(rgb1 >> 8), (uint8_t)rgb1};
    put(&o, plte, 6, true);
    chunk_end(&o);

    const uint32_t row_bytes = (uint32_t)(w + 7) / 8 + 1; // filter byte + pixels
    const uint32_t raw = row_bytes * (uint32_t)h;
    const uint32_t nblocks = (raw + 65534) / 65535;
    chunk_begin(&o, "IDAT", 2 + nblocks * 5 + raw + 4);
    const uint8_t zhdr[2] = {0x78, 0x01};
    put(&o, zhdr, 2, true);

    uint32_t a = 1, b = 0; // Adler-32
    uint32_t left_in_block = 0, remaining = raw;
    uint8_t row[1 + 512 / 8];
    for (int y = 0; y < h; y++) {
        memset(row, 0, row_bytes);
        for (int x = 0; x < w; x++)
            if (pixel(x, y, pctx)) row[1 + x / 8] |= 0x80 >> (x & 7);
        for (uint32_t i = 0; i < row_bytes;) {
            if (left_in_block == 0) {
                left_in_block = remaining < 65535 ? remaining : 65535;
                uint8_t bh[5] = {(uint8_t)(remaining == left_in_block), (uint8_t)left_in_block,
                                 (uint8_t)(left_in_block >> 8), (uint8_t)~left_in_block,
                                 (uint8_t)(~left_in_block >> 8)};
                put(&o, bh, 5, true);
            }
            uint32_t k = row_bytes - i;
            if (k > left_in_block) k = left_in_block;
            put(&o, row + i, k, true);
            for (uint32_t j = 0; j < k; j++) {
                a = (a + row[i + j]) % 65521;
                b = (b + a) % 65521;
            }
            i += k;
            left_in_block -= k;
            remaining -= k;
        }
    }
    put_u32(&o, (b << 16) | a, true);
    chunk_end(&o);

    chunk_begin(&o, "IEND", 0);
    chunk_end(&o);
    flush(&o);
    return o.ok;
}
