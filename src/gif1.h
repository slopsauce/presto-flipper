// Streaming GIF89a writer for 2-colour animations: LZW over a direct child
// table (2 symbols, no hashing), sub-rectangle frames, per-frame delays.
// No allocation; one encoder at a time.
#pragma once
#include <stdbool.h>
#include <stdint.h>

typedef bool (*gif1_write_fn)(const uint8_t *data, uint32_t len, void *ctx);
typedef int (*gif1_pixel_fn)(int x, int y, void *ctx); // 0 or 1

typedef struct {
    gif1_write_fn write;
    void *ctx;
    bool ok;
    uint32_t bytes;
} gif1_t;

bool gif1_begin(gif1_t *g, int w, int h, uint32_t rgb0, uint32_t rgb1, gif1_write_fn write, void *ctx);
// One frame covering (x, y, w, h) of the canvas, shown for delay_cs 1/100 s.
// Previous frames stay underneath (disposal "do not dispose").
bool gif1_frame(gif1_t *g, int x, int y, int w, int h, uint16_t delay_cs, gif1_pixel_fn pixel, void *pctx);
bool gif1_end(gif1_t *g);
