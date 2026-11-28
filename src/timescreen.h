// "Heure" screen: NTP sync over Wi-Fi (by hand), the Flipper's clock offset
// measured against it (value and error bound), and a manual "set the
// Flipper's clock" with a two-tap confirmation and a check afterwards.
// Opened from the scan screen (button Heure) or by a long press on the clock
// of the remote screen's status bar.
#pragma once
#include <stdbool.h>
#include <stdint.h>

#include "rpc.h"

typedef struct {
    bool (*connected)(void);                          // Flipper RPC session ready
    uint32_t (*send_get_datetime)(void);              // returns the command id
    uint32_t (*send_set_datetime)(const rpc_datetime_t *dt);
} timescreen_io_t;

void timescreen_open(const timescreen_io_t *io);
void timescreen_redraw(void);
void timescreen_close(void); // abandons a measurement in progress (not the NTP sync)
bool timescreen_touch(bool down, int x, int y, uint32_t now_ms); // false: leave
void timescreen_tick(uint32_t now_ms);
// RPC replies, forwarded by ui.c (whatever the screen: ids are ours).
void timescreen_on_datetime(const rpc_datetime_t *dt, uint32_t command_id);
void timescreen_on_response(uint32_t command_id, uint32_t status);
