#include "clock.h"

#include "pico/time.h"

static bool valid;
static int64_t base_s;       // seconds since 1970-01-01 at set time
static uint64_t base_us;     // time_us_64() at set time

// Howard Hinnant's days_from_civil / civil_from_days.
static int64_t days_from_civil(int y, unsigned m, unsigned d) {
    y -= m <= 2;
    const int64_t era = (y >= 0 ? y : y - 399) / 400;
    const unsigned yoe = (unsigned)(y - era * 400);
    const unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + (int64_t)doe - 719468;
}

static void civil_from_days(int64_t z, int *y, unsigned *m, unsigned *d) {
    z += 719468;
    const int64_t era = (z >= 0 ? z : z - 146096) / 146097;
    const unsigned doe = (unsigned)(z - era * 146097);
    const unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    const unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    const unsigned mp = (5 * doy + 2) / 153;
    *d = doy - (153 * mp + 2) / 5 + 1;
    *m = mp < 10 ? mp + 3 : mp - 9;
    *y = (int)(yoe + era * 400) + (*m <= 2);
}

void clock_set(const clock_dt_t *dt) {
    if (dt->year < 2000 || dt->month < 1 || dt->month > 12 || dt->day < 1 || dt->day > 31) return;
    base_s = days_from_civil(dt->year, dt->month, dt->day) * 86400 + dt->hour * 3600 + dt->minute * 60 + dt->second;
    base_us = time_us_64();
    valid = true;
}

bool clock_valid(void) { return valid; }

bool clock_now(clock_dt_t *dt) {
    if (!valid) return false;
    int64_t s = base_s + (int64_t)((time_us_64() - base_us) / 1000000);
    int64_t days = s / 86400;
    int64_t rem = s % 86400;
    int y;
    unsigned m, d;
    civil_from_days(days, &y, &m, &d);
    dt->year = (uint16_t)y;
    dt->month = (uint8_t)m;
    dt->day = (uint8_t)d;
    dt->hour = (uint8_t)(rem / 3600);
    dt->minute = (uint8_t)(rem / 60 % 60);
    dt->second = (uint8_t)(rem % 60);
    return true;
}
