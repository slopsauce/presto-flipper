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

static bool ends_with(const char *s, const char *ext) {
    size_t n = strlen(s), m = strlen(ext);
    if (n < m) return false;
    for (size_t i = 0; i < m; i++) {
        char c = s[n - m + i];
        if (c >= 'A' && c <= 'Z') c += 32;
        if (c != ext[i]) return false;
    }
    return true;
}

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
    else snprintf(path, sizeof path, CAPTURE_ROOT "/%s", folder);
    DIR dir;
    if (f_opendir(&dir, path) != FR_OK) {
        snprintf(message, sizeof message, level == LV_FOLDERS ? "Aucune capture pour l'instant." : "Dossier illisible.");
        return;
    }
    FILINFO fi;
    while (f_readdir(&dir, &fi) == FR_OK && fi.fname[0]) {
        if (fi.fname[0] == '.') continue;
        bool is_dir = fi.fattrib & AM_DIR;
        if (level == LV_FOLDERS ? !is_dir : (is_dir || !(ends_with(fi.fname, ".png") || ends_with(fi.fname, ".gif"))))
            continue;
        if (strlen(fi.fname) >= NAME_LEN) continue;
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
        snprintf(names[i], NAME_LEN, "%s", fi.fname);
        sizes[i] = (uint32_t)fi.fsize;
    }
    f_closedir(&dir);
    if (!count) snprintf(message, sizeof message, level == LV_FOLDERS ? "Aucune capture pour l'instant." : "Dossier vide.");
}

// ------------------------------------------------------------------ drawing

static void draw_header(const char *title, int scale) {
    gfx_fill(0, 0, DISP_W, 56, C_PANEL);
    gfx_text(16, 28 - 8 * scale, title, scale, C_FG, -1);
    ui_draw_button(&back_btn, pressed == G_BACK);
}

static void draw_row(int i) {
    int r = i - first, y = ROW_Y + r * ROW_H;
    bool down = pressed == G_ROW0 + r;
    gfx_fill(16, y, DISP_W - 32, ROW_H - 6, down ? C_BTN_HI : C_PANEL);
    uint8_t fg = down ? C_BG : C_FG;
    gfx_text(28, y + 9, names[i], 2, fg, -1);
    if (level == LV_FILES) {
        char s[24];
        const char *kind = ends_with(names[i], ".gif") ? "GIF" : "PNG";
        snprintf(s, sizeof s, "%s  %lu Ko", kind, (unsigned long)((sizes[i] + 1023) / 1024));
        gfx_text(DISP_W - 28 - gfx_text_width(s, 1), y + 17, s, 1, down ? C_BG : C_DIM, -1);
    }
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
    char s[64];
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

static void draw_image(void) {
    const int bx = LCD_X - 8, by = LCD_Y - 6, bw = LCD_W + 16, bh = LCD_H + 12;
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
    static uint16_t xmap[LCD_W];
    for (int tx = 0; tx < tw; tx++) xmap[tx] = (uint16_t)((2 * tx + 1) * img.w / (2 * tw));
    static uint8_t line[LCD_W];
    uint8_t *fb = display_fb();
    int built = -1;
    display_wait_scan_outside(by, INFO_Y + INFO_H); // the info line is redrawn right after
    gfx_fill(bx, by, bw, oy - by, C_BEZEL);
    gfx_fill(bx, oy + th, bw, by + bh - oy - th, C_BEZEL);
    gfx_fill(bx, oy, ox - bx, th, C_BEZEL);
    gfx_fill(ox + tw, oy, bx + bw - ox - tw, th, C_BEZEL);
    for (int ty = 0; ty < th; ty++) {
        int sy = (2 * ty + 1) * img.h / (2 * th);
        if (sy != built) {
            for (int tx = 0; tx < tw; tx++) line[tx] = bitimg_get(&img, xmap[tx], sy) ? C_IMG1 : C_IMG0;
            built = sy;
        }
        memcpy(fb + (oy + ty) * DISP_W + ox, line, (size_t)tw);
    }
}

static void draw_info(void) {
    char s[64];
    if (!view_ok) s[0] = 0;
    else if (is_gif)
        snprintf(s, sizeof s, "GIF %ux%u  image %lu  %lu,%lu s%s", img.w, img.h, (unsigned long)gif.frame + 1,
                 (unsigned long)(gif_cs / 100), (unsigned long)(gif_cs / 10 % 10), gif_total_cs ? "" : "");
    else snprintf(s, sizeof s, "PNG %ux%u  %lu Ko", img.w, img.h, (unsigned long)((sizes[current] + 1023) / 1024));
    if (is_gif && gif_total_cs)
        snprintf(s + strlen(s), sizeof s - strlen(s), " / %lu,%lu s", (unsigned long)(gif_total_cs / 100),
                 (unsigned long)(gif_total_cs / 10 % 10));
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

static void draw_view_button(const button_t *b) {
    button_t t = *b;
    bool down = pressed == b->id;
    if (b->id == G_PLAY) {
        if (!is_gif || !view_ok) { // nothing to play: empty slot
            gfx_fill(b->x, b->y, b->w, b->h, C_BG);
            return;
        }
        t.label = playing ? "Pause" : "Lecture";
    } else if (b->id == G_RESTART && (!is_gif || !view_ok)) {
        gfx_fill(b->x, b->y, b->w, b->h, C_BG);
        return;
    } else if (b->id == G_DELETE) {
        bool confirm = confirm_until != 0;
        t.label = confirm ? "Confirmer ?" : "Supprimer";
        ui_draw_button_colored(&t, down, confirm ? C_RED : C_DIM);
        return;
    }
    ui_draw_button(&t, down);
}

static void draw_view_screen(void) {
    gfx_fill(0, 0, DISP_W, DISP_H, C_BG);
    char title[80];
    snprintf(title, sizeof title, "%s/%s", folder, names[current]);
    gfx_fill(0, 0, DISP_W, 28, C_PANEL);
    gfx_text(12, 6, title, 1, C_FG, -1);
    snprintf(title, sizeof title, "%d / %d", current + 1, count);
    gfx_text(DISP_W - 12 - gfx_text_width(title, 1), 6, title, 1, C_DIM, -1);
    ui_draw_button(&view_back_btn, pressed == G_BACK);
    draw_image();
    draw_info();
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
    snprintf(path, sizeof path, CAPTURE_ROOT "/%s/%s", folder, names[current]);
    is_gif = ends_with(names[current], ".gif");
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
            next_frame_ms = now + (gif.delay_cs < 2 ? 10 : gif.delay_cs) * 10;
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
    snprintf(path, sizeof path, CAPTURE_ROOT "/%s/%s", folder, names[current]);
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
        snprintf(path, sizeof path, CAPTURE_ROOT "/%s", folder);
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
        if ((int32_t)(now - usb_stats_drawn) >= 500) {
            usb_stats_drawn = now;
            draw_usb_stats();
        }
        if (takeback_confirm_until && (int32_t)(now - takeback_confirm_until) >= 0) {
            takeback_confirm_until = 0;
            draw_usb_screen();
        }
        return;
    }
    if (level != LV_VIEW) return;
    if (confirm_until && (int32_t)(now - confirm_until) >= 0) {
        confirm_until = 0;
        draw_view_button(&view_btns[N_VIEW - 1]);
    }
    if (!playing || !vf_open || (int32_t)(now - next_frame_ms) < 0) return;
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
        draw_image();
        draw_info();
        return;
    }
    uint32_t d = gif.delay_cs < 2 ? 10 : gif.delay_cs; // browsers' rule for 0-1 cs
    next_frame_ms += d * 10;
    if ((int32_t)(now - next_frame_ms) > 500) next_frame_ms = now + d * 10; // too slow: resync
    draw_image();
    draw_info();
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
                if ((id == G_PLAY || id == G_RESTART) && (!is_gif || !view_ok)) return G_NONE;
                return (int16_t)id;
            }
        return G_NONE;
    }
    if (count && button_hit(&pgup_btn, x, y)) return G_PGUP;
    if (count && button_hit(&pgdn_btn, x, y)) return G_PGDN;
    for (int r = 0; r < ROWS && first + r < count; r++) {
        int y0 = ROW_Y + r * ROW_H;
        if (y >= y0 && y < y0 + ROW_H - 6 && x >= 16 && x < DISP_W - 16) return (int16_t)(G_ROW0 + r);
    }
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
            if (!takeback_confirm_until) {
                takeback_confirm_until = now + 3000;
                draw_usb_screen();
            } else {
                takeback_confirm_until = 0;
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
            next_frame_ms = now + (gif.delay_cs < 2 ? 10 : gif.delay_cs) * 10;
            draw_image();
            draw_info();
        }
        break;
    case G_DELETE:
        if (!confirm_until) {
            confirm_until = now + 3000; // second tap within 3 s deletes
            draw_view_button(&view_btns[N_VIEW - 1]);
        } else {
            confirm_until = 0;
            delete_current(now);
            gallery_redraw();
        }
        break;
    default:
        if (id >= G_ROW0) {
            int i = first + id - G_ROW0;
            if (level == LV_FOLDERS) {
                snprintf(folder, sizeof folder, "%s", names[i]);
                level = LV_FILES;
                load_list();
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
    if (count == 1) {
        snprintf(folder, sizeof folder, "%s", names[0]);
        level = LV_FILES;
        load_list();
    }
    gallery_redraw();
}
