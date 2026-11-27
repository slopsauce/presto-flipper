#include "screenshot.h"

#include <stdio.h>
#include <string.h>

#include "clock.h"
#include "ff.h"
#include "flipper_frame.h"
#include "png1.h"

#define ROOT "/FlipperScreens"

void sd_forget(void);

static FATFS fs;
static bool mounted;

static bool mount(void) {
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

static bool write_file(const uint8_t *d, uint32_t len, void *ctx) {
    UINT bw;
    return f_write((FIL *)ctx, d, len, &bw) == FR_OK && bw == len;
}

static bool exists(const char *path) {
    FILINFO fi;
    return f_stat(path, &fi) == FR_OK;
}

static bool make_path(char *path, size_t n, char *dir, size_t dn) {
    clock_dt_t dt;
    if (f_mkdir(ROOT) != FR_OK && !exists(ROOT)) return false;
    if (clock_now(&dt)) {
        snprintf(dir, dn, ROOT "/%04u-%02u-%02u", dt.year, dt.month, dt.day);
        if (f_mkdir(dir) != FR_OK && !exists(dir)) return false;
        for (int i = 1; i < 100; i++) {
            if (i == 1) snprintf(path, n, "%s/%02u-%02u-%02u.png", dir, dt.hour, dt.minute, dt.second);
            else snprintf(path, n, "%s/%02u-%02u-%02u-%d.png", dir, dt.hour, dt.minute, dt.second, i);
            if (!exists(path)) return true;
        }
        return false;
    }
    snprintf(dir, dn, ROOT "/sans-date");
    if (f_mkdir(dir) != FR_OK && !exists(dir)) return false;
    for (int i = 1; i < 10000; i++) {
        snprintf(path, n, "%s/capture-%04d.png", dir, i);
        if (!exists(path)) return true;
    }
    return false;
}

static FRESULT save(const uint8_t *frame, int orientation, char *path, size_t pn) {
    char dir[48];
    if (!make_path(path, pn, dir, sizeof dir)) return FR_DENIED;
    FIL f;
    FRESULT r = f_open(&f, path, FA_WRITE | FA_CREATE_NEW);
    if (r != FR_OK) return r;
    src_t s = {frame, orientation};
    bool vertical = flipper_vertical(orientation);
    int w = (vertical ? 64 : 128) * SCREENSHOT_SCALE, h = (vertical ? 128 : 64) * SCREENSHOT_SCALE;
    bool ok = png1_write(w, h, FLIPPER_LCD_OFF_RGB, FLIPPER_LCD_ON_RGB, pixel, &s, write_file, &f);
    r = f_close(&f);
    if (!ok) {
        f_unlink(path);
        return FR_DISK_ERR;
    }
    return r;
}

bool screenshot_save(const uint8_t *frame, int orientation, char *msg, size_t msg_len) {
    char path[80];
    for (int attempt = 0; attempt < 2; attempt++) {
        if (!mount()) {
            unmount();
            if (attempt) {
                snprintf(msg, msg_len, "pas de carte SD lisible");
                return false;
            }
            continue;
        }
        FRESULT r = save(frame, orientation, path, sizeof path);
        if (r == FR_OK) {
            snprintf(msg, msg_len, "%s", path + sizeof ROOT); // without "/FlipperScreens/"
            return true;
        }
        unmount(); // card swapped or removed: remount once
        if (attempt) {
            snprintf(msg, msg_len, "erreur SD (FatFs %d)", (int)r);
            return false;
        }
    }
    return false;
}
