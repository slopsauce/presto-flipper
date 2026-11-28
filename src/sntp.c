#include "sntp.h"

#include <string.h>

#define NTP_UNIX_DELTA 2208988800ll // 1900-01-01 to 1970-01-01, seconds

static uint32_t get32(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }
static void put32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)(v >> 24), p[1] = (uint8_t)(v >> 16), p[2] = (uint8_t)(v >> 8), p[3] = (uint8_t)v; }

// NTP timestamp -> µs since 1970. Era 1 (after 2036-02-07) when the high
// bit is clear.
static int64_t ntp_to_us(const uint8_t *p) {
    int64_t s = get32(p);
    if (!(s & 0x80000000)) s += 0x100000000ll;
    uint64_t frac = get32(p + 4);
    return (s - NTP_UNIX_DELTA) * 1000000 + (int64_t)((frac * 1000000) >> 32);
}

void sntp_build_request(uint8_t pkt[SNTP_LEN], uint64_t t1_us) {
    memset(pkt, 0, SNTP_LEN);
    pkt[0] = 0x23; // LI 0, version 4, mode 3 (client)
    put32(pkt + 40, (uint32_t)(t1_us >> 32)); // transmit timestamp: our cookie
    put32(pkt + 44, (uint32_t)t1_us);
}

bool sntp_parse_reply(const uint8_t pkt[SNTP_LEN], uint64_t t1_us, uint64_t t4_us, sntp_sample_t *out) {
    unsigned li = pkt[0] >> 6, vn = (pkt[0] >> 3) & 7, mode = pkt[0] & 7, stratum = pkt[1];
    if (mode != 4 || vn < 3 || li == 3 || stratum == 0 || stratum > 15) return false;
    if (get32(pkt + 24) != (uint32_t)(t1_us >> 32) || get32(pkt + 28) != (uint32_t)t1_us) return false;
    if (!get32(pkt + 40)) return false;
    int64_t t2 = ntp_to_us(pkt + 32), t3 = ntp_to_us(pkt + 40);
    int64_t delay = (int64_t)(t4_us - t1_us) - (t3 - t2);
    if (t4_us < t1_us || t3 < t2 || delay < 0 || delay > 2000000) return false;
    out->utc_us = t3 + delay / 2;
    out->t4_us = t4_us;
    out->delay_us = delay;
    return true;
}

int sntp_best(const sntp_sample_t *s, int n) {
    int best = -1;
    for (int i = 0; i < n; i++)
        if (best < 0 || s[i].delay_us < s[best].delay_us) best = i;
    return best;
}
