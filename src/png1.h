// Minimal PNG writer: 1-bit indexed image, zlib "stored" blocks (no
// compression, no allocation). The pixel source is a callback.
#pragma once
#include <stdbool.h>
#include <stdint.h>

#include "util.h"

bool png1_write(int w, int h, uint32_t rgb0, uint32_t rgb1, pixel_fn_t pixel, void *pixel_ctx,
                write_fn_t write, void *write_ctx);
