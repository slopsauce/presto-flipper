// SNTP packet logic, independent of the network stack (tested on a PC).
// A request carries our send time as its transmit timestamp (a cookie the
// server copies into "originate"); the reply gives the server's receive (t2)
// and transmit (t3) times. With t1/t4 our send/receive instants:
//   delay = (t4 - t1) - (t3 - t2), UTC at t4 = t3 + delay / 2, error <= delay / 2.
// Several samples are taken; the one with the smallest delay wins (a delayed
// packet mostly lengthens its own round trip).
#pragma once
#include <stdbool.h>
#include <stdint.h>

#define SNTP_LEN 48
#define SNTP_PORT 123

typedef struct {
    int64_t utc_us;   // UTC (µs since 1970) at local instant t4
    uint64_t t4_us;   // local monotonic time (time_us_64())
    int64_t delay_us; // round trip minus server processing
} sntp_sample_t;

void sntp_build_request(uint8_t pkt[SNTP_LEN], uint64_t t1_us);

// false if the reply is not a valid answer to the request sent at t1_us
// (wrong mode, unsynchronised server, cookie mismatch, absurd delay).
bool sntp_parse_reply(const uint8_t pkt[SNTP_LEN], uint64_t t1_us, uint64_t t4_us, sntp_sample_t *out);

// Index of the best sample (smallest delay), -1 if n == 0.
int sntp_best(const sntp_sample_t *s, int n);
