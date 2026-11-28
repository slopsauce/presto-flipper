#include "config.h"

#include <string.h>

#ifndef CONFIG_NO_FATFS
#include "ff.h"
#include "screenshot.h"
#include "usb_disk.h"
#endif

static void defaults(config_t *c) {
    memset(c, 0, sizeof *c);
    strcpy(c->ntp_server, "pool.ntp.org");
    strcpy(c->tz, "UTC0");
}

static bool is_blank(char ch) { return ch == ' ' || ch == '\t' || ch == '\r'; }

static void copy_value(char *dst, size_t n, const char *v, size_t vlen) {
    if (vlen >= n) vlen = n - 1;
    memcpy(dst, v, vlen);
    dst[vlen] = 0;
}

int config_parse(const char *text, size_t len, config_t *c) {
    defaults(c);
    int errors = 0;
    size_t i = 0;
    while (i < len) {
        size_t e = i;
        while (e < len && text[e] != '\n') e++;
        const char *l = text + i, *end = text + e;
        i = e + 1;
        if (end - l >= 3 && (unsigned char)l[0] == 0xEF && (unsigned char)l[1] == 0xBB && (unsigned char)l[2] == 0xBF)
            l += 3; // UTF-8 BOM (TextEdit, Notepad)
        while (l < end && is_blank(*l)) l++;
        if (l == end || *l == '#' || *l == ';') continue;
        const char *eq = memchr(l, '=', (size_t)(end - l));
        if (!eq) {
            errors++;
            continue;
        }
        const char *k = l, *ke = eq;
        while (ke > k && is_blank(ke[-1])) ke--;
        const char *v = eq + 1;
        while (v < end && is_blank(*v)) v++;
        size_t klen = (size_t)(ke - k);
        bool password = klen == 13 && !memcmp(k, "wifi_password", 13);
        const char *ve = v;
        if (password) ve = end; // may contain '#' or ';'
        else
            while (ve < end && *ve != '#' && *ve != ';') ve++;
        while (ve > v && is_blank(ve[-1])) ve--;
        size_t vlen = (size_t)(ve - v);
#define KEY(name) (klen == sizeof name - 1 && !memcmp(k, name, klen))
        if (KEY("wifi_ssid")) copy_value(c->wifi_ssid, sizeof c->wifi_ssid, v, vlen);
        else if (password) copy_value(c->wifi_password, sizeof c->wifi_password, v, vlen);
        else if (KEY("wifi_country")) copy_value(c->wifi_country, sizeof c->wifi_country, v, vlen);
        else if (KEY("ntp_server")) {
            if (vlen) copy_value(c->ntp_server, sizeof c->ntp_server, v, vlen);
        } else if (KEY("tz")) {
            if (vlen) copy_value(c->tz, sizeof c->tz, v, vlen);
        }
#undef KEY
    }
    c->have_ssid = c->wifi_ssid[0] != 0;
    c->bad_lines = errors;
    return errors;
}

#ifndef CONFIG_NO_FATFS
bool config_load(config_t *c) {
    defaults(c);
    if (usbdisk_lent() || !capture_mount()) return false;
    FIL f;
    if (f_open(&f, CONFIG_PATH, FA_READ) != FR_OK) return false;
    static char buf[1024];
    UINT n = 0;
    FRESULT r = f_read(&f, buf, sizeof buf, &n);
    f_close(&f);
    if (r != FR_OK) return false;
    config_parse(buf, n, c);
    return true;
}
#endif
