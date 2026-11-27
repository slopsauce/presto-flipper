#include "gifrec.h"

#include <stdio.h>
#include <string.h>

#include "ms_since.h"
#include "ff.h"
#include "flipper_frame.h"
#include "gif1.h"
#include "screenshot.h"

static bool active;
static FIL file;
static char path[80];
static gif1_t gif;
static int orient;
static uint32_t start_ms, pending_ms, written_cs, last_sync_ms;
static uint8_t pending[RPC_FRAME_BYTES]; // shown since pending_ms, not written yet
static uint8_t shown[RPC_FRAME_BYTES];   // what the GIF canvas shows so far
static bool have_shown;

typedef struct {
    const uint8_t *buf;
} src_t;

static int pixel(int x, int y, void *ctx) {
    const src_t *s = ctx;
    return flipper_pixel(s->buf, x / GIFREC_SCALE, y / GIFREC_SCALE, orient);
}

// Writes `pending`, displayed from pending_ms to end_ms. Delays are derived
// from the total elapsed time so rounding never accumulates.
static bool write_pending(uint32_t end_ms) {
    uint32_t target_cs = ms_since(end_ms, start_ms) / 10;
    uint32_t delay = target_cs > written_cs ? target_cs - written_cs : 0;
    if (delay < 2) delay = 2; // browsers turn 0-1 cs into 10 cs
    if (delay > 65535) delay = 65535;
    written_cs += delay;

    bool vertical = flipper_vertical(orient);
    int lw = vertical ? 64 : 128, lh = vertical ? 128 : 64;
    int x0 = 0, y0 = 0, x1 = lw - 1, y1 = lh - 1;
    if (have_shown) { // bounding box of the changed pixels
        x0 = lw; y0 = lh; x1 = -1; y1 = -1;
        for (int y = 0; y < lh; y++)
            for (int x = 0; x < lw; x++)
                if (flipper_pixel(pending, x, y, orient) != flipper_pixel(shown, x, y, orient)) {
                    if (x < x0) x0 = x;
                    if (x > x1) x1 = x;
                    if (y < y0) y0 = y;
                    if (y > y1) y1 = y;
                }
        if (x1 < 0) x0 = x1 = y0 = y1 = 0; // unchanged: 1 pixel, same value
    }
    src_t s = {pending};
    const int S = GIFREC_SCALE;
    bool ok = gif1_frame(&gif, x0 * S, y0 * S, (x1 - x0 + 1) * S, (y1 - y0 + 1) * S, (uint16_t)delay, pixel, &s);
    memcpy(shown, pending, sizeof shown);
    have_shown = true;
    return ok;
}

static bool finish(uint32_t now_ms, const char *why, char *msg, size_t msg_len) {
    if (!active) return false;
    active = false;
    uint32_t end = now_ms;
    if (ms_since(end, pending_ms) < 100) end = pending_ms + 100; // last frame visible a bit
    bool ok = write_pending(end) && gif1_end(&gif);
    ok = (f_close(&file) == FR_OK) && ok;
    if (!ok) {
        capture_failed();
        snprintf(msg, msg_len, "erreur SD, vidéo incomplète");
        return false;
    }
    snprintf(msg, msg_len, "%s%s", why, capture_short_path(path));
    return true;
}

bool gifrec_start(const uint8_t *frame, int orientation, uint32_t now_ms, char *msg, size_t msg_len) {
    if (active) return true;
    if (!capture_open(&file, "gif", path, sizeof path, msg, msg_len)) return false;
    orient = orientation;
    bool vertical = flipper_vertical(orient);
    if (!gif1_begin(&gif, (vertical ? 64 : 128) * GIFREC_SCALE, (vertical ? 128 : 64) * GIFREC_SCALE,
                    FLIPPER_LCD_OFF_RGB, FLIPPER_LCD_ON_RGB, capture_write, &file)) {
        f_close(&file);
        f_unlink(path);
        capture_failed();
        snprintf(msg, msg_len, "erreur d'écriture SD");
        return false;
    }
    memcpy(pending, frame, sizeof pending);
    have_shown = false;
    start_ms = pending_ms = last_sync_ms = now_ms;
    written_cs = 0;
    active = true;
    snprintf(msg, msg_len, "REC %s", capture_short_path(path));
    return true;
}

bool gifrec_tick(uint32_t now_ms, char *msg, size_t msg_len) {
    if (!active) return false;
    if (ms_since(now_ms, start_ms) >= GIFREC_MAX_MS) {
        finish(now_ms, "max 2 min : ", msg, msg_len);
        return false;
    }
    if (gif.bytes >= GIFREC_MAX_BYTES) {
        finish(now_ms, "max 16 Mo : ", msg, msg_len);
        return false;
    }
    if (ms_since(now_ms, last_sync_ms) >= 5000) { // keep the FAT up to date if power is cut
        f_sync(&file);
        last_sync_ms = now_ms;
    }
    return true;
}

bool gifrec_frame(const uint8_t *frame, int orientation, uint32_t now_ms, char *msg, size_t msg_len) {
    if (!active) return false;
    if (flipper_vertical(orientation) != flipper_vertical(orient)) {
        finish(now_ms, "rotation : ", msg, msg_len);
        return false;
    }
    if (orientation == orient && memcmp(frame, pending, sizeof pending) == 0) return true; // same image
    if (!write_pending(now_ms)) {
        finish(now_ms, "", msg, msg_len);
        return false;
    }
    if (orientation != orient) have_shown = false; // 180° flip: same canvas, full redraw
    orient = orientation;
    memcpy(pending, frame, sizeof pending);
    pending_ms = now_ms;
    return gifrec_tick(now_ms, msg, msg_len);
}

bool gifrec_stop(uint32_t now_ms, char *msg, size_t msg_len) { return finish(now_ms, "", msg, msg_len); }
bool gifrec_active(void) { return active; }
uint32_t gifrec_elapsed_ms(uint32_t now_ms) { return active ? ms_since(now_ms, start_ms) : 0; }
uint32_t gifrec_bytes(void) { return gif.bytes; }
