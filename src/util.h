// Small helpers shared by the whole firmware (and the host tests).
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// Elapsed time between two millisecond timestamps, clamped at 0. Timestamps
// are taken at different points of a tick (the tick's `now`, then a fresh
// now_ms() inside a handler), so `t` can be slightly *after* `now`: a plain
// unsigned `now - t` then wraps to ~4e9 ms (bug seen on the board: every
// tap became a long press, every GIF hit its 2-minute limit at once).
static inline uint32_t ms_since(uint32_t now, uint32_t t) {
    int32_t d = (int32_t)(now - t);
    return d > 0 ? (uint32_t)d : 0;
}

// Deadline `t` reached at `now` (wrap-safe).
static inline bool ms_reached(uint32_t now, uint32_t t) { return (int32_t)(now - t) >= 0; }

// A deadline that is set (non-zero) and not reached yet.
static inline bool ms_pending(uint32_t now, uint32_t t) { return t && !ms_reached(now, t); }

// `s` ends with `suffix`, ASCII case-insensitive (`suffix` in lower case).
static inline bool ends_with_ci(const char *s, const char *suffix) {
    size_t n = 0, m = 0;
    while (s[n]) n++;
    while (suffix[m]) m++;
    if (n < m) return false;
    for (size_t i = 0; i < m; i++) {
        char c = s[n - m + i];
        if (c >= 'A' && c <= 'Z') c += 32;
        if (c != suffix[i]) return false;
    }
    return true;
}

// Size in KiB, rounded up (file sizes shown to the user).
static inline uint32_t kib_ceil(uint32_t bytes) { return (bytes + 1023) / 1024; }

// Two-tap confirmation (delete, take the card back): the first tap arms a
// 3 s window and returns false, a second tap within it returns true.
#define CONFIRM_MS 3000
static inline bool confirm_tap(uint32_t *until, uint32_t now) {
    if (*until && !ms_reached(now, *until)) {
        *until = 0;
        return true;
    }
    *until = now + CONFIRM_MS;
    if (!*until) *until = 1; // 0 means "not armed"
    return false;
}
// True once when an armed confirmation times out (the button is redrawn).
static inline bool confirm_expired(uint32_t *until, uint32_t now) {
    if (!*until || !ms_reached(now, *until)) return false;
    *until = 0;
    return true;
}

// 1-bit image source and byte sink, shared by the PNG/GIF writers, the
// screen blitter and the frame sources.
typedef int (*pixel_fn_t)(int x, int y, void *ctx); // returns 0 or 1
typedef bool (*write_fn_t)(const uint8_t *data, uint32_t len, void *ctx);
