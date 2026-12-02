// Screens: scan list, connection progress, passkey entry, remote (mirror +
// buttons), and two overlays: the gallery and the time screen. Everything here runs in the BTstack run loop context (a 10 ms
// timer), so calling BTstack from here is safe.

#include "util.h"
#include "ui.h"

#include <stdio.h>
#include <string.h>

#include "btstack.h"
#include "buzzer.h"
#include "sounds.h"
#include "clock.h"
#include "display.h"
#include "flipper_ble.h"
#include "flipper_frame.h"
#include "gamepad_ble.h"
#include "gfx.h"
#include "rpc.h"
#include "gifrec.h"
#include "screenshot.h"
#include "settings.h"
#include "touch.h"
#include "gallery.h"
#include "leds.h"
#include "usb_disk.h"
#include "ui_common.h"
#include "timescreen.h"
#include "wifi_ntp.h"

// ------------------------------------------------------------------ palette
static const uint32_t PALETTE[] = {
    [C_BG] = 0x0d1014, [C_FG] = 0xeceff1, [C_DIM] = 0x7d8790, [C_PANEL] = 0x1b2128,
    [C_BTN] = 0x262d36, [C_BTN_HI] = 0xff8200, [C_ACCENT] = 0xff8200, [C_LCD_OFF] = FLIPPER_LCD_OFF_RGB,
    [C_LCD_ON] = FLIPPER_LCD_ON_RGB, [C_RED] = 0xe5484d, [C_GREEN] = 0x46a758, [C_BEZEL] = 0x3a434e,
};

// ------------------------------------------------------------------ buttons
typedef enum {
    B_NONE = -1,
    // Flipper keys: values = PB_Gui.InputKey
    B_UP = RPC_KEY_UP, B_DOWN = RPC_KEY_DOWN, B_RIGHT = RPC_KEY_RIGHT, B_LEFT = RPC_KEY_LEFT,
    B_OK = RPC_KEY_OK, B_BACK = RPC_KEY_BACK,
    B_BRI_DN = 10, B_BRI_UP, B_ALERT, B_CLICK, B_DISC,
    B_FORGET = 20, B_CANCEL, B_SHOT, B_GALLERY, B_STATUS, B_TIME,
    B_DIGIT0 = 30, // .. B_DIGIT0 + 9
    B_DEL = 40, B_ENTER,
    B_DEV0 = 50, // .. B_DEV0 + FBLE_MAX_DEVICES - 1
} btn_id_t;

static const button_t remote_buttons[] = {
    {88, 242, 72, 72, B_UP, NULL},     {12, 318, 72, 72, B_LEFT, NULL},
    {88, 318, 72, 72, B_OK, NULL},     {164, 318, 72, 72, B_RIGHT, NULL},
    {88, 394, 72, 72, B_DOWN, NULL},   {256, 318, 214, 72, B_BACK, "RETOUR"},
    {256, 242, 66, 60, B_BRI_DN, "-"}, {330, 242, 66, 60, B_BRI_UP, "+"},
    {404, 242, 66, 60, B_ALERT, "BIP"}, {256, 398, 66, 68, B_CLICK, "Clic"},
    {330, 398, 66, 68, B_GALLERY, "Galerie"}, {404, 398, 66, 68, B_DISC, "Déco."},
};
#define N_REMOTE (int)(sizeof remote_buttons / sizeof remote_buttons[0])

static const button_t keypad_buttons[] = {
    {60, 160, 120, 70, B_DIGIT0 + 1, "1"}, {184, 160, 120, 70, B_DIGIT0 + 2, "2"}, {308, 160, 120, 70, B_DIGIT0 + 3, "3"},
    {60, 236, 120, 70, B_DIGIT0 + 4, "4"}, {184, 236, 120, 70, B_DIGIT0 + 5, "5"}, {308, 236, 120, 70, B_DIGIT0 + 6, "6"},
    {60, 312, 120, 70, B_DIGIT0 + 7, "7"}, {184, 312, 120, 70, B_DIGIT0 + 8, "8"}, {308, 312, 120, 70, B_DIGIT0 + 9, "9"},
    {60, 388, 120, 70, B_DEL, "<-"},       {184, 388, 120, 70, B_DIGIT0 + 0, "0"}, {308, 388, 120, 70, B_ENTER, "OK"},
    {372, 8, 100, 44, B_CANCEL, "Annuler"},
};
#define N_KEYPAD (int)(sizeof keypad_buttons / sizeof keypad_buttons[0])

static const button_t busy_buttons[] = {{140, 380, 200, 64, B_CANCEL, "Annuler"}};
static const button_t forget_button = {16, 410, 196, 56, B_FORGET, "Oublier l'appairage"};
static const button_t scan_time_button = {222, 410, 116, 56, B_TIME, "Heure"};
static const button_t scan_gallery_button = {348, 410, 116, 56, B_GALLERY, "Galerie"};

#define LIST_Y 96
#define ROW_H 62
#define LIST_ROWS 4 // rows 96..344; error line at 360, button at 410

// ------------------------------------------------------------------- state
typedef enum { SCR_SCAN, SCR_BUSY, SCR_PASSKEY, SCR_REMOTE, SCR_GALLERY, SCR_TIME } screen_t;

// Full-screen pages opened from the others, that keep the BLE link running.
#define IS_OVERLAY(s) ((s) == SCR_GALLERY || (s) == SCR_TIME)

static screen_t screen = SCR_SCAN;
static bool dirty_full = true, dirty_list, dirty_status;
static char busy_text[48], busy_detail[48], last_error[48];

static char digits[7];
static int ndigits;

static int16_t pressed = B_NONE;
static uint32_t press_t0;
static int press_x;

// A Flipper key held down, by a finger or on the gamepad: Press, then Long
// after 300 ms and Repeat every 150 ms (the Flipper's own timing), Short if
// released before Long, Release.
typedef struct {
    int key;
    bool down, long_sent;
    uint32_t t0, next;
} held_key_t;
static held_key_t touch_key;
// Gamepad: d-pad, A = OK, B = Back (Nintendo labels of the Q36).
static const struct {
    uint32_t bit;
    int key;
} pad_map[] = {
    {PAD_BTN_UP, RPC_KEY_UP},       {PAD_BTN_DOWN, RPC_KEY_DOWN}, {PAD_BTN_LEFT, RPC_KEY_LEFT},
    {PAD_BTN_RIGHT, RPC_KEY_RIGHT}, {PAD_BTN_A, RPC_KEY_OK},      {PAD_BTN_B, RPC_KEY_BACK},
};
#define N_PAD_KEYS (int)(sizeof pad_map / sizeof pad_map[0])
static held_key_t pad_keys[N_PAD_KEYS];
static uint32_t pad_prev, pad_seen_changes;
static bool touch_was_down;

static uint8_t frame[RPC_FRAME_BYTES];
static int frame_orientation, drawn_orientation = -1;
static volatile bool frame_pending;
static bool stream_started;
static uint32_t command_id = 1, stream_cmd_id;
static uint32_t clock_cmd_id; // the GetDateTime sent at connection: sets our clock

static char status_msg[64];
static bool status_msg_error;
static uint32_t status_msg_until, flash_until;
static bool shot_long; // long press on the image = start recording
// Frames overwritten before the UI tick could draw/encode them (Presto side
// only: frames the Flipper itself skips are invisible, the RPC frame has no
// sequence number). Reset when a recording starts.
static uint32_t frames_dropped;

// Key diagnostics, shown in the status bar for 3 s after each key: what was
// sent (P=Press S=Short L=Long r=Repeat R=Release), how many the Flipper
// acknowledged, TX credit and the touch/flow counters.
#define LONG_PRESS_MS 300  // Flipper: INPUT_LONG_PRESS_COUNTS x INPUT_PRESS_TICKS
#define REC_PRESS_MS 600
#define SHOT_COOLDOWN_MS 800
static struct {
    uint32_t until, first_id, last_id, acks, errors, last_error;
    int key, n;
    char seq[12];
} diag;
static uint32_t shot_cooldown_until;
#define DIAG_PRESS_MS 800
#define BATTERY_POLL_MS 30000
static bool status_long;
static int16_t clock_x0 = -1, clock_x1 = -1; // the clock in the status bar (long press: Heure)
static int battery_level = -1; // %, -1 = unknown
static bool battery_charging;
static uint32_t battery_asked;
static uint32_t last_rec_second = UINT32_MAX;
static int last_minute = -1;

static btstack_timer_source_t tick_timer;
static uint32_t last_slow_tick;


static uint32_t now_ms(void) { return btstack_run_loop_get_time_ms(); }
static void set_screen(screen_t s);

static bool is_flipper_key(int id) { return id >= B_UP && id <= B_BACK; }

// Brightness setting (1..10) as a 0..255 level, for the backlight and LEDs.
static uint8_t brightness_level(void) { return (uint8_t)(settings.brightness * 255 / 10); }

// "  3 perdues" (with the separator given), or nothing when no frame was lost.
static void fmt_dropped(char *s, size_t n, const char *sep) {
    if (frames_dropped) snprintf(s, n, "%s%lu perdue%s", sep, (unsigned long)frames_dropped, frames_dropped > 1 ? "s" : "");
    else s[0] = 0;
}

// Long-press progress bar in the bottom bezel: w px in colour c, the rest
// erased (w = 0: no bar). Each pixel written once (redrawn every tick).
static void draw_rec_progress(int w, uint8_t c) {
    gfx_fill(LCD_X, LCD_Y + LCD_H + 1, w, 4, c);
    gfx_fill(LCD_X + w, LCD_Y + LCD_H + 1, LCD_W - w, 4, C_BEZEL);
}

// ------------------------------------------------------------------ drawing

static void draw_button(const button_t *b, bool down) {
    // "Clic": orange when the key clicks are on, grey when off
    if (b->id == B_CLICK) ui_draw_button_colored(b, down, settings.key_clicks ? C_ACCENT : C_DIM);
    else ui_draw_button(b, down);
}

static void draw_status_bar(void) {
    bool clock_shown = false;
    // Redrawn every second (clock, REC counter): clear-then-draw is only safe
    // once the scanout has left the bar (<= 1.6 ms wait, 28 rows).
    display_wait_scan_outside(0, TITLE_BAR_H);
    gfx_fill(0, 0, DISP_W, TITLE_BAR_H, C_PANEL);
    char s[64];
    snprintf(s, sizeof s, "%s", fble_connected_name());
    gfx_fill(10, 9, 10, 10, C_GREEN);
    gfx_text(28, 6, s, 1, C_FG, -1);
    uint8_t color = C_DIM;
    uint32_t now = now_ms();
    if (gifrec_active()) {
        uint32_t el = gifrec_elapsed_ms(now) / 1000, max = GIFREC_MAX_MS / 1000;
        char lost[24];
        fmt_dropped(lost, sizeof lost, "  ");
        snprintf(s, sizeof s, "REC %lu:%02lu / %lu:%02lu  %lu Ko%s", (unsigned long)(el / 60), (unsigned long)(el % 60),
                 (unsigned long)(max / 60), (unsigned long)(max % 60), (unsigned long)(gifrec_bytes() / 1024), lost);
        color = C_RED;
        gfx_fill(DISP_W - 10 - gfx_text_width(s, 1) - 16, 9, 10, 10, C_RED);
    } else if (ms_pending(now, diag.until)) {
        static const char *names[] = {"Haut", "Bas", "Droite", "Gauche", "OK", "Retour"};
        uint32_t credit, queued, stalls, dropped, terr, glitches;
        fble_stats(&credit, &queued, &stalls, &dropped);
        touch_stats(&terr, &glitches);
        uint32_t sent = diag.last_id - diag.first_id + 1;
        snprintf(s, sizeof s, "%s %s ack %lu/%lu cr %lu q%lu g%lu mtu %u", names[diag.key], diag.seq,
                 (unsigned long)diag.acks, (unsigned long)sent, (unsigned long)credit, (unsigned long)queued,
                 (unsigned long)glitches, fble_mtu());
        color = diag.errors || dropped || stalls ? C_RED : C_DIM;
        if (diag.errors)
            snprintf(s, sizeof s, "%s %s ERREUR RPC %lu (x%lu)", names[diag.key], diag.seq,
                     (unsigned long)diag.last_error, (unsigned long)diag.errors);
        else if (dropped || stalls)
            snprintf(s + strlen(s), sizeof s - strlen(s), " perdus %lu bloc %lu", (unsigned long)dropped,
                     (unsigned long)stalls);
    } else if (status_msg[0] && !ms_reached(now, status_msg_until)) {
        snprintf(s, sizeof s, "%s", status_msg);
        color = status_msg_error ? C_RED : C_ACCENT;
    } else {
        clock_dt_t dt;
        status_msg[0] = 0;
        int n = 0;
        if (clock_now(&dt)) n = snprintf(s, sizeof s, "%02u:%02u  ", dt.hour, dt.minute);
        clock_shown = n > 0;
        if (battery_level >= 0)
            n += snprintf(s + n, sizeof s - n, "Bat %d%%%s  ", battery_level, battery_charging ? "+" : "");
        if (gamepad_ble_state() == PAD_READY) n += snprintf(s + n, sizeof s - n, "Manette  ");
        snprintf(s + n, sizeof s - n, "Lum %d/10", settings.brightness);
    }
    // Opaque: a long message may run over the Flipper name on the left.
    int x = gfx_text_right(DISP_W - 10, 6, s, 1, color, C_PANEL);
    clock_x0 = clock_x1 = -1;
    if (clock_shown) { // the "HH:MM" at the start, with a margin for the finger
        clock_x0 = (int16_t)(x - 12);
        clock_x1 = (int16_t)(x + gfx_text_width("00:00", 1) + 12);
    }
}

static void draw_lcd(void) {
    bool vertical = flipper_vertical(frame_orientation);
    int lw, lh;
    flipper_size(frame_orientation, &lw, &lh);
    int tw = vertical ? 96 : LCD_W; // x3, or x1.5 when vertical (full height)
    // Wait for the scanout to leave the mirror, then redraw it in ~1 ms.
    display_wait_scan_outside(LCD_Y, LCD_Y + LCD_H);
    if (frame_orientation != drawn_orientation) {
        gfx_fill(LCD_X, LCD_Y, LCD_W, LCD_H, vertical ? C_BEZEL : C_LCD_OFF);
        drawn_orientation = frame_orientation;
    }
    flipper_src_t src = {frame, frame_orientation, 1};
    ui_blit_scaled(LCD_X + (LCD_W - tw) / 2, LCD_Y, tw, LCD_H, lw, lh, flipper_src_pixel, &src, C_LCD_OFF, C_LCD_ON);
}

static void draw_rec_frame(void) {
    gfx_frame(BEZEL_X, BEZEL_Y, BEZEL_W, BEZEL_H, 4, gifrec_active() ? C_RED : C_BEZEL);
}

static void draw_remote(void) {
    gfx_fill(0, 0, DISP_W, DISP_H, C_BG);
    draw_status_bar();
    gfx_fill(BEZEL_X, BEZEL_Y, BEZEL_W, BEZEL_H, C_BEZEL);
    gfx_fill(LCD_X, LCD_Y, LCD_W, LCD_H, C_LCD_OFF);
    draw_rec_frame();
    drawn_orientation = RPC_OR_HORIZONTAL;
    if (!stream_started) gfx_text_centered(LCD_X, LCD_Y + LCD_H / 2 - 8, LCD_W, "en attente de l'écran...", 1, C_LCD_ON, -1);
    for (int i = 0; i < N_REMOTE; i++) draw_button(&remote_buttons[i], remote_buttons[i].id == pressed);
}

// What the list shows, apart from the RSSI: a change is drawn at once.
static uint32_t list_layout_hash(const fble_device_t *d, int n) {
    uint32_t h = 2166136261u;
#define MIX(v) (h = (h ^ (uint32_t)(v)) * 16777619u)
    MIX(n);
    MIX(pressed);
    for (int i = 0; i < n && i < LIST_ROWS; i++) {
        for (const char *c = d[i].name; *c; c++) MIX(*c);
        MIX(d[i].bonded);
    }
#undef MIX
    return h;
}

// Called on every advertising report (several per second). Redraws only what
// changed the picture, RSSI at most once a second, and only once the scanout
// has left the list: no flicker from the clear-then-draw.
static void draw_list(bool force, uint32_t now) {
    static uint32_t drawn_layout, drawn_ms;
    static int8_t drawn_rssi[LIST_ROWS];
    int n;
    const fble_device_t *d = fble_devices(&n);
    uint32_t layout = list_layout_hash(d, n);
    bool rssi_changed = false;
    for (int i = 0; i < n && i < LIST_ROWS; i++) rssi_changed |= d[i].rssi != drawn_rssi[i];
    if (!force && layout == drawn_layout && (!rssi_changed || ms_since(now, drawn_ms) < 1000)) return;
    drawn_layout = layout;
    drawn_ms = now;
    for (int i = 0; i < n && i < LIST_ROWS; i++) drawn_rssi[i] = d[i].rssi;

    display_wait_scan_outside(LIST_Y, LIST_Y + LIST_ROWS * ROW_H);
    int shown = n < LIST_ROWS ? n : LIST_ROWS;
    // Background only where no row is drawn (gaps and unused rows).
    for (int i = 0; i < shown; i++) {
        int y = LIST_Y + i * ROW_H;
        gfx_fill(0, y, ROW_X, ROW_H, C_BG);
        gfx_fill(ROW_X + ROW_W, y, ROW_X, ROW_H, C_BG);
        gfx_fill(ROW_X, y + ROW_H - 6, ROW_W, 6, C_BG);
    }
    gfx_fill(0, LIST_Y + shown * ROW_H, DISP_W, (LIST_ROWS - shown) * ROW_H, C_BG);
    if (n == 0) {
        gfx_text_centered(0, LIST_Y + 20, DISP_W, "Aucun Flipper visible.", 1, C_DIM, -1);
        gfx_text_centered(0, LIST_Y + 44, DISP_W, "Sur le Flipper : Bluetooth activé,", 1, C_DIM, -1);
        gfx_text_centered(0, LIST_Y + 62, DISP_W, "et pas connecté à un téléphone.", 1, C_DIM, -1);
    }
    for (int i = 0; i < shown; i++) {
        char rssi[16];
        snprintf(rssi, sizeof rssi, "%d dBm", d[i].rssi);
        ui_draw_row(LIST_Y + i * ROW_H, ROW_H - 6, pressed == B_DEV0 + i, d[i].name, rssi, C_DIM,
                    d[i].bonded ? "appairé" : NULL, C_ACCENT);
    }
}

// The gamepad, one line on the scan screen (where a new one gets paired).
static const char *pad_line(void) {
    static char s[64];
    switch (gamepad_ble_state()) {
    case PAD_READY:
        snprintf(s, sizeof s, "Manette : %s%s", gamepad_ble_name(),
                 gamepad_ble_media_mode() ? " (mode média : Home)" : "");
        return s;
    case PAD_CONNECTING:
    case PAD_PAIRING:
    case PAD_DISCOVERING: return "Manette : connexion...";
    default:
        return gamepad_ble_bonded() ? "Manette appairée : allumez-la" : "Allumez une manette BLE pour l'appairer";
    }
}

static void draw_scan(void) {
    gfx_fill(0, 0, DISP_W, DISP_H, C_BG);
    gfx_text_centered(0, 18, DISP_W, "Presto <> Flipper", 2, C_ACCENT, -1);
    gfx_text_centered(0, 60, DISP_W, "Touchez un Flipper pour vous connecter", 1, C_DIM, -1);
    draw_list(true, now_ms());
    if (last_error[0]) gfx_text_centered(0, 364, DISP_W, last_error, 1, C_RED, -1);
    else gfx_text_centered(0, 364, DISP_W, pad_line(), 1, C_DIM, -1);
    if (fble_has_bond()) draw_button(&forget_button, pressed == B_FORGET);
    draw_button(&scan_time_button, pressed == B_TIME);
    draw_button(&scan_gallery_button, pressed == B_GALLERY);
}

static void draw_busy(void) {
    gfx_fill(0, 0, DISP_W, DISP_H, C_BG);
    gfx_text_centered(0, 150, DISP_W, busy_text, 2, C_FG, -1);
    gfx_text_centered(0, 200, DISP_W, fble_connected_name(), 2, C_ACCENT, -1);
    if (busy_detail[0]) gfx_text_centered(0, 250, DISP_W, busy_detail, 1, C_DIM, -1);
    draw_button(&busy_buttons[0], pressed == B_CANCEL);
}

static void draw_digits(void) {
    gfx_fill(0, 64, DISP_W, 84, C_BG);
    for (int i = 0; i < 6; i++) {
        int x = 60 + i * 62;
        gfx_fill(x, 72, 54, 72, C_PANEL);
        gfx_frame(x, 72, 54, 72, 2, i == ndigits ? C_ACCENT : C_BEZEL);
        if (i < ndigits) {
            char s[2] = {digits[i], 0};
            gfx_text_centered(x, 76, 54, s, 4, C_FG, -1);
        }
    }
}

static void draw_passkey(void) {
    gfx_fill(0, 0, DISP_W, DISP_H, C_BG);
    gfx_text(16, 14, "Code du Flipper", 2, C_FG, -1);
    draw_digits();
    for (int i = 0; i < N_KEYPAD; i++) draw_button(&keypad_buttons[i], keypad_buttons[i].id == pressed);
}

static void redraw(void) {
    switch (screen) {
    case SCR_SCAN: draw_scan(); break;
    case SCR_BUSY: draw_busy(); break;
    case SCR_PASSKEY: draw_passkey(); break;
    case SCR_REMOTE: draw_remote(); break;
    case SCR_GALLERY: gallery_redraw(); break;
    case SCR_TIME: timescreen_redraw(); break;
    }
    dirty_full = dirty_list = dirty_status = false;
}

// ------------------------------------------------------------------- input

static const button_t *buttons_for_screen(int *n) {
    switch (screen) {
    case SCR_REMOTE: *n = N_REMOTE; return remote_buttons;
    case SCR_PASSKEY: *n = N_KEYPAD; return keypad_buttons;
    case SCR_BUSY: *n = 1; return busy_buttons;
    default: *n = 0; return NULL;
    }
}

static int16_t hit_test(int x, int y) {
    int n;
    const button_t *b = buttons_for_screen(&n);
    for (int i = 0; i < n; i++)
        if (button_hit(&b[i], x, y)) return b[i].id;
    if (screen == SCR_REMOTE && rect_hit(LCD_X, LCD_Y, LCD_W, LCD_H, x, y)) return B_SHOT;
    if (screen == SCR_REMOTE && y < TITLE_BAR_H) return B_STATUS;
    if (screen == SCR_SCAN) {
        int count;
        fble_devices(&count);
        for (int i = 0; i < count && i < LIST_ROWS; i++)
            if (row_hit(LIST_Y + i * ROW_H, ROW_H - 6, x, y)) return B_DEV0 + i;
        if (fble_has_bond() && button_hit(&forget_button, x, y)) return B_FORGET;
        if (button_hit(&scan_gallery_button, x, y)) return B_GALLERY;
        if (button_hit(&scan_time_button, x, y)) return B_TIME;
    }
    return B_NONE;
}

static void redraw_button(int16_t id, bool down) {
    if (id == B_SHOT || id == B_STATUS) return;
    if (screen == SCR_SCAN) {
        if (id == B_FORGET) draw_button(&forget_button, down);
        else if (id == B_GALLERY) draw_button(&scan_gallery_button, down);
        else if (id == B_TIME) draw_button(&scan_time_button, down);
        else dirty_list = true;
        return;
    }
    int n;
    const button_t *b = buttons_for_screen(&n);
    for (int i = 0; i < n; i++)
        if (b[i].id == id) draw_button(&b[i], down);
}

static void send_rpc(const uint8_t *buf, size_t len) {
    if (!fble_send(buf, len)) printf("tx queue full, dropped %u bytes\n", (unsigned)len);
}

// Encodes and sends one request with the next command id, and evaluates to
// that id: id = RPC_SEND(rpc_encode_input, key, type).
#define RPC_SEND(encode, ...)                                                   \
    ({                                                                          \
        uint8_t rpc_buf_[RPC_MAX_ENCODED];                                      \
        uint32_t rpc_id_ = command_id++;                                        \
        send_rpc(rpc_buf_, encode(rpc_buf_, rpc_id_, ##__VA_ARGS__));            \
        rpc_id_;                                                                \
    })

static void ask_battery(uint32_t now) {
    RPC_SEND(rpc_encode_property_get, "pwrinfo.charge");
    battery_asked = now;
}

static void send_key(int key, int type) {
    static const char letters[] = "PRSLr"; // RPC_IN_PRESS .. RPC_IN_REPEAT
    if (type == RPC_IN_PRESS) {
        memset(&diag, 0, sizeof diag);
        diag.key = key;
        diag.first_id = command_id;
    }
    if (diag.n < (int)sizeof diag.seq - 1 && !(type == RPC_IN_REPEAT && diag.n && diag.seq[diag.n - 1] == 'r'))
        diag.seq[diag.n++] = letters[type];
    diag.last_id = command_id;
    diag.until = settings.diag ? now_ms() + 3000 : 0;
    dirty_status = true;
    if (settings.diag) printf("key %d type %d (cmd %lu)\n", key, type, (unsigned long)command_id);
    RPC_SEND(rpc_encode_input, key, type);
}

static void held_press(held_key_t *h, int key, uint32_t now) {
    *h = (held_key_t){key, true, false, now, 0};
    send_key(key, RPC_IN_PRESS);
}

static void held_release(held_key_t *h) {
    if (!h->down) return;
    h->down = false;
    if (!h->long_sent) send_key(h->key, RPC_IN_SHORT);
    send_key(h->key, RPC_IN_RELEASE);
}

static void held_tick(held_key_t *h, uint32_t now) {
    if (!h->down) return;
    if (!h->long_sent && ms_since(now, h->t0) >= LONG_PRESS_MS) {
        send_key(h->key, RPC_IN_LONG);
        h->long_sent = true;
        h->next = now + 150;
    } else if (h->long_sent && ms_reached(now, h->next)) {
        send_key(h->key, RPC_IN_REPEAT);
        h->next += 150;
    }
}

static void apply_brightness(void) { display_set_backlight(brightness_level()); }

static void show_status(const char *msg, bool error) {
    snprintf(status_msg, sizeof status_msg, "%s", msg);
    status_msg_error = error;
    status_msg_until = now_ms() + 4000;
    dirty_status = true;
}

// Tap on the mirrored screen: PNG on the microSD card.
static void take_screenshot(void) {
    if (!stream_started) return;
    char msg[48];
    bool ok = screenshot_save(frame, frame_orientation, msg, sizeof msg);
    show_status(msg, !ok);
    printf("screenshot: %s\n", msg);
    if (ok) {
        leds_flash(0xffffff, now_ms());
        buzzer_play(SND_SHUTTER);
        gfx_fill(LCD_X, LCD_Y, LCD_W, LCD_H, C_FG); // flash, redrawn by the tick
        flash_until = now_ms() + 80;
    } else {
        buzzer_play(SND_ERROR);
    }
}

static void rec_start(void) {
    if (!stream_started || gifrec_active()) return;
    char msg[48];
    bool ok = gifrec_start(frame, frame_orientation, now_ms(), msg, sizeof msg);
    printf("gif: %s\n", msg);
    if (ok) {
        frames_dropped = 0;
        buzzer_play(SND_REC_START);
        status_msg[0] = 0;
        dirty_status = true;
    } else {
        show_status(msg, true);
        buzzer_play(SND_ERROR);
    }
    draw_rec_frame();
}

// Called when a recording ended, by the user or by itself (msg = result).
static void rec_ended(bool ok, const char *msg) {
    char full[64], lost[24];
    fmt_dropped(lost, sizeof lost, " (");
    snprintf(full, sizeof full, "%s%s%s", msg, lost, lost[0] ? ")" : "");
    printf("gif: %s\n", full);
    show_status(full, !ok);
    buzzer_play(ok ? SND_REC_STOP : SND_ERROR);
    if (screen == SCR_REMOTE) draw_rec_frame();
}

static void rec_stop(void) {
    char msg[48];
    bool ok = gifrec_stop(now_ms(), msg, sizeof msg);
    rec_ended(ok, msg);
}

static void open_time_screen(void);

// The overlays are refused while a GIF records: the mirror must keep running.
static bool refuse_while_recording(void) {
    if (!gifrec_active()) return false;
    show_status("arrête d'abord l'enregistrement", true);
    buzzer_play(SND_ERROR);
    return true;
}

// `now` is the tick's timestamp, the same one the long-press checks use.
static void on_press(int16_t id, uint32_t now) {
    if (settings.key_clicks && id != B_SHOT && id != B_STATUS) buzzer_play(SND_CLICK);
    if (id == B_SHOT || id == B_STATUS) {
        press_t0 = now;
        shot_long = status_long = false;
    }
    if (is_flipper_key(id)) held_press(&touch_key, id, now);
}

static void on_release(int16_t id) {
    if (is_flipper_key(id)) {
        held_release(&touch_key);
        return;
    }
    switch (id) {
    case B_BRI_DN:
    case B_BRI_UP:
        settings.brightness += id == B_BRI_UP ? 1 : -1;
        if (settings.brightness < 1) settings.brightness = 1;
        if (settings.brightness > 10) settings.brightness = 10;
        apply_brightness();
        settings_changed();
        dirty_status = true;
        break;
    case B_ALERT: // makes the Flipper beep, vibrate and blink
        RPC_SEND(rpc_encode_audiovisual_alert);
        break;
    case B_CLICK:
        settings.key_clicks = !settings.key_clicks;
        settings_changed();
        break;
    case B_DISC:
    case B_CANCEL:
        fble_disconnect(false);
        break;
    case B_FORGET: // the Flipper and the gamepad
        gamepad_ble_forget();
        fble_forget_all();
        dirty_full = true;
        break;
    case B_GALLERY:
        if (refuse_while_recording()) break;
        set_screen(SCR_GALLERY);
        gallery_open();
        break;
    case B_TIME:
        open_time_screen();
        break;
    case B_SHOT: // tap: photo, or stop the recording; long press handled in handle_touch
        if (shot_long) break;
        if (!gifrec_active()) draw_rec_progress(0, 0);
        if (!ms_reached(now_ms(), shot_cooldown_until)) break; // bounce after a capture
        if (gifrec_active()) rec_stop();
        else take_screenshot();
        shot_cooldown_until = now_ms() + SHOT_COOLDOWN_MS;
        break;
    case B_DEL:
        if (ndigits) digits[--ndigits] = 0;
        draw_digits();
        break;
    case B_ENTER:
        if (ndigits == 6) {
            uint32_t pin = 0;
            for (int i = 0; i < 6; i++) pin = pin * 10 + (uint32_t)(digits[i] - '0');
            fble_passkey(pin);
        } else {
            buzzer_play(SND_ERROR);
        }
        break;
    default:
        if (id >= B_DIGIT0 && id <= B_DIGIT0 + 9 && ndigits < 6) {
            digits[ndigits++] = (char)('0' + id - B_DIGIT0);
            digits[ndigits] = 0;
            draw_digits();
        } else if (id >= B_DEV0 && id < B_DEV0 + FBLE_MAX_DEVICES) {
            last_error[0] = 0;
            fble_connect(id - B_DEV0);
        }
        break;
    }
}

static void leave_overlay(void);

static void handle_touch(uint32_t now) {
    touch_point_t t;
    touch_poll(&t);
    if (IS_OVERLAY(screen)) {
        bool stay = true;
        if (t.down != touch_was_down) {
            if (t.down && settings.key_clicks) buzzer_play(SND_CLICK);
            stay = screen == SCR_GALLERY ? gallery_touch(t.down, t.x, t.y, now) : timescreen_touch(t.down, t.x, t.y, now);
        }
        touch_was_down = t.down;
        if (!stay) leave_overlay();
        return;
    }
    if (t.down && !touch_was_down) {
        pressed = hit_test(t.x, t.y);
        press_x = t.x;
        if (pressed != B_NONE) {
            redraw_button(pressed, true);
            on_press(pressed, now);
        }
    } else if (!t.down && touch_was_down && pressed != B_NONE) {
        int16_t id = pressed;
        pressed = B_NONE;
        redraw_button(id, false);
        on_release(id); // may switch screen
    }
    touch_was_down = t.down;

    // Long press on the status bar: on the clock, the time screen; elsewhere,
    // the key diagnostics on/off.
    if (pressed == B_STATUS && !status_long && ms_since(now, press_t0) >= DIAG_PRESS_MS) {
        status_long = true;
        buzzer_play(SND_CLICK);
        if (press_x >= clock_x0 && press_x < clock_x1) {
            pressed = B_NONE;
            open_time_screen();
            return;
        }
        settings.diag = !settings.diag;
        settings_changed();
        diag.until = 0;
        show_status(settings.diag ? "diagnostic activé" : "diagnostic désactivé", false);
    }

    if (pressed == B_SHOT && !shot_long && !gifrec_active()) {
        // Progress bar in the bottom bezel: fills up until the recording starts.
        uint32_t held = ms_since(now, press_t0);
        int w = held >= REC_PRESS_MS ? LCD_W : (int)(held * LCD_W / REC_PRESS_MS);
        if (held > 120) draw_rec_progress(w, C_RED);
        if (held >= REC_PRESS_MS) {
            shot_long = true;
            draw_rec_progress(0, 0);
            rec_start();
            shot_cooldown_until = now + SHOT_COOLDOWN_MS;
        }
    }

    if (screen == SCR_REMOTE) held_tick(&touch_key, now);
}

// Gamepad: Flipper keys on the remote screen, Start = PNG (or stops the
// GIF), Select = GIF on/off. Pairing a new pad is allowed on the scan screen.
static void handle_pad(uint32_t now) {
    gamepad_ble_set_pairing(screen == SCR_SCAN);
    uint32_t ch = gamepad_ble_changes();
    if (ch != pad_seen_changes) {
        static int prev_state = PAD_OFF;
        int st = gamepad_ble_state();
        pad_seen_changes = ch;
        if (screen == SCR_SCAN) dirty_full = true; // the pad line
        dirty_status = true;
        if (st == PAD_READY && prev_state != PAD_READY) {
            show_status(gamepad_ble_media_mode() ? "manette en mode média : appuyez sur Home" : "manette connectée", false);
            buzzer_play(SND_CONNECTED);
        } else if (st != PAD_READY && prev_state == PAD_READY) {
            show_status("manette déconnectée", false);
        } else if (st == PAD_READY && gamepad_ble_media_mode()) {
            show_status("manette en mode média : appuyez sur Home", true);
        }
        prev_state = st;
    }

    uint32_t b = gamepad_ble_buttons();
    bool live = screen == SCR_REMOTE && fble_state() == FBLE_READY;
    for (int i = 0; i < N_PAD_KEYS; i++) {
        held_key_t *h = &pad_keys[i];
        bool down = live && (b & pad_map[i].bit);
        if (down && !h->down) held_press(h, pad_map[i].key, now);
        else if (!down && h->down) {
            if (fble_state() == FBLE_READY) held_release(h);
            else h->down = false; // link gone: nothing to release
        }
        held_tick(h, now);
    }
    uint32_t pressed_now = b & ~pad_prev;
    pad_prev = b;
    if (!live) return;
    if (pressed_now & PAD_BTN_START) {
        if (gifrec_active()) rec_stop();
        else if (ms_reached(now, shot_cooldown_until)) take_screenshot();
        shot_cooldown_until = now + SHOT_COOLDOWN_MS;
    }
    if (pressed_now & PAD_BTN_SELECT) {
        if (gifrec_active()) rec_stop();
        else rec_start();
    }
}

// ---------------------------------------------------------- BLE / RPC hooks

static void set_screen(screen_t s) {
    pressed = B_NONE; // a key held when the link drops needs no release
    touch_key.down = false;

    screen = s;
    dirty_full = true;
}

// The screen a BLE state calls for.
static screen_t screen_for_state(fble_state_t st) {
    switch (st) {
    case FBLE_READY: return SCR_REMOTE;
    case FBLE_PASSKEY: return SCR_PASSKEY;
    case FBLE_CONNECTING:
    case FBLE_SECURING:
    case FBLE_DISCOVERING:
    case FBLE_WAIT_RPC: return SCR_BUSY;
    default: return SCR_SCAN;
    }
}

// The time screen talks to the Flipper through these.
static bool ts_connected(void) { return fble_state() == FBLE_READY; }
static uint32_t ts_get_datetime(void) { return RPC_SEND(rpc_encode_get_datetime); }
static uint32_t ts_set_datetime(const rpc_datetime_t *dt) { return RPC_SEND(rpc_encode_set_datetime, dt); }
static const timescreen_io_t ts_io = {ts_connected, ts_get_datetime, ts_set_datetime};

static void open_time_screen(void) {
    if (refuse_while_recording()) return;
    set_screen(SCR_TIME);
    timescreen_open(&ts_io);
}

static void close_overlay(void) {
    if (screen == SCR_GALLERY) gallery_close();
    else timescreen_close();
}

// Back from the gallery or the time screen to whatever the BLE state calls for.
static void leave_overlay(void) {
    close_overlay();
    set_screen(screen_for_state(fble_state()));
    if (screen == SCR_REMOTE) {
        drawn_orientation = -1;
        frame_pending = stream_started; // repaint the last frame
    }
}

// Screen change requested by the BLE state. An overlay is left alone (it
// picks the right screen when the user exits), except for the passkey which
// needs the user now.
static void goto_screen(screen_t s) {
    if (IS_OVERLAY(screen)) {
        if (s != SCR_PASSKEY) return;
        close_overlay();
    }
    set_screen(s);
}

static void on_state(fble_state_t st, const char *detail) {
    bool error = detail && detail[0] == '!';
    if (error) {
        snprintf(last_error, sizeof last_error, "%s", detail + 1);
        buzzer_play(SND_ERROR);
    }
    static fble_state_t prev = FBLE_OFF;
    switch (st) {
    case FBLE_SCANNING:
        if (prev == FBLE_READY) buzzer_play(SND_DISCONNECTED);
        stream_started = false;
        goto_screen(SCR_SCAN);
        break;
    case FBLE_CONNECTING: // the busy screen
    case FBLE_SECURING:
    case FBLE_DISCOVERING:
    case FBLE_WAIT_RPC:
        snprintf(busy_text, sizeof busy_text, "%s",
                 st == FBLE_CONNECTING ? "Connexion..." : st == FBLE_SECURING ? "Sécurisation..."
                 : st == FBLE_DISCOVERING ? "Découverte..." : "Attente du RPC...");
        snprintf(busy_detail, sizeof busy_detail, "%s", detail && !error ? detail : "");
        if (screen == SCR_BUSY) dirty_full = true;
        else goto_screen(SCR_BUSY);
        break;
    case FBLE_PASSKEY:
        ndigits = 0;
        digits[0] = 0;
        buzzer_play(SND_PASSKEY);
        goto_screen(SCR_PASSKEY);
        break;
    case FBLE_READY: {
        last_error[0] = 0;
        buzzer_play(SND_CONNECTED);
        stream_started = false;
        goto_screen(SCR_REMOTE);
        stream_cmd_id = RPC_SEND(rpc_encode_start_screen_stream);
        clock_cmd_id = RPC_SEND(rpc_encode_get_datetime); // our clock, from the Flipper RTC (file names)
        ask_battery(now_ms());
        break;
    }
    default:
        break;
    }
    if (st != FBLE_READY) {
        rpc_parser_reset();
        battery_level = -1;
        if (gifrec_active()) {
            char msg[48];
            bool ok = gifrec_stop(now_ms(), msg, sizeof msg);
            printf("gif (link lost): %s, %lu dropped\n", msg, (unsigned long)frames_dropped);
            if (!ok) buzzer_play(SND_ERROR);
        }
    }
    prev = st;
}

static void on_devices(void) {
    if (screen == SCR_SCAN) dirty_list = true;
}

static void on_frame(const uint8_t *data, size_t len, int orientation) {
    if (len != RPC_FRAME_BYTES) return;
    // A different image still waiting for the tick is lost (latest wins).
    if (frame_pending && memcmp(frame, data, len) != 0) frames_dropped++;
    memcpy(frame, data, len);
    frame_orientation = orientation;
    frame_pending = true;
    stream_started = true;
}

static void on_response(uint32_t id, uint32_t status, uint32_t content) {
    timescreen_on_response(id, status);
    if (diag.first_id && id >= diag.first_id && id <= diag.last_id) {
        if (status == 0) diag.acks++;
        else {
            diag.errors++;
            diag.last_error = status;
        }
        dirty_status = true;
    }
    if (status != 0) {
        printf("rpc: command %lu -> status %lu\n", (unsigned long)id, (unsigned long)status);
        if (id == stream_cmd_id) {
            snprintf(last_error, sizeof last_error, "flux écran refusé (statut %lu)", (unsigned long)status);
        }
    }
}

static void on_datetime(const rpc_datetime_t *d, uint32_t command_id) {
    timescreen_on_datetime(d, command_id);
    // Only the request sent at connection sets our clock; the time screen's
    // measurement bursts (~60 replies) are for it alone.
    if (!clock_cmd_id || command_id != clock_cmd_id) return;
    clock_cmd_id = 0;
    if (clock_source() == CLOCK_NTP) return;
    clock_dt_t dt = rpc_datetime_to_clock(d);
    clock_set(&dt);
    printf("clock set from Flipper: %04lu-%02lu-%02lu %02lu:%02lu:%02lu\n", (unsigned long)d->year,
           (unsigned long)d->month, (unsigned long)d->day, (unsigned long)d->hour, (unsigned long)d->minute,
           (unsigned long)d->second);
    dirty_status = true;
}

// pwrinfo.charge.level = "87", pwrinfo.charge.state = charging / charged / discharging
static void on_property(const char *key, const char *value) {
    if (ends_with_ci(key, "charge.level")) {
        int v = 0;
        for (const char *p = value; *p >= '0' && *p <= '9'; p++) v = v * 10 + (*p - '0');
        if (v <= 100) battery_level = v;
    } else if (ends_with_ci(key, "charge.state")) {
        battery_charging = strcmp(value, "charging") == 0;
    } else {
        return;
    }
    dirty_status = true;
}

static const fble_callbacks_t fble_cbs = {
    .on_state = on_state,
    .on_devices = on_devices,
    .on_rx = rpc_parser_feed,
};
static const rpc_callbacks_t rpc_cbs = {
    .on_frame = on_frame,
    .on_response = on_response,
    .on_datetime = on_datetime,
    .on_property = on_property,
};

// --------------------------------------------------------------------- tick

static void tick(btstack_timer_source_t *ts) {
    uint32_t now = now_ms();
    handle_touch(now);
    handle_pad(now);

    if (ms_since(now, last_slow_tick) >= 100) {
        last_slow_tick = now;
        fble_tick(now);
        if (fble_state() == FBLE_READY && ms_since(now, battery_asked) >= BATTERY_POLL_MS) ask_battery(now);
    }

    // The Finder ejected the card: it is ours again.
    if (usbdisk_ejected_by_host()) {
        usbdisk_take_back();
        show_status("carte SD rendue au Presto", false);
        buzzer_play(SND_REC_STOP);
        if (screen == SCR_GALLERY) gallery_open();
    }

    // Status LEDs
    leds_mode_t lm;
    switch (fble_state()) {
    case FBLE_SCANNING: lm = LEDS_SCANNING; break;
    case FBLE_PASSKEY: lm = LEDS_PASSKEY; break;
    case FBLE_READY: lm = LEDS_READY; break;
    case FBLE_OFF: lm = LEDS_OFF; break;
    default: lm = LEDS_CONNECTING; break;
    }
    if (gifrec_active()) lm = LEDS_RECORDING;
    if (usbdisk_lent()) lm = LEDS_USB;
    leds_set(lm);
    leds_tick(now, brightness_level());

    if (dirty_full) redraw();
    if (screen == SCR_GALLERY) gallery_tick(now);
    ntp_sync_tick(now); // runs on even if the time screen is left
    if (screen == SCR_TIME) timescreen_tick(now);
    if (screen == SCR_SCAN && dirty_list) {
        draw_list(false, now);
        dirty_list = false;
    }
    if (screen == SCR_REMOTE) {
        clock_dt_t dt;
        if (clock_now(&dt) && dt.minute != last_minute) {
            last_minute = dt.minute;
            dirty_status = true;
        }
        if (status_msg[0] && ms_reached(now, status_msg_until)) dirty_status = true;
        if (dirty_status) {
            draw_status_bar();
            dirty_status = false;
        }
        if (flash_until && ms_reached(now, flash_until)) {
            flash_until = 0;
            drawn_orientation = -1; // repaint the whole LCD area
            frame_pending = true;
        }
        if (gifrec_active()) {
            char msg[48];
            bool still = frame_pending ? gifrec_frame(frame, frame_orientation, now, msg, sizeof msg)
                                       : gifrec_tick(now, msg, sizeof msg);
            if (!still) rec_ended(gifrec_last_ok(), msg);
            uint32_t sec = gifrec_elapsed_ms(now) / 1000;
            if (sec != last_rec_second) {
                last_rec_second = sec;
                dirty_status = true;
            }
        }
        if (frame_pending && !flash_until) {
            frame_pending = false;
            draw_lcd();
        }
    }

    btstack_run_loop_set_timer(ts, 10);
    btstack_run_loop_add_timer(ts);
}

void ui_init(void) {
    for (unsigned i = 0; i < sizeof PALETTE / sizeof PALETTE[0]; i++) display_set_palette((uint8_t)i, PALETTE[i]);
    buzzer_volume(settings.volume);
    redraw();
    apply_brightness();
    rpc_parser_init(&rpc_cbs);

    btstack_run_loop_set_timer_handler(&tick_timer, tick);
    btstack_run_loop_set_timer(&tick_timer, 10);
    btstack_run_loop_add_timer(&tick_timer);
}

const fble_callbacks_t *ui_ble_callbacks(void) { return &fble_cbs; }
