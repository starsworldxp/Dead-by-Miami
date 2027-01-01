/* raw RGBA on stdin -> DXT1 on stdout.   usage: mkpic [width height levels]   (1024 512 1: a map picker picture; 2048 2048 5: the material sheet) */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define STB_DXT_IMPLEMENTATION
#include "../bake/stb_dxt.h"
int main(int c, char **v) {
    int w = c > 1 ? atoi(v[1]) : 1024, h = c > 2 ? atoi(v[2]) : 512, n = c > 3 ? atoi(v[3]) : 1; unsigned char *p = malloc(w * h * 4); if (fread(p, 1, w * h * 4, stdin) != (size_t)w * h * 4) return 1;
    for (; n--; w /= 2, h /= 2) {
        for (int y = 0; y < h; y += 4) for (int x = 0; x < w; x += 4) { unsigned char b[64], o[8]; for (int i = 0; i < 4; i++) memcpy(b + i * 16, p + ((y + i) * w + x) * 4, 16); stb_compress_dxt_block(o, b, 0, STB_DXT_HIGHQUAL); fwrite(o, 1, 8, stdout); }
        for (int y = 0; y < h / 2; y++) for (int x = 0; x < w / 2; x++) for (int k = 0; k < 4; k++) p[(y * (w / 2) + x) * 4 + k] = (p[(y * 2 * w + x * 2) * 4 + k] + p[(y * 2 * w + x * 2 + 1) * 4 + k] + p[((y * 2 + 1) * w + x * 2) * 4 + k] + p[((y * 2 + 1) * w + x * 2 + 1) * 4 + k] + 2) / 4;
    }
    return 0;
}
