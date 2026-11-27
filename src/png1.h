// Minimal PNG writer: 1-bit indexed image, zlib "stored" blocks (no
// compression, no allocation). The pixel source is a callback.
#pragma once
#include <stdbool.h>
#include <stdint.h>

typedef int (*png1_pixel_fn)(int x, int y, void *ctx); // returns 0 or 1
typedef bool (*png1_write_fn)(const uint8_t *data, uint32_t len, void *ctx);

bool png1_write(int w, int h, uint32_t rgb0, uint32_t rgb1, png1_pixel_fn pixel, void *pixel_ctx,
                png1_write_fn write, void *write_ctx);
