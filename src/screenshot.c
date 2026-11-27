#include "screenshot.h"

#include <stdio.h>
#include <string.h>

#include "clock.h"
#include "ff.h"
#include "flipper_frame.h"
#include "png1.h"
#include "usb_disk.h"

#define ROOT "/FlipperScreens"

void sd_forget(void);

static FATFS fs;
static bool mounted;

static bool mount(void) {
    if (usbdisk_lent()) return false; // the computer owns the card
    if (mounted) return true;
    mounted = f_mount(&fs, "", 1) == FR_OK;
    return mounted;
}

static void unmount(void) {
    f_mount(NULL, "", 0);
    sd_forget();
    mounted = false;
}

DWORD get_fattime(void) {
    clock_dt_t dt;
    if (!clock_now(&dt) || dt.year < 1980) return (DWORD)(46u << 25 | 1u << 21 | 1u << 16); // 2026-01-01
    return (DWORD)(dt.year - 1980) << 25 | (DWORD)dt.month << 21 | (DWORD)dt.day << 16 |
           (DWORD)dt.hour << 11 | (DWORD)dt.minute << 5 | (DWORD)(dt.second / 2);
}

typedef struct {
    const uint8_t *frame;
    int orientation;
} src_t;

static int pixel(int x, int y, void *ctx) {
    const src_t *s = ctx;
    return flipper_pixel(s->frame, x / SCREENSHOT_SCALE, y / SCREENSHOT_SCALE, s->orientation);
}

static bool exists(const char *path) {
    FILINFO fi;
    return f_stat(path, &fi) == FR_OK;
}

static bool make_path(char *path, size_t n, char *dir, size_t dn, const char *ext) {
    clock_dt_t dt;
    if (f_mkdir(ROOT) != FR_OK && !exists(ROOT)) return false;
    if (clock_now(&dt)) {
        snprintf(dir, dn, ROOT "/%04u-%02u-%02u", dt.year, dt.month, dt.day);
        if (f_mkdir(dir) != FR_OK && !exists(dir)) return false;
        for (int i = 1; i < 100; i++) {
            if (i == 1) snprintf(path, n, "%s/%02u-%02u-%02u.%s", dir, dt.hour, dt.minute, dt.second, ext);
            else snprintf(path, n, "%s/%02u-%02u-%02u-%d.%s", dir, dt.hour, dt.minute, dt.second, i, ext);
            if (!exists(path)) return true;
        }
        return false;
    }
    snprintf(dir, dn, ROOT "/sans-date");
    if (f_mkdir(dir) != FR_OK && !exists(dir)) return false;
    for (int i = 1; i < 10000; i++) {
        snprintf(path, n, "%s/capture-%04d.%s", dir, i, ext);
        if (!exists(path)) return true;
    }
    return false;
}

bool capture_open(FIL *f, const char *ext, char *path, size_t pn, char *msg, size_t msg_len) {
    if (usbdisk_lent()) { // never touch the card (nor reset its driver) while lent
        snprintf(msg, msg_len, "carte SD prêtée à l'ordinateur");
        return false;
    }
    for (int attempt = 0; attempt < 2; attempt++) {
        if (mount()) {
            char dir[48];
            FRESULT r = FR_DENIED;
            if (make_path(path, pn, dir, sizeof dir, ext)) r = f_open(f, path, FA_WRITE | FA_CREATE_NEW);
            if (r == FR_OK) return true;
            if (attempt) {
                snprintf(msg, msg_len, "erreur SD (FatFs %d)", (int)r);
                return false;
            }
        } else if (usbdisk_lent()) {
            snprintf(msg, msg_len, "carte SD prêtée à l'ordinateur");
            return false;
        } else if (attempt) {
            snprintf(msg, msg_len, "pas de carte SD lisible");
            return false;
        }
        unmount(); // card swapped or removed: remount once
    }
    return false;
}

bool capture_write(const uint8_t *d, uint32_t len, void *ctx) {
    UINT bw;
    return f_write((FIL *)ctx, d, len, &bw) == FR_OK && bw == len;
}

const char *capture_short_path(const char *path) { return path + sizeof ROOT; } // drop "/FlipperScreens/"

void capture_failed(void) {
    if (!usbdisk_lent()) unmount();
}

void capture_release(void) {
    if (mounted) f_mount(NULL, "", 0);
    mounted = false;
}

bool capture_mount(void) {
    if (usbdisk_lent()) return false;
    if (mount()) return true;
    unmount();
    return mount();
}

bool screenshot_save(const uint8_t *frame, int orientation, char *msg, size_t msg_len) {
    char path[80];
    FIL f;
    if (!capture_open(&f, "png", path, sizeof path, msg, msg_len)) return false;
    src_t s = {frame, orientation};
    bool vertical = flipper_vertical(orientation);
    int w = (vertical ? 64 : 128) * SCREENSHOT_SCALE, h = (vertical ? 128 : 64) * SCREENSHOT_SCALE;
    bool ok = png1_write(w, h, FLIPPER_LCD_OFF_RGB, FLIPPER_LCD_ON_RGB, pixel, &s, capture_write, &f);
    ok = (f_close(&f) == FR_OK) && ok;
    if (!ok) {
        f_unlink(path);
        capture_failed();
        snprintf(msg, msg_len, "erreur d'écriture SD");
        return false;
    }
    snprintf(msg, msg_len, "%s", capture_short_path(path));
    return true;
}
