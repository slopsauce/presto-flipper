#include "clock.h"

#include "pico/time.h"

static clock_source_t source;
static int64_t base_ms;  // local ms (Flipper) or UTC ms (NTP) at base_us
static uint64_t base_us; // time_us_64() at that instant
static uint32_t err_ms;
static tz_t zone;        // all zeros: UTC

static int64_t floor_div(int64_t a, int64_t b) { return a >= 0 ? a / b : -((-a + b - 1) / b); }

int64_t clock_dt_to_s(const clock_dt_t *dt) {
    return tz_days_from_civil(dt->year, dt->month, dt->day) * 86400 + dt->hour * 3600 + dt->minute * 60 + dt->second;
}

void clock_dt_from_s(int64_t s, clock_dt_t *dt) {
    int64_t days = floor_div(s, 86400), rem = s - days * 86400;
    int y;
    unsigned m, d;
    tz_civil_from_days(days, &y, &m, &d);
    dt->year = (uint16_t)y;
    dt->month = (uint8_t)m;
    dt->day = (uint8_t)d;
    dt->hour = (uint8_t)(rem / 3600);
    dt->minute = (uint8_t)(rem / 60 % 60);
    dt->second = (uint8_t)(rem % 60);
}

void clock_dt_from_ms(int64_t ms, clock_dt_t *dt) { clock_dt_from_s(floor_div(ms, 1000), dt); }

uint8_t clock_weekday(int64_t s) { return (uint8_t)((floor_div(s, 86400) % 7 + 7 + 3) % 7 + 1); }

bool clock_dt_valid(const clock_dt_t *dt) {
    static const uint8_t mdays[] = {31, 29, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    if (dt->year < 2000 || dt->year > 2099 || dt->month < 1 || dt->month > 12 || dt->day < 1) return false;
    if (dt->day > mdays[dt->month - 1]) return false;
    if (dt->month == 2 && dt->day == 29 && (dt->year % 4 != 0 || (dt->year % 100 == 0 && dt->year % 400 != 0)))
        return false;
    return dt->hour < 24 && dt->minute < 60 && dt->second < 60;
}

void clock_set(const clock_dt_t *dt) {
    if (source == CLOCK_NTP || !clock_dt_valid(dt)) return;
    base_ms = clock_dt_to_s(dt) * 1000;
    base_us = time_us_64();
    source = CLOCK_FLIPPER;
}

void clock_set_utc(int64_t utc_ms, uint64_t at_us, uint32_t error_ms) {
    base_ms = utc_ms;
    base_us = at_us;
    err_ms = error_ms;
    source = CLOCK_NTP;
}

void clock_set_tz(const tz_t *tz) { zone = *tz; }

bool clock_set_tz_str(const char *posix) {
    tz_t tz;
    bool ok = tz_parse(posix, &tz); // UTC when unreadable
    zone = tz;
    return ok;
}

bool clock_valid(void) { return source != CLOCK_NONE; }
clock_source_t clock_source(void) { return source; }
uint64_t clock_synced_us(void) { return source == CLOCK_NTP ? base_us : 0; }
uint32_t clock_error_ms(void) { return err_ms; }

// base_ms carried to at_us: local ms (Flipper) or UTC ms (NTP).
static int64_t base_ms_at(uint64_t at_us) { return base_ms + floor_div((int64_t)(at_us - base_us), 1000); }

bool clock_local_ms_at(uint64_t at_us, int64_t *local_ms) {
    if (source == CLOCK_NONE) return false;
    int64_t ms = base_ms_at(at_us);
    if (source == CLOCK_NTP) ms += (int64_t)tz_offset_at(&zone, floor_div(ms, 1000)) * 1000;
    *local_ms = ms;
    return true;
}

const char *clock_tz_name(void) {
    if (source != CLOCK_NTP) return "";
    return tz_name_at(&zone, floor_div(base_ms_at(time_us_64()), 1000));
}

bool clock_now(clock_dt_t *dt) {
    int64_t ms;
    if (!clock_local_ms_at(time_us_64(), &ms)) return false;
    clock_dt_from_ms(ms, dt);
    return true;
}
