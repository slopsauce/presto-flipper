#include <stdio.h>
#include <stdlib.h>
#include "gif1.h"
static FILE *f;
static bool wr(const uint8_t *d, uint32_t n, void *c) { return fwrite(d, 1, n, f) == n; }
static uint8_t img[3][512 * 512];
static int W, H, cur;
static int px(int x, int y, void *c) { return img[cur][y * W + x]; }
int main(int argc, char **argv) {
    W = atoi(argv[1]); H = atoi(argv[2]); srand(atoi(argv[3]));
    for (int k = 0; k < 3; k++) for (int i = 0; i < W * H; i++) {
        int x = i % W, y = i / W;
        img[k][i] = k == 0 ? (rand() & 1) : k == 1 ? ((x / 4 + y / 4 + (x * y) % 7) & 1) : (((x - y) % 9) == 0);
    }
    FILE *o = fopen("/tmp/ref.bin", "wb"); fwrite(img, 1, sizeof img, o); fclose(o);
    f = fopen("/tmp/t.gif", "wb");
    gif1_t g; gif1_begin(&g, W, H, 0xfe8a2c, 0, wr, NULL);
    for (cur = 0; cur < 3; cur++) gif1_frame(&g, 0, 0, W, H, 10 + cur, px, NULL);
    cur = 2; gif1_frame(&g, W / 4, H / 4, W / 2, H / 3, 50, px, NULL);
    gif1_end(&g); fclose(f);
    printf("%u bytes\n", g.bytes);
}
