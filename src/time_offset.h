// Offset of the Flipper's RTC against our (NTP) clock, from GetDateTime
// replies. The Flipper only gives whole seconds, so one reply pins the
// offset within a second; many replies around its second changes pin it
// much better. Each reply says: when the Flipper built it (some instant g
// between our send and our receive), its clock read S, i.e.
//   S <= g + off < S + 1   (all in seconds, local time)
//   => off in [S - recv, S + 1 - send)
// and the intersection over all replies bounds the offset. A burst of
// replies every few tens of ms over 2 s narrows it to about one round trip.
#pragma once
#include <stdbool.h>
#include <stdint.h>

typedef struct {
    int64_t lo_ms, hi_ms; // off in [lo, hi), ms (Flipper - Presto)
    int n;
    bool empty;           // replies contradict each other (clock jumped?)
    uint32_t rtt_min_ms, rtt_sum_ms;
} time_offset_t;

void time_offset_init(time_offset_t *o);
// flip_s: the Flipper's local time in seconds since 1970; send/recv: our
// local time in ms when the request left and the reply arrived.
void time_offset_add(time_offset_t *o, int64_t flip_s, int64_t send_ms, int64_t recv_ms);
bool time_offset_valid(const time_offset_t *o);
int64_t time_offset_ms(const time_offset_t *o);   // middle of the interval
uint32_t time_offset_err_ms(const time_offset_t *o); // half its width
uint32_t time_offset_rtt_ms(const time_offset_t *o); // mean round trip
