// sntp.c on synthetic replies. Prints "sntp: ok".
#include <stdio.h>
#include <string.h>
#include "sntp.h"
#define CHECK(c) do { if (!(c)) { printf("sntp FAIL line %d: %s\n", __LINE__, #c); return 1; } } while (0)
static void put_ts(uint8_t *p, int64_t unix_us) {
    uint64_t s = (uint64_t)(unix_us / 1000000 + 2208988800ll);
    uint64_t frac = ((uint64_t)(unix_us % 1000000) << 32) / 1000000;
    for (int i = 0; i < 4; i++) p[i] = (uint8_t)(s >> (24 - 8 * i)), p[4 + i] = (uint8_t)(frac >> (24 - 8 * i));
}
// Server whose clock reads `truth + skew` replies after one-way delays d1, d2.
static void reply(uint8_t *r, const uint8_t *req, int64_t t2, int64_t t3) {
    memset(r, 0, SNTP_LEN);
    r[0] = 0x24, r[1] = 2;            // v4, server, stratum 2
    memcpy(r + 24, req + 40, 8);      // originate = our transmit
    put_ts(r + 32, t2), put_ts(r + 40, t3);
}
int main(void) {
    uint8_t req[SNTP_LEN], r[SNTP_LEN];
    sntp_sample_t s[4];
    const int64_t utc0 = 1795000000ll * 1000000; // 2026-11-17
    const uint64_t boot = 5000000;               // local µs when UTC = utc0
    int64_t d1[4] = {12000, 40000, 9000, 300000}, d2[4] = {11000, 5000, 9500, 1000};
    int n = 0;
    for (int i = 0; i < 4; i++) {
        uint64_t t1 = boot + (uint64_t)i * 250000;
        sntp_build_request(req, t1);
        CHECK(req[0] == 0x23);
        int64_t t2 = utc0 + (int64_t)(t1 - boot) + d1[i], t3 = t2 + 300; // 0.3 ms in the server
        reply(r, req, t2, t3);
        uint64_t t4 = (uint64_t)(t3 - utc0) + boot + (uint64_t)d2[i];
        CHECK(sntp_parse_reply(r, t1, t4, &s[n]));
        int64_t truth = utc0 + (int64_t)(t4 - boot), err = s[n].utc_us - truth;
        CHECK(err < 0 ? -err <= s[n].delay_us / 2 + 1 : err <= s[n].delay_us / 2 + 1); // within the bound
        n++;
    }
    int b = sntp_best(s, n);
    CHECK(b == 2); // 18.5 ms round trip
    int64_t truth = utc0 + (int64_t)(s[b].t4_us - boot), err = s[b].utc_us - truth;
    CHECK(err > -1000 && err < 1000);
    // Rejections: wrong cookie, unsynchronised, client mode.
    sntp_build_request(req, 123456);
    reply(r, req, utc0, utc0 + 10);
    sntp_sample_t x;
    CHECK(!sntp_parse_reply(r, 123457, 200000, &x));
    r[0] = 0xE4; CHECK(!sntp_parse_reply(r, 123456, 200000, &x)); // LI 3
    r[0] = 0x24; r[1] = 0; CHECK(!sntp_parse_reply(r, 123456, 200000, &x)); // kiss-o'-death
    r[1] = 2; r[0] = 0x23; CHECK(!sntp_parse_reply(r, 123456, 200000, &x)); // mode 3
    printf("sntp: ok\n");
    return 0;
}
