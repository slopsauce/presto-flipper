// Persistent settings in the BTstack TLV flash bank (next to the bonding keys).
#pragma once
#include <stdbool.h>
#include <stdint.h>

typedef struct {
    uint8_t brightness; // 1..10
    uint8_t volume;     // 0..100
    bool key_clicks;
    bool diag;          // key diagnostics in the status bar + USB logs
} settings_t;

extern settings_t settings;

void settings_load(void);        // call after BTstack is initialised
void settings_changed(void);     // schedules a save 3 s later (flash wear)
