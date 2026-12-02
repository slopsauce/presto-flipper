#include "ble_scan.h"

#include "btstack.h"

static bool wants[BLE_USERS];
static int connecting = -1; // user holding the connection slot
static int applied = -1;    // parameters in use: -1 = not scanning, else the user they come from

static void update(void) {
    int target = -1;
    if (connecting < 0) {
        if (wants[BLE_USER_FLIPPER]) target = BLE_USER_FLIPPER;
        else if (wants[BLE_USER_PAD]) target = BLE_USER_PAD;
    }
    if (target == applied) return;
    if (target < 0) {
        gap_stop_scan();
    } else {
        // Active scans: names come in scan responses. The Flipper list
        // listens half the time; a bonded pad is looked for at ~10 % only, so
        // that the Flipper's link keeps the radio while the pad is away.
        if (target == BLE_USER_FLIPPER) gap_set_scan_parameters(1, 0x0060, 0x0030); // 60 / 30 ms
        else gap_set_scan_parameters(1, 0x0200, 0x0030);                            // 320 / 30 ms
        if (applied < 0) gap_start_scan(); // else BTstack restarts it with the new parameters
    }
    applied = target;
}

void ble_scan_want(ble_user_t u, bool want) {
    wants[u] = want;
    update();
}

bool ble_connect_begin(ble_user_t u) {
    if (connecting >= 0 && connecting != (int)u) return false;
    connecting = u;
    update();
    return true;
}

void ble_connect_end(ble_user_t u) {
    if (connecting != (int)u) return;
    connecting = -1;
    update();
}
