// Wall clock with no RTC, kept by the RP2350 timer from one of two sources:
// - the Flipper's RTC (RPC GetDateTime at each connection), local time;
// - an NTP sync over Wi-Fi (screen "Heure"), UTC converted with the time
//   zone of /presto-flipper.ini. NTP wins: once synced, the Flipper's time
//   is only compared (and can be corrected), not taken.
// Lost on reset.
#pragma once
#include <stdbool.h>
#include <stdint.h>

#include "tz.h"

typedef struct {
    uint16_t year;
    uint8_t month, day, hour, minute, second;
} clock_dt_t;

typedef enum { CLOCK_NONE, CLOCK_FLIPPER, CLOCK_NTP } clock_source_t;

void clock_set(const clock_dt_t *dt); // from the Flipper; ignored once NTP-synced
// From NTP: UTC milliseconds at the monotonic instant at_us (time_us_64()),
// known within err_ms.
void clock_set_utc(int64_t utc_ms, uint64_t at_us, uint32_t err_ms);
void clock_set_tz(const tz_t *tz);
// POSIX TZ string (from /presto-flipper.ini); false if unreadable: UTC then.
bool clock_set_tz_str(const char *posix);

bool clock_valid(void);
bool clock_now(clock_dt_t *dt); // local time; false if never set
// Local time in ms since 1970 (local fields read as UTC) at monotonic at_us.
bool clock_local_ms_at(uint64_t at_us, int64_t *local_ms);
clock_source_t clock_source(void);
uint64_t clock_synced_us(void);   // time_us_64() of the last NTP sync
uint32_t clock_error_ms(void);    // NTP uncertainty at sync time
const char *clock_tz_name(void);  // "CET", "CEST"... (NTP source)

// Date helpers on "local seconds since 1970".
int64_t clock_dt_to_s(const clock_dt_t *dt);
void clock_dt_from_s(int64_t s, clock_dt_t *dt);
void clock_dt_from_ms(int64_t ms, clock_dt_t *dt); // rounds down, also before 1970
uint8_t clock_weekday(int64_t s); // 1 = Monday .. 7 = Sunday (Flipper's convention)
bool clock_dt_valid(const clock_dt_t *dt);
