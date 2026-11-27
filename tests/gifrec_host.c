#include <stdio.h>
#include <string.h>
#include <time.h>
#include "clock.h"
#include "gifrec.h"
#include "rpc.h"
uint64_t fake_us;
uint64_t time_us_64(void) { return fake_us; }
static uint8_t fr[RPC_FRAME_BYTES];
static void make(int t) { // moving 16x8 block + frame counter bar, Flipper page layout
    memset(fr, 0, sizeof fr);
    for (int x = 0; x < 128; x++) for (int y = 0; y < 64; y++) {
        int on = (x == 0 || y == 0 || x == 127 || y == 63) || (x >= (t * 3) % 112 && x < (t * 3) % 112 + 16 && y >= 20 && y < 28) || (y == 60 && x < t % 128);
        if (on) fr[x + (y >> 3) * 128] |= 1 << (y & 7);
    }
}
int main(void) {
    char msg[48];
    clock_dt_t dt = {2026, 11, 27, 1, 30, 0}; clock_set(&dt);
    uint32_t now = 1000;
    make(0);
    printf("start %d %s\n", gifrec_start(fr, RPC_OR_HORIZONTAL, now, msg, sizeof msg), msg);
    clock_t c0 = clock(); int n = 0;
    for (int t = 1; t <= 200; t++) {           // ~13 fps with jitter
        now += 60 + (t % 5) * 5;
        make(t); n++;
        if (!gifrec_frame(fr, RPC_OR_HORIZONTAL, now, msg, sizeof msg)) { printf("stopped: %s\n", msg); break; }
        if (t == 50) gifrec_frame(fr, RPC_OR_HORIZONTAL, now + 1, msg, sizeof msg); // duplicate: ignored
    }
    double ms = (clock() - c0) * 1000.0 / CLOCKS_PER_SEC / n;
    printf("host time per frame %.3f ms, bytes %u, elapsed %u ms\n", ms, gifrec_bytes(), gifrec_elapsed_ms(now));
    now += 500;
    printf("stop %d %s\n", gifrec_stop(now, msg, sizeof msg), msg);
    // auto-stop on the time limit
    make(0); gifrec_start(fr, RPC_OR_HORIZONTAL, now, msg, sizeof msg);
    now += GIFREC_MAX_MS + 10;
    printf("tick %d %s\n", gifrec_tick(now, msg, sizeof msg), msg);
    // rotation to vertical stops
    make(0); gifrec_start(fr, RPC_OR_HORIZONTAL, now, msg, sizeof msg);
    make(3); printf("rotate %d %s\n", gifrec_frame(fr, RPC_OR_VERTICAL, now + 100, msg, sizeof msg), msg);
    return 0;
}
