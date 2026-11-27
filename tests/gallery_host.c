#include <stdio.h>
#include <string.h>
#include "display.h"
#include "gallery.h"
#include "gfx.h"
#include "ui_common.h"
#include "buzzer.h"
static uint8_t fb[480 * 480]; static uint32_t pal[256];
uint8_t *display_fb(void) { return fb; }
void display_wait_scan_outside(int y0, int y1) { (void)y0; (void)y1; }
void display_set_palette(uint8_t i, uint32_t c) { pal[i] = c; }
void buzzer_play(const note_t *n) {}
void ui_draw_button_colored(const button_t *b, bool down, uint8_t fg) {
    gfx_fill(b->x, b->y, b->w, b->h, down ? C_BTN_HI : C_BTN);
    gfx_frame(b->x, b->y, b->w, b->h, 2, C_BEZEL);
    if (b->label) { int s = gfx_text_width(b->label, 2) <= b->w - 8 ? 2 : 1; gfx_text_centered(b->x, b->y + b->h / 2 - 8 * s, b->w, b->label, s, down ? C_BG : fg, -1); }
}
void ui_draw_button(const button_t *b, bool d) { ui_draw_button_colored(b, d, C_FG); }
static void dump(const char *name) {
    FILE *f = fopen(name, "wb"); fprintf(f, "P6 480 480 255\n");
    for (int i = 0; i < 480 * 480; i++) { uint32_t c = pal[fb[i]]; fputc(c >> 16, f); fputc((c >> 8) & 255, f); fputc(c & 255, f); }
    fclose(f);
}
static void tap(int x, int y, uint32_t t) { gallery_touch(true, x, y, t); gallery_touch(false, x, y, t + 50); }
int main(void) {
    uint32_t P[] = {0x0d1014, 0xeceff1, 0x7d8790, 0x1b2128, 0x262d36, 0xff8200, 0xff8200, 0xfe8a2c, 0, 0xe5484d, 0x46a758, 0x3a434e};
    memcpy(pal, P, sizeof P);
    gallery_open(); dump("1_folders.ppm");
    tap(100, 60 + 10, 1000); dump("2_files.ppm");             // 2026-11-28? (newest first)
    gallery_touch(true, 420, 20, 1100); gallery_touch(false, 420, 20, 1150); // back
    tap(100, 60 + 56 + 10, 1200); dump("3_files27.ppm");      // 2026-11-27
    tap(150, 410 + 20, 1300); dump("4_page2.ppm");            // page down
    tap(70, 430, 1400);                                       // page up
    // find the gif row: newest first -> 23-59-59, 23-59-58, 02-00-18.. , 01-30-00 is 12th, 00-00-00 13th
    tap(150, 430, 1500); tap(150, 430, 1550);                 // to page 3 (rows 13..)
    dump("5_page3.ppm");
    tap(100, 60 + 10, 1600); dump("6_view_gif.ppm");          // first row on page 3: 01-30-00.gif
    uint32_t t = 1600; for (int i = 0; i < 4; i++) { t += 70; gallery_tick(t); } dump("7_gif_playing.ppm");
    tap(200, 290, t + 10); dump("7b_gif_paused.ppm");          // Pause (middle button)
    tap(80, 380, t + 20); dump("7c_gif_restart.ppm");         // Début
    tap(350, 290, t + 30); dump("8_view_compressed.ppm");     // Suiv. -> 00-00-00.png (refused)
    t += 30;
    gallery_touch(true, 200, 430, t + 100); dump("9_back_pressed.ppm"); gallery_touch(false, 200, 430, t + 150);
    dump("10_list_after_back.ppm");
    tap(70, 430, t + 200); tap(70, 430, t + 250);              // page up x2 -> page 1
    tap(100, 60 + 10, t + 300); dump("11_view_vertical.ppm");  // 23-59-59 = portrait
    tap(60, 290, t + 400); dump("12_prev_wraps_to_last.ppm");  // Préc. from first -> last
    return 0;
}
#include "ff.h"
static FATFS fs; static bool m;
bool capture_mount(void) { if (!m) m = f_mount(&fs, "", 1) == FR_OK; return m; }
void capture_failed(void) {}
