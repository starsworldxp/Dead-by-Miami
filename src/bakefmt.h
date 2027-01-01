/* One baked map file (maps/mNN.bin), written by tools/bake on the build machine and read by src/baked.h on the Vita.
 * header, then BK_BLOCKS blocks, each LZ4-packed: mesh, floor light, wall light, sky, character light */
#ifndef BAKEFMT_H
#define BAKEFMT_H
#define BK_MAGIC 0x314B4256u               /* "VBK1"; change it whenever this file changes */
#define BK_TEX 1024                        /* light textures are BK_TEX square, DXT1 */
#define BK_MIPS 3                          /* floor only */
#define BK_UV 16384                        /* texture coordinates are stored as 1/16384ths */
#define BK_SKYW 512
#define BK_SKYH 256
#define BK_PROBE 72                        /* character light: one sample every 2 m, two storeys */
enum { BK_MESH, BK_FLOOR, BK_WALL, BK_SKY, BK_PROBES, BK_BLOCKS };
typedef struct { float x, y, z; unsigned c; short u, v; } BVert;
typedef struct { float lo[3], hi[3]; int first, count, layer; } BChunk;      /* layer 0 floor, 1 above it, 2 below it */
typedef struct { unsigned magic; int verts, chunks, raw[BK_BLOCKS], packed[BK_BLOCKS]; } BHead;
#endif
