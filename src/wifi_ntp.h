// One NTP sync over Wi-Fi, started by hand from the "Heure" screen: join the
// network of /presto-flipper.ini, resolve the server, send 4 SNTP requests
// 250 ms apart, keep the best, set the clock, then switch Wi-Fi off again
// (the CYW43 shares its radio between Wi-Fi and BLE). Driven from the UI tick.
#pragma once
#include <stdbool.h>
#include <stdint.h>

#include "config.h"

typedef enum { NTP_IDLE, NTP_CONNECTING, NTP_RESOLVING, NTP_QUERYING, NTP_DONE, NTP_FAILED } ntp_state_t;

bool ntp_sync_start(const config_t *c, uint32_t now); // false if already running
void ntp_sync_tick(uint32_t now);
ntp_state_t ntp_sync_state(void);
bool ntp_sync_busy(void);
const char *ntp_sync_message(void); // French status / error line
