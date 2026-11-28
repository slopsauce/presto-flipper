// Host test for rpc.c: encodes our requests to stdout (hex lines), decodes a
// stream given as hex on argv[1] fed in chunks of argv[2] bytes.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "rpc.h"
static void on_frame(const uint8_t *d, size_t len, int o) {
    unsigned sum = 0; for (size_t i = 0; i < len; i++) sum = sum * 31 + d[i];
    printf("FRAME len=%zu orient=%d sum=%u\n", len, o, sum);
}
static void on_resp(uint32_t id, uint32_t st, uint32_t f) { printf("RESP id=%u status=%u field=%u\n", id, st, f); }
static void on_dt(const rpc_datetime_t *d, uint32_t id) { printf("DT %u-%u-%u %u:%u:%u wd%u id%u\n", d->year, d->month, d->day, d->hour, d->minute, d->second, d->weekday, id); }
static void on_prop(const char *k, const char *v) { printf("PROP %s=%s\n", k, v); }
static void hex(const char *n, uint8_t *b, size_t l) { printf("%s ", n); for (size_t i = 0; i < l; i++) printf("%02x", b[i]); printf("\n"); }
int main(int argc, char **argv) {
    uint8_t b[RPC_MAX_ENCODED];
    if (argc < 2) {
        hex("start", b, rpc_encode_start_screen_stream(b, 7));
        hex("stop", b, rpc_encode_stop_screen_stream(b, 300));
        hex("input", b, rpc_encode_input(b, 12345, RPC_KEY_BACK, RPC_IN_LONG));
        hex("input0", b, rpc_encode_input(b, 1, RPC_KEY_UP, RPC_IN_PRESS));
        hex("alert", b, rpc_encode_audiovisual_alert(b, 9));
        hex("ping", b, rpc_encode_ping(b, 2));
        hex("getdt", b, rpc_encode_get_datetime(b, 3));
        hex("prop", b, rpc_encode_property_get(b, 4, "power.charge"));
        rpc_datetime_t dt = {2026, 11, 28, 0, 59, 7, 6}; // hour 0: omitted on the wire
        hex("setdt", b, rpc_encode_set_datetime(b, 4000000000u, &dt));
        return 0;
    }
    static rpc_callbacks_t cb = {on_frame, on_resp, on_dt, on_prop};
    rpc_parser_init(&cb);
    size_t n = strlen(argv[1]) / 2, chunk = atoi(argv[2]);
    uint8_t *s = malloc(n);
    for (size_t i = 0; i < n; i++) sscanf(argv[1] + 2 * i, "%2hhx", &s[i]);
    for (size_t i = 0; i < n; i += chunk) rpc_parser_feed(s + i, (i + chunk > n) ? n - i : chunk);
    return 0;
}
