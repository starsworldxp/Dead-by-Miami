/* raw 1024x512 RGBA on stdin -> DXT1 on stdout: one map picker picture */
#include <stdio.h>
#include <string.h>
#define STB_DXT_IMPLEMENTATION
#include "../bake/stb_dxt.h"
int main(void) {
    static unsigned char p[512][1024][4]; if (fread(p, 1, sizeof(p), stdin) != sizeof(p)) return 1;
    for (int y = 0; y < 512; y += 4) for (int x = 0; x < 1024; x += 4) { unsigned char b[64], o[8]; for (int i = 0; i < 4; i++) memcpy(b + i * 16, p[y + i][x], 16); stb_compress_dxt_block(o, b, 0, STB_DXT_HIGHQUAL); fwrite(o, 1, 8, stdout); }
    return 0;
}
