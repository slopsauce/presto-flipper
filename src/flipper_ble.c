#include "flipper_ble.h"

#include <stdio.h>
#include <string.h>

#include "ble_scan.h"
#include "util.h"
#include "pico/time.h"
#include "settings.h"

// ---------------------------------------------------------------------------
// Flipper "Serial" service (firmware targets/f7/ble_glue/services/
// serial_service_uuid.inc). The firmware lists the bytes little-endian;
// BTstack wants them in string order, so these are reversed.
//   TX   (Flipper -> us): READ | INDICATE, value up to 486 bytes
//   RX   (us -> Flipper): WRITE | WRITE_WITHOUT_RESPONSE
//   Flow control: READ | NOTIFY, uint32 big-endian = bytes we may send.
//          Re-notified with the full size only once our credit hits zero
//          and the Flipper has drained its 1024-byte RPC buffer.
//   RPC status: READ | NOTIFY, 1 = RPC session open.
// All of them need an authenticated (MITM) link: passkey pairing.
// ---------------------------------------------------------------------------
static const uint8_t UUID_SERVICE[16] = {0x8f, 0xe5, 0xb3, 0xd5, 0x2e, 0x7f, 0x4a, 0x98,
                                         0x2a, 0x48, 0x7a, 0xcc, 0x60, 0xfe, 0x00, 0x00};
#define CHAR_UUID(x) {0x19, 0xed, 0x82, 0xae, 0xed, 0x21, 0x4c, 0x9d, 0x41, 0x45, 0x22, 0x8e, (x), 0xfe, 0x00, 0x00}
static const uint8_t UUID_TX[16] = CHAR_UUID(0x61);
static const uint8_t UUID_RX[16] = CHAR_UUID(0x62);
static const uint8_t UUID_FLOW[16] = CHAR_UUID(0x63);
static const uint8_t UUID_STATUS[16] = CHAR_UUID(0x64);

// Advertised 16-bit service UUID: 0x3080 | body colour.
#define FLIPPER_ADV_UUID 0x3080
#define FLIPPER_ADV_MASK 0xfff0

#define CONNECT_TIMEOUT_MS 8000
#define DISCOVERY_TIMEOUT_MS 10000
#define DEVICE_EXPIRY_MS 15000

static const fble_callbacks_t *cb;
static fble_state_t state = FBLE_OFF;

static fble_device_t devices[FBLE_MAX_DEVICES];
static int device_count;
static bool auto_reconnect = true;
static uint32_t no_auto_until_ms; // back-off after a failed attempt

static hci_con_handle_t con = HCI_CON_HANDLE_INVALID;
static int connecting_index = -1;
static char connected_name[24];
static uint32_t state_since_ms;

static gatt_client_service_t service;
static gatt_client_characteristic_t ch_tx, ch_rx, ch_flow, ch_status;
static bool found_service, found_tx, found_rx, found_flow, found_status;
static gatt_client_notification_t listen_tx, listen_flow, listen_status;
static bool listening;
static enum { D_IDLE, D_SERVICE, D_CHARS, D_CCC_TX, D_CCC_FLOW, D_CCC_STATUS, D_READ_FLOW, D_READ_STATUS, D_DONE } dstep;

static uint32_t credit;      // bytes the Flipper accepts before the next flow notification
static uint32_t stall_since_ms, flow_stalls, tx_dropped;
#define FLIPPER_RPC_BUFFER 1024  // RPC_BUFFER_SIZE in the firmware
#define FLOW_STALL_MS 1500
static bool rpc_active;
static uint16_t mtu = ATT_DEFAULT_MTU;

#define TXQ_SIZE 512
static uint8_t txq[TXQ_SIZE];
static size_t txq_head, txq_len;
static bool tx_waiting_can_send;

static btstack_packet_callback_registration_t hci_cb_reg, sm_cb_reg;

static void gatt_handler(uint8_t packet_type, uint16_t channel, uint8_t *packet, uint16_t size);
static void tx_pump(void);
static void reset_link(void);

static uint32_t now_ms(void) { return to_ms_since_boot(get_absolute_time()); }

static void set_state(fble_state_t s, const char *detail) {
    state = s;
    state_since_ms = now_ms();
    if (cb && cb->on_state) cb->on_state(s, detail);
}

// ---------------------------------------------------------------- bonding db

static bool is_bonded(const bd_addr_t addr) {
    for (int i = 0; i < le_device_db_max_count(); i++) {
        int type = BD_ADDR_TYPE_UNKNOWN;
        bd_addr_t a;
        le_device_db_info(i, &type, a, NULL);
        if (type != BD_ADDR_TYPE_UNKNOWN && bd_addr_cmp(a, addr) == 0) return true;
    }
    return false;
}

bool fble_has_bond(void) {
    for (int i = 0; i < le_device_db_max_count(); i++) {
        int type = BD_ADDR_TYPE_UNKNOWN;
        bd_addr_t a;
        le_device_db_info(i, &type, a, NULL);
        if (type != BD_ADDR_TYPE_UNKNOWN) return true;
    }
    return false;
}

void fble_forget_all(void) {
    for (int i = 0; i < le_device_db_max_count(); i++) {
        int type = BD_ADDR_TYPE_UNKNOWN;
        bd_addr_t a;
        le_device_db_info(i, &type, a, NULL);
        if (type != BD_ADDR_TYPE_UNKNOWN) gap_delete_bonding((bd_addr_type_t)type, a);
    }
    for (int i = 0; i < device_count; i++) devices[i].bonded = false;
    if (cb && cb->on_devices) cb->on_devices();
}

// ------------------------------------------------------------------- scanning

static void start_scan(void) {
    ble_scan_want(BLE_USER_FLIPPER, true);
    set_state(FBLE_SCANNING, NULL);
}

// Stops creating the connection (timeout, cancel) and scans again.
static void connect_abort(void) {
    gap_connect_cancel();
    ble_connect_end(BLE_USER_FLIPPER);
    reset_link();
    start_scan();
}

static void handle_adv(uint8_t *packet) {
    bd_addr_t addr;
    gap_event_advertising_report_get_address(packet, addr);
    uint8_t len = gap_event_advertising_report_get_data_length(packet);
    const uint8_t *data = gap_event_advertising_report_get_data(packet);

    int flipper_color = -1;
    char name[24] = {0};
    ad_context_t ctx;
    for (ad_iterator_init(&ctx, len, data); ad_iterator_has_more(&ctx); ad_iterator_next(&ctx)) {
        uint8_t type = ad_iterator_get_data_type(&ctx);
        uint8_t dlen = ad_iterator_get_data_len(&ctx);
        const uint8_t *d = ad_iterator_get_data(&ctx);
        if (type == BLUETOOTH_DATA_TYPE_INCOMPLETE_LIST_OF_16_BIT_SERVICE_CLASS_UUIDS ||
            type == BLUETOOTH_DATA_TYPE_COMPLETE_LIST_OF_16_BIT_SERVICE_CLASS_UUIDS) {
            for (int i = 0; i + 1 < dlen; i += 2) {
                uint16_t u = little_endian_read_16(d, i);
                if ((u & FLIPPER_ADV_MASK) == FLIPPER_ADV_UUID) flipper_color = u & 0x0f;
            }
        } else if (type == BLUETOOTH_DATA_TYPE_COMPLETE_LOCAL_NAME ||
                   type == BLUETOOTH_DATA_TYPE_SHORTENED_LOCAL_NAME) {
            size_t n = dlen < sizeof name - 1 ? dlen : sizeof name - 1;
            memcpy(name, d, n);
            name[n] = 0;
        }
    }

    // Scan responses carry the name without the UUID: update known entries.
    int idx = -1;
    for (int i = 0; i < device_count; i++) {
        if (bd_addr_cmp(devices[i].addr, addr) == 0) idx = i;
    }
    if (idx < 0 && flipper_color < 0) return;
    if (idx < 0) {
        if (device_count == FBLE_MAX_DEVICES) return;
        idx = device_count++;
        memset(&devices[idx], 0, sizeof devices[idx]);
        bd_addr_copy(devices[idx].addr, addr);
        snprintf(devices[idx].name, sizeof devices[idx].name, "%s", bd_addr_to_str(addr));
    }
    fble_device_t *dev = &devices[idx];
    dev->addr_type = (bd_addr_type_t)gap_event_advertising_report_get_address_type(packet);
    dev->rssi = (int8_t)gap_event_advertising_report_get_rssi(packet);
    dev->last_seen_ms = now_ms();
    dev->bonded = is_bonded(addr);
    if (flipper_color >= 0) dev->color = (uint8_t)flipper_color;
    if (name[0]) snprintf(dev->name, sizeof dev->name, "%s", name);
    if (cb && cb->on_devices) cb->on_devices();

    if (state == FBLE_SCANNING && auto_reconnect && dev->bonded && (int32_t)(now_ms() - no_auto_until_ms) >= 0)
        fble_connect(idx);
}

const fble_device_t *fble_devices(int *count) {
    *count = device_count;
    return devices;
}

// ----------------------------------------------------------------- connection

void fble_connect(int index) {
    if (index < 0 || index >= device_count) return;
    if (state != FBLE_SCANNING) return;
    if (!ble_connect_begin(BLE_USER_FLIPPER)) return; // the gamepad is connecting: retried on the next advertisement
    ble_scan_want(BLE_USER_FLIPPER, false);
    connecting_index = index;
    snprintf(connected_name, sizeof connected_name, "%s", devices[index].name);
    // 7.5..15 ms interval: within what the Flipper accepts (7.5..45 ms) and
    // fast enough for ~3 indications per screen frame.
    gap_set_connection_parameters(0x0060, 0x0030, 6, 12, 0, 400, 0, 0);
    uint8_t st = gap_connect(devices[index].addr, devices[index].addr_type);
    if (st != ERROR_CODE_SUCCESS) {
        ble_connect_end(BLE_USER_FLIPPER);
        start_scan();
        return;
    }
    auto_reconnect = true;
    set_state(FBLE_CONNECTING, connected_name);
}

static void reset_link(void) {
    if (listening) {
        gatt_client_stop_listening_for_characteristic_value_updates(&listen_tx);
        gatt_client_stop_listening_for_characteristic_value_updates(&listen_flow);
        gatt_client_stop_listening_for_characteristic_value_updates(&listen_status);
        listening = false;
    }
    con = HCI_CON_HANDLE_INVALID;
    dstep = D_IDLE;
    credit = 0;
    rpc_active = false;
    mtu = ATT_DEFAULT_MTU;
    txq_head = txq_len = 0;
    tx_waiting_can_send = false;
}

void fble_disconnect(bool reconnect) {
    auto_reconnect = reconnect;
    if (con != HCI_CON_HANDLE_INVALID) {
        gap_disconnect(con); // -> HCI_EVENT_DISCONNECTION_COMPLETE -> scan
    } else if (state == FBLE_CONNECTING) {
        connect_abort();
    }
}

void fble_passkey(uint32_t passkey) {
    if (state != FBLE_PASSKEY || con == HCI_CON_HANDLE_INVALID) return;
    sm_passkey_input(con, passkey);
    set_state(FBLE_SECURING, "vérification");
}

const char *fble_connected_name(void) { return connected_name; }
fble_state_t fble_state(void) { return state; }
uint16_t fble_mtu(void) { return mtu; }

// ------------------------------------------------------------ GATT discovery

static void start_discovery(void) {
    found_service = found_tx = found_rx = found_flow = found_status = false;
    dstep = D_SERVICE;
    set_state(FBLE_DISCOVERING, NULL);
    gatt_client_discover_primary_services_by_uuid128(gatt_handler, con, UUID_SERVICE);
}

static void discovery_failed(const char *why) {
    static char msg[48];
    printf("discovery failed: %s\n", why);
    snprintf(msg, sizeof msg, "!%s", why); // '!' = error, shown on the scan screen
    set_state(FBLE_DISCOVERING, msg);
    gap_disconnect(con);
}

static void rpc_ready_check(void) {
    if (dstep == D_DONE && rpc_active && state != FBLE_READY) {
        set_state(FBLE_READY, connected_name);
        tx_pump();
    } else if (dstep == D_DONE && !rpc_active && state != FBLE_WAIT_RPC) {
        set_state(FBLE_WAIT_RPC, NULL);
    }
}

static void discovery_next(uint8_t att_status) {
    if (att_status != ATT_ERROR_SUCCESS) {
        static char why[40];
        snprintf(why, sizeof why, "erreur GATT 0x%02x (étape %d)", att_status, (int)dstep);
        discovery_failed(why);
        return;
    }
    switch (dstep) {
    case D_SERVICE:
        if (!found_service) {
            discovery_failed("service série absent");
            return;
        }
        dstep = D_CHARS;
        gatt_client_discover_characteristics_for_service(gatt_handler, con, &service);
        break;
    case D_CHARS:
        if (!found_tx || !found_rx || !found_flow || !found_status) {
            discovery_failed("caractéristiques manquantes");
            return;
        }
        gatt_client_listen_for_characteristic_value_updates(&listen_tx, gatt_handler, con, &ch_tx);
        gatt_client_listen_for_characteristic_value_updates(&listen_flow, gatt_handler, con, &ch_flow);
        gatt_client_listen_for_characteristic_value_updates(&listen_status, gatt_handler, con, &ch_status);
        listening = true;
        dstep = D_CCC_TX;
        gatt_client_write_client_characteristic_configuration(gatt_handler, con, &ch_tx,
            GATT_CLIENT_CHARACTERISTICS_CONFIGURATION_INDICATION);
        break;
    case D_CCC_TX:
        dstep = D_CCC_FLOW;
        gatt_client_write_client_characteristic_configuration(gatt_handler, con, &ch_flow,
            GATT_CLIENT_CHARACTERISTICS_CONFIGURATION_NOTIFICATION);
        break;
    case D_CCC_FLOW:
        dstep = D_CCC_STATUS;
        gatt_client_write_client_characteristic_configuration(gatt_handler, con, &ch_status,
            GATT_CLIENT_CHARACTERISTICS_CONFIGURATION_NOTIFICATION);
        break;
    case D_CCC_STATUS:
        dstep = D_READ_FLOW;
        gatt_client_read_value_of_characteristic(gatt_handler, con, &ch_flow);
        break;
    case D_READ_FLOW:
        dstep = D_READ_STATUS;
        gatt_client_read_value_of_characteristic(gatt_handler, con, &ch_status);
        break;
    case D_READ_STATUS:
        dstep = D_DONE;
        gatt_client_get_mtu(con, &mtu);
        printf("serial service ready, mtu %u, credit %lu, rpc %d\n", mtu, (unsigned long)credit, rpc_active);
        rpc_ready_check();
        break;
    default:
        break;
    }
}

static void on_value(uint16_t value_handle, const uint8_t *v, uint16_t len) {
    if (value_handle == ch_tx.value_handle) {
        if (cb && cb->on_rx) cb->on_rx(v, len);
    } else if (value_handle == ch_flow.value_handle) {
        if (len >= 4) credit = big_endian_read_32(v, 0);
        if (settings.diag) printf("flow: credit %lu\n", (unsigned long)credit);
        tx_pump();
    } else if (value_handle == ch_status.value_handle) {
        // Written little-endian by the firmware; any non-zero byte = active.
        bool active = false;
        for (int i = 0; i < len; i++) active |= v[i] != 0;
        rpc_active = active;
        rpc_ready_check();
    }
}

static void gatt_handler(uint8_t packet_type, uint16_t channel, uint8_t *packet, uint16_t size) {
    if (packet_type != HCI_EVENT_PACKET) return;
    switch (hci_event_packet_get_type(packet)) {
    case GATT_EVENT_SERVICE_QUERY_RESULT:
        gatt_event_service_query_result_get_service(packet, &service);
        found_service = true;
        break;
    case GATT_EVENT_CHARACTERISTIC_QUERY_RESULT: {
        gatt_client_characteristic_t c;
        gatt_event_characteristic_query_result_get_characteristic(packet, &c);
        if (memcmp(c.uuid128, UUID_TX, 16) == 0) { ch_tx = c; found_tx = true; }
        else if (memcmp(c.uuid128, UUID_RX, 16) == 0) { ch_rx = c; found_rx = true; }
        else if (memcmp(c.uuid128, UUID_FLOW, 16) == 0) { ch_flow = c; found_flow = true; }
        else if (memcmp(c.uuid128, UUID_STATUS, 16) == 0) { ch_status = c; found_status = true; }
        break;
    }
    case GATT_EVENT_CHARACTERISTIC_VALUE_QUERY_RESULT:
        on_value(gatt_event_characteristic_value_query_result_get_value_handle(packet),
                 gatt_event_characteristic_value_query_result_get_value(packet),
                 gatt_event_characteristic_value_query_result_get_value_length(packet));
        break;
    case GATT_EVENT_QUERY_COMPLETE:
        if (dstep != D_IDLE && dstep != D_DONE) discovery_next(gatt_event_query_complete_get_att_status(packet));
        break;
    case GATT_EVENT_NOTIFICATION:
        on_value(gatt_event_notification_get_value_handle(packet), gatt_event_notification_get_value(packet),
                 gatt_event_notification_get_value_length(packet));
        break;
    case GATT_EVENT_INDICATION: // BTstack sends the confirmation itself
        on_value(gatt_event_indication_get_value_handle(packet), gatt_event_indication_get_value(packet),
                 gatt_event_indication_get_value_length(packet));
        break;
    case GATT_EVENT_CAN_WRITE_WITHOUT_RESPONSE:
        tx_waiting_can_send = false;
        tx_pump();
        break;
    default:
        break;
    }
}

// ------------------------------------------------------------------------ TX

bool fble_send(const uint8_t *data, size_t len) {
    if (state != FBLE_READY || len > TXQ_SIZE - txq_len) {
        tx_dropped++;
        return false;
    }
    for (size_t i = 0; i < len; i++) txq[(txq_head + txq_len + i) % TXQ_SIZE] = data[i];
    txq_len += len;
    tx_pump();
    return true;
}

// The RX characteristic is a byte stream for the RPC: a message may be split
// across writes. We must spend the credit down to exactly 0 to get the next
// flow-control notification, so partial writes are required.
static void tx_pump(void) {
    while (state == FBLE_READY && txq_len && credit && !tx_waiting_can_send) {
        uint8_t chunk[TXQ_SIZE];
        size_t n = txq_len;
        if (n > credit) n = credit;
        if (n > (size_t)(mtu - 3)) n = mtu - 3;
        for (size_t i = 0; i < n; i++) chunk[i] = txq[(txq_head + i) % TXQ_SIZE];
        uint8_t st = gatt_client_write_value_of_characteristic_without_response(con, ch_rx.value_handle, (uint16_t)n, chunk);
        if (st != ERROR_CODE_SUCCESS) {
            tx_waiting_can_send = true;
            gatt_client_request_can_write_without_response_event(gatt_handler, con);
            return;
        }
        txq_head = (txq_head + n) % TXQ_SIZE;
        txq_len -= n;
        credit -= (uint32_t)n;
    }
}

// --------------------------------------------------------- HCI / SM handlers

static void hci_handler(uint8_t packet_type, uint16_t channel, uint8_t *packet, uint16_t size) {
    if (packet_type != HCI_EVENT_PACKET) return;
    switch (hci_event_packet_get_type(packet)) {
    case BTSTACK_EVENT_STATE:
        if (btstack_event_state_get_state(packet) == HCI_STATE_WORKING) start_scan();
        break;
    case GAP_EVENT_ADVERTISING_REPORT:
        handle_adv(packet);
        break;
    case HCI_EVENT_META_GAP:
        if (hci_event_gap_meta_get_subevent_code(packet) != GAP_SUBEVENT_LE_CONNECTION_COMPLETE) break;
        if (state != FBLE_CONNECTING) break; // the gamepad's (ble_scan.c: one at a time)
        ble_connect_end(BLE_USER_FLIPPER);
        if (gap_subevent_le_connection_complete_get_status(packet) != ERROR_CODE_SUCCESS) {
            no_auto_until_ms = now_ms() + 5000;
            reset_link();
            start_scan();
            break;
        }
        con = gap_subevent_le_connection_complete_get_connection_handle(packet);
        set_state(FBLE_SECURING, "chiffrement");
        // Pairs, or re-encrypts with the stored keys if already bonded.
        sm_request_pairing(con);
        break;
    case HCI_EVENT_DISCONNECTION_COMPLETE:
        if (con == HCI_CON_HANDLE_INVALID || hci_event_disconnection_complete_get_connection_handle(packet) != con) break;
        if (state != FBLE_READY) no_auto_until_ms = now_ms() + 5000;
        reset_link();
        start_scan();
        break;
    case GATT_EVENT_MTU:
        if (gatt_event_mtu_get_handle(packet) == con) mtu = gatt_event_mtu_get_MTU(packet);
        break;
    default:
        break;
    }
}

// SM events of every connection come here: only the Flipper's are handled
// (gamepad_ble.c takes the pad's).
static void sm_handler(uint8_t packet_type, uint16_t channel, uint8_t *packet, uint16_t size) {
    if (packet_type != HCI_EVENT_PACKET || con == HCI_CON_HANDLE_INVALID) return;
    switch (hci_event_packet_get_type(packet)) {
    case SM_EVENT_JUST_WORKS_REQUEST: // the Flipper asks for MITM: should not happen
        if (sm_event_just_works_request_get_handle(packet) == con) sm_bonding_decline(con);
        break;
    case SM_EVENT_PASSKEY_INPUT_NUMBER:
        if (sm_event_passkey_input_number_get_handle(packet) == con) set_state(FBLE_PASSKEY, NULL);
        break;
    case SM_EVENT_PAIRING_COMPLETE:
        if (sm_event_pairing_complete_get_handle(packet) != con) break;
        if (sm_event_pairing_complete_get_status(packet) == ERROR_CODE_SUCCESS) {
            start_discovery();
        } else {
            static char why[40];
            snprintf(why, sizeof why, "!appairage refusé (0x%02x/%u)", sm_event_pairing_complete_get_status(packet),
                     sm_event_pairing_complete_get_reason(packet));
            set_state(FBLE_SECURING, why);
            if (con != HCI_CON_HANDLE_INVALID) gap_disconnect(con);
        }
        break;
    case SM_EVENT_REENCRYPTION_COMPLETE: {
        if (sm_event_reencryption_complete_get_handle(packet) != con) break;
        uint8_t st = sm_event_reencryption_complete_get_status(packet);
        if (st == ERROR_CODE_SUCCESS) {
            start_discovery();
        } else if (st == ERROR_CODE_PIN_OR_KEY_MISSING) {
            // The Flipper forgot us (Settings > Bluetooth > Forget): pair again.
            bd_addr_t addr;
            sm_event_reencryption_complete_get_address(packet, addr);
            gap_delete_bonding((bd_addr_type_t)sm_event_reencryption_complete_get_addr_type(packet), addr);
            sm_request_pairing(con);
        }
        break;
    }
    default:
        break;
    }
}

void fble_init(const fble_callbacks_t *callbacks) {
    cb = callbacks;
    l2cap_init();
    sm_init();
    gatt_client_init();

    // The Flipper (serial profile) is DISPLAY_ONLY with MITM required: we type
    // the code it shows. LE Secure Connections when possible, bonding on.
    sm_set_io_capabilities(IO_CAPABILITY_KEYBOARD_ONLY);
    sm_set_authentication_requirements(SM_AUTHREQ_SECURE_CONNECTION | SM_AUTHREQ_MITM_PROTECTION | SM_AUTHREQ_BONDING);

    hci_cb_reg.callback = hci_handler;
    hci_add_event_handler(&hci_cb_reg);
    sm_cb_reg.callback = sm_handler;
    sm_add_event_handler(&sm_cb_reg);

    hci_power_control(HCI_POWER_ON);
}

void fble_stats(uint32_t *credit_out, uint32_t *queued, uint32_t *stalls, uint32_t *dropped) {
    *credit_out = credit;
    *queued = (uint32_t)txq_len;
    *stalls = flow_stalls;
    *dropped = tx_dropped;
}

void fble_tick(uint32_t now) {
    // Safety net: the Flipper re-announces its buffer only when our credit is
    // exactly 0 and its RPC stream has drained. If that notification never
    // comes while we have data waiting, assume the (idle) buffer is empty.
    if (state == FBLE_READY && credit == 0 && txq_len) {
        if (!stall_since_ms) stall_since_ms = now ? now : 1;
        else if (ms_since(now, stall_since_ms) > FLOW_STALL_MS) {
            flow_stalls++;
            printf("flow control stalled %lu ms, assuming %u bytes free\n", (unsigned long)ms_since(now, stall_since_ms),
                   FLIPPER_RPC_BUFFER);
            credit = FLIPPER_RPC_BUFFER;
            stall_since_ms = 0;
            tx_pump();
        }
    } else {
        stall_since_ms = 0;
    }

    // Expire devices that stopped advertising (not the one we talk to).
    bool changed = false;
    for (int i = 0; i < device_count;) {
        bool busy = state != FBLE_SCANNING && i == connecting_index;
        if (!busy && ms_since(now, devices[i].last_seen_ms) > DEVICE_EXPIRY_MS) {
            devices[i] = devices[--device_count];
            if (connecting_index == device_count) connecting_index = i;
            changed = true;
        } else {
            i++;
        }
    }
    if (changed && cb && cb->on_devices) cb->on_devices();

    uint32_t age = ms_since(now, state_since_ms);
    if (state == FBLE_CONNECTING && age > CONNECT_TIMEOUT_MS) {
        no_auto_until_ms = now + 5000;
        connect_abort();
    } else if ((state == FBLE_DISCOVERING || state == FBLE_WAIT_RPC) && age > DISCOVERY_TIMEOUT_MS &&
               con != HCI_CON_HANDLE_INVALID) {
        gap_disconnect(con);
    }
}
