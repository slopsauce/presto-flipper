// Saves the Flipper screen as a PNG on the Presto microSD card:
//   /FlipperScreens/YYYY-MM-DD/HH-MM-SS.png  (clock set from the Flipper)
//   /FlipperScreens/sans-date/capture-NNNN.png (clock never set)
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define SCREENSHOT_SCALE 4 // 128x64 -> 512x256, nearest neighbour

// msg receives the saved path or an error, for the status bar.
bool screenshot_save(const uint8_t *frame, int orientation, char *msg, size_t msg_len);
