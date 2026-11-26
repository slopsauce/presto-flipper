#pragma once
#include "flipper_ble.h"

// Draws the first screen, sets the palette and backlight, starts the 10 ms
// UI timer. Call after settings_load().
void ui_init(void);
const fble_callbacks_t *ui_ble_callbacks(void);
