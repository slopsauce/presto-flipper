#include "imgread.h"

#include <stdio.h>
#include <string.h>

// ----------------------------------------------------------- buffered reader

static void rd_init(rd_t *r, FIL *f) {
    r->f = f;
    r->n = r->pos = 0;
    r->eof = r->err = false;
}

static int rd_byte(rd_t *r) {
    if (r->pos == r->n) {
        if (r->eof || r->err) return -1;
        if (f_read(r->f, r->buf, sizeof r->buf, &r->n) != FR_OK) {
            r->err = true;
            return -1;
        }
        r->pos = 0;
        if (r->n == 0) {
            r->eof = true;
            return -1;
        }
    }
    return r->buf[r->pos++];
}

static bool rd_bytes(rd_t *r, uint8_t *d, uint32_t n) {
    while (n--) {
        int b = rd_byte(r);
        if (b < 0) return false;
        *d++ = (uint8_t)b;
    }
    return true;
}

static bool rd_skip(rd_t *r, uint32_t n) {
    while (n--)
        if (rd_byte(r) < 0) return false;
    return true;
}

static FSIZE_t rd_tell(rd_t *r) { return f_tell(r->f) - (r->n - r->pos); }

static void rd_seek(rd_t *r, FSIZE_t ofs) {
    f_lseek(r->f, ofs);
    r->n = r->pos = 0;
    r->eof = r->err = false;
}

static void fail(char *err, int len, const char *msg) {
    if (err) snprintf(err, (size_t)len, "%s", msg);
}

static void clear_canvas(bitimg_t *im, int v) { memset(im->bits, v ? 0xff : 0, (size_t)im->stride * im->h); }

static inline void put_px(bitimg_t *im, int x, int y, int v) {
    uint8_t *p = &im->bits[y * im->stride + (x >> 3)];
    uint8_t m = (uint8_t)(0x80 >> (x & 7));
    if (v) *p |= m;
    else *p &= (uint8_t)~m;
}

// ----------------------------------------------------------------------- PNG

static uint32_t be32(const uint8_t *b) { return (uint32_t)b[0] << 24 | (uint32_t)b[1] << 16 | (uint32_t)b[2] << 8 | b[3]; }

typedef struct {
    bitimg_t *im;
    // zlib/deflate (stored blocks only)
    int zstate; // 0,1: zlib header; 2: block header; 3..6: LEN/NLEN; 7: data; 8: done
    uint8_t hdr[5];
    uint32_t left;
    bool final;
    // scanlines
    uint32_t rowbytes; // without the filter byte
    uint32_t col;      // 0 = filter byte
    int row, filter;
    uint8_t cur[IMG_MAX_W / 8], prev[IMG_MAX_W / 8];
    bool bad;
    const char *why;
} png_t;

static uint8_t paeth(int a, int b, int c) {
    int p = a + b - c, pa = p > a ? p - a : a - p, pb = p > b ? p - b : b - p, pc = p > c ? p - c : c - p;
    return (uint8_t)((pa <= pb && pa <= pc) ? a : (pb <= pc ? b : c));
}

static void png_scan_byte(png_t *p, uint8_t v) {
    if (p->row >= p->im->h) return; // trailing data
    if (p->col == 0) {
        p->filter = v;
        if (v > 4) {
            p->bad = true;
            p->why = "PNG : filtre invalide";
        }
        p->col = 1;
        return;
    }
    uint32_t i = p->col - 1; // bpp < 8: "a" is the previous byte
    uint8_t a = i ? p->cur[i - 1] : 0, b = p->prev[i], c = i ? p->prev[i - 1] : 0, x;
    switch (p->filter) {
    case 1: x = v + a; break;
    case 2: x = v + b; break;
    case 3: x = v + (uint8_t)((a + b) >> 1); break;
    case 4: x = v + paeth(a, b, c); break;
    default: x = v; break;
    }
    p->cur[i] = x;
    if (++p->col > p->rowbytes) {
        memcpy(p->im->bits + (size_t)p->row * p->im->stride, p->cur, p->rowbytes);
        memcpy(p->prev, p->cur, p->rowbytes);
        p->row++;
        p->col = 0;
    }
}

static void png_z_byte(png_t *p, uint8_t v) {
    switch (p->zstate) {
    case 0:
        if ((v & 0x0f) != 8) { p->bad = true; p->why = "PNG : zlib invalide"; }
        p->zstate = 1;
        break;
    case 1:
        if (v & 0x20) { p->bad = true; p->why = "PNG : dictionnaire zlib"; }
        p->zstate = 2;
        break;
    case 2:
        p->final = v & 1;
        if (((v >> 1) & 3) != 0) {
            p->bad = true;
            p->why = "PNG compressé : non pris en charge";
        }
        p->zstate = 3;
        break;
    case 3: case 4: case 5: case 6:
        p->hdr[p->zstate - 3] = v;
        if (++p->zstate == 7) {
            uint16_t len = (uint16_t)(p->hdr[0] | p->hdr[1] << 8), nlen = (uint16_t)(p->hdr[2] | p->hdr[3] << 8);
            if ((uint16_t)~nlen != len) { p->bad = true; p->why = "PNG : bloc corrompu"; }
            p->left = len;
            if (len == 0) p->zstate = p->final ? 8 : 2;
        }
        break;
    case 7:
        png_scan_byte(p, v);
        if (--p->left == 0) p->zstate = p->final ? 8 : 2;
        break;
    default: // Adler-32 and beyond: ignored
        break;
    }
}

bool png_read(FIL *f, bitimg_t *im, uint8_t *canvas, char *err, int err_len) {
    static png_t p; // row buffers: keep them off the stack
    static rd_t rd;
    rd_t *r = &rd;
    rd_init(r, f);
    uint8_t b[13];
    static const uint8_t sig[8] = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n'};
    if (!rd_bytes(r, b, 8) || memcmp(b, sig, 8)) { fail(err, err_len, "pas un PNG"); return false; }
    memset(&p, 0, sizeof p);
    p.im = im;
    im->bits = canvas;
    im->pal[0] = 0x000000;
    im->pal[1] = 0xffffff;
    bool have_ihdr = false;
    for (;;) {
        uint8_t h[8];
        if (!rd_bytes(r, h, 8)) { fail(err, err_len, "PNG tronqué"); return false; }
        uint32_t len = be32(h);
        if (!memcmp(h + 4, "IHDR", 4)) {
            if (len != 13 || !rd_bytes(r, b, 13)) { fail(err, err_len, "PNG : IHDR"); return false; }
            uint32_t w = be32(b), hh = be32(b + 4);
            if (b[8] != 1 || (b[9] != 0 && b[9] != 3) || b[12] != 0) {
                fail(err, err_len, "PNG : 1 bit non entrelacé seulement");
                return false;
            }
            if (w == 0 || hh == 0 || w > IMG_MAX_W || hh > IMG_MAX_H) { fail(err, err_len, "PNG trop grand (512 max)"); return false; }
            im->w = (uint16_t)w;
            im->h = (uint16_t)hh;
            im->stride = (uint16_t)((w + 7) / 8);
            p.rowbytes = im->stride;
            clear_canvas(im, 0);
            have_ihdr = true;
            rd_skip(r, 4);
        } else if (!memcmp(h + 4, "PLTE", 4)) {
            uint8_t c[6] = {0};
            uint32_t n = len < 6 ? len : 6;
            if (!rd_bytes(r, c, n) || !rd_skip(r, len - n + 4)) { fail(err, err_len, "PNG tronqué"); return false; }
            im->pal[0] = (uint32_t)c[0] << 16 | c[1] << 8 | c[2];
            if (n == 6) im->pal[1] = (uint32_t)c[3] << 16 | c[4] << 8 | c[5];
        } else if (!memcmp(h + 4, "IDAT", 4)) {
            if (!have_ihdr) { fail(err, err_len, "PNG : IDAT avant IHDR"); return false; }
            for (uint32_t i = 0; i < len; i++) {
                int v = rd_byte(r);
                if (v < 0) { fail(err, err_len, "PNG tronqué"); return false; }
                png_z_byte(&p, (uint8_t)v);
                if (p.bad) { fail(err, err_len, p.why); return false; }
            }
            rd_skip(r, 4);
        } else if (!memcmp(h + 4, "IEND", 4)) {
            break;
        } else {
            if (!rd_skip(r, len + 4)) { fail(err, err_len, "PNG tronqué"); return false; }
        }
    }
    if (!have_ihdr || p.row < im->h) { fail(err, err_len, "PNG incomplet"); return false; }
    return true;
}

// ----------------------------------------------------------------------- GIF

static uint16_t lzw_prefix[4096];
static uint8_t lzw_suffix[4096];
static uint8_t lzw_stack[4097];

typedef struct {
    rd_t *r;
    int block_left;
    bool ended;
    uint32_t acc;
    int nbits;
} bits_t;

static int sub_byte(bits_t *b) {
    if (b->ended) return -1;
    while (b->block_left == 0) {
        int n = rd_byte(b->r);
        if (n <= 0) { // terminator (or error)
            b->ended = true;
            return -1;
        }
        b->block_left = n;
    }
    b->block_left--;
    return rd_byte(b->r);
}

static int read_code(bits_t *b, int width) {
    while (b->nbits < width) {
        int v = sub_byte(b);
        if (v < 0) return -1;
        b->acc |= (uint32_t)v << b->nbits;
        b->nbits += 8;
    }
    int code = (int)(b->acc & ((1u << width) - 1));
    b->acc >>= width;
    b->nbits -= width;
    return code;
}

// Pixel sink: places decoded indices into the frame rectangle.
typedef struct {
    bitimg_t *im;
    int x0, y0, w, h, x, y, pass;
    bool interlaced, has_t;
    uint8_t t;
} sink_t;

static void sink_px(sink_t *s, uint8_t idx) {
    if (s->y >= s->h) return;
    int X = s->x0 + s->x, Y = s->y0 + s->y;
    if (!(s->has_t && idx == s->t) && X < s->im->w && Y < s->im->h) put_px(s->im, X, Y, idx != 0);
    if (++s->x < s->w) return;
    s->x = 0;
    if (!s->interlaced) {
        s->y++;
        return;
    }
    static const uint8_t start[4] = {0, 4, 2, 1}, step[4] = {8, 8, 4, 2};
    s->y += step[s->pass];
    while (s->y >= s->h && s->pass < 3) {
        s->pass++;
        s->y = start[s->pass];
    }
}

static bool lzw_image(rd_t *r, sink_t *s, int min_size) {
    if (min_size < 2 || min_size > 8) return false;
    bits_t b = {.r = r};
    const int clear = 1 << min_size, eoi = clear + 1;
    int width = min_size + 1, next = eoi + 1, prev = -1;
    uint8_t first = 0;
    for (;;) {
        int code = read_code(&b, width);
        if (code < 0 || code == eoi) break;
        if (code == clear) {
            width = min_size + 1;
            next = eoi + 1;
            prev = -1;
            continue;
        }
        int sp = 0, c = code;
        if (prev < 0) {
            if (code >= clear) return false;
            sink_px(s, (uint8_t)code);
            first = (uint8_t)code;
            prev = code;
            continue;
        }
        if (code > next) return false;
        if (code == next) { // KwKwK
            lzw_stack[sp++] = first;
            c = prev;
        }
        while (c >= clear) {
            if (sp >= 4096) return false;
            lzw_stack[sp++] = lzw_suffix[c];
            c = lzw_prefix[c];
        }
        first = (uint8_t)c;
        lzw_stack[sp++] = first;
        while (sp) sink_px(s, lzw_stack[--sp]);
        if (next < 4096) {
            lzw_prefix[next] = (uint16_t)prev;
            lzw_suffix[next] = first;
            next++;
            if (next == (1 << width) && width < 12) width++;
        }
        prev = code;
    }
    // drain the remaining sub-blocks up to the terminator
    while (!b.ended) {
        b.block_left = 0;
        int n = rd_byte(r);
        if (n <= 0) break;
        if (!rd_skip(r, (uint32_t)n)) return false;
    }
    return true;
}

static uint16_t le16(const uint8_t *b) { return (uint16_t)(b[0] | b[1] << 8); }

bool gif_open(gifr_t *g, FIL *f, bitimg_t *im, uint8_t *canvas, char *err, int err_len) {
    memset(g, 0, sizeof *g);
    rd_init(&g->rd, f);
    g->im = im;
    uint8_t h[13];
    if (!rd_bytes(&g->rd, h, 13) || (memcmp(h, "GIF89a", 6) && memcmp(h, "GIF87a", 6))) {
        fail(err, err_len, "pas un GIF");
        return false;
    }
    uint16_t w = le16(h + 6), hh = le16(h + 8);
    if (w == 0 || hh == 0 || w > IMG_MAX_W || hh > IMG_MAX_H) { fail(err, err_len, "GIF trop grand (512 max)"); return false; }
    im->w = w;
    im->h = hh;
    im->stride = (uint16_t)((w + 7) / 8);
    im->bits = canvas;
    im->pal[0] = 0x000000;
    im->pal[1] = 0xffffff;
    g->bg = h[11] != 0;
    if (h[10] & 0x80) { // colours 0 and 1 are kept; larger tables (encoders pad to 4) are skipped
        int n = 2 << (h[10] & 7);
        uint8_t c[6];
        if (!rd_bytes(&g->rd, c, 6) || !rd_skip(&g->rd, (uint32_t)(n - 2) * 3)) { fail(err, err_len, "GIF tronqué"); return false; }
        im->pal[0] = (uint32_t)c[0] << 16 | c[1] << 8 | c[2];
        im->pal[1] = (uint32_t)c[3] << 16 | c[4] << 8 | c[5];
    }
    g->first_frame = rd_tell(&g->rd);
    clear_canvas(im, g->bg);
    g->frame = UINT32_MAX;
    return true;
}

void gif_rewind(gifr_t *g) {
    rd_seek(&g->rd, g->first_frame);
    clear_canvas(g->im, g->bg);
    g->dispose = 0;
    g->frame = UINT32_MAX;
    g->gce_dispose = 0;
    g->gce_has_transparent = false;
    g->gce_delay = 0;
}

static void fill_rect(bitimg_t *im, int x, int y, int w, int h, int v) {
    for (int j = y; j < y + h && j < im->h; j++)
        for (int i = x; i < x + w && i < im->w; i++) put_px(im, i, j, v);
}

int gif_next(gifr_t *g, char *err, int err_len) {
    rd_t *r = &g->rd;
    for (;;) {
        int t = rd_byte(r);
        if (t < 0 || t == 0x3b) return 0; // end (or truncated file: treat as end)
        if (t == 0x21) { // extension
            int label = rd_byte(r);
            if (label < 0) return 0;
            for (;;) {
                int n = rd_byte(r);
                if (n <= 0) break;
                uint8_t blk[255];
                if (!rd_bytes(r, blk, (uint32_t)n)) return 0;
                if (label == 0xf9 && n >= 4) {
                    g->gce_dispose = (blk[0] >> 2) & 7;
                    g->gce_has_transparent = blk[0] & 1;
                    g->gce_delay = le16(blk + 1);
                    g->gce_transparent = blk[3];
                }
            }
            continue;
        }
        if (t != 0x2c) {
            fail(err, err_len, "GIF : bloc inconnu");
            return -1;
        }
        uint8_t d[9];
        if (!rd_bytes(r, d, 9)) return 0;
        // apply the previous frame's disposal
        if (g->dispose == 2) fill_rect(g->im, g->dx, g->dy, g->dw, g->dh, g->bg);
        sink_t s = {.im = g->im, .x0 = le16(d), .y0 = le16(d + 2), .w = le16(d + 4), .h = le16(d + 6),
                    .interlaced = (d[8] & 0x40) != 0, .has_t = g->gce_has_transparent, .t = g->gce_transparent};
        if (d[8] & 0x80) { // local colour table: skipped, indices kept
            int n = 2 << (d[8] & 7);
            if (!rd_skip(r, (uint32_t)n * 3)) return 0;
        }
        int min_size = rd_byte(r);
        if (min_size < 0) return 0;
        if (!lzw_image(r, &s, min_size)) {
            fail(err, err_len, "GIF : données LZW invalides");
            return -1;
        }
        // disposal 3 (restore previous) is handled as 1 (keep)
        g->dispose = g->gce_dispose == 2 ? 2 : 0;
        g->dx = (uint16_t)s.x0;
        g->dy = (uint16_t)s.y0;
        g->dw = (uint16_t)s.w;
        g->dh = (uint16_t)s.h;
        g->delay_cs = g->gce_delay;
        g->frame = g->frame == UINT32_MAX ? 0 : g->frame + 1;
        g->gce_dispose = 0;
        g->gce_has_transparent = false;
        g->gce_delay = 0;
        return 1;
    }
}
