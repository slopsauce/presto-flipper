// BLE HID gamepad (HID over GATT host), on the BTstack started by
// flipper_ble.c. Ported from presto-gnw (itself from presto-pico8).
//
// Scans for an advertiser with the HID service that looks like a gamepad
// (appearance gamepad/joystick, or a name such as "Q36 for Android"),
// connects, re-encrypts with the bond or pairs (Just Works: the pad has no
// display nor keys) and subscribes to the input reports through hids_host.
// Reports are decoded with the report map (btstack_hid_parser) into a
// button mask (PAD_BTN_*). Everything runs in BTstack's context.
//
// Living next to the Flipper link:
// - scanning and connecting go through ble_scan.c;
// - every HCI/SM event reaches both modules: this one only handles its own
//   connection (state CONNECTING for the connection complete, con_handle
//   for the rest);
// - the security settings are global and the Flipper's (keyboard only,
//   MITM): a pad without display nor keys still pairs in Just Works.
//
// The Q36 changes its address at every connection (resolvable private
// address): a bonded pad is found by scanning, and BTstack resolves it with
// its IRK at the connection (re-encryption instead of pairing). A pad that
// asks for a new pairing while pairing is not allowed is a stranger, or ours
// with a lost bond: refused, and its address ignored for a while.

#include "gamepad_ble.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>

#include "ble/gatt-service/hids_host.h"
#include "ble_scan.h"
#include "btstack.h"
#include "btstack_hid_parser.h"
#include "btstack_tlv.h"

#define CONNECT_TIMEOUT_MS 10000
#define RESCAN_DELAY_MS 200
#define BACKOFF_MS 3000 // after a failed pairing/discovery
#define TAG_PAD 0x5046504bu // 'PFPK': identity address of the bonded pad

static int state = PAD_OFF;
static bool pairing_allowed, bonded, media_mode, stack_up;
static struct {
    uint8_t type;
    bd_addr_t addr;
} bond; // identity address of the bonded pad (TLV)
static char pad_name[32];
static uint32_t pad_mask, pad_changes;

static hci_con_handle_t con_handle = HCI_CON_HANDLE_INVALID;
static bd_addr_t con_addr; // advertised address we connected to
static uint16_t hids_cid;
static uint8_t hid_descriptor_storage[512];

static btstack_packet_callback_registration_t hci_cb_reg, sm_cb_reg;
static btstack_timer_source_t timer;
static bool failed; // last session failed before PAD_READY: back off

// Pads that wanted a new pairing while it was not allowed (strangers).
static bd_addr_t ignored[4];
static int ignored_next;

// ------------------------------------------------------- scan candidates
// The name often comes in the scan response, separately from the HID UUID
// and the appearance: merge what we saw per address.

typedef struct {
    bd_addr_t addr;
    uint8_t addr_type;
    bool used, hid, gamepad_appearance;
    char name[32];
} candidate_t;

static candidate_t cand[8];
static int cand_next;

static candidate_t *cand_get(const bd_addr_t addr, uint8_t type) {
    for (int i = 0; i < 8; i++)
        if (cand[i].used && cand[i].addr_type == type && bd_addr_cmp(cand[i].addr, addr) == 0) return &cand[i];
    candidate_t *c = &cand[cand_next];
    cand_next = (cand_next + 1) & 7;
    memset(c, 0, sizeof(*c));
    c->used = true;
    c->addr_type = type;
    bd_addr_copy(c->addr, addr);
    return c;
}

static bool name_looks_like_pad(const char *n) {
    static const char *const words[] = {"q36", "pad", "controller", "joy", "game", "xbox", "8bitdo", "shanwan"};
    char low[32];
    size_t i;
    for (i = 0; n[i] && i < sizeof(low) - 1; i++) low[i] = (char)tolower((unsigned char)n[i]);
    low[i] = 0;
    for (size_t w = 0; w < sizeof(words) / sizeof(words[0]); w++)
        if (strstr(low, words[w])) return true;
    return false;
}

static void parse_adv(candidate_t *c, const uint8_t *data, uint8_t len) {
    ad_context_t ctx;
    for (ad_iterator_init(&ctx, len, data); ad_iterator_has_more(&ctx); ad_iterator_next(&ctx)) {
        uint8_t type = ad_iterator_get_data_type(&ctx);
        uint8_t n = ad_iterator_get_data_len(&ctx);
        const uint8_t *d = ad_iterator_get_data(&ctx);
        switch (type) {
        case BLUETOOTH_DATA_TYPE_INCOMPLETE_LIST_OF_16_BIT_SERVICE_CLASS_UUIDS:
        case BLUETOOTH_DATA_TYPE_COMPLETE_LIST_OF_16_BIT_SERVICE_CLASS_UUIDS:
            for (int i = 0; i + 1 < n; i += 2)
                if (little_endian_read_16(d, i) == ORG_BLUETOOTH_SERVICE_HUMAN_INTERFACE_DEVICE) c->hid = true;
            break;
        case BLUETOOTH_DATA_TYPE_APPEARANCE:
            if (n >= 2) {
                uint16_t a = little_endian_read_16(d, 0);
                if (a == 0x03C3 || a == 0x03C4) c->gamepad_appearance = true; // joystick, gamepad
            }
            break;
        case BLUETOOTH_DATA_TYPE_SHORTENED_LOCAL_NAME:
        case BLUETOOTH_DATA_TYPE_COMPLETE_LOCAL_NAME:
            if (n >= sizeof(c->name)) n = sizeof(c->name) - 1;
            memcpy(c->name, d, n);
            c->name[n] = 0;
            break;
        default:
            break;
        }
    }
}

static bool is_ignored(const bd_addr_t a) {
    for (int i = 0; i < 4; i++)
        if (bd_addr_cmp(ignored[i], a) == 0) return true;
    return false;
}

// ------------------------------------------------------------- reports

// HID buttons follow the Android numbering used by BLE pads: 1 bottom,
// 2 right, 4 left, 5 top, 7 L1, 8 R1, 9 L2, 10 R2, 11 Select, 12 Start.
// Named after the Nintendo labels of the ShanWan Q36 (mode D): right = A,
// bottom = B, top = X, left = Y.
static uint32_t button_bit(uint16_t usage) {
    switch (usage) {
    case 2: return PAD_BTN_A;
    case 1: return PAD_BTN_B;
    case 5: return PAD_BTN_X;
    case 4: return PAD_BTN_Y;
    case 7: case 9: return PAD_BTN_L;
    case 8: case 10: return PAD_BTN_R;
    case 11: return PAD_BTN_SELECT;
    case 12: return PAD_BTN_START;
    default: return 0;
    }
}

static uint32_t hat_bits(int32_t v) {
    static const uint8_t dirs[8] = {
        PAD_BTN_UP,                   // N
        PAD_BTN_UP | PAD_BTN_RIGHT,   // NE
        PAD_BTN_RIGHT,                // E
        PAD_BTN_DOWN | PAD_BTN_RIGHT, // SE
        PAD_BTN_DOWN,                 // S
        PAD_BTN_DOWN | PAD_BTN_LEFT,  // SW
        PAD_BTN_LEFT,                 // W
        PAD_BTN_UP | PAD_BTN_LEFT,    // NW
    };
    return (v >= 0 && v < 8) ? dirs[v] : 0;
}

static void handle_report(uint8_t service_index, const uint8_t *report, uint16_t len) {
    const uint8_t *desc = hids_host_descriptor_storage_get_descriptor_data(hids_cid, service_index);
    uint16_t desc_len = hids_host_descriptor_storage_get_descriptor_len(hids_cid, service_index);
    uint32_t mask = 0;
    bool pad_fields = false;

    if (desc && desc_len) {
        btstack_hid_parser_t parser;
        btstack_hid_parser_init(&parser, desc, desc_len, HID_REPORT_TYPE_INPUT, report, len);
        while (btstack_hid_parser_has_more(&parser)) {
            uint16_t page, usage;
            int32_t value;
            btstack_hid_parser_get_field(&parser, &page, &usage, &value);
            uint8_t size = parser.descriptor_usage_item.size;
            if (page == 0x01) {
                if (usage == 0x39) { // hat switch
                    pad_fields = true;
                    mask |= hat_bits(value - parser.descriptor_usage_item.global_logical_minimum);
                } else if ((usage == 0x30 || usage == 0x31) && size >= 2 && size <= 16) {
                    pad_fields = true;
                    int32_t lo = parser.descriptor_usage_item.global_logical_minimum;
                    int32_t span = lo < 0 ? (1 << (size - 1)) : (1 << size); // half range if signed
                    int32_t centre = lo < 0 ? 0 : span / 2;
                    int32_t dead = lo < 0 ? span / 2 : span / 4;
                    if (value < centre - dead) mask |= usage == 0x30 ? PAD_BTN_LEFT : PAD_BTN_UP;
                    if (value > centre + dead) mask |= usage == 0x30 ? PAD_BTN_RIGHT : PAD_BTN_DOWN;
                }
            } else if (page == 0x09) {
                pad_fields = true;
                if (value) mask |= button_bit(usage);
            }
        }
    } else if (len >= 8 && report[0] == 4) {
        // No report map: ShanWan Q36 report 4 (X, Y, .., hat at byte 4, buttons at 5-6).
        pad_fields = true;
        const uint8_t *r = report + 1;
        if (r[0] < 64) mask |= PAD_BTN_LEFT;
        if (r[0] > 192) mask |= PAD_BTN_RIGHT;
        if (r[1] < 64) mask |= PAD_BTN_UP;
        if (r[1] > 192) mask |= PAD_BTN_DOWN;
        mask |= hat_bits(r[4] & 0x0F);
        uint16_t b = (uint16_t)(r[5] | r[6] << 8);
        for (int i = 0; i < 16; i++)
            if (b & (1u << i)) mask |= button_bit((uint16_t)(i + 1));
    }

    bool media = !pad_fields; // consumer keys only: the Q36 is in media mode (Home toggles it)
    if (media != media_mode) {
        media_mode = media;
        pad_changes++;
        printf("pad: %s\n", media ? "media mode (press Home to get the buttons back)" : "gamepad mode");
    }
    pad_mask = media ? 0 : mask;
}

// --------------------------------------------------------- connection flow

static void set_state(int s) {
    if (s == state) return;
    state = s;
    pad_changes++;
    static const char *const names[] = {"off", "scanning", "connecting", "pairing", "discovering", "ready"};
    printf("pad: %s%s%s\n", names[s], pad_name[0] ? " " : "", pad_name);
}

// Looks for a pad when none is connected and either pairing is allowed or
// one is bonded; stops looking otherwise.
static void refresh_scan(void) {
    if (state != PAD_OFF && state != PAD_SCANNING) return;
    bool look = stack_up && (pairing_allowed || bonded);
    if (look && state == PAD_OFF) {
        memset(cand, 0, sizeof(cand));
        pad_mask = 0;
        media_mode = false;
    }
    set_state(look ? PAD_SCANNING : PAD_OFF);
    ble_scan_want(BLE_USER_PAD, look);
}

static void rescan_later(btstack_timer_source_t *ts) {
    (void)ts;
    refresh_scan();
}

static void back_to_scan(void) {
    set_state(PAD_OFF);
    btstack_run_loop_remove_timer(&timer);
    btstack_run_loop_set_timer_handler(&timer, rescan_later);
    btstack_run_loop_set_timer(&timer, failed ? BACKOFF_MS : RESCAN_DELAY_MS);
    failed = false;
    btstack_run_loop_add_timer(&timer);
}

static void connect_timeout(btstack_timer_source_t *ts) {
    (void)ts;
    printf("pad: connection timeout\n");
    gap_connect_cancel();
    ble_connect_end(BLE_USER_PAD);
    failed = true;
    back_to_scan();
}

static void try_connect(candidate_t *c) {
    if (!ble_connect_begin(BLE_USER_PAD)) return; // the Flipper is connecting: next advertisement
    ble_scan_want(BLE_USER_PAD, false);
    snprintf(pad_name, sizeof(pad_name), "%s", c->name[0] ? c->name : bd_addr_to_str(c->addr));
    bd_addr_copy(con_addr, c->addr);
    if (gap_connect(c->addr, (bd_addr_type_t)c->addr_type) != ERROR_CODE_SUCCESS) {
        ble_connect_end(BLE_USER_PAD);
        failed = true;
        back_to_scan();
        return;
    }
    set_state(PAD_CONNECTING);
    btstack_run_loop_remove_timer(&timer);
    btstack_run_loop_set_timer_handler(&timer, connect_timeout);
    btstack_run_loop_set_timer(&timer, CONNECT_TIMEOUT_MS);
    btstack_run_loop_add_timer(&timer);
}

static void hids_event(uint8_t packet_type, uint16_t channel, uint8_t *packet, uint16_t size) {
    (void)packet_type, (void)channel, (void)size;
    if (hci_event_packet_get_type(packet) != HCI_EVENT_GATTSERVICE_META) return;
    switch (hci_event_gattservice_meta_get_subevent_code(packet)) {
    case GATTSERVICE_SUBEVENT_HID_SERVICE_CONNECTED:
        if (gattservice_subevent_hid_service_connected_get_status(packet) != ERROR_CODE_SUCCESS) {
            printf("pad: HID service failed (0x%02x)\n", gattservice_subevent_hid_service_connected_get_status(packet));
            gap_disconnect(con_handle);
            break;
        }
        set_state(PAD_READY);
        break;
    case GATTSERVICE_SUBEVENT_HID_REPORT:
        handle_report(gattservice_subevent_hid_report_get_service_index(packet),
                      gattservice_subevent_hid_report_get_report(packet),
                      gattservice_subevent_hid_report_get_report_len(packet));
        break;
    case GATTSERVICE_SUBEVENT_HID_SERVICE_DISCONNECTED:
        pad_mask = 0;
        break;
    default:
        break;
    }
}

static void hci_event(uint8_t packet_type, uint16_t channel, uint8_t *packet, uint16_t size) {
    (void)channel, (void)size;
    if (packet_type != HCI_EVENT_PACKET) return;
    switch (hci_event_packet_get_type(packet)) {
    case BTSTACK_EVENT_STATE:
        stack_up = btstack_event_state_get_state(packet) == HCI_STATE_WORKING;
        refresh_scan();
        break;

    case GAP_EVENT_ADVERTISING_REPORT: { // also while the Flipper list is scanned
        if (state != PAD_SCANNING) break;
        bd_addr_t addr;
        gap_event_advertising_report_get_address(packet, addr);
        uint8_t type = gap_event_advertising_report_get_address_type(packet);
        candidate_t *c = cand_get(addr, type);
        parse_adv(c, gap_event_advertising_report_get_data(packet), gap_event_advertising_report_get_data_length(packet));
        if (!c->hid || !(c->gamepad_appearance || (c->name[0] && name_looks_like_pad(c->name)))) break;
        if (is_ignored(c->addr)) break;
        try_connect(c);
        break;
    }

    case HCI_EVENT_META_GAP:
        if (hci_event_gap_meta_get_subevent_code(packet) != GAP_SUBEVENT_LE_CONNECTION_COMPLETE) break;
        if (state != PAD_CONNECTING) break; // the Flipper's (ble_scan.c: one at a time)
        btstack_run_loop_remove_timer(&timer);
        ble_connect_end(BLE_USER_PAD);
        if (gap_subevent_le_connection_complete_get_status(packet) != ERROR_CODE_SUCCESS) {
            printf("pad: connection failed (0x%02x)\n", gap_subevent_le_connection_complete_get_status(packet));
            failed = true;
            back_to_scan();
            break;
        }
        con_handle = gap_subevent_le_connection_complete_get_connection_handle(packet);
        set_state(PAD_PAIRING);
        sm_request_pairing(con_handle); // re-encrypts if bonded
        break;

    case HCI_EVENT_DISCONNECTION_COMPLETE:
        if (con_handle == HCI_CON_HANDLE_INVALID ||
            hci_event_disconnection_complete_get_connection_handle(packet) != con_handle)
            break;
        printf("pad: disconnected (0x%02x)\n", hci_event_disconnection_complete_get_reason(packet));
        if (state != PAD_READY) failed = true;
        con_handle = HCI_CON_HANDLE_INVALID;
        hids_cid = 0;
        pad_mask = 0;
        back_to_scan();
        break;

    default:
        break;
    }
}

static void connect_hid(void) {
    set_state(PAD_DISCOVERING);
    uint8_t st = hids_host_connect(con_handle, hids_event, HID_PROTOCOL_MODE_REPORT, &hids_cid);
    if (st != ERROR_CODE_SUCCESS) {
        printf("pad: hids_host_connect failed (0x%02x)\n", st);
        gap_disconnect(con_handle);
    }
}

static void save_bond(void) {
    int idx = sm_le_device_index(con_handle);
    if (idx < 0) return;
    int type = BD_ADDR_TYPE_UNKNOWN;
    le_device_db_info(idx, &type, bond.addr, NULL);
    if (type == BD_ADDR_TYPE_UNKNOWN) return;
    bond.type = (uint8_t)type;
    bonded = true;
    const btstack_tlv_t *tlv;
    void *ctx;
    btstack_tlv_get_instance(&tlv, &ctx);
    if (tlv) tlv->store_tag(ctx, TAG_PAD, (const uint8_t *)&bond, sizeof bond);
}

// A stranger (or ours, with a lost bond) asking for a new pairing while it
// is not allowed: refuse, and leave it alone until pairing is allowed again.
static void ignore_this_pad(void) {
    bd_addr_copy(ignored[ignored_next], con_addr);
    ignored_next = (ignored_next + 1) & 3;
    printf("pad: new pairing refused (open the scan screen to pair a pad)\n");
}

static void refuse(hci_con_handle_t h) {
    sm_bonding_decline(h);
    ignore_this_pad();
}

static void sm_event(uint8_t packet_type, uint16_t channel, uint8_t *packet, uint16_t size) {
    (void)channel, (void)size;
    if (packet_type != HCI_EVENT_PACKET || con_handle == HCI_CON_HANDLE_INVALID) return;
    switch (hci_event_packet_get_type(packet)) {
    case SM_EVENT_JUST_WORKS_REQUEST:
        if (sm_event_just_works_request_get_handle(packet) != con_handle) break;
        if (pairing_allowed) sm_just_works_confirm(con_handle);
        else refuse(con_handle);
        break;
    case SM_EVENT_PASSKEY_INPUT_NUMBER: // a pad with a display: not supported
        if (sm_event_passkey_input_number_get_handle(packet) == con_handle) refuse(con_handle);
        break;
    case SM_EVENT_PAIRING_COMPLETE:
        if (sm_event_pairing_complete_get_handle(packet) != con_handle) break;
        if (sm_event_pairing_complete_get_status(packet) == ERROR_CODE_SUCCESS) {
            printf("pad: paired\n");
            save_bond();
            connect_hid();
        } else {
            printf("pad: pairing failed (status 0x%02x, reason %u)\n", sm_event_pairing_complete_get_status(packet),
                   sm_event_pairing_complete_get_reason(packet));
            gap_disconnect(con_handle);
        }
        break;
    case SM_EVENT_REENCRYPTION_COMPLETE:
        if (sm_event_reencryption_complete_get_handle(packet) != con_handle) break;
        if (sm_event_reencryption_complete_get_status(packet) == ERROR_CODE_SUCCESS) {
            printf("pad: encrypted with the bond\n");
            connect_hid();
        } else if (pairing_allowed) {
            // Bond lost on the pad side: drop ours and pair again.
            printf("pad: bond refused (0x%02x), pairing again\n", sm_event_reencryption_complete_get_status(packet));
            bd_addr_t a;
            sm_event_reencryption_complete_get_address(packet, a);
            gap_delete_bonding((bd_addr_type_t)sm_event_reencryption_complete_get_addr_type(packet), a);
            sm_request_pairing(con_handle);
        } else {
            ignore_this_pad();
            gap_disconnect(con_handle);
        }
        break;
    default:
        break;
    }
}

// ------------------------------------------------------------------ API

void gamepad_ble_init(void) {
    // BTstack (l2cap, sm, gatt_client) is set up by fble_init(). Cheap pads
    // such as the Q36 only do LE legacy pairing, some with keys shorter than
    // 16 bytes; the Flipper still gets Secure Connections and 16 bytes.
    sm_set_secure_connections_only_mode(false);
    sm_set_encryption_key_size_range(7, 16);
    hids_host_init(hid_descriptor_storage, sizeof(hid_descriptor_storage));

    const btstack_tlv_t *tlv;
    void *ctx;
    btstack_tlv_get_instance(&tlv, &ctx);
    if (tlv && tlv->get_tag(ctx, TAG_PAD, (uint8_t *)&bond, sizeof bond) == (int)sizeof bond) bonded = true;

    hci_cb_reg.callback = hci_event;
    hci_add_event_handler(&hci_cb_reg);
    sm_cb_reg.callback = sm_event;
    sm_add_event_handler(&sm_cb_reg);
}

void gamepad_ble_set_pairing(bool allowed) {
    if (allowed == pairing_allowed) return;
    pairing_allowed = allowed;
    if (allowed) memset(ignored, 0, sizeof ignored);
    refresh_scan();
}

int gamepad_ble_state(void) { return state; }
bool gamepad_ble_bonded(void) { return bonded; }
const char *gamepad_ble_name(void) { return pad_name; }
uint32_t gamepad_ble_buttons(void) { return state == PAD_READY ? pad_mask : 0; }
uint32_t gamepad_ble_changes(void) { return pad_changes; }
bool gamepad_ble_media_mode(void) { return state == PAD_READY && media_mode; }

void gamepad_ble_forget(void) {
    if (bonded) gap_delete_bonding((bd_addr_type_t)bond.type, bond.addr);
    bonded = false;
    const btstack_tlv_t *tlv;
    void *ctx;
    btstack_tlv_get_instance(&tlv, &ctx);
    if (tlv) tlv->delete_tag(ctx, TAG_PAD);
    pad_name[0] = 0;
    pad_changes++;
    if (con_handle != HCI_CON_HANDLE_INVALID) gap_disconnect(con_handle); // -> back_to_scan
    else refresh_scan();
}
