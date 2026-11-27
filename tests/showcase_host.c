// Renders the gallery on real captures, for the README (docs/make_screens.sh).
#include <stdio.h>
#include <string.h>
#include "buzzer.h"
#include "display.h"
#include "gallery.h"
#include "gfx.h"
#include "ui_common.h"
static uint8_t fb[480 * 480];
static uint32_t pal[256];
uint8_t *display_fb(void) { return fb; }
void display_wait_scan_outside(int y0, int y1) { (void)y0; (void)y1; }
void display_set_palette(uint8_t i, uint32_t c) { pal[i] = c; }
void buzzer_play(const note_t *n) { (void)n; }
static void dump(const char *name) {
    FILE *f = fopen(name, "wb");
    fprintf(f, "P6 480 480 255\n");
    for (int i = 0; i < 480 * 480; i++) {
        uint32_t c = pal[fb[i]];
        fputc(c >> 16, f), fputc((c >> 8) & 255, f), fputc(c & 255, f);
    }
    fclose(f);
}
static void tap(int x, int y, uint32_t t) {
    gallery_touch(true, x, y, t);
    gallery_touch(false, x, y, t + 50);
}
int main(void) {
    // Same colours as ui.c's palette (the file colours come from the image).
    uint32_t P[] = {0x0d1014, 0xeceff1, 0x7d8790, 0x1b2128, 0x262d36, 0xff8200,
                    0xff8200, 0xfe8a2c, 0,        0xe5484d, 0x46a758, 0x3a434e};
    memcpy(pal, P, sizeof P);
    gallery_open(); // a single dated folder opens directly
    dump("list.ppm");
    tap(100, 70, 1000); // newest first: the GIF
    uint32_t t = 1000;
    for (int i = 0; i < 6; i++) gallery_tick(t += 440);
    dump("gif.ppm");
    tap(350, 290, t + 10); // Suiv.: portrait capture
    dump("portrait.ppm");
    tap(350, 290, t + 20); // Suiv.: landscape capture
    dump("landscape.ppm");
    return 0;
}

#include "ff.h"
static FATFS fs;
static bool mounted;
bool capture_mount(void) {
    if (!mounted) mounted = f_mount(&fs, "", 1) == FR_OK;
    return mounted;
}
void capture_failed(void) {}
