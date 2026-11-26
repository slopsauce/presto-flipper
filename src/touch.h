// FT6236 capacitive touch controller of the Presto (I2C1, 0x48, INT on GPIO32).
#pragma once
#include <stdbool.h>
#include <stdint.h>

typedef struct {
    bool down;
    int16_t x, y; // panel pixels, 0..479
} touch_point_t;

void touch_init(void);
// Polls the controller (only reads over I2C while INT is low or a touch is held).
void touch_poll(touch_point_t *p);
