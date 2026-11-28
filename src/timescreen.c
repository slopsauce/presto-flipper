#include "timescreen.h"

#include <stdio.h>
#include <string.h>

#include "buzzer.h"
#include "sounds.h"
#include "clock.h"
#include "config.h"
#include "display.h"
#include "gfx.h"
#include "pico/time.h"
#include "time_offset.h"
#include "ui_common.h"
#include "util.h"
#include "wifi_ntp.h"

enum { T_NONE = -1, T_BACK = 300, T_SYNC, T_MEASURE, T_SET };

static const button_t back_btn = {372, 8, 100, 44, T_BACK, "Retour"};
static const button_t sync_btn = {16, 340, 216, 56, T_SYNC, "Synchroniser"};
static const button_t measure_btn = {248, 340, 216, 56, T_MEASURE, "Mesurer"};
static const button_t set_btn = {16, 410, 448, 56, T_SET, "Régler le Flipper"};

#define MEASURE_MS 2200     // a burst over 2 s sees two second changes
#define MEASURE_MAX 60
#define REPLY_TIMEOUT_MS 500
#define SET_LEAD_MS 300     // earliest second change we aim at, from now
#define SET_REPLY_MS 2000
#define SETTLE_MS 1200      // then measure again, to show what is left

typedef enum { M_IDLE, M_MEASURING, M_WAIT_SET, M_SETTING, M_SETTLE } mstate_t;

static const timescreen_io_t *io;
static config_t cfg;
static bool cfg_found, open_;
static int16_t pressed = T_NONE;
static uint32_t confirm_until;

static mstate_t mstate;
static time_offset_t meas;
static bool after_set;               // this measurement checks a setting
static uint32_t meas_t0, pending_id, pending_t0, set_id, settle_until;
static uint64_t pending_us;
static int64_t set_second, set_at_ms; // local second sent, local ms to send it
static bool have_result;
static int64_t result_off_ms;
static uint32_t result_err_ms, result_rtt_ms;
static char flip_msg[64];
static bool flip_msg_err;
static bool dirty;                   // dynamic lines to redraw
static uint32_t last_draw_s = UINT32_MAX;
static int drawn_buttons = -1;       // enabled/confirm state drawn last
static ntp_state_t drawn_ntp;        // sync state and message drawn last
static char drawn_ntp_msg[96];

static bool ntp_synced(void) { return clock_source() == CLOCK_NTP; }
static bool flipper_ready(void) { return io && io->connected(); }
static bool can_sync(void) { return cfg.have_ssid && !ntp_sync_busy(); }
static bool can_measure(void) { return ntp_synced() && flipper_ready() && mstate == M_IDLE; }
static bool can_set(void) { return can_measure() && have_result; }

static void set_flip_msg(const char *s, bool err) {
    snprintf(flip_msg, sizeof flip_msg, "%s", s);
    flip_msg_err = err;
    dirty = true;
}

// The settings file, read again each time: it may have been edited over USB.
static void reload_config(void) {
    cfg_found = config_load(&cfg); // defaults (tz UTC0) when absent
    if (!clock_set_tz_str(cfg.tz)) set_flip_msg("tz illisible dans " CONFIG_PATH ", UTC utilisé", true);
    dirty = true;
}

// --------------------------------------------------------------- drawing

// One line of text from x to the right edge, each pixel written once.
static void text_line(int y, int scale, const char *s, uint8_t fg) {
    int top, h;
    gfx_text_box(scale, &top, &h);
    int x = 16, w = gfx_text_width(s, scale);
    if (w > DISP_W - 32) w = DISP_W - 32;
    gfx_fill(0, y + top, x, h, C_BG);
    gfx_fill(x + w, y + top, DISP_W - x - w, h, C_BG);
    gfx_text(x, y, s, scale, fg, C_BG);
}

static void fmt_hms(char *s, size_t n, int64_t local_ms) {
    clock_dt_t dt;
    clock_dt_from_ms(local_ms, &dt);
    snprintf(s, n, "%02u:%02u:%02u", dt.hour, dt.minute, dt.second);
}

// "+37,24 s" with sign; ms -> s with 2 decimals.
static void fmt_offset(char *s, size_t n, int64_t ms) {
    char sign = ms < 0 ? '-' : '+';
    uint64_t a = (uint64_t)(ms < 0 ? -ms : ms);
    snprintf(s, n, "%c%llu,%02llu s", sign, (unsigned long long)(a / 1000), (unsigned long long)(a % 1000 / 10));
}

static void fmt_age(char *s, size_t n, uint64_t us) {
    uint32_t sec = (uint32_t)((time_us_64() - us) / 1000000);
    if (sec < 60) snprintf(s, n, "il y a %lu s", (unsigned long)sec);
    else if (sec < 3600) snprintf(s, n, "il y a %lu min", (unsigned long)(sec / 60));
    else snprintf(s, n, "il y a %lu h %02lu", (unsigned long)(sec / 3600), (unsigned long)(sec / 60 % 60));
}

// Uncertainty of our own clock: NTP error at sync + timer drift since
// (the RP2350 crystal: ~30 ppm, i.e. 0.03 ms per second).
static uint32_t presto_err_ms(void) {
    if (!ntp_synced()) return 0;
    uint64_t age_s = (time_us_64() - clock_synced_us()) / 1000000;
    return clock_error_ms() + (uint32_t)(age_s * 3 / 100);
}

static void draw_dynamic(void) {
    char s[200], t[24], a[24];
    int64_t now_ms;
    display_wait_scan_outside(60, 330);
    // Presto
    if (clock_local_ms_at(time_us_64(), &now_ms)) {
        fmt_hms(t, sizeof t, now_ms);
        snprintf(s, sizeof s, "%s %s", t, clock_tz_name());
        text_line(84, 2, s, C_FG);
        if (ntp_synced()) {
            fmt_age(a, sizeof a, clock_synced_us());
            snprintf(s, sizeof s, "NTP %s, ±%lu ms", a, (unsigned long)presto_err_ms());
        } else {
            snprintf(s, sizeof s, "Heure prise sur le Flipper (pas de synchro NTP)");
        }
        text_line(122, 1, s, C_DIM);
    } else {
        text_line(84, 2, "--:--:--", C_DIM);
        text_line(122, 1, "Heure inconnue", C_DIM);
    }
    // Wi-Fi / NTP
    if (!cfg_found) text_line(158, 1, "Pas de " CONFIG_PATH " sur la carte : Wi-Fi désactivé", C_DIM);
    else if (!cfg.have_ssid) text_line(158, 1, "wifi_ssid absent de " CONFIG_PATH, C_DIM);
    else if (cfg.bad_lines) {
        snprintf(s, sizeof s, "Wi-Fi %s, serveur %s (%d ligne%s ignorée%s)", cfg.wifi_ssid, cfg.ntp_server,
                 cfg.bad_lines, cfg.bad_lines > 1 ? "s" : "", cfg.bad_lines > 1 ? "s" : "");
        text_line(158, 1, s, C_RED);
    } else {
        snprintf(s, sizeof s, "Wi-Fi %s, serveur %s", cfg.wifi_ssid, cfg.ntp_server);
        text_line(158, 1, s, C_DIM);
    }
    ntp_state_t st = ntp_sync_state();
    const char *m = ntp_sync_message();
    text_line(180, 1, st == NTP_IDLE ? "" : m, st == NTP_FAILED ? C_RED : st == NTP_DONE ? C_ACCENT : C_FG);
    // Flipper
    if (!flipper_ready()) {
        text_line(236, 2, "--:--:--", C_DIM);
        text_line(274, 1, "Flipper non connecté", C_DIM);
    } else if (have_result && clock_local_ms_at(time_us_64(), &now_ms)) {
        fmt_hms(t, sizeof t, now_ms + result_off_ms);
        text_line(236, 2, t, C_FG);
        char o[24];
        fmt_offset(o, sizeof o, result_off_ms);
        uint32_t err = result_err_ms + presto_err_ms();
        snprintf(s, sizeof s, "%s %s ± %lu ms (aller-retour BLE %lu ms)", after_set ? "Écart restant" : "Écart", o,
                 (unsigned long)err, (unsigned long)result_rtt_ms);
        text_line(274, 1, s, C_FG);
    } else {
        text_line(236, 2, "--:--:--", C_DIM);
        text_line(274, 1, ntp_synced() ? "Touchez Mesurer" : "Synchronisez d'abord le Presto (NTP)", C_DIM);
    }
    text_line(296, 1, flip_msg, flip_msg_err ? C_RED : C_DIM);
}

static void draw_btn(const button_t *b) {
    bool enabled = b->id == T_SYNC ? can_sync() : b->id == T_MEASURE ? can_measure() : can_set();
    button_t t = *b;
    if (b->id == T_SET && confirm_until) t.label = "Toucher encore pour régler";
    ui_draw_button_colored(&t, pressed == b->id && enabled, enabled ? (b->id == T_SET && confirm_until ? C_RED : C_FG) : C_DIM);
}

static int buttons_state(void) {
    return can_sync() | can_measure() << 1 | can_set() << 2 | (confirm_until != 0) << 3 | (pressed & 0xfff) << 4;
}

// Only when something changed: a button is cleared then drawn.
static void draw_buttons(void) {
    drawn_buttons = buttons_state();
    draw_btn(&sync_btn);
    draw_btn(&measure_btn);
    draw_btn(&set_btn);
}

void timescreen_redraw(void) {
    gfx_fill(0, 0, DISP_W, DISP_H, C_BG);
    gfx_text(16, 12, "Heure", 2, C_ACCENT, -1);
    ui_draw_button(&back_btn, pressed == T_BACK);
    gfx_text(16, 64, "Presto", 1, C_DIM, -1);
    gfx_text(16, 216, "Flipper", 1, C_DIM, -1);
    draw_dynamic();
    draw_buttons();
    dirty = false;
}

// ----------------------------------------------------------- measurement

static void start_measure(uint32_t now, bool checking) {
    time_offset_init(&meas);
    mstate = M_MEASURING;
    after_set = checking;
    meas_t0 = now;
    pending_id = 0;
    set_flip_msg(checking ? "Vérification…" : "Mesure…", false);
}

static void finish_measure(void) {
    mstate = M_IDLE;
    if (!time_offset_valid(&meas)) {
        have_result = false;
        set_flip_msg(meas.n ? "Mesure incohérente (l'heure a sauté ?)" : "Pas de réponse du Flipper", true);
        return;
    }
    have_result = true;
    result_off_ms = time_offset_ms(&meas);
    result_err_ms = time_offset_err_ms(&meas);
    result_rtt_ms = time_offset_rtt_ms(&meas);
    char s[64];
    snprintf(s, sizeof s, "%d réponses du Flipper", meas.n);
    set_flip_msg(after_set ? "Réglé" : s, false);
    if (after_set) buzzer_play(SND_DONE);
    printf("flipper offset %lld ms ± %lu (rtt %lu, n %d)\n", (long long)result_off_ms, (unsigned long)result_err_ms,
           (unsigned long)result_rtt_ms, meas.n);
}

void timescreen_on_datetime(const rpc_datetime_t *d, uint32_t id) {
    if (mstate != M_MEASURING || !id || id != pending_id) return;
    uint64_t recv_us = time_us_64();
    pending_id = 0;
    clock_dt_t dt = rpc_datetime_to_clock(d);
    int64_t send_ms, recv_ms;
    if (!clock_dt_valid(&dt) || !clock_local_ms_at(pending_us, &send_ms) || !clock_local_ms_at(recv_us, &recv_ms))
        return;
    time_offset_add(&meas, clock_dt_to_s(&dt), send_ms, recv_ms);
}

void timescreen_on_response(uint32_t id, uint32_t status) {
    if (mstate != M_SETTING || id != set_id) return;
    if (status) {
        mstate = M_IDLE;
        char s[48];
        snprintf(s, sizeof s, "Réglage refusé (statut %lu)", (unsigned long)status);
        set_flip_msg(s, true);
        buzzer_play(SND_ERROR);
        return;
    }
    mstate = M_SETTLE;
    settle_until = 0; // armed by the next tick
}

// Aim the Flipper's next second change at ours: send second N, one-way
// latency (half the mean round trip) before our second N starts.
static void schedule_set(void) {
    int64_t now_ms;
    if (!clock_local_ms_at(time_us_64(), &now_ms)) return;
    int64_t lat = result_rtt_ms / 2;
    set_second = (now_ms + lat + SET_LEAD_MS) / 1000 + 1;
    set_at_ms = set_second * 1000 - lat;
    mstate = M_WAIT_SET;
    set_flip_msg("Réglage…", false);
}

static void send_set(uint32_t now) {
    // The tick is 10 ms: finish the wait to the millisecond.
    int64_t local;
    while (clock_local_ms_at(time_us_64(), &local) && local < set_at_ms) tight_loop_contents();
    clock_dt_t dt;
    clock_dt_from_s(set_second, &dt);
    if (!clock_dt_valid(&dt)) { // never send the Flipper a date it would store blindly
        mstate = M_IDLE;
        set_flip_msg("Date hors limites, non envoyée", true);
        return;
    }
    rpc_datetime_t r = rpc_datetime_from_clock(&dt, clock_weekday(set_second));
    set_id = io->send_set_datetime(&r);
    mstate = M_SETTING;
    pending_t0 = now;
}

void timescreen_tick(uint32_t now) {
    if (!open_) return;
    if (!flipper_ready()) {
        if (mstate != M_IDLE) set_flip_msg("Flipper déconnecté", true);
        mstate = M_IDLE;
        have_result = false; // maybe another Flipper next time
    }
    switch (mstate) {
    case M_MEASURING:
        if (pending_id && ms_since(now, pending_t0) > REPLY_TIMEOUT_MS) pending_id = 0; // lost
        if (!pending_id) {
            if (ms_since(now, meas_t0) >= MEASURE_MS || meas.n >= MEASURE_MAX) finish_measure();
            else {
                pending_us = time_us_64();
                pending_t0 = now;
                pending_id = io->send_get_datetime();
            }
        }
        break;
    case M_WAIT_SET: {
        int64_t local;
        if (clock_local_ms_at(time_us_64(), &local) && local >= set_at_ms - 15) send_set(now);
        break;
    }
    case M_SETTING:
        if (ms_since(now, pending_t0) > SET_REPLY_MS) {
            mstate = M_IDLE;
            set_flip_msg("Pas de réponse au réglage", true);
        }
        break;
    case M_SETTLE:
        if (!settle_until) settle_until = now + SETTLE_MS;
        else if (ms_reached(now, settle_until)) start_measure(now, true);
        break;
    default:
        break;
    }
    confirm_expired(&confirm_until, now);
    // Clocks when their second changes; messages and NTP progress as they
    // come. Not during a measurement or a timed set: a redraw waits for the
    // scanout (up to ~15 ms) and would delay the timestamps of the replies.
    int64_t local;
    uint32_t sec = clock_local_ms_at(time_us_64(), &local) ? (uint32_t)(local / 1000)
                                                           : (uint32_t)(time_us_64() / 1000000);
    ntp_state_t st = ntp_sync_state();
    if (st != drawn_ntp || strcmp(drawn_ntp_msg, ntp_sync_message())) {
        if (st != drawn_ntp && st == NTP_DONE) {
            buzzer_play(SND_DONE);
            have_result = false; // measured against the clock before this sync
        }
        if (st != drawn_ntp && st == NTP_FAILED) buzzer_play(SND_ERROR);
        drawn_ntp = st;
        snprintf(drawn_ntp_msg, sizeof drawn_ntp_msg, "%s", ntp_sync_message());
        dirty = true;
    }
    bool timing = mstate == M_MEASURING || mstate == M_WAIT_SET || mstate == M_SETTING;
    if ((sec != last_draw_s || dirty) && !timing) {
        last_draw_s = sec;
        dirty = false;
        draw_dynamic();
    }
    if (buttons_state() != drawn_buttons && !timing) draw_buttons();
}

// ------------------------------------------------------------------ touch

static int16_t hit(int x, int y) {
    const button_t *all[] = {&back_btn, &sync_btn, &measure_btn, &set_btn};
    for (unsigned i = 0; i < sizeof all / sizeof all[0]; i++)
        if (button_hit(all[i], x, y)) return all[i]->id;
    return T_NONE;
}

// Retour here; the other buttons follow buttons_state() in the tick.
static void redraw_pressed(int16_t id) {
    if (id == T_BACK) ui_draw_button(&back_btn, pressed == T_BACK);
}

bool timescreen_touch(bool down, int x, int y, uint32_t now) {
    if (down) {
        pressed = hit(x, y);
        redraw_pressed(pressed);
        return true;
    }
    int16_t id = pressed;
    pressed = T_NONE;
    redraw_pressed(id);
    if (id == T_NONE || hit(x, y) != id) return true;
    switch (id) {
    case T_BACK: return false;
    case T_SYNC:
        if (!can_sync()) break;
        reload_config();
        if (cfg.have_ssid) ntp_sync_start(&cfg, now);
        break;
    case T_MEASURE:
        if (!can_measure()) break;
        start_measure(now, false);
        break;
    case T_SET:
        if (!can_set()) break;
        if (confirm_tap(&confirm_until, now)) schedule_set();
        break;
    }
    return true;
}

void timescreen_open(const timescreen_io_t *i) {
    io = i;
    open_ = true;
    pressed = T_NONE;
    confirm_until = 0;
    flip_msg[0] = 0;
    reload_config();
    // A sync that ended while the screen was closed: no late sound.
    drawn_ntp = ntp_sync_state();
    snprintf(drawn_ntp_msg, sizeof drawn_ntp_msg, "%s", ntp_sync_message());
    timescreen_redraw();
}

void timescreen_close(void) {
    open_ = false;
    mstate = M_IDLE;
    pending_id = 0;
}
