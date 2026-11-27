// The 7 SK6812 LEDs behind the Presto display, used as a status light.
#pragma once
#include <stdint.h>

typedef enum {
    LEDS_OFF,
    LEDS_SCANNING,   // slow blue breathing
    LEDS_CONNECTING, // blue blink
    LEDS_PASSKEY,    // orange blink
    LEDS_READY,      // steady dim green
    LEDS_RECORDING,  // red pulse
    LEDS_USB,        // purple: SD card lent to the computer
} leds_mode_t;

void leds_init(void);                 // after cyw43_arch_init (PIO allocation)
void leds_set(leds_mode_t mode);
void leds_flash(uint32_t rgb, uint32_t now_ms); // short flash (capture, error)
void leds_tick(uint32_t now_ms, uint8_t level); // level 0..255 (follows the backlight)
