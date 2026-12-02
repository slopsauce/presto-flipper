// BLE HID gamepad (HID over GATT), e.g. the ShanWan Q36 in mode D, next to
// the Flipper link on the same BTstack (ported from presto-gnw/presto-pico8).
//
// A new pad is only paired while pairing is allowed (the scan screen is
// shown, the Flipper list is being scanned anyway). A bonded pad is looked
// for in the background, with a slow scan, whenever it is not connected.
#pragma once
#include <stdbool.h>
#include <stdint.h>

enum {
    PAD_OFF,        // not looking (no bonded pad, pairing not allowed)
    PAD_SCANNING,   // looking for a gamepad
    PAD_CONNECTING,
    PAD_PAIRING,    // pairing or re-encrypting
    PAD_DISCOVERING,// HID service discovery
    PAD_READY,
};

// After fble_init() (which starts BTstack) and settings_load() (TLV ready).
void gamepad_ble_init(void);
void gamepad_ble_set_pairing(bool allowed);

int gamepad_ble_state(void);
bool gamepad_ble_bonded(void);
const char *gamepad_ble_name(void);   // name of the pad, "" if unknown

// Buttons held (PAD_BTN_*), 0 unless the pad is ready.
enum {
    PAD_BTN_LEFT = 1u << 0, PAD_BTN_RIGHT = 1u << 1, PAD_BTN_UP = 1u << 2, PAD_BTN_DOWN = 1u << 3,
    PAD_BTN_A = 1u << 4, PAD_BTN_B = 1u << 5, PAD_BTN_X = 1u << 6, PAD_BTN_Y = 1u << 7,
    PAD_BTN_L = 1u << 8, PAD_BTN_R = 1u << 9, PAD_BTN_SELECT = 1u << 10, PAD_BTN_START = 1u << 11,
};
uint32_t gamepad_ble_buttons(void);

// Counter bumped when the state, the name or the media mode changes.
uint32_t gamepad_ble_changes(void);
bool gamepad_ble_media_mode(void); // Q36: Home switched it to media keys

// Forgets the pad's bond (only it) and disconnects it.
void gamepad_ble_forget(void);
