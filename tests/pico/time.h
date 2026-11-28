// Host stand-in for the pico-sdk header (the harness defines time_us_64).
#pragma once
#include <stdint.h>
uint64_t time_us_64(void);
static inline void tight_loop_contents(void) {}
