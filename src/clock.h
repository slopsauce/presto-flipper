// Wall clock with no RTC: set from the Flipper's RTC at each connection
// (RPC GetDateTime), then kept by the RP2350 timer. Local time, as on the
// Flipper. Lost on reset until the next connection.
#pragma once
#include <stdbool.h>
#include <stdint.h>

typedef struct {
    uint16_t year;
    uint8_t month, day, hour, minute, second;
} clock_dt_t;

void clock_set(const clock_dt_t *dt);
bool clock_valid(void);
bool clock_now(clock_dt_t *dt); // false if never set
