// Host test: decode PNG/GIF with imgread.c through FatFs on sd.img, dump
// each image/frame as PBM-like hex for comparison with PIL.
#include <stdio.h>
#include <string.h>
#include "imgread.h"
static FATFS fs;
static uint8_t canvas[IMG_CANVAS_BYTES];
static void dump(FILE *o, bitimg_t *im) {
    for (int y = 0; y < im->h; y++) for (int x = 0; x < im->w; x++) fputc('0' + bitimg_get(im, x, y), o);
    fputc('\n', o);
}
int main(int argc, char **argv) {
    f_mount(&fs, "", 1);
    char err[64] = "";
    for (int i = 1; i < argc; i++) {
        FIL f;
        if (f_open(&f, argv[i], FA_READ) != FR_OK) { printf("%s: open failed\n", argv[i]); continue; }
        bitimg_t im;
        char out[128]; snprintf(out, sizeof out, "/tmp/dec_%d.txt", i);
        FILE *o = fopen(out, "w");
        if (strstr(argv[i], ".png")) {
            bool ok = png_read(&f, &im, canvas, err, sizeof err);
            printf("%s: png %d %s %dx%d pal %06x %06x\n", argv[i], ok, ok ? "" : err, im.w, im.h, im.pal[0], im.pal[1]);
            if (ok) dump(o, &im);
        } else {
            static gifr_t g;
            if (!gif_open(&g, &f, &im, canvas, err, sizeof err)) { printf("%s: %s\n", argv[i], err); fclose(o); continue; }
            int n = 0, r; unsigned total = 0;
            while ((r = gif_next(&g, err, sizeof err)) == 1) { dump(o, &im); n++; total += g.delay_cs; }
            printf("%s: gif %dx%d frames %d total %u cs end %d %s\n", argv[i], im.w, im.h, n, total, r, r < 0 ? err : "");
            gif_rewind(&g); r = gif_next(&g, err, sizeof err); printf("  rewind -> %d frame %u\n", r, g.frame);
        }
        fclose(o);
        f_close(&f);
    }
}
