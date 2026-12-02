// LE scanning and outgoing connections shared by the Flipper link and the
// gamepad: BTstack has one scanner and one connection being created at a
// time. Each user says whether it wants to scan; the scan runs while one of
// them does, with the Flipper's (faster) parameters when it is among them,
// and pauses while a connection is being created. Run loop context only.
#pragma once
#include <stdbool.h>

typedef enum { BLE_USER_FLIPPER, BLE_USER_PAD, BLE_USERS } ble_user_t;

void ble_scan_want(ble_user_t u, bool want);
// Takes the (single) connection slot: false if another user holds it. The
// scan pauses until ble_connect_end().
bool ble_connect_begin(ble_user_t u);
void ble_connect_end(ble_user_t u);
