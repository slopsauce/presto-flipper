#include "rpc.h"

#include <stdbool.h>
#include <string.h>

// PB_Main field numbers (flipper.proto)
#define F_COMMAND_ID 1
#define F_COMMAND_STATUS 2
#define F_SYSTEM_PING_REQUEST 5
#define F_SYSTEM_GET_DATETIME_REQUEST 35
#define F_SYSTEM_GET_DATETIME_RESPONSE 36
#define F_SYSTEM_SET_DATETIME_REQUEST 37
#define F_PROPERTY_GET_REQUEST 61
#define F_PROPERTY_GET_RESPONSE 62
#define F_GUI_START_SCREEN_STREAM 20
#define F_GUI_STOP_SCREEN_STREAM 21
#define F_GUI_SCREEN_FRAME 22
#define F_GUI_SEND_INPUT_EVENT 23
#define F_SYSTEM_PLAY_AV_ALERT 38

enum { WT_VARINT = 0, WT_64BIT = 1, WT_LEN = 2, WT_32BIT = 5 };

static uint8_t *put_varint(uint8_t *p, uint32_t v) {
    while (v >= 0x80) {
        *p++ = (uint8_t)(v | 0x80);
        v >>= 7;
    }
    *p++ = (uint8_t)v;
    return p;
}

static uint8_t *put_tag(uint8_t *p, uint32_t field, uint32_t wt) { return put_varint(p, (field << 3) | wt); }

static uint8_t *put_varint_field(uint8_t *p, uint32_t field, uint32_t v) {
    return put_varint(put_tag(p, field, WT_VARINT), v);
}

// Length-delimited field (string, bytes, submessage).
static uint8_t *put_len_field(uint8_t *p, uint32_t field, const void *data, size_t n) {
    p = put_varint(put_tag(p, field, WT_LEN), (uint32_t)n);
    if (n) memcpy(p, data, n);
    return p + n;
}

// Wraps body (already encoded at body[0..n)) into a delimited PB_Main with
// command_id, content = `field` (length-delimited submessage).
static size_t finish(uint8_t *out, uint32_t command_id, uint32_t field, const uint8_t *sub, size_t sub_len) {
    uint8_t body[RPC_MAX_ENCODED];
    uint8_t *p = body;
    if (command_id) p = put_varint_field(p, F_COMMAND_ID, command_id);
    p = put_len_field(p, field, sub, sub_len);
    size_t body_len = (size_t)(p - body);
    uint8_t *o = put_varint(out, (uint32_t)body_len);
    memcpy(o, body, body_len);
    return (size_t)(o - out) + body_len;
}

size_t rpc_encode_start_screen_stream(uint8_t *out, uint32_t id) { return finish(out, id, F_GUI_START_SCREEN_STREAM, NULL, 0); }
size_t rpc_encode_stop_screen_stream(uint8_t *out, uint32_t id) { return finish(out, id, F_GUI_STOP_SCREEN_STREAM, NULL, 0); }
size_t rpc_encode_audiovisual_alert(uint8_t *out, uint32_t id) { return finish(out, id, F_SYSTEM_PLAY_AV_ALERT, NULL, 0); }

size_t rpc_encode_get_datetime(uint8_t *out, uint32_t id) { return finish(out, id, F_SYSTEM_GET_DATETIME_REQUEST, NULL, 0); }

// SetDateTimeRequest { DateTime datetime = 1; } with DateTime { hour = 1,
// minute = 2, second = 3, day = 4, month = 5, year = 6, weekday = 7 }.
// The Flipper writes it to its RTC without any check: validate before.
size_t rpc_encode_set_datetime(uint8_t *out, uint32_t id, const rpc_datetime_t *dt) {
    uint8_t d[32], req[40], *p = d;
    const uint32_t v[7] = {dt->hour, dt->minute, dt->second, dt->day, dt->month, dt->year, dt->weekday};
    for (int i = 0; i < 7; i++)
        if (v[i]) p = put_varint_field(p, (uint32_t)i + 1, v[i]); // proto3: zero fields omitted
    uint8_t *q = put_len_field(req, 1, d, (size_t)(p - d));
    return finish(out, id, F_SYSTEM_SET_DATETIME_REQUEST, req, (size_t)(q - req));
}

size_t rpc_encode_property_get(uint8_t *out, uint32_t id, const char *key) {
    uint8_t sub[24], *p = sub;
    size_t n = strlen(key);
    if (n > sizeof sub - 2) n = sizeof sub - 2;
    p = put_len_field(p, 1, key, n);
    return finish(out, id, F_PROPERTY_GET_REQUEST, sub, (size_t)(p - sub));
}

size_t rpc_encode_ping(uint8_t *out, uint32_t id) {
    static const uint8_t sub[] = {0x0a, 0x02, 'h', 'i'}; // data = "hi"
    return finish(out, id, F_SYSTEM_PING_REQUEST, sub, sizeof sub);
}

size_t rpc_encode_input(uint8_t *out, uint32_t id, int key, int type) {
    uint8_t sub[8], *p = sub;
    p = put_varint_field(p, 1, (uint32_t)key);
    p = put_varint_field(p, 2, (uint32_t)type);
    return finish(out, id, F_GUI_SEND_INPUT_EVENT, sub, (size_t)(p - sub));
}

// ------------------------------------------------------------------ decoding

static bool get_varint(const uint8_t **pp, const uint8_t *end, uint64_t *v) {
    uint64_t r = 0;
    for (int shift = 0; shift < 64 && *pp < end; shift += 7) {
        uint8_t b = *(*pp)++;
        r |= (uint64_t)(b & 0x7f) << shift;
        if (!(b & 0x80)) {
            *v = r;
            return true;
        }
    }
    return false;
}

// Iterates the fields of a message. Returns false at the end or on error.
typedef struct {
    uint32_t field, wt;
    uint64_t value;         // varint / fixed
    const uint8_t *data;    // WT_LEN
    size_t len;
} pb_field_t;

static bool next_field(const uint8_t **pp, const uint8_t *end, pb_field_t *f) {
    uint64_t tag;
    if (*pp >= end || !get_varint(pp, end, &tag)) return false;
    f->field = (uint32_t)(tag >> 3);
    f->wt = (uint32_t)(tag & 7);
    switch (f->wt) {
    case WT_VARINT:
        return get_varint(pp, end, &f->value);
    case WT_64BIT:
        if (end - *pp < 8) return false;
        *pp += 8;
        return true;
    case WT_32BIT:
        if (end - *pp < 4) return false;
        *pp += 4;
        return true;
    case WT_LEN: {
        uint64_t l;
        if (!get_varint(pp, end, &l) || l > (uint64_t)(end - *pp)) return false;
        f->data = *pp;
        f->len = (size_t)l;
        *pp += l;
        return true;
    }
    default:
        return false;
    }
}

static const rpc_callbacks_t *cbs;

static void decode_main(const uint8_t *msg, size_t len) {
    const uint8_t *p = msg, *end = msg + len;
    uint32_t command_id = 0, status = 0, content = 0;
    const uint8_t *frame = NULL;
    size_t frame_len = 0;
    rpc_datetime_t dt = {0};
    bool have_dt = false;
    int orientation = RPC_OR_HORIZONTAL;
    pb_field_t f = {0};
    while (next_field(&p, end, &f)) {
        if (f.field == F_COMMAND_ID && f.wt == WT_VARINT) command_id = (uint32_t)f.value;
        else if (f.field == F_COMMAND_STATUS && f.wt == WT_VARINT) status = (uint32_t)f.value;
        else if (f.field >= 4 && f.wt == WT_LEN) {
            content = f.field;
            if (f.field == F_PROPERTY_GET_RESPONSE && cbs && cbs->on_property) {
                char key[40] = "", value[24] = "";
                const uint8_t *q = f.data, *qend = f.data + f.len;
                pb_field_t g = {0};
                while (next_field(&q, qend, &g)) {
                    if (g.wt != WT_LEN) continue;
                    char *dst = g.field == 1 ? key : g.field == 2 ? value : NULL;
                    size_t cap = g.field == 1 ? sizeof key : sizeof value;
                    if (!dst) continue;
                    size_t n = g.len < cap - 1 ? g.len : cap - 1;
                    memcpy(dst, g.data, n);
                    dst[n] = 0;
                }
                cbs->on_property(key, value);
            }
            if (f.field == F_SYSTEM_GET_DATETIME_RESPONSE) {
                // GetDateTimeResponse { DateTime datetime = 1; }
                const uint8_t *q = f.data, *qend = f.data + f.len;
                pb_field_t g = {0};
                while (next_field(&q, qend, &g)) {
                    if (g.field != 1 || g.wt != WT_LEN) continue;
                    const uint8_t *r = g.data, *rend = g.data + g.len;
                    pb_field_t h = {0};
                    uint32_t *slot[8] = {NULL, &dt.hour, &dt.minute, &dt.second, &dt.day, &dt.month, &dt.year, &dt.weekday};
                    while (next_field(&r, rend, &h))
                        if (h.wt == WT_VARINT && h.field >= 1 && h.field <= 7) *slot[h.field] = (uint32_t)h.value;
                    have_dt = true;
                }
            } else if (f.field == F_GUI_SCREEN_FRAME) {
                const uint8_t *q = f.data, *qend = f.data + f.len;
                pb_field_t g = {0};
                while (next_field(&q, qend, &g)) {
                    if (g.field == 1 && g.wt == WT_LEN) {
                        frame = g.data;
                        frame_len = g.len;
                    } else if (g.field == 2 && g.wt == WT_VARINT) {
                        orientation = (int)g.value;
                    }
                }
            }
        }
    }
    if (have_dt && cbs && cbs->on_datetime) cbs->on_datetime(&dt, command_id);
    if (frame && cbs && cbs->on_frame) cbs->on_frame(frame, frame_len, orientation);
    else if (cbs && cbs->on_response) cbs->on_response(command_id, status, content);
}

// Stream reassembly: varint length, then the message. Oversized messages
// (e.g. a storage response we did not ask for) are skipped without storing.
#define RX_CAP 1536
static uint8_t rx_buf[RX_CAP];
static size_t rx_len, rx_need, rx_skip;
static uint32_t len_acc;
static int len_shift;
static enum { RX_LEN, RX_BODY, RX_SKIP } rx_state;

void rpc_parser_init(const rpc_callbacks_t *cb) {
    cbs = cb;
    rpc_parser_reset();
}

void rpc_parser_reset(void) {
    rx_state = RX_LEN;
    rx_len = rx_need = rx_skip = 0;
    len_acc = 0;
    len_shift = 0;
}

void rpc_parser_feed(const uint8_t *data, size_t len) {
    while (len) {
        switch (rx_state) {
        case RX_LEN: {
            uint8_t b = *data++;
            len--;
            len_acc |= (uint32_t)(b & 0x7f) << len_shift;
            len_shift += 7;
            if (b & 0x80) {
                if (len_shift >= 35) rpc_parser_reset(); // garbage
                break;
            }
            rx_need = len_acc;
            len_acc = 0;
            len_shift = 0;
            rx_len = 0;
            if (rx_need == 0) {
                decode_main(rx_buf, 0);
            } else if (rx_need > RX_CAP) {
                rx_skip = rx_need;
                rx_state = RX_SKIP;
            } else {
                rx_state = RX_BODY;
            }
            break;
        }
        case RX_BODY: {
            size_t n = rx_need - rx_len;
            if (n > len) n = len;
            memcpy(rx_buf + rx_len, data, n);
            rx_len += n;
            data += n;
            len -= n;
            if (rx_len == rx_need) {
                decode_main(rx_buf, rx_len);
                rx_state = RX_LEN;
            }
            break;
        }
        case RX_SKIP: {
            size_t n = rx_skip < len ? rx_skip : len;
            rx_skip -= n;
            data += n;
            len -= n;
            if (rx_skip == 0) rx_state = RX_LEN;
            break;
        }
        }
    }
}
