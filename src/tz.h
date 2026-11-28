// Time zone from a POSIX TZ string, e.g. "CET-1CEST,M3.5.0,M10.5.0/3"
// (Paris), "GMT0BST,M3.5.0/1,M10.5.0" (London), "UTC0", "<+03>-3".
// NTP gives UTC; the Flipper's RTC keeps local time, so we convert.
#pragma once
#include <stdbool.h>
#include <stdint.h>

typedef struct {
    uint8_t kind; // 0: Mm.w.d, 1: Jn (1..365, no Feb 29), 2: n (0..365)
    uint8_t m, w, d;
    uint16_t n;
    int32_t time_s; // local time of the change, seconds after midnight
} tz_rule_t;

typedef struct {
    int32_t std_offset_s; // local - UTC, standard time (POSIX sign inverted)
    int32_t dst_offset_s; // local - UTC, daylight saving time
    bool has_dst;
    tz_rule_t start, end; // DST start (in standard time), end (in DST)
    char std_name[8], dst_name[8];
} tz_t;

// false on a syntax error (*tz then means UTC).
bool tz_parse(const char *s, tz_t *tz);

// local - UTC in seconds at the instant utc_s (seconds since 1970, UTC).
int32_t tz_offset_at(const tz_t *tz, int64_t utc_s);

// Name in effect at utc_s ("CET", "CEST"...).
const char *tz_name_at(const tz_t *tz, int64_t utc_s);

// Civil date helpers (proleptic Gregorian, days since 1970-01-01).
int64_t tz_days_from_civil(int y, unsigned m, unsigned d);
void tz_civil_from_days(int64_t z, int *y, unsigned *m, unsigned *d);
