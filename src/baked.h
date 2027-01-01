/* ====================== Baked light: read from maps/mNN.bin, never worked out on the Vita ======================
 * tools/bake makes the files on the build machine. If one is missing the game simply uses its old plain look. */
#include "bakefmt.h"
#include <stdio.h>
#ifndef BK_DIR
#define BK_DIR "app0:maps"
#endif
static int bkOn, bkSky, bkChunks, bkVerts, bkTinted, bkMat, bkDetail = 1, bkTwo;     /* bkMat: material sheet loaded; bkDetail: wanted (options) */
static GLuint bkMatTex;
static GLuint bkVbo, bkNear, bkDyn, bkDome, bkTex[4];          /* textures: floor, wall, sky, character light */
static BChunk bkChunk[700];
static int bkFloorN; static float bkFarK;
static BVert *bkFloor;                                         /* floor kept in memory for the mirror's see-through edges */
static unsigned char bkProbe[BK_PROBE * BK_PROBE * 2 * 4];
#define DOMEA 32
#define DOMEE 12

static int unlz4(const unsigned char *s, int n, unsigned char *d, int max) {
    const unsigned char *e = s + n; unsigned char *o = d, *oe = d + max;
    while (s < e) {
        int t = *s++, l = t >> 4, b;
        if (l == 15) do { if (s >= e) return -1; b = *s++; l += b; } while (b == 255);
        if (l > e - s || l > oe - o) return -1;
        memcpy(o, s, l); o += l; s += l;
        if (s >= e) break;
        if (e - s < 2) return -1;
        int back = s[0] | s[1] << 8; s += 2; l = t & 15;
        if (l == 15) do { if (s >= e) return -1; b = *s++; l += b; } while (b == 255);
        l += 4;
        if (!back || back > o - d || l > oe - o) return -1;
        const unsigned char *m = o - back;
        if (back >= l) { memcpy(o, m, l); o += l; } else while (l--) *o++ = *m++;
    }
    return o - d;
}
/* the people, shaped on the build machine (maps/people.bin): part table, corners, indices */
static int peopleLoad(Vert **pv, unsigned short **pi, int *nvv, int *ni) {
    int h[5]; Disk f = dopen(BK_DIR "/people.bin"); if (!DOK(f)) return 0;
    unsigned char *work = (unsigned char *)sbuf; int size = sizeof(sbuf), ok = dread(f, h, sizeof(h)) && h[0] == (int)BK_MAGIC && h[1] > 0 && h[2] > 0 && h[1] < 400000 && h[2] < 2000000;
    int raw = ok ? (int)(sizeof(mesh) + h[1] * sizeof(Vert) + h[2] * 2) : 0;
    ok = ok && h[3] == raw && h[4] > 0 && h[4] + raw < size && dread(f, work + size - h[4], h[4]);
    dclose(f);
    if (!ok || unlz4(work + size - h[4], h[4], work, raw) != raw) return 0;
    memcpy(mesh, work, sizeof(mesh)); *pv = (Vert *)(work + sizeof(mesh)); *pi = (unsigned short *)(*pv + h[1]); *nvv = h[1]; *ni = h[2];
    return 1;
}
static void texSetup(int wrap, int min) {
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, wrap); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, min); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
}
/* brick, concrete, planks, sand...: one sheet for every map, and a second one (ice, frosted panels, tread plate, lab tiles) for the Arctic station */
static void matSheet(int which) {
    static int have = -1; if (which == have) return;
    int size = 0; for (int k = 0; k < BK_MATMIPS; k++) size += (BK_MATS >> k) * (BK_MATS >> k) / 2;
    unsigned char *p = (unsigned char *)sbuf + sizeof(sbuf) - size; Disk f = dopen(which ? BK_DIR "/mats2.bin" : BK_DIR "/mats.bin"); if (!DOK(f)) return;
    if (dread(f, p, size)) {
        if (!bkMatTex) glGenTextures(1, &bkMatTex); glBindTexture(GL_TEXTURE_2D, bkMatTex);
        for (int k = 0; k < BK_MATMIPS; k++) { int w = BK_MATS >> k; glCompressedTexImage2D(GL_TEXTURE_2D, k, GL_COMPRESSED_RGB_S3TC_DXT1_EXT, w, w, 0, w * w / 2, p); p += w * w / 2; sceGxmTransferFinish(); }
#ifdef GL_TEXTURE_MAX_LEVEL
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, BK_MATMIPS - 1);
#endif
        texSetup(GL_CLAMP_TO_EDGE, GL_LINEAR_MIPMAP_NEAREST); glBindTexture(GL_TEXTURE_2D, 0); bkMat = 1; have = which;
    }
    dclose(f);
}
static void bakedInit(void) {
    glGenBuffers(1, &bkVbo); glGenBuffers(1, &bkNear); glGenBuffers(1, &bkDyn); glGenBuffers(1, &bkDome); glGenTextures(4, bkTex);
    static BVert dome[DOMEA * DOMEE * 4]; int n = 0;
    for (int i = 0; i < DOMEA; i++) for (int j = 0; j < DOMEE; j++) for (int k = 0; k < 4; k++) {
        float u = (float)(i + (k == 1 || k == 2)) / DOMEA, v = (float)(j + (k >= 2)) / DOMEE; v *= v * 0.5f + 0.5f;
        float a = u * 2 * PI, e = (-6 + 96 * v) * PI / 180;
        BVert b = {cosf(a) * cosf(e) * 300, sinf(e) * 300, sinf(a) * cosf(e) * 300, 0xFFFFFFFFu, u * BK_UV, v * BK_UV, 0, 0}; dome[n++] = b;
    }
    matSheet(0);
    glBindBuffer(GL_ARRAY_BUFFER, bkDome); glBufferData(GL_ARRAY_BUFFER, sizeof(dome), dome, GL_STATIC_DRAW); glBindBuffer(GL_ARRAY_BUFFER, 0);
}
/* read one map; work needs to hold the packed file and its largest block side by side */
static int bakedLoad(int m, unsigned char *work, int size) {
    bkOn = bkSky = 0; free(bkFloor); bkFloor = NULL;
    BHead h; unsigned t = msNow(); tm.unpack = tm.send = 0;
    unsigned char *in = fetch(m, &h, work, size);            /* often read already, while the picture was showing */
    tm.read = msNow() - t; if (!in) return 0;
    if (h.raw[BK_MESH] != (int)(h.chunks * sizeof(BChunk) + h.verts * sizeof(BVert))) return 0;
    for (int b = 0; b < BK_BLOCKS; b++) {
        if (!h.raw[b]) continue;
        t = msNow(); if (h.raw[b] > in - work || unlz4(in, h.packed[b], work, h.raw[b]) != h.raw[b]) return 0;
        tm.unpack += msNow() - t; t = msNow();
        in += h.packed[b];
        if (b == BK_MESH) {
            bkChunks = h.chunks; bkVerts = h.verts; memcpy(bkChunk, work, h.chunks * sizeof(BChunk));
            const unsigned char *v = work + h.chunks * sizeof(BChunk); int floorV = 0;
            for (int i = 0; i < bkChunks; i++) if ((bkChunk[i].layer & 15) == 0) floorV = bkChunk[i].first + bkChunk[i].count;      /* floor chunks come first */
            bkFloor = malloc((floorV + 1) * sizeof(BVert)); if (!bkFloor) return 0;
            memcpy(bkFloor, v, floorV * sizeof(BVert)); bkFloorN = floorV; bkFarK = -1;
            glBindBuffer(GL_ARRAY_BUFFER, bkVbo); glBufferData(GL_ARRAY_BUFFER, h.verts * sizeof(BVert), v, GL_STATIC_DRAW); glBindBuffer(GL_ARRAY_BUFFER, 0);
        } else if (b == BK_FLOOR || b == BK_WALL) {
            int mips = b == BK_FLOOR ? BK_MIPS : 1; const unsigned char *p = work;
            glBindTexture(GL_TEXTURE_2D, bkTex[b - BK_FLOOR]);
            for (int k = 0; k < mips; k++) {
                int w = BK_TEX >> k; glCompressedTexImage2D(GL_TEXTURE_2D, k, GL_COMPRESSED_RGB_S3TC_DXT1_EXT, w, w, 0, w * w / 2, p); p += w * w / 2;
                sceGxmTransferFinish();                        /* each level must land before the next one grows the texture */
            }
#ifdef GL_TEXTURE_MAX_LEVEL                          /* vitaGL counts the levels by itself */
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, mips - 1);
#endif
            texSetup(GL_CLAMP_TO_EDGE, mips > 1 ? GL_LINEAR_MIPMAP_LINEAR : GL_LINEAR);
        } else if (b == BK_SKY) {
            glBindTexture(GL_TEXTURE_2D, bkTex[2]); glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, BK_SKYW, BK_SKYH, 0, GL_RGBA, GL_UNSIGNED_BYTE, work); texSetup(GL_REPEAT, GL_LINEAR); bkSky = 1;
        } else {
            memcpy(bkProbe, work, sizeof(bkProbe));
            unsigned char *t = work + sizeof(bkProbe); memset(t, 255, 128 * 256 * 4);      /* two storeys, one above the other */
            for (int i = 0; i < BK_PROBE * 2; i++) memcpy(t + ((i / BK_PROBE) * 128 + i % BK_PROBE) * 128 * 4, bkProbe + i * BK_PROBE * 4, BK_PROBE * 4);
            glBindTexture(GL_TEXTURE_2D, bkTex[3]); glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 128, 256, 0, GL_RGBA, GL_UNSIGNED_BYTE, t); texSetup(GL_CLAMP_TO_EDGE, GL_LINEAR);
        }
        sceGxmTransferFinish(); tm.send += msNow() - t;
    }
    glBindTexture(GL_TEXTURE_2D, 0);
    return bkOn = 1;
}
/* ---- what the camera can see ---- */
static float bkPlane[5][4];
static void bakedView(void) {
    float p[16], v[16], m[16]; glGetFloatv(GL_PROJECTION_MATRIX, p); glGetFloatv(GL_MODELVIEW_MATRIX, v);
    for (int c = 0; c < 4; c++) for (int r = 0; r < 4; r++) { m[c * 4 + r] = 0; for (int k = 0; k < 4; k++) m[c * 4 + r] += p[k * 4 + r] * v[c * 4 + k]; }
    for (int i = 0; i < 5; i++) for (int c = 0; c < 4; c++) bkPlane[i][c] = m[c * 4 + 3] + (i & 1 ? -1 : 1) * m[c * 4 + i / 2];   /* left right bottom top near */
    for (int i = 0; i < 5; i++) { float *q = bkPlane[i], l = 1 / sqrtf(q[0] * q[0] + q[1] * q[1] + q[2] * q[2]); for (int c = 0; c < 4; c++) q[c] *= l; }     /* true distances, for inView */
}
static int inView(float x, float y, float z, float r_) {
    for (int i = 0; i < 5; i++) { const float *p = bkPlane[i]; if (p[0] * x + p[1] * y + p[2] * z + p[3] < -r_) return 0; }
    return 1;
}
static int inBox(const float *lo, const float *hi) { for (int i = 0; i < 5; i++) { const float *p = bkPlane[i]; if (p[0] * (p[0] > 0 ? hi[0] : lo[0]) + p[1] * (p[1] > 0 ? hi[1] : lo[1]) + p[2] * (p[2] > 0 ? hi[2] : lo[2]) + p[3] < 0) return 0; } return 1; }
/* a room is drawn when you are in it, or when one of its openings is on screen and faces you */
static unsigned roomsSeen; static float eyeX, eyeZ;
static int clearTo(float x, float y, float z, float X, float Y, float Z) { float d = sqrtf((X - x) * (X - x) + (Z - z) * (Z - z)); for (float t = 1.2f; t < d - 1.6f; t += 0.45f) { float k = t / d, h = y + (Y - y) * k; int i = x + (X - x) * k, j = z + (Z - z) * k; if (i < 0 || j < 0 || i >= G || j >= G) continue; if (height[i][j] >= DK && h < 3.6f && !(pane[i][j] & 1)) return 0; if (h > 4.1f && upB[i][j] > 7 && h < 7.6f && !(pane[i][j] & 2)) return 0; } return 1; }
static void roomsView(float x, float y, float z) {
    roomsSeen = ~0u; eyeX = x; eyeZ = z; if (mapId != 19 || !opt) return; roomsSeen = 1;
    int in = roomAt(x, y, z, 0.2f); roomsSeen |= 1u << in; if (in == 1 || in == 2) roomsSeen |= 6; if (in == 5 || in == 7 || in == 1) roomsSeen |= 1 << 7 | 1 << 5 | 1 << 1;
    for (int i = 0; i < gapN; i++) { int r = gap_[i].room; if (roomsSeen >> r & 1) continue; float e = gap_[i].ax ? x : z, at = gap_[i].out > 0 ? gap_[i].lo[gap_[i].ax ? 0 : 2] : gap_[i].hi[gap_[i].ax ? 0 : 2]; if ((e - at) * gap_[i].out < 0 || !inBox(gap_[i].lo, gap_[i].hi)) continue;
        const float *lo = gap_[i].lo, *hi = gap_[i].hi; int ok = (lo[0] - x) * (lo[0] - x) + (lo[2] - z) * (lo[2] - z) < 196; for (int k = 0; k < 6 && !ok; k++) { float u = (k % 3) * 0.46f + 0.04f, X = gap_[i].ax ? (lo[0] + hi[0]) / 2 : lo[0] + (hi[0] - lo[0]) * u, Z = gap_[i].ax ? lo[2] + (hi[2] - lo[2]) * u : (lo[2] + hi[2]) / 2; ok = clearTo(x, y, z, X, lo[1] + (k < 3 ? 0.5f : 2.2f), Z); } if (ok) roomsSeen |= 1u << r; }
    if (roomsSeen & 1 << 1 || roomsSeen & 1 << 5) roomsSeen |= 1 << 7;
}
static int seen(const BChunk *c, int flip) {
    if (c->layer > 15) { if (c->layer < 256) { if (!(roomsSeen >> (c->layer >> 4) & 1)) return 0; } else if (opt) { float dx = fmaxf(c->lo[0] - eyeX, fmaxf(0, eyeX - c->hi[0])), dz = fmaxf(c->lo[2] - eyeZ, fmaxf(0, eyeZ - c->hi[2])); if (dx * dx + dz * dz > 38 * 38) return 0; } }
    float lo = flip ? -c->hi[1] : c->lo[1], hi = flip ? -c->lo[1] : c->hi[1];
    for (int i = 0; i < 5; i++) {
        const float *p = bkPlane[i];
        if (p[0] * (p[0] > 0 ? c->hi[0] : c->lo[0]) + p[1] * (p[1] > 0 ? hi : lo) + p[2] * (p[2] > 0 ? c->hi[2] : c->lo[2]) + p[3] < 0) return 0;
    }
    return 1;
}
static void bakedTex(int t) {                                  /* -1: plain drawing again */
    if (t < 0) { glDisableClientState(GL_TEXTURE_COORD_ARRAY); glDisable(GL_TEXTURE_2D); return; }
    glEnable(GL_TEXTURE_2D); glBindTexture(GL_TEXTURE_2D, bkTex[t]); glEnableClientState(GL_TEXTURE_COORD_ARRAY);
    glMatrixMode(GL_TEXTURE); glLoadIdentity(); glScalef(1.0f / BK_UV, 1.0f / BK_UV, 1); glMatrixMode(GL_MODELVIEW);
}
/* the material sheet on the second texture unit, doubled so that mid grey leaves the paint as it is: same pass, no extra draws */
static void bakedMats(int on) {
    if (!bkMat || !bkDetail || on == bkTwo) return;
    bkTwo = on; glActiveTexture(GL_TEXTURE1); glClientActiveTexture(GL_TEXTURE1);
    if (on) {
        glEnable(GL_TEXTURE_2D); glBindTexture(GL_TEXTURE_2D, bkMatTex); glEnableClientState(GL_TEXTURE_COORD_ARRAY);
        glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_COMBINE); glTexEnvi(GL_TEXTURE_ENV, GL_COMBINE_RGB, GL_MODULATE); glTexEnvi(GL_TEXTURE_ENV, GL_COMBINE_ALPHA, GL_REPLACE);
        glTexEnvi(GL_TEXTURE_ENV, GL_SRC0_RGB, GL_TEXTURE); glTexEnvi(GL_TEXTURE_ENV, GL_SRC1_RGB, GL_PREVIOUS); glTexEnvi(GL_TEXTURE_ENV, GL_SRC0_ALPHA, GL_PREVIOUS); glTexEnvf(GL_TEXTURE_ENV, GL_RGB_SCALE, 2);
        glMatrixMode(GL_TEXTURE); glLoadIdentity(); glScalef(1.0f / BK_UV, 1.0f / BK_UV, 1); glMatrixMode(GL_MODELVIEW);
    } else { glDisableClientState(GL_TEXTURE_COORD_ARRAY); glDisable(GL_TEXTURE_2D); }
    glActiveTexture(GL_TEXTURE0); glClientActiveTexture(GL_TEXTURE0);
}
static void quads(GLuint vbo, int first, int count) {
    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    for (; count > 0; first += 28000, count -= 28000) {
        size_t at = first * sizeof(BVert);
        glVertexPointer(3, GL_FLOAT, sizeof(BVert), (const void *)at);
        glColorPointer(4, GL_UNSIGNED_BYTE, sizeof(BVert), (const void *)(at + offsetof(BVert, c)));
        glTexCoordPointer(2, GL_SHORT, sizeof(BVert), (const void *)(at + offsetof(BVert, u)));
        if (bkTwo) { glClientActiveTexture(GL_TEXTURE1); glTexCoordPointer(2, GL_SHORT, sizeof(BVert), (const void *)(at + offsetof(BVert, mu))); glClientActiveTexture(GL_TEXTURE0); }
        glDrawArrays(GL_QUADS, 0, count > 28000 ? 28000 : count);
    }
    glBindBuffer(GL_ARRAY_BUFFER, 0);
}
static void bakedLayer(int layer, int flip) {
    int first = 0, count = 0;
    bakedTex(layer ? 1 : 0); if (!flip) bakedMats(1);           /* reflections go without */
    for (int i = 0; i < bkChunks; i++) {
        const BChunk *c = &bkChunk[i];
        if ((c->layer & 15) != layer || !seen(c, flip)) continue;
        if (count && c->first == first + count) { count += c->count; continue; }
        if (count) quads(bkVbo, first, count);
        first = c->first; count = c->count;
    }
    if (count) quads(bkVbo, first, count);
    bakedMats(0); bakedTex(-1);
}
/* the glossy floor, see-through so the flipped world shows, more so further away */
static void bakedGloss(float px, float pz, float gloss) {
    static BVert near_[140000]; int n = 0;
    for (int i = 0; i < bkChunks; i++) {
        const BChunk *c = &bkChunk[i];
        if (c->layer & 15 || !seen(c, 0) || n + c->count > 140000) continue;
        float k = gloss * 255;
        if (opt) {                                       /* past 26 m the see-through amount no longer changes: copy it ready-made */
            float cx = fmaxf(c->lo[0] - px, fmaxf(0, px - c->hi[0])), cz = fmaxf(c->lo[2] - pz, fmaxf(0, pz - c->hi[2]));
            if (bkFarK != k) { bkFarK = k; unsigned a = (unsigned)(255 - k * 1.3f) << 24; for (int j = 0; j < bkFloorN; j++) bkFloor[j].c = (bkFloor[j].c & 0xFFFFFF) | a; }
            if (cx * cx + cz * cz >= 676) { memcpy(near_ + n, bkFloor + c->first, c->count * sizeof(BVert)); n += c->count; continue; }
        }
        for (int j = c->first; j < c->first + c->count; j++) {
            BVert v = bkFloor[j]; float dx = v.x - px, dz = v.z - pz, d = (dx * dx + dz * dz) * (1 / 676.0f);
            v.c = (v.c & 0xFFFFFF) | (unsigned)(255 - k * (0.55f + 0.75f * (d < 1 ? d : 1))) << 24; near_[n++] = v;
        }
    }
    if (!n) return;
    glBindBuffer(GL_ARRAY_BUFFER, bkNear); glBufferData(GL_ARRAY_BUFFER, n * sizeof(BVert), near_, GL_DYNAMIC_DRAW);
    glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
    quads(bkNear, 0, n);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glDepthFunc(GL_LEQUAL); glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    bakedTex(0); bakedMats(1); quads(bkNear, 0, n); bakedMats(0); bakedTex(-1);
    glDisable(GL_BLEND); glDepthFunc(GL_LESS);
}
static void bakedSky(float x, float z) {                       /* call with fog and depth writes off */
    glPushMatrix(); glTranslatef(x, 0, z); bakedTex(2); quads(bkDome, 0, DOMEA * DOMEE * 4); bakedTex(-1); glPopMatrix();
}
/* ---- light falling on things that move ---- */
static int storey(float x, float y, float z) {
    int i = (int)x, j = (int)z; return i >= 0 && j >= 0 && i < G && j < G && roofH[i][j] > 0 && y > roofH[i][j] - 1;
}
static void bakedTint(Vert *v, int from, int to, float x, float y, float z) {
    if (!bkOn) return;
    float u = fminf(BK_PROBE - 1.001f, fmaxf(0, x / 2 - 0.5f)), w = fminf(BK_PROBE - 1.001f, fmaxf(0, z / 2 - 0.5f)); int i = (int)u, j = (int)w, k[3]; u -= i; w -= j;
    const unsigned char *p = bkProbe + ((storey(x, y, z) * BK_PROBE + j) * BK_PROBE + i) * 4, *q = p + BK_PROBE * 4;
    for (int c = 0; c < 3; c++) k[c] = (int)((p[c] * (1 - u) + p[c + 4] * u) * (1 - w) + (q[c] * (1 - u) + q[c + 4] * u) * w) + 1;
    for (int n = from; n < to; n++) { unsigned c = v[n].c; v[n].c = (c & 0xFF000000u) | ((c & 255) * k[0] >> 8) | ((c >> 8 & 255) * k[1] >> 8) << 8 | ((c >> 16 & 255) * k[2] >> 8) << 16; }
}
static void actorLight(float x, float y, float z) {            /* the whole mesh reads one spot of the character light texture */
    if (!bkTinted) return;
    glMatrixMode(GL_TEXTURE); glLoadIdentity();
    glTranslatef(fminf(BK_PROBE, fmaxf(0.5f, x / 2)) / 128, (fminf(BK_PROBE - 0.5f, fmaxf(0.5f, z / 2)) + storey(x, y, z) * 128) / 256, 0); glScalef(0, 0, 0);
    glMatrixMode(GL_MODELVIEW);
}
