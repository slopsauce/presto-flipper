// BLE central for the Flipper Zero "Serial" GATT service, which carries the
// Flipper RPC (same protocol as over USB). See NOTES.md for the protocol.
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "btstack.h"

typedef enum {
    FBLE_OFF,
    FBLE_SCANNING,
    FBLE_CONNECTING,
    FBLE_SECURING,     // pairing or re-encryption in progress
    FBLE_PASSKEY,      // waiting for the 6-digit code shown on the Flipper
    FBLE_DISCOVERING,  // GATT discovery and subscriptions
    FBLE_WAIT_RPC,     // subscribed, waiting for the Flipper's RPC session
    FBLE_READY,
} fble_state_t;

#define FBLE_MAX_DEVICES 6

typedef struct {
    bd_addr_t addr;
    bd_addr_type_t addr_type;
    int8_t rssi;
    uint8_t color;  // low bits of the 0x308x service UUID (body colour)
    bool bonded;
    uint32_t last_seen_ms;
    char name[24];
} fble_device_t;

typedef struct {
    void (*on_state)(fble_state_t state, const char *detail);
    void (*on_devices)(void);
    void (*on_rx)(const uint8_t *data, size_t len);
} fble_callbacks_t;

void fble_init(const fble_callbacks_t *cb);
fble_state_t fble_state(void);

const fble_device_t *fble_devices(int *count);
void fble_connect(int index);
// Drops the link. auto_reconnect = false keeps scanning without reconnecting
// to the bonded Flipper (user asked to disconnect).
void fble_disconnect(bool auto_reconnect);
void fble_passkey(uint32_t passkey);
void fble_forget_all(void);
bool fble_has_bond(void);
const char *fble_connected_name(void);
uint16_t fble_mtu(void);

// Queues bytes for the RX characteristic (Flipper input). Returns false if the
// queue is full or the link is not ready.
bool fble_send(const uint8_t *data, size_t len);

// Diagnostics: current TX credit, bytes waiting, flow-control stalls
// recovered by the safety net, messages dropped (queue full / not ready).
void fble_stats(uint32_t *credit, uint32_t *queued, uint32_t *stalls, uint32_t *dropped);

// Called every ~100 ms from the UI tick (timeouts, pruning).
void fble_tick(uint32_t now_ms);
