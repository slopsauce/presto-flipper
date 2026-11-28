// Records the Flipper screen as an animated GIF on the microSD card, next to
// the screenshots (/FlipperScreens/<date>/<time>.gif). Frames are written as
// they arrive (only the changed rectangle), each one shown until the next.
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define GIFREC_SCALE 4                    // 512x256, like the screenshots
#define GIFREC_MAX_MS (2 * 60 * 1000)     // auto-stop after 2 minutes
#define GIFREC_MAX_BYTES (16u * 1024 * 1024)

bool gifrec_start(const uint8_t *frame, int orientation, uint32_t now_ms, char *msg, size_t msg_len);
// New frame from the Flipper. Returns false if the recording stopped (limit
// reached, orientation changed, SD error): msg then says why.
bool gifrec_frame(const uint8_t *frame, int orientation, uint32_t now_ms, char *msg, size_t msg_len);
// Periodic check of the limits (the Flipper may stop sending frames).
bool gifrec_tick(uint32_t now_ms, char *msg, size_t msg_len);
bool gifrec_stop(uint32_t now_ms, char *msg, size_t msg_len);
// After gifrec_frame()/gifrec_tick() returned false: the file was closed
// cleanly (limit, rotation), or not (SD error).
bool gifrec_last_ok(void);

bool gifrec_active(void);
uint32_t gifrec_elapsed_ms(uint32_t now_ms);
uint32_t gifrec_bytes(void);
