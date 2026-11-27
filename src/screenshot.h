// Saves the Flipper screen as a PNG on the Presto microSD card:
//   /FlipperScreens/YYYY-MM-DD/HH-MM-SS.png  (clock set from the Flipper)
//   /FlipperScreens/sans-date/capture-NNNN.png (clock never set)
// Recordings (gifrec.c) use the same folders with a .gif extension.
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define SCREENSHOT_SCALE 4 // 128x64 -> 512x256, nearest neighbour

#include "ff.h"

// Shared with the GIF recorder: mounts the card if needed (remounting once
// after an error), creates the dated folder and opens a new file
// /FlipperScreens/<date>/<time>.<ext>. On failure msg holds the reason.
bool capture_open(FIL *f, const char *ext, char *path, size_t path_len, char *msg, size_t msg_len);
bool capture_write(const uint8_t *data, uint32_t len, void *fil); // for png1/gif1
const char *capture_short_path(const char *path);
// Write error on a file from capture_open(): closes and deletes it, forces a
// remount, sets msg. Returns false (for `return capture_abort(...)`).
bool capture_abort(FIL *f, const char *path, char *msg, size_t msg_len);
void capture_failed(void); // forces a remount next time
bool capture_mount(void);  // for readers (gallery); retries once
void capture_release(void); // unmount (card lent over USB, or taken back)
#define CAPTURE_ROOT "/FlipperScreens"

// msg receives the saved path or an error, for the status bar.
bool screenshot_save(const uint8_t *frame, int orientation, char *msg, size_t msg_len);
