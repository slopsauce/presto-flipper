// Minimal hand-written protobuf codec for the Flipper Zero RPC
// (flipperdevices/flipperzero-protobuf). Messages are PB_Main, each prefixed
// by its length as a varint (nanopb PB_ENCODE_DELIMITED). No allocation.
#pragma once
#include <stddef.h>
#include <stdint.h>

// PB_Gui.InputKey / InputType
enum { RPC_KEY_UP, RPC_KEY_DOWN, RPC_KEY_RIGHT, RPC_KEY_LEFT, RPC_KEY_OK, RPC_KEY_BACK };
enum { RPC_IN_PRESS, RPC_IN_RELEASE, RPC_IN_SHORT, RPC_IN_LONG, RPC_IN_REPEAT };
// PB_Gui.ScreenOrientation
enum { RPC_OR_HORIZONTAL, RPC_OR_HORIZONTAL_FLIP, RPC_OR_VERTICAL, RPC_OR_VERTICAL_FLIP };

#define RPC_FRAME_BYTES 1024 // 128x64 1 bpp, u8g2 page layout
#define RPC_MAX_ENCODED 64

// Encoders: write a complete delimited message into out (>= RPC_MAX_ENCODED)
// and return its length.
size_t rpc_encode_start_screen_stream(uint8_t *out, uint32_t command_id);
size_t rpc_encode_stop_screen_stream(uint8_t *out, uint32_t command_id);
size_t rpc_encode_input(uint8_t *out, uint32_t command_id, int key, int type);
size_t rpc_encode_audiovisual_alert(uint8_t *out, uint32_t command_id);
size_t rpc_encode_ping(uint8_t *out, uint32_t command_id);
size_t rpc_encode_get_datetime(uint8_t *out, uint32_t command_id);
typedef struct rpc_datetime rpc_datetime_t;
size_t rpc_encode_set_datetime(uint8_t *out, uint32_t command_id, const rpc_datetime_t *dt);
// PB_Property.GetRequest, e.g. key "power.charge" -> charge.level, charge.state
size_t rpc_encode_property_get(uint8_t *out, uint32_t command_id, const char *key);

// PB_System.DateTime (local time of the Flipper RTC)
struct rpc_datetime {
    uint32_t year, month, day, hour, minute, second, weekday; // weekday 1 = Monday
};

typedef struct {
    void (*on_frame)(const uint8_t *data, size_t len, int orientation);
    void (*on_response)(uint32_t command_id, uint32_t status, uint32_t content_field);
    void (*on_datetime)(const rpc_datetime_t *dt, uint32_t command_id);
    // PB_Property.GetResponse (one per key; strings are NUL-terminated copies)
    void (*on_property)(const char *key, const char *value);
} rpc_callbacks_t;

void rpc_parser_init(const rpc_callbacks_t *cb);
void rpc_parser_reset(void);
// Feed raw bytes from the BLE serial TX characteristic (any chunking).
void rpc_parser_feed(const uint8_t *data, size_t len);
