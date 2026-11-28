#include "tz.h"

#include <string.h>

// Howard Hinnant's days_from_civil / civil_from_days.
int64_t tz_days_from_civil(int y, unsigned m, unsigned d) {
    y -= m <= 2;
    const int64_t era = (y >= 0 ? y : y - 399) / 400;
    const unsigned yoe = (unsigned)(y - era * 400);
    const unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + (int64_t)doe - 719468;
}

void tz_civil_from_days(int64_t z, int *y, unsigned *m, unsigned *d) {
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

static bool is_leap(int y) { return (y % 4 == 0 && y % 100 != 0) || y % 400 == 0; }

// --- parser ---------------------------------------------------------------

static bool parse_name(const char **p, char *out, size_t n) {
    const char *s = *p;
    size_t len = 0;
    if (*s == '<') { // quoted: <+03>
        s++;
        while (*s && *s != '>') {
            if (len + 1 < n) out[len++] = *s;
            s++;
        }
        if (*s != '>') return false;
        s++;
    } else {
        while ((*s >= 'A' && *s <= 'Z') || (*s >= 'a' && *s <= 'z')) {
            if (len + 1 < n) out[len++] = *s;
            s++;
        }
    }
    out[len] = 0;
    *p = s;
    return len > 0;
}

static bool parse_num(const char **p, int *v) {
    const char *s = *p;
    if (*s < '0' || *s > '9') return false;
    int x = 0;
    while (*s >= '0' && *s <= '9') x = x * 10 + (*s++ - '0');
    *v = x;
    *p = s;
    return true;
}

// [+|-]hh[:mm[:ss]], in seconds.
static bool parse_hms(const char **p, int32_t *out) {
    const char *s = *p;
    int sign = 1, h, m = 0, sec = 0;
    if (*s == '+' || *s == '-') sign = *s++ == '-' ? -1 : 1;
    if (!parse_num(&s, &h)) return false;
    if (*s == ':') {
        s++;
        if (!parse_num(&s, &m)) return false;
        if (*s == ':') {
            s++;
            if (!parse_num(&s, &sec)) return false;
        }
    }
    *out = sign * (h * 3600 + m * 60 + sec);
    *p = s;
    return true;
}

static bool parse_rule(const char **p, tz_rule_t *r) {
    const char *s = *p;
    int a, b, c;
    memset(r, 0, sizeof *r);
    if (*s == 'M') {
        s++;
        if (!parse_num(&s, &a) || *s++ != '.' || !parse_num(&s, &b) || *s++ != '.' || !parse_num(&s, &c)) return false;
        if (a < 1 || a > 12 || b < 1 || b > 5 || c > 6) return false;
        r->kind = 0, r->m = (uint8_t)a, r->w = (uint8_t)b, r->d = (uint8_t)c;
    } else if (*s == 'J') {
        s++;
        if (!parse_num(&s, &a) || a < 1 || a > 365) return false;
        r->kind = 1, r->n = (uint16_t)a;
    } else {
        if (!parse_num(&s, &a) || a > 365) return false;
        r->kind = 2, r->n = (uint16_t)a;
    }
    r->time_s = 2 * 3600;
    if (*s == '/' && (s++, !parse_hms(&s, &r->time_s))) return false;
    *p = s;
    return true;
}

bool tz_parse(const char *s, tz_t *tz) {
    memset(tz, 0, sizeof *tz);
    strcpy(tz->std_name, "UTC");
    int32_t off;
    tz_t t;
    memset(&t, 0, sizeof t);
    if (!s || !parse_name(&s, t.std_name, sizeof t.std_name) || !parse_hms(&s, &off)) return false;
    t.std_offset_s = -off; // POSIX: offset to add to local time to get UTC
    if (*s) {
        if (!parse_name(&s, t.dst_name, sizeof t.dst_name)) return false;
        t.has_dst = true;
        t.dst_offset_s = t.std_offset_s + 3600;
        if (*s && *s != ',') {
            if (!parse_hms(&s, &off)) return false;
            t.dst_offset_s = -off;
        }
        if (*s == ',') {
            s++;
            if (!parse_rule(&s, &t.start) || *s++ != ',' || !parse_rule(&s, &t.end)) return false;
        } else { // no rules: the POSIX default is the US one
            t.start = (tz_rule_t){0, 3, 2, 0, 0, 7200};
            t.end = (tz_rule_t){0, 11, 1, 0, 0, 7200};
        }
    }
    if (*s) return false;
    *tz = t;
    return true;
}

// --- conversion -----------------------------------------------------------

// Day (days since 1970) on which rule r falls in year y.
static int64_t rule_day(const tz_rule_t *r, int y) {
    int64_t jan1 = tz_days_from_civil(y, 1, 1);
    if (r->kind == 1) { // Jn: 1..365, Feb 29 never counted
        int n = r->n;
        if (is_leap(y) && n >= 60) n++;
        return jan1 + n - 1;
    }
    if (r->kind == 2) return jan1 + r->n;
    // Mm.w.d: day d (0 = Sunday) of week w (5 = last) of month m.
    int64_t first = tz_days_from_civil(y, r->m, 1);
    int wd_first = (int)((first % 7 + 7 + 4) % 7); // 1970-01-01 was a Thursday (4)
    int64_t day = first + (r->d - wd_first + 7) % 7 + (r->w - 1) * 7;
    unsigned mdays[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    int len = (int)mdays[r->m - 1] + (r->m == 2 && is_leap(y));
    while (day >= first + len) day -= 7;
    return day;
}

static bool in_dst(const tz_t *tz, int64_t utc_s) {
    if (!tz->has_dst) return false;
    int y;
    unsigned m, d;
    int64_t days = utc_s >= 0 ? utc_s / 86400 : (utc_s - 86399) / 86400;
    tz_civil_from_days(days, &y, &m, &d);
    // Transitions as UTC instants: start in standard time, end in DST.
    int64_t start = rule_day(&tz->start, y) * 86400 + tz->start.time_s - tz->std_offset_s;
    int64_t end = rule_day(&tz->end, y) * 86400 + tz->end.time_s - tz->dst_offset_s;
    if (start < end) return utc_s >= start && utc_s < end; // northern hemisphere
    return !(utc_s >= end && utc_s < start);               // southern: DST spans new year
}

int32_t tz_offset_at(const tz_t *tz, int64_t utc_s) { return in_dst(tz, utc_s) ? tz->dst_offset_s : tz->std_offset_s; }

const char *tz_name_at(const tz_t *tz, int64_t utc_s) { return in_dst(tz, utc_s) ? tz->dst_name : tz->std_name; }
