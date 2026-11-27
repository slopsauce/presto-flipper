// Readers for the files we write (PNG 1 bit, GIF 2 colours), streaming from
// FatFs into a 1-bit canvas (max 512x512). Other files of the same kind are
// accepted: PNG 1-bit grey/indexed with stored deflate blocks, GIF87a/89a
// where index 0 = colour 0 and any other index = colour 1 (meant for
// 2-colour images; encoders often pad the table to 4 entries).
// No allocation: the caller provides the canvas.
#pragma once
#include <stdbool.h>
#include <stdint.h>

#include "ff.h"

#define IMG_MAX_W 512
#define IMG_MAX_H 512
#define IMG_CANVAS_BYTES (IMG_MAX_W / 8 * IMG_MAX_H)

typedef struct {
    uint16_t w, h, stride; // stride in bytes
    uint32_t pal[2];       // 0xRRGGBB
    uint8_t *bits;         // 1 bpp, MSB = leftmost
} bitimg_t;

static inline int bitimg_get(const bitimg_t *im, int x, int y) {
    return (im->bits[y * im->stride + (x >> 3)] >> (7 - (x & 7))) & 1;
}

typedef struct {
    FIL *f;
    uint8_t buf[512];
    UINT n, pos;
    bool eof, err;
} rd_t;

// PNG: 1-bit greyscale or indexed, non-interlaced, all filters. Deflate:
// stored blocks only (what png1.c writes); compressed files are refused.
bool png_read(FIL *f, bitimg_t *im, uint8_t *canvas, char *err, int err_len);

// GIF player state
typedef struct {
    rd_t rd;
    bitimg_t *im;
    FSIZE_t first_frame;   // file offset of the first block after the header
    uint16_t delay_cs;     // of the frame just decoded
    uint32_t frame;        // index of the frame just decoded (0-based)
    uint8_t bg;            // background index
    // pending disposal of the previous frame
    uint8_t dispose;
    uint16_t dx, dy, dw, dh;
    // GCE for the next image
    uint8_t gce_dispose, gce_transparent;
    bool gce_has_transparent;
    uint16_t gce_delay;
} gifr_t;

bool gif_open(gifr_t *g, FIL *f, bitimg_t *im, uint8_t *canvas, char *err, int err_len);
// Decodes the next frame into the canvas. 1 = frame decoded (delay_cs set),
// 0 = end of file reached (call gif_rewind), -1 = error.
int gif_next(gifr_t *g, char *err, int err_len);
void gif_rewind(gifr_t *g);
