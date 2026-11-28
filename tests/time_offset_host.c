// time_offset.c against a simulated Flipper: random true offsets, random
// BLE latencies, requests back to back for 2 s. Checks the truth is always
// inside the interval and prints the typical error. "time_offset: ok".
#include <stdio.h>
#include <stdlib.h>
#include "time_offset.h"
static int64_t floordiv(int64_t a, int64_t b) { return a >= 0 ? a / b : -((-a + b - 1) / b); }
int main(void) {
    srand(42);
    double sum_err = 0;
    for (int trial = 0; trial < 2000; trial++) {
        int64_t off = (rand() % 200000) - 100000; // ±100 s, ms
        time_offset_t o;
        time_offset_init(&o);
        int64_t t = 1795000000000ll + rand() % 1000; // ms, Presto local
        while (o.n < 60 && t < 1795000000000ll + 2200) {
            int64_t up = 8 + rand() % 40, down = 8 + rand() % 40; // ms each way
            int64_t g = t + up;                                // Flipper builds the reply
            int64_t s = floordiv(g + off, 1000);
            time_offset_add(&o, s, t, g + down);
            t = g + down + 2;
        }
        if (!time_offset_valid(&o)) { printf("time_offset FAIL: empty (trial %d)\n", trial); return 1; }
        int64_t est = time_offset_ms(&o), err = est - off;
        if (llabs(err) > time_offset_err_ms(&o)) { printf("time_offset FAIL: truth outside (trial %d)\n", trial); return 1; }
        sum_err += time_offset_err_ms(&o);
    }
    // A contradiction (clock jumped by 5 s between two replies) is reported.
    time_offset_t o;
    time_offset_init(&o);
    time_offset_add(&o, 100, 100000, 100040);
    time_offset_add(&o, 105, 100050, 100090);
    if (!o.empty) { printf("time_offset FAIL: jump not detected\n"); return 1; }
    printf("time_offset: ok (mean bound %.0f ms)\n", sum_err / 2000);
    return 0;
}
