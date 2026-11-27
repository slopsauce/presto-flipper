#include <stdio.h>
#include <string.h>
#include "clock.h"
#include "screenshot.h"
#include "rpc.h"
uint64_t fake_us;
uint64_t time_us_64(void) { return fake_us; }
int main(void) {
    static uint8_t frame[1024];
    for (int x = 0; x < 128; x++) for (int y = 0; y < 64; y++)
        if (x == 0 || y == 0 || x == 127 || y == 63 || x == 2 * y || (x > 10 && x < 40 && y > 10 && y < 20))
            frame[x + (y >> 3) * 128] |= 1 << (y & 7);
    char msg[48];
    printf("%d %s\n", screenshot_save(frame, RPC_OR_HORIZONTAL, msg, sizeof msg), msg);
    clock_dt_t dt = {2026, 11, 27, 23, 59, 58};
    clock_set(&dt);
    printf("%d %s\n", screenshot_save(frame, RPC_OR_HORIZONTAL, msg, sizeof msg), msg);
    printf("%d %s\n", screenshot_save(frame, RPC_OR_VERTICAL, msg, sizeof msg), msg);
    fake_us = 3000000; // +3 s: crosses midnight
    printf("%d %s\n", screenshot_save(frame, RPC_OR_HORIZONTAL, msg, sizeof msg), msg);
    return 0;
}
