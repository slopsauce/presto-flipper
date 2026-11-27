#include "gallery.h"

#include <stdio.h>
#include <string.h>

#include "buzzer.h"
#include "display.h"
#include "ff.h"
#include "gfx.h"
#include "imgread.h"
#include "screenshot.h"
#include "ui_common.h"
#include "usb_disk.h"
#include "util.h"

#define MAX_ENTRIES 128
#define NAME_LEN 40
#define ROWS 6
#define ROW_Y 60
#define ROW_H 56

enum {
    G_NONE = -1,
    G_BACK = 100, G_PGUP, G_PGDN, G_PREV, G_NEXT, G_PLAY, G_RESTART, G_DELETE, G_USB, G_TAKEBACK,
    G_ROW0 = 200,
};

typedef enum { LV_FOLDERS, LV_FILES, LV_VIEW } level_t;

static level_t level;
static char names[MAX_ENTRIES][NAME_LEN];
static uint32_t sizes[MAX_ENTRIES];
static int count, first; // list contents and first visible row
static bool truncated;
static char folder[NAME_LEN];
static char message[64]; // shown instead of an empty list

// viewer
static int current = -1;
static FIL vf;
static bool vf_open, is_gif, playing, view_ok;
static bitimg_t img;
static uint8_t canvas[IMG_CANVAS_BYTES];
static gifr_t gif;
static uint32_t next_frame_ms, gif_cs, gif_total_cs;
static char view_err[64];
static uint32_t confirm_until;

static int16_t pressed = G_NONE;

static const button_t back_btn = {372, 8, 100, 44, G_BACK, "Retour"};
// In the viewer the image box sits right under a 28 px title bar (same layout
// as the live mirror), so Retour moves down with the other buttons.
static const button_t view_back_btn = {172, 404, 110, 60, G_BACK, "Retour"};
static const button_t pgup_btn = {16, 410, 100, 56, G_PGUP, "^"};
static const button_t pgdn_btn = {126, 410, 100, 56, G_PGDN, "v"};
static const button_t usb_btn = {330, 410, 134, 56, G_USB, "USB"};
static const button_t takeback_btn = {100, 360, 280, 64, G_TAKEBACK, NULL};
static char usb_msg[64];
static uint32_t takeback_confirm_until, usb_stats_drawn;
static const button_t view_btns[] = {
    {12, 262, 110, 72, G_PREV, "Préc."},   {132, 262, 150, 72, G_PLAY, NULL},
    {292, 262, 110, 72, G_NEXT, "Suiv."},  {12, 350, 150, 60, G_RESTART, "Début"},
    {292, 404, 180, 60, G_DELETE, NULL},
};
#define N_VIEW (int)(sizeof view_btns / sizeof view_btns[0])

static const note_t SND_ERR[] = {{220, 200}, {0, 0}};
static const note_t SND_DEL[] = {{660, 60}, {440, 90}, {0, 0}};

// ------------------------------------------------------------------ listing

static bool is_gif_name(const char *name) { return ends_with_ci(name, ".gif"); }

// Path of an entry of the current folder (name NULL: the folder itself).
static void entry_path(char *path, size_t n, const char *name) {
    if (name) snprintf(path, n, CAPTURE_ROOT "/%s/%s", folder, name);
    else snprintf(path, n, CAPTURE_ROOT "/%s", folder);
}

// "1,5 s" from centiseconds.
static void fmt_seconds(char *s, size_t n, uint32_t cs) {
    snprintf(s, n, "%lu,%lu s", (unsigned long)(cs / 100), (unsigned long)(cs / 10 % 10));
}

// Display time of the current GIF frame: 0-1 cs means 10 cs (browsers' rule).
static uint32_t gif_frame_ms(void) { return (gif.delay_cs < 2 ? 10 : gif.delay_cs) * 10u; }

static void load_list(void) {
    count = first = 0;
    truncated = false;
    message[0] = 0;
    if (!capture_mount()) {
        snprintf(message, sizeof message, "Pas de carte SD lisible.");
        return;
    }
    char path[80];
    if (level == LV_FOLDERS) snprintf(path, sizeof path, CAPTURE_ROOT);
    else entry_path(path, sizeof path, NULL);
    DIR dir;
    if (f_opendir(&dir, path) != FR_OK) {
        snprintf(message, sizeof message, level == LV_FOLDERS ? "Aucune capture pour l'instant." : "Dossier illisible.");
        return;
    }
    FILINFO fi;
    while (f_readdir(&dir, &fi) == FR_OK && fi.fname[0]) {
        if (fi.fname[0] == '.') continue;
        bool is_dir = fi.fattrib & AM_DIR;
        if (level == LV_FOLDERS ? !is_dir : (is_dir || !(ends_with_ci(fi.fname, ".png") || is_gif_name(fi.fname))))
            continue;
        size_t len = strlen(fi.fname);
        if (len >= NAME_LEN) continue;
        if (count == MAX_ENTRIES) {
            truncated = true;
            break;
        }
        // insertion, newest first (names are dates / times)
        int i = count++;
        while (i > 0 && strcmp(names[i - 1], fi.fname) < 0) {
            memcpy(names[i], names[i - 1], NAME_LEN);
            sizes[i] = sizes[i - 1];
            i--;
        }
        memcpy(names[i], fi.fname, len + 1); // len < NAME_LEN, checked above
        sizes[i] = (uint32_t)fi.fsize;
    }
    f_closedir(&dir);
    if (!count) snprintf(message, sizeof message, level == LV_FOLDERS ? "Aucune capture pour l'instant." : "Dossier vide.");
}

// ------------------------------------------------------------------ drawing

// Folder chosen in the list: show its files.
static void enter_folder(const char *name) {
    snprintf(folder, sizeof folder, "%s", name);
    level = LV_FILES;
    load_list();
}

static void draw_header(const char *title, int scale) {
    gfx_fill(0, 0, DISP_W, 56, C_PANEL);
    gfx_text(16, 28 - 8 * scale, title, scale, C_FG, -1);
    ui_draw_button(&back_btn, pressed == G_BACK);
}

static void draw_row(int i) {
    int r = i - first;
    char s[24] = "";
    if (level == LV_FILES)
        snprintf(s, sizeof s, "%s  %lu Ko", is_gif_name(names[i]) ? "GIF" : "PNG", (unsigned long)kib_ceil(sizes[i]));
    ui_draw_row(ROW_Y + r * ROW_H, ROW_H - 6, pressed == G_ROW0 + r, names[i], s[0] ? s : NULL, C_DIM, NULL, 0);
}

static void draw_list_screen(void) {
    gfx_fill(0, 0, DISP_W, DISP_H, C_BG);
    char title[64];
    if (level == LV_FOLDERS) snprintf(title, sizeof title, "Galerie");
    else snprintf(title, sizeof title, "%s", folder);
    draw_header(title, 2);
    ui_draw_button(&usb_btn, pressed == G_USB);
    if (usb_msg[0]) gfx_text_centered(0, 388, DISP_W, usb_msg, 1, C_RED, -1);
    if (!count) {
        gfx_text_centered(0, 200, DISP_W, message, 1, C_DIM, -1);
        return;
    }
    for (int i = first; i < count && i < first + ROWS; i++) draw_row(i);
    ui_draw_button(&pgup_btn, pressed == G_PGUP);
    ui_draw_button(&pgdn_btn, pressed == G_PGDN);
    char s[40];
    snprintf(s, sizeof s, "%d-%d / %d%s", first + 1, first + ROWS < count ? first + ROWS : count, count,
             truncated ? "+" : "");
    gfx_text(236, 430, s, 1, C_DIM, -1);
}

static void draw_usb_stats(void) {
    uint32_t mb, rd, wr, err, hit;
    usbdisk_stats(&mb, &rd, &wr, &err, &hit);
    char s[112];
    snprintf(s, sizeof s, "%lu Mo  lus %lu Ko (anticipés %lu%%)  écrits %lu Ko  err %lu", (unsigned long)mb,
             (unsigned long)rd, (unsigned long)hit, (unsigned long)wr, (unsigned long)err);
    gfx_fill(0, 286, DISP_W, 20, C_BG);
    gfx_text_centered(0, 288, DISP_W, s, 1, err ? C_RED : C_DIM, -1);
}

// While the card is lent to the computer.
static void draw_usb_screen(void) {
    gfx_fill(0, 0, DISP_W, DISP_H, C_BG);
    draw_header("Galerie", 2);
    gfx_text_centered(0, 110, DISP_W, "Carte SD prêtée", 2, C_ACCENT, -1);
    gfx_text_centered(0, 146, DISP_W, "à l'ordinateur", 2, C_ACCENT, -1);
    gfx_text_centered(0, 200, DISP_W, "Elle apparaît comme une clé USB (Presto microSD).", 1, C_FG, -1);
    gfx_text_centered(0, 222, DISP_W, "Éjecte-la dans le Finder : le Presto la reprend", 1, C_DIM, -1);
    gfx_text_centered(0, 240, DISP_W, "tout seul. Captures et galerie en pause d'ici là.", 1, C_DIM, -1);
    draw_usb_stats();
    button_t b = takeback_btn;
    bool confirm = takeback_confirm_until != 0;
    b.label = confirm ? "Sans éjecter ? Confirmer" : "Reprendre la carte";
    ui_draw_button_colored(&b, pressed == G_TAKEBACK, confirm ? C_RED : C_FG);
}

// Fits the canvas into the LCD box, nearest neighbour, centred. Our files are
// x4 bitmaps of the 128x64 screen, so this lands exactly on x3 (or x1.5 for
// portrait), like the live mirror.
// Each pixel of the box is written once, with its final colour, after the
// scanout has left the box: GIF frames neither flicker nor tear.
#define INFO_Y (LCD_Y + LCD_H + 6) // 232: below the bezel
#define INFO_H 26

static int img_pixel(int x, int y, void *ctx) { return bitimg_get((const bitimg_t *)ctx, x, y); }

static void draw_image(void) {
    const int bx = BEZEL_X, by = BEZEL_Y, bw = BEZEL_W, bh = BEZEL_H;
    if (!view_ok) {
        gfx_fill(bx, by, bw, bh, C_BEZEL);
        gfx_fill(LCD_X, LCD_Y, LCD_W, LCD_H, C_BG);
        gfx_text_centered(LCD_X, LCD_Y + LCD_H / 2 - 8, LCD_W, view_err, 1, C_RED, -1);
        return;
    }
    int tw, th;
    if ((uint32_t)img.w * LCD_H <= (uint32_t)LCD_W * img.h) {
        th = LCD_H;
        tw = img.w * LCD_H / img.h;
    } else {
        tw = LCD_W;
        th = img.h * LCD_W / img.w;
    }
    if (tw < 1) tw = 1;
    if (th < 1) th = 1;
    int ox = LCD_X + (LCD_W - tw) / 2, oy = LCD_Y + (LCD_H - th) / 2;
    display_wait_scan_outside(by, INFO_Y + INFO_H); // the info line is redrawn right after
    gfx_fill(bx, by, bw, oy - by, C_BEZEL);
    gfx_fill(bx, oy + th, bw, by + bh - oy - th, C_BEZEL);
    gfx_fill(bx, oy, ox - bx, th, C_BEZEL);
    gfx_fill(ox + tw, oy, bx + bw - ox - tw, th, C_BEZEL);
    ui_blit_scaled(ox, oy, tw, th, img.w, img.h, img_pixel, &img, C_IMG0, C_IMG1);
}

static void draw_info(void) {
    char s[96] = "", t[16], total[24] = ""; // worst case 74 bytes
    if (view_ok && is_gif) {
        fmt_seconds(t, sizeof t, gif_cs);
        if (gif_total_cs) {
            char tt[16];
            fmt_seconds(tt, sizeof tt, gif_total_cs);
            snprintf(total, sizeof total, " / %s", tt);
        }
        snprintf(s, sizeof s, "GIF %ux%u  image %lu  %s%s", img.w, img.h, (unsigned long)gif.frame + 1, t, total);
    } else if (view_ok) {
        snprintf(s, sizeof s, "PNG %ux%u  %lu Ko", img.w, img.h, (unsigned long)kib_ceil(sizes[current]));
    }
    // Opaque text and fills around it, never over it: no blank flash between
    // two GIF frames. Rows INFO_Y..INFO_Y+INFO_H-1, just below the bezel.
    int w = gfx_text_width(s, 1), x = (DISP_W - w) / 2, top, h;
    gfx_text_box(1, &top, &h);
    int ty = INFO_Y + 4; // text cell
    gfx_fill(0, INFO_Y, x, INFO_H, C_BG);
    gfx_fill(x + w, INFO_Y, DISP_W - x - w, INFO_H, C_BG);
    gfx_fill(x, INFO_Y, w, ty + top - INFO_Y, C_BG);
    gfx_fill(x, ty + top + h, w, INFO_Y + INFO_H - (ty + top + h), C_BG);
    if (w) gfx_text(x, ty, s, 1, C_DIM, C_BG);
}

// Lecture/Pause and Début exist only for a GIF that opened.
static bool gif_controls(void) { return is_gif && view_ok; }

static void draw_view_button(const button_t *b) {
    button_t t = *b;
    bool down = pressed == b->id;
    if ((b->id == G_PLAY || b->id == G_RESTART) && !gif_controls()) { // nothing to play: empty slot
        gfx_fill(b->x, b->y, b->w, b->h, C_BG);
        return;
    }
    if (b->id == G_PLAY) {
        t.label = playing ? "Pause" : "Lecture";
    } else if (b->id == G_DELETE) {
        bool confirm = confirm_until != 0;
        t.label = confirm ? "Confirmer ?" : "Supprimer";
        ui_draw_button_colored(&t, down, confirm ? C_RED : C_DIM);
        return;
    }
    ui_draw_button(&t, down);
}

// The image, its info line under the bezel (one scanout wait for both).
static void draw_frame(void) {
    draw_image();
    draw_info();
}

static void draw_view_screen(void) {
    gfx_fill(0, 0, DISP_W, DISP_H, C_BG);
    char title[80];
    snprintf(title, sizeof title, "%s/%s", folder, names[current]);
    gfx_fill(0, 0, DISP_W, TITLE_BAR_H, C_PANEL);
    gfx_text(12, 6, title, 1, C_FG, -1);
    snprintf(title, sizeof title, "%d / %d", current + 1, count);
    gfx_text_right(DISP_W - 12, 6, title, 1, C_DIM, -1);
    ui_draw_button(&view_back_btn, pressed == G_BACK);
    draw_frame();
    for (int i = 0; i < N_VIEW; i++) draw_view_button(&view_btns[i]);
}

void gallery_redraw(void) {
    if (usbdisk_lent()) draw_usb_screen();
    else if (level == LV_VIEW) draw_view_screen();
    else draw_list_screen();
}

// ------------------------------------------------------------------- viewer

void gallery_close(void) {
    if (vf_open) f_close(&vf);
    vf_open = false;
    playing = false;
}

static void open_current(uint32_t now) {
    gallery_close();
    view_ok = false;
    view_err[0] = 0;
    confirm_until = 0;
    gif_cs = gif_total_cs = 0;
    char path[96];
    entry_path(path, sizeof path, names[current]);
    is_gif = is_gif_name(names[current]);
    if (f_open(&vf, path, FA_READ) != FR_OK) {
        capture_failed();
        snprintf(view_err, sizeof view_err, "fichier illisible");
        return;
    }
    vf_open = true;
    if (is_gif) {
        if (gif_open(&gif, &vf, &img, canvas, view_err, sizeof view_err) &&
            gif_next(&gif, view_err, sizeof view_err) == 1) {
            view_ok = true;
            playing = true;
            gif_cs = 0;
            next_frame_ms = now + gif_frame_ms();
        } else if (!view_err[0]) {
            snprintf(view_err, sizeof view_err, "GIF vide");
        }
    } else {
        view_ok = png_read(&vf, &img, canvas, view_err, sizeof view_err);
        gallery_close(); // the whole image is in the canvas
    }
    if (view_ok) {
        display_set_palette(C_IMG0, img.pal[0]);
        display_set_palette(C_IMG1, img.pal[1]);
    }
}

static void delete_current(uint32_t now) {
    gallery_close();
    char path[96];
    entry_path(path, sizeof path, names[current]);
    if (f_unlink(path) != FR_OK) {
        buzzer_play(SND_ERR);
        snprintf(view_err, sizeof view_err, "suppression impossible");
        view_ok = false;
        return;
    }
    buzzer_play(SND_DEL);
    for (int i = current; i < count - 1; i++) {
        memcpy(names[i], names[i + 1], NAME_LEN);
        sizes[i] = sizes[i + 1];
    }
    count--;
    if (count == 0) { // folder now empty: remove it and go back to the dates
        entry_path(path, sizeof path, NULL);
        f_unlink(path);
        level = LV_FOLDERS;
        load_list();
        return;
    }
    if (current >= count) current = count - 1;
    open_current(now);
}

void gallery_tick(uint32_t now) {
    if (usbdisk_lent()) {
        if (ms_since(now, usb_stats_drawn) >= 500) {
            usb_stats_drawn = now;
            draw_usb_stats();
        }
        if (confirm_expired(&takeback_confirm_until, now)) draw_usb_screen();
        return;
    }
    if (level != LV_VIEW) return;
    if (confirm_expired(&confirm_until, now)) draw_view_button(&view_btns[N_VIEW - 1]);
    if (!playing || !vf_open || !ms_reached(now, next_frame_ms)) return;
    int r = gif_next(&gif, view_err, sizeof view_err);
    if (r == 0) { // end: loop
        if (!gif_total_cs) gif_total_cs = gif_cs + gif.delay_cs;
        gif_rewind(&gif);
        gif_cs = 0;
        r = gif_next(&gif, view_err, sizeof view_err);
    } else if (r == 1) {
        gif_cs += gif.delay_cs; // time at which this frame starts... approximately
    }
    if (r != 1) {
        view_ok = false;
        playing = false;
        draw_frame();
        return;
    }
    next_frame_ms += gif_frame_ms();
    if (ms_since(now, next_frame_ms) > 500) next_frame_ms = now + gif_frame_ms(); // too slow: resync
    draw_frame();
}

// -------------------------------------------------------------------- input

static int16_t hit(int x, int y) {
    if (usbdisk_lent()) {
        if (button_hit(&back_btn, x, y)) return G_BACK;
        if (button_hit(&takeback_btn, x, y)) return G_TAKEBACK;
        return G_NONE;
    }
    if (button_hit(level == LV_VIEW ? &view_back_btn : &back_btn, x, y)) return G_BACK;
    if (level != LV_VIEW && button_hit(&usb_btn, x, y)) return G_USB;
    if (level == LV_VIEW) {
        for (int i = 0; i < N_VIEW; i++)
            if (button_hit(&view_btns[i], x, y)) {
                int id = view_btns[i].id;
                if ((id == G_PLAY || id == G_RESTART) && !gif_controls()) return G_NONE;
                return (int16_t)id;
            }
        return G_NONE;
    }
    if (count && button_hit(&pgup_btn, x, y)) return G_PGUP;
    if (count && button_hit(&pgdn_btn, x, y)) return G_PGDN;
    for (int r = 0; r < ROWS && first + r < count; r++)
        if (row_hit(ROW_Y + r * ROW_H, ROW_H - 6, x, y)) return (int16_t)(G_ROW0 + r);
    return G_NONE;
}

static void redraw_pressed(int16_t id) {
    if (usbdisk_lent()) {
        if (id == G_BACK) ui_draw_button(&back_btn, pressed == G_BACK);
        else draw_usb_screen();
        return;
    }
    if (id == G_USB) ui_draw_button(&usb_btn, pressed == G_USB);
    else if (id == G_BACK) ui_draw_button(level == LV_VIEW ? &view_back_btn : &back_btn, pressed == G_BACK);
    else if (id == G_PGUP) ui_draw_button(&pgup_btn, pressed == G_PGUP);
    else if (id == G_PGDN) ui_draw_button(&pgdn_btn, pressed == G_PGDN);
    else if (id >= G_ROW0) draw_row(first + id - G_ROW0);
    else
        for (int i = 0; i < N_VIEW; i++)
            if (view_btns[i].id == id) draw_view_button(&view_btns[i]);
}

bool gallery_touch(bool down, int x, int y, uint32_t now) {
    if (down) {
        pressed = hit(x, y);
        if (pressed != G_NONE) redraw_pressed(pressed);
        return true;
    }
    int16_t id = pressed;
    pressed = G_NONE;
    if (id == G_NONE) return true;
    redraw_pressed(id);

    if (usbdisk_lent()) {
        if (id == G_BACK) return false; // leave the gallery, the card stays lent
        if (id == G_TAKEBACK) {
            if (!confirm_tap(&takeback_confirm_until, now)) {
                draw_usb_screen();
            } else {
                usbdisk_take_back();
                level = LV_FOLDERS;
                load_list();
                gallery_redraw();
            }
        }
        return true;
    }

    switch (id) {
    case G_USB:
        gallery_close();
        switch (usbdisk_lend()) {
        case USBDISK_OK:
            usb_msg[0] = 0;
            takeback_confirm_until = 0;
            break;
        case USBDISK_NO_HOST: snprintf(usb_msg, sizeof usb_msg, "Branche le Presto à un ordinateur en USB."); break;
        default: snprintf(usb_msg, sizeof usb_msg, "Pas de carte SD utilisable."); break;
        }
        gallery_redraw();
        break;
    case G_BACK:
        if (level == LV_VIEW) {
            gallery_close();
            level = LV_FILES;
            int keep = current;
            load_list();
            first = keep - keep % ROWS;
            if (first >= count) first = 0;
        } else if (level == LV_FILES) {
            level = LV_FOLDERS;
            load_list();
        } else {
            return false; // leave the gallery
        }
        gallery_redraw();
        break;
    case G_PGUP:
        if (first > 0) first -= ROWS;
        if (first < 0) first = 0;
        draw_list_screen();
        break;
    case G_PGDN:
        if (first + ROWS < count) first += ROWS;
        draw_list_screen();
        break;
    case G_PREV:
    case G_NEXT:
        current = (current + (id == G_NEXT ? 1 : count - 1)) % count;
        open_current(now);
        draw_view_screen();
        break;
    case G_PLAY:
        playing = !playing;
        if (playing) next_frame_ms = now;
        draw_view_button(&view_btns[1]);
        break;
    case G_RESTART:
        gif_rewind(&gif);
        gif_cs = 0;
        if (gif_next(&gif, view_err, sizeof view_err) == 1) {
            next_frame_ms = now + gif_frame_ms();
            draw_frame();
        }
        break;
    case G_DELETE: // second tap within 3 s deletes
        if (!confirm_tap(&confirm_until, now)) {
            draw_view_button(&view_btns[N_VIEW - 1]);
        } else {
            delete_current(now);
            gallery_redraw();
        }
        break;
    default:
        if (id >= G_ROW0) {
            int i = first + id - G_ROW0;
            if (level == LV_FOLDERS) {
                enter_folder(names[i]);
            } else {
                level = LV_VIEW;
                current = i;
                open_current(now);
            }
            gallery_redraw();
        }
        break;
    }
    return true;
}

void gallery_open(void) {
    gallery_close();
    usb_msg[0] = 0;
    level = LV_FOLDERS;
    pressed = G_NONE;
    load_list();
    // Single date folder: open it directly.
    if (count == 1) enter_folder(names[0]);
    gallery_redraw();
}
