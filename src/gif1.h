// Streaming GIF89a writer for 2-colour animations: LZW over a direct child
// table (2 symbols, no hashing), sub-rectangle frames, per-frame delays.
// No allocation; one encoder at a time.
#pragma once
#include <stdbool.h>
#include <stdint.h>

#include "util.h"

typedef struct {
    write_fn_t write;
    void *ctx;
    bool ok;
    uint32_t bytes;
} gif1_t;

bool gif1_begin(gif1_t *g, int w, int h, uint32_t rgb0, uint32_t rgb1, write_fn_t write, void *ctx);
// One frame covering (x, y, w, h) of the canvas, shown for delay_cs 1/100 s.
// Previous frames stay underneath (disposal "do not dispose").
bool gif1_frame(gif1_t *g, int x, int y, int w, int h, uint16_t delay_cs, pixel_fn_t pixel, void *pctx);
bool gif1_end(gif1_t *g);
