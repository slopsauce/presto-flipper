// FT6236 capacitive touch controller of the Presto (I2C1, 0x48, INT on GPIO32).
#pragma once
#include <stdbool.h>
#include <stdint.h>

typedef struct {
    bool down;
    int16_t x, y; // panel pixels, 0..479
} touch_point_t;

void touch_init(void);
// Call every 10 ms. Reads over I2C while INT is low or a touch is held, and
// debounces: a touch is reported after 20 ms, a release after 40 ms.
void touch_poll(touch_point_t *p);
// Diagnostics: failed I2C reads, and short-lived changes filtered out.
void touch_stats(uint32_t *i2c_errors, uint32_t *glitches);
