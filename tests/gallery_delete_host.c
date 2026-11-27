#include <stdio.h>
#include <string.h>
#include "display.h"
#include "gallery.h"
#include "gfx.h"
#include "ui_common.h"
#include "buzzer.h"
#include "ff.h"
static uint8_t fb[480 * 480];
uint8_t *display_fb(void) { return fb; }
void display_wait_scan_outside(int y0, int y1) { (void)y0; (void)y1; }
void display_set_palette(uint8_t i, uint32_t c) {}
void buzzer_play(const note_t *n) {}
void ui_draw_button_colored(const button_t *b, bool down, uint8_t fg) {}
void ui_draw_button(const button_t *b, bool d) {}
static FATFS fs; static bool m;
bool capture_mount(void) { if (!m) m = f_mount(&fs, "", 1) == FR_OK; return m; }
void capture_failed(void) {}
static void tap(int x, int y, uint32_t t) { gallery_touch(true, x, y, t); gallery_touch(false, x, y, t + 50); }
static void ls(const char *p) { DIR d; FILINFO fi; printf("%s:", p); if (f_opendir(&d, p) != FR_OK) { printf(" (absent)\n"); return; } while (f_readdir(&d, &fi) == FR_OK && fi.fname[0]) printf(" %s", fi.fname); printf("\n"); f_closedir(&d); }
int main(void) {
    gallery_open();
    tap(100, 70, 1000);          // 2026-11-28
    tap(100, 70, 1100);          // its only file
    tap(380, 430, 1200);         // Supprimer
    tap(380, 430, 1300);         // Confirmer
    ls("/FlipperScreens"); ls("/FlipperScreens/2026-11-28");
    tap(100, 70, 1400);          // now first folder = 2026-11-27
    tap(100, 70, 1500);          // first file 23-59-59
    tap(380, 430, 1600); gallery_tick(5000); tap(380, 430, 5100); // confirm expired: only arms again
    ls("/FlipperScreens/2026-11-27");
    tap(380, 430, 5200);         // second tap within 3 s: deletes
    ls("/FlipperScreens/2026-11-27");
    return 0;
}
