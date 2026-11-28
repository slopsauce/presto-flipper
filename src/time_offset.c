#include "time_offset.h"

void time_offset_init(time_offset_t *o) {
    *o = (time_offset_t){0};
    o->lo_ms = INT64_MIN / 2;
    o->hi_ms = INT64_MAX / 2;
    o->rtt_min_ms = UINT32_MAX;
}

void time_offset_add(time_offset_t *o, int64_t flip_s, int64_t send_ms, int64_t recv_ms) {
    if (recv_ms < send_ms) return;
    int64_t lo = flip_s * 1000 - recv_ms, hi = (flip_s + 1) * 1000 - send_ms;
    if (lo > o->lo_ms) o->lo_ms = lo;
    if (hi < o->hi_ms) o->hi_ms = hi;
    if (o->lo_ms >= o->hi_ms) o->empty = true;
    uint32_t rtt = (uint32_t)(recv_ms - send_ms);
    if (rtt < o->rtt_min_ms) o->rtt_min_ms = rtt;
    o->rtt_sum_ms += rtt;
    o->n++;
}

bool time_offset_valid(const time_offset_t *o) { return o->n > 0 && !o->empty; }
int64_t time_offset_ms(const time_offset_t *o) { return (o->lo_ms + o->hi_ms) / 2; }
uint32_t time_offset_err_ms(const time_offset_t *o) { return (uint32_t)((o->hi_ms - o->lo_ms + 1) / 2); }
uint32_t time_offset_rtt_ms(const time_offset_t *o) { return o->n ? o->rtt_sum_ms / (uint32_t)o->n : 0; }
