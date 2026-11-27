// Elapsed time between two millisecond timestamps, clamped at 0. Timestamps
// are taken at different points of a tick (the tick's `now`, then a fresh
// now_ms() inside a handler), so `t` can be slightly *after* `now`: a plain
// unsigned `now - t` then wraps to ~4e9 ms (bug seen on the board: every
// tap became a long press, every GIF hit its 2-minute limit at once).
#pragma once
#include <stdint.h>

static inline uint32_t ms_since(uint32_t now, uint32_t t) {
    int32_t d = (int32_t)(now - t);
    return d > 0 ? (uint32_t)d : 0;
}
