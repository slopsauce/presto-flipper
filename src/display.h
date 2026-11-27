// ST7701 480x480 panel of the Presto, 8-bit palette mode (P8).
// The framebuffer lives in SRAM (230 KB) and is scanned out by PIO1 + 4 DMA
// channels. All display interrupts run on core 1 from RAM.
#pragma once
#include <stdint.h>

#define DISP_W 480
#define DISP_H 480

// Starts core 1, initialises the panel and the scanout. Backlight stays off.
void display_init(void);

uint8_t *display_fb(void);

// rgb888 = 0xRRGGBB. Takes effect on the next scanned pixel.
void display_set_palette(uint8_t index, uint32_t rgb888);

// 0 = off, 255 = full. Same curve as the Pimoroni driver.
void display_set_backlight(uint8_t level);

void display_wait_vsync(void);

// Busy-waits (at most ~11 ms for a 192-row band) until the scanout is outside
// rows [y0, y1), so that a fast top-to-bottom redraw of the band does not tear.
// No double buffering: two 230 KB framebuffers do not fit in SRAM.
void display_wait_scan_outside(int y0, int y1);
