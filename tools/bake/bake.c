/* Light baker, runs on the build machine, never on the Vita.
 * It builds each map with the game's own code (src/main.c), ray traces sun, sky, lamps, neon and one bounce
 * of coloured light, and writes maps/mNN.bin for the game to load.
 *   usage: bake outdir [map|all] [quality 0.1..1] */
#include "shim.h"
#include <pthread.h>
#include <unistd.h>
#include "../../src/bakefmt.h"
/* the same random numbers as the Vita's C library, so scenery lands in the same places */
static unsigned long long rs_ = 1;
static int vita_rand(void) { rs_ = rs_ * 6364136223846793005ULL + 1; return (int)((rs_ >> 32) & 0x7fffffff); }
static void vita_srand(unsigned s) { rs_ = s; }
#define rand vita_rand
#define srand vita_srand
#define BAKE 1
#include "../../src/main.c"
#undef rand
#undef srand
#undef S
#undef K
#undef O
#undef T
#undef R
#undef N
#undef G
#define STB_DXT_IMPLEMENTATION
#include "stb_dxt.h"
#define GR_ 144

typedef struct { float x, y, z; } V3;
static V3 v3(float x, float y, float z) { V3 v = {x, y, z}; return v; }
static V3 add3(V3 a, V3 b) { return v3(a.x + b.x, a.y + b.y, a.z + b.z); }
static V3 sub3(V3 a, V3 b) { return v3(a.x - b.x, a.y - b.y, a.z - b.z); }
static V3 mul3(V3 a, float s) { return v3(a.x * s, a.y * s, a.z * s); }
static V3 mulc(V3 a, V3 b) { return v3(a.x * b.x, a.y * b.y, a.z * b.z); }
static float dot3(V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
static V3 cross3(V3 a, V3 b) { return v3(a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x); }
static V3 norm3(V3 a) { float l = sqrtf(dot3(a, a)); return l > 1e-12f ? mul3(a, 1 / l) : v3(0, 1, 0); }
static V3 pos(const Vert *v) { return v3(v->x, v->y, v->z); }
static V3 col3(unsigned c) { return v3((c & 255) / 255.0f, (c >> 8 & 255) / 255.0f, (c >> 16 & 255) / 255.0f); }
static float max3(V3 a) { return fmaxf(a.x, fmaxf(a.y, a.z)); }
static float lum(V3 a) { return a.x * 0.3f + a.y * 0.59f + a.z * 0.11f; }

/* ---------- mood of each map ---------- */
typedef struct { V3 sun; float sky; V3 amb; float lamps, neon, glow; int grain; } Mood;     /* grain 1 stone, 2 wood, 3 soft, 0 none */
static const Mood mood[20] = {
    /* 0 Miami      */ {{1.95f,1.46f,0.92f}, 0.66f, {0.19f,0.19f,0.23f}, 1, 1.3f, 0.95f, 1},
    /* 1 trampoline */ {{0,0,0}, 0, {0.66f,0.65f,0.70f}, 1.25f, 1.5f, 1, 1},
    /* 2 Emberton   */ {{0.34f,0.20f,0.20f}, 0.50f, {0.26f,0.20f,0.24f}, 1.3f, 2.4f, 1, 1},
    /* 3 cat        */ {{0,0,0}, 0, {0.46f,0.42f,0.43f}, 1.1f, 1.3f, 1, 2},
    /* 4 ice rink   */ {{0,0,0}, 0, {0.50f,0.53f,0.58f}, 1.05f, 1, 1, 0},
    /* 5 High Tide  */ {{1.25f,1.12f,0.90f}, 0.52f, {0.14f,0.16f,0.20f}, 1, 0.5f, 0.9f, 2},
    /* 6 pinball    */ {{0,0,0}, 0, {0.80f,0.78f,0.86f}, 1, 1.0f, 1, 0},
    /* 7 roller     */ {{0,0,0}, 0, {0.46f,0.43f,0.54f}, 1.15f, 1.5f, 1, 2},
    /* 8 toys       */ {{0,0,0}, 0, {0.54f,0.54f,0.57f}, 1, 1, 1, 2},
    /* 9 festival   */ {{0.38f,0.20f,0.24f}, 0.34f, {0.20f,0.16f,0.24f}, 1, 1.6f, 1, 3},
    /* 10 candy     */ {{0.72f,0.66f,0.60f}, 0.44f, {0.16f,0.14f,0.17f}, 1, 0.3f, 0.9f, 3},
    /* 11 terminus  */ {{0.52f,0.51f,0.50f}, 0.72f, {0.16f,0.17f,0.19f}, 1, 0.5f, 0.9f, 1},
    /* 12 dustwater */ {{1.35f,1.12f,0.78f}, 0.50f, {0.14f,0.13f,0.14f}, 1, 0.5f, 0.9f, 1},
    /* 13 derrick   */ {{1.45f,1.06f,0.66f}, 0.52f, {0.17f,0.15f,0.17f}, 1, 0.5f, 0.9f, 1},
    /* 14 frost     */ {{0.92f,0.86f,0.76f}, 0.52f, {0.15f,0.16f,0.18f}, 1, 0.6f, 0.9f, 3},
    /* 15 skyline   */ {{1.50f,1.14f,0.82f}, 0.62f, {0.17f,0.18f,0.23f}, 1, 1.2f, 0.95f, 1},
    /* 16 zombie    */ {{0.16f,0.22f,0.16f}, 0.34f, {0.27f,0.31f,0.27f}, 1.3f, 1.8f, 1, 1},
    /* 17 splash    */ {{0.22f,0.23f,0.25f}, 1.0f, {0.15f,0.16f,0.18f}, 1, 1.2f, 1, 1},
    /* 18 alley     */ {{0.18f,0.20f,0.34f}, 0.50f, {0.42f,0.38f,0.58f}, 1, 3.4f, 1, 1},
    /* 19 station   */ {{0.95f,0.92f,0.90f}, 0.66f, {0.17f,0.185f,0.215f}, 1.0f, 1.5f, 0.95f, 3}};
static const Mood *M;
static int indoor, night;
static const V3 SUN = {-0.5283f, 0.8128f, -0.2438f};          /* matches SUNX, SUNZ in the game */
static V3 skyC[4]; static float skyGain;
static void setSky(int m) {
    M = &mood[m];
    indoor = m == 1 || m == 3 || m == 4 || m == 6 || m == 7 || m == 8;
    night = m == 2 || m == 9 || m == 16 || m == 18;
    for (int k = 0; k < 4; k++) skyC[k] = col3(SKY[m][k]);
    V3 a = mul3(add3(skyC[1], skyC[2]), 0.5f);
    skyGain = M->sky / fmaxf(0.02f, lum(a));
}
static V3 skyAt(V3 d) {
    float e = fmaxf(0, d.y);
    V3 a = e < 0.3f ? add3(mul3(skyC[1], 1 - e / 0.3f), mul3(skyC[2], e / 0.3f)) : add3(mul3(skyC[2], 1 - (e - 0.3f) / 0.7f), mul3(skyC[3], (e - 0.3f) / 0.7f));
    float l = lum(a); a = add3(mul3(a, 0.35f), mul3(v3(l, l, l), 0.65f));     /* not too colourful, and cool against the warm sun */
    if (M->sun.x > 0.45f && mapId != 19) a = mulc(a, v3(0.72f, 0.92f, 1.45f));
    return mul3(a, skyGain * (d.y < 0 ? 0.35f : 1));
}

/* ---------- triangles and a bounding volume tree ---------- */
typedef struct { V3 a, e1, e2, n; } Tri;
typedef struct { float lo[3], hi[3]; int a, n; } Node;        /* n = 0: children at a and a + 1 */
static Tri *tri; static int *order, triN; static Node *node; static int nodeN;
static V3 *cent, *rad, *alb; static unsigned char *glowT;
static void build(int id, int from, int to) {
    Node *k = &node[id];
    for (int c = 0; c < 3; c++) { k->lo[c] = 1e9f; k->hi[c] = -1e9f; }
    float cl[3] = {1e9f,1e9f,1e9f}, ch[3] = {-1e9f,-1e9f,-1e9f};
    for (int i = from; i < to; i++) {
        const Tri *t = &tri[order[i]]; V3 p[3] = {t->a, add3(t->a, t->e1), add3(t->a, t->e2)};
        for (int j = 0; j < 3; j++) { const float *f = &p[j].x; for (int c = 0; c < 3; c++) { k->lo[c] = fminf(k->lo[c], f[c] - 1e-4f); k->hi[c] = fmaxf(k->hi[c], f[c] + 1e-4f); } }
        const float *f = &cent[order[i]].x; for (int c = 0; c < 3; c++) { cl[c] = fminf(cl[c], f[c]); ch[c] = fmaxf(ch[c], f[c]); }
    }
    int ax = 0; for (int c = 1; c < 3; c++) if (ch[c] - cl[c] > ch[ax] - cl[ax]) ax = c;
    if (to - from <= 4 || ch[ax] - cl[ax] < 1e-5f) { k->a = from; k->n = to - from; return; }
    enum { B = 12 }; int cnt[B] = {0}; float bl[B][3], bh[B][3];
    for (int b = 0; b < B; b++) for (int c = 0; c < 3; c++) { bl[b][c] = 1e9f; bh[b][c] = -1e9f; }
    float s = B * 0.9999f / (ch[ax] - cl[ax]);
    for (int i = from; i < to; i++) {
        int b = (int)(((&cent[order[i]].x)[ax] - cl[ax]) * s); cnt[b]++;
        const Tri *t = &tri[order[i]]; V3 p[3] = {t->a, add3(t->a, t->e1), add3(t->a, t->e2)};
        for (int j = 0; j < 3; j++) for (int c = 0; c < 3; c++) { float f = (&p[j].x)[c]; bl[b][c] = fminf(bl[b][c], f); bh[b][c] = fmaxf(bh[b][c], f); }
    }
    float best = 1e30f; int cut = -1;
    for (int q = 1; q < B; q++) {
        float cost = 0; int tot[2] = {0, 0};
        for (int side = 0; side < 2; side++) {
            float l[3] = {1e9f,1e9f,1e9f}, h[3] = {-1e9f,-1e9f,-1e9f};
            for (int b = side ? q : 0; b < (side ? B : q); b++) { tot[side] += cnt[b]; for (int c = 0; c < 3; c++) { l[c] = fminf(l[c], bl[b][c]); h[c] = fmaxf(h[c], bh[b][c]); } }
            if (tot[side]) { float x = h[0] - l[0], y = h[1] - l[1], z = h[2] - l[2]; cost += tot[side] * (x * y + y * z + z * x); }
        }
        if (tot[0] && tot[1] && cost < best) { best = cost; cut = q; }
    }
    if (cut < 0) { k->a = from; k->n = to - from; return; }
    int i = from, j = to - 1;
    while (i <= j) { if ((int)(((&cent[order[i]].x)[ax] - cl[ax]) * s) < cut) i++; else { int t = order[i]; order[i] = order[j]; order[j--] = t; } }
    int ch2 = nodeN; nodeN += 2; k->a = ch2; k->n = 0;
    build(ch2, from, i); build(ch2 + 1, i, to);
}
/* nearest hit (or any hit); returns distance, or far if nothing is in the way */
static float trace(V3 o, V3 d, float tmin, float far, int any, int *hit) {
    int st[96], sp = 0; st[sp++] = 0; float id[3] = {1 / (fabsf(d.x) < 1e-9f ? 1e-9f : d.x), 1 / (fabsf(d.y) < 1e-9f ? 1e-9f : d.y), 1 / (fabsf(d.z) < 1e-9f ? 1e-9f : d.z)}, oo[3] = {o.x, o.y, o.z};
    if (hit) *hit = -1;
    while (sp) {
        const Node *k = &node[st[--sp]]; float t0 = tmin, t1 = far;
        for (int c = 0; c < 3; c++) { float a = (k->lo[c] - oo[c]) * id[c], b = (k->hi[c] - oo[c]) * id[c]; if (a > b) { float t = a; a = b; b = t; } if (a > t0) t0 = a; if (b < t1) t1 = b; }
        if (t0 > t1) continue;
        if (!k->n) { int near = k->a, f = k->a + 1; const Node *l = &node[near], *r = &node[f]; float dl = 0;
            for (int c = 0; c < 3; c++) dl += ((l->lo[c] + l->hi[c]) - (r->lo[c] + r->hi[c])) * (&d.x)[c];
            if (dl > 0) { int t = near; near = f; f = t; } st[sp++] = f; st[sp++] = near; continue; }
        for (int i = k->a; i < k->a + k->n; i++) {
            const Tri *t = &tri[order[i]]; V3 p = cross3(d, t->e2); float det = dot3(t->e1, p); if (fabsf(det) < 1e-10f) continue;
            float inv = 1 / det; V3 s = sub3(o, t->a); float u = dot3(s, p) * inv; if (u < 0 || u > 1) continue;
            V3 q = cross3(s, t->e1); float v = dot3(d, q) * inv; if (v < 0 || u + v > 1) continue;
            float w = dot3(t->e2, q) * inv; if (w > tmin && w < far) { far = w; if (hit) *hit = order[i]; if (any) return w; }
        }
    }
    return far;
}
typedef struct { unsigned s; } Rng;
static float rnd(Rng *r) { r->s ^= r->s << 13; r->s ^= r->s >> 17; r->s ^= r->s << 5; return (r->s >> 8) / 16777216.0f; }
static void frame3(V3 n, V3 *t, V3 *b) { *t = norm3(fabsf(n.y) < 0.9f ? cross3(v3(0,1,0), n) : cross3(v3(1,0,0), n)); *b = cross3(n, *t); }

/* ---------- lamps ---------- */
typedef struct { V3 p, c; float r; int flat; } Lamp;
static Lamp lamps[900]; static int lampsN; static short *cellL[24][24]; static int cellN[24][24];
static void addLamp(V3 p, V3 c, float r, int flat) { if (lampsN < 900) { Lamp l = {p, c, r, flat}; lamps[lampsN++] = l; } }
static void gather_(void) {
    lampsN = 0;
    for (int i = 0; i < lampN; i++) addLamp(v3(lamp_[i].x, mapId == 1 ? 14.2f : indoor ? 7.6f : 6, lamp_[i].z), mul3(col3(lamp_[i].c), M->lamps), lamp_[i].r, 1);
    for (int i = 0; i < glowN; i++) addLamp(v3(glow_[i].x, glow_[i].y - 0.25f, glow_[i].z), mul3(col3(glow_[i].c), (night ? 1.25f : 0.55f) * (glow_[i].cone > 0 ? 1 : 0.7f)), glow_[i].cone > 0 ? 11 : 4 + glow_[i].r * 2.5f, 0);
    for (int i = 0; i < roomN; i++) addLamp(v3(roomL[i].x, roomL[i].y, roomL[i].z), mul3(col3(roomL[i].c), 1.6f), roomL[i].r * 1.2f, 0);
    for (int i = 0; i < lavaN; i++) addLamp(v3((lava[i][0] + lava[i][2]) / 2, 0.9f, (lava[i][1] + lava[i][3]) / 2), v3(1.3f, 0.5f, 0.12f), 10, 0);
    for (int i = 0; i < 24; i++) for (int j = 0; j < 24; j++) {
        if (!cellL[i][j]) cellL[i][j] = malloc(900 * sizeof(short));
        cellN[i][j] = 0;
        for (int l = 0; l < lampsN; l++) { float x = i * 8 - 20, z = j * 8 - 20, dx = fmaxf(0, fabsf(lamps[l].p.x - x) - 4), dz = fmaxf(0, fabsf(lamps[l].p.z - z) - 4);
            if (dx * dx + dz * dz < lamps[l].r * lamps[l].r) cellL[i][j][cellN[i][j]++] = l; }
    }
}
/* light arriving straight from the sun and the lamps */
static V3 direct(V3 p, V3 n, int sunRays, int lampRays, Rng *r) {
    V3 L = {0, 0, 0};
    float nd = dot3(n, SUN);
    if (nd > 0 && M->sun.x > 0) {
        V3 t, b; frame3(SUN, &t, &b); float vis = 0, turn = rnd(r) * 6.2832f;
        for (int i = 0; i < sunRays; i++) {
            float a = i * 2.39996f + turn, q = sqrtf((i + 0.5f) / sunRays) * 0.030f;            /* a wide sun: soft edges far from the caster */
            V3 d = norm3(add3(SUN, add3(mul3(t, cosf(a) * q), mul3(b, sinf(a) * q))));
            vis += trace(p, d, 0.02f, 400, 1, 0) >= 400;
        }
        L = mul3(M->sun, nd * vis / sunRays);
    }
    int i = (int)((p.x + 24) / 8), j = (int)((p.z + 24) / 8);
    if (i >= 0 && j >= 0 && i < 24 && j < 24)
        for (int k = 0; k < cellN[i][j]; k++) {
            const Lamp *l = &lamps[cellL[i][j][k]]; V3 to = sub3(l->p, p); float fall, d = sqrtf(dot3(to, to)) + 1e-4f;
            if (l->flat) { fall = 1 - (to.x * to.x + to.z * to.z) / (l->r * l->r); if (fall <= 0) continue; fall *= fall; }
            else { fall = 1 - d * d / (l->r * l->r); if (fall <= 0) continue; fall *= fall; }
            V3 u = mul3(to, 1 / d); float c = dot3(n, u); c = l->flat ? 0.25f + 0.75f * fmaxf(0, c) : fmaxf(0, c * 0.85f + 0.15f);
            if (c <= 0) continue;
            float vis = 0, soft = l->flat ? 0.7f : 0.25f;
            for (int q = 0; q < lampRays; q++) {
                V3 tgt = add3(l->p, v3((rnd(r) - 0.5f) * 2 * soft, (rnd(r) - 0.5f) * soft, (rnd(r) - 0.5f) * 2 * soft)), dd = sub3(tgt, p); float ln = sqrtf(dot3(dd, dd));
                float far = ln - (l->flat ? 1.0f : 0.45f); vis += far <= 0.03f || trace(p, mul3(dd, 1 / ln), 0.02f, far, 1, 0) >= far;
            }
            L = add3(L, mul3(l->c, fall * c * vis / lampRays));
        }
    return L;
}
static int hemi = 64;
/* sky plus one bounce, and how open the spot is (1 = nothing within reach) */
static V3 indirect(V3 p, V3 n, int rays, Rng *r, float *open) {
    V3 t, b, L = {0, 0, 0}; frame3(n, &t, &b); float o = 0, turn = rnd(r);
    for (int i = 0; i < rays; i++) {
        float u = (i + rnd(r)) / rays, a = 6.2832f * (i * 0.618034f + turn), q = sqrtf(u), h = sqrtf(1 - u);
        V3 d = add3(add3(mul3(t, cosf(a) * q), mul3(b, sinf(a) * q)), mul3(n, h)); int hit;
        float w = trace(p, d, 0.02f, 300, 0, &hit);
        if (hit < 0) { if (!indoor) L = add3(L, skyAt(d)); }
        else L = add3(L, rad[hit]);
        o += fminf(1, w / 3.2f);
    }
    *open = o / rays;
    return mul3(L, 1.0f / rays);
}
static V3 lightAt_(V3 p, V3 n, int sunRays, int rays, Rng *r, float *open) {
    V3 L = direct(p, n, sunRays, indoor ? 4 : 2, r), g = indirect(p, n, rays, r, open);
    float ao = 0.35f + 0.65f * *open;
    return add3(add3(L, g), mul3(M->amb, ao));
}

/* ---------- threads ---------- */
static void (*job)(int i, Rng *r); static int jobN, jobAt;
static void *worker(void *x) {
    for (;;) { int i = __sync_fetch_and_add(&jobAt, 1); if (i >= jobN) return 0; Rng r = {(unsigned)i * 2654435761u ^ 0x9E3779B9u}; r.s |= 1; for (int k = 0; k < 4; k++) rnd(&r); job(i, &r); }
}
static void run(void (*f)(int, Rng *), int n) {
    pthread_t th[16]; int c = sysconf(_SC_NPROCESSORS_ONLN); if (c > 16) c = 16; if (c < 1) c = 1;
    job = f; jobN = n; jobAt = 0; for (int i = 0; i < c; i++) pthread_create(&th[i], 0, worker, 0); for (int i = 0; i < c; i++) pthread_join(th[i], 0);
}

/* ---------- quads, each with a patch of light texture or light at its corners ---------- */
typedef struct { Vert v[4]; V3 n; int t0, t1, layer, glow, w, h, x, y, planar; float lu, lv; V3 L[4], paint; } Quad;
static Quad *quad_; static int quadN;
#include "mats.h"
static float fx0, fz0, fspan;                                /* the square of floor the floor texture covers */
static void region(int m) {
    if (m == 0) { fx0 = fz0 = -15; fspan = 162; }
    else if (m == 5) { fx0 = 9; fz0 = 8; fspan = 126; }
    else if (indoor) { fx0 = fz0 = 38; fspan = 68; }
    else if (m == 18) { fx0 = fz0 = 12; fspan = 120; }
    else if (m == 19) { fx0 = 26; fz0 = 26; fspan = 92; }
    else if (m == 9 || m == 14) { fx0 = fz0 = 20; fspan = 104; }
    else { fx0 = fz0 = 24; fspan = 96; }
}
static int emits(unsigned c, V3 p) {
    int r = c & 255, g = c >> 8 & 255, b = c >> 16 & 255, hi = r > g ? (r > b ? r : b) : (g > b ? g : b), lo = r < g ? (r < b ? r : b) : (g < b ? g : b);
    if (hi >= 250 && lo <= 70) return 1;
    if (indoor && p.y > 3.5f && hi >= 250 && lo >= 120) return 1;                    /* ceiling lights, tubes */
    return night && hi >= 195 && hi - lo >= 90;
}
static int same(const Vert *a, const Vert *b) { return a->x == b->x && a->y == b->y && a->z == b->z; }
static void orient(int i, Rng *r) {                           /* which side of a surface is out in the open? */
    Quad *q = &quad_[i]; V3 c = v3(0,0,0); for (int k = 0; k < 4; k++) c = add3(c, mul3(pos(&q->v[k]), 0.25f));
    if (q->layer == 0 && fabsf(q->n.y) > 0.7f) { if (q->n.y < 0) q->n = mul3(q->n, -1); return; }
    float s[2] = {0, 0};
    for (int f = 0; f < 2; f++) { V3 n = mul3(q->n, f ? -1 : 1), t, b; frame3(n, &t, &b);
        for (int k = 0; k < 24; k++) { float a = k * 2.39996f, w = sqrtf((k + 0.5f) / 24); V3 d = add3(add3(mul3(t, cosf(a) * w), mul3(b, sinf(a) * w)), mul3(n, sqrtf(1 - w * w)));
            s[f] += fminf(25, trace(add3(c, mul3(n, 0.01f)), d, 0.001f, 25, 0, 0)); } }
    if (s[1] > s[0] * 1.02f) q->n = mul3(q->n, -1);
}
static V3 quadPoint(const Quad *q, float s, float t); static int skyMapOf;
/* surfaces nobody can ever see: sunk into something else, or the far side of distant scenery */
static unsigned char *gone;
static void hidden(int i, Rng *r) {
    Quad *q = &quad_[i]; gone[i] = 0; V3 m = mul3(add3(pos(&q->v[0]), pos(&q->v[2])), 0.5f);
    if (fmaxf(fabsf(m.x - 72), fabsf(m.z - 72)) > 96 && skyMapOf != 5) {
        int seen_ = 0; for (int k = 0; k < 8; k++) seen_ |= dot3(q->n, sub3(v3(k & 1 ? 150 : -40, k & 4 ? 45 : 0, k & 2 ? 150 : -6), m)) > 0; if (!seen_) { gone[i] = 1; return; } }
    for (int f = 0; f < 2; f++) { V3 n = mul3(q->n, f ? -1 : 1), t, b; frame3(n, &t, &b);
        for (int p = 0; p < 9; p++) { float s = 0.5f + (p % 3 - 1) * 0.47f, u = 0.5f + (p / 3 - 1) * 0.47f; V3 o = add3(quadPoint(q, s, u), mul3(n, 0.004f));
            for (int k = 0; k < 10; k++) { float a = k * 2.39996f, w = sqrtf((k + 0.5f) / 10) * 0.97f; if (trace(o, add3(add3(mul3(t, cosf(a) * w), mul3(b, sinf(a) * w)), mul3(n, sqrtf(1 - w * w))), 0.0005f, 0.5f, 1, 0) >= 0.5f) return; } } }
    gone[i] = 1;
}
static void firstLight(int i, Rng *r) {                       /* what each triangle gives back: the bounce */
    V3 n = tri[i].n, p = add3(cent[i], mul3(n, 0.05f));
    if (glowT[i]) { rad[i] = mul3(alb[i], M->neon); return; }
    V3 L = add3(direct(p, n, 2, 1, r), M->amb); if (!indoor) L = add3(L, mul3(skyAt(n), 0.45f));
    rad[i] = mulc(alb[i], L);
}
static V3 quadPoint(const Quad *q, float s, float t) {
    V3 a = pos(&q->v[0]), b = pos(&q->v[1]), c = pos(&q->v[2]), d = pos(&q->v[3]);
    return t <= s ? add3(a, add3(mul3(sub3(b, a), s), mul3(sub3(c, b), t))) : add3(a, add3(mul3(sub3(d, a), t), mul3(sub3(c, d), s)));
}
static V3 inset(const Quad *q, V3 p) {                        /* step off the surface, and a touch towards its middle */
    V3 c = mul3(add3(add3(pos(&q->v[0]), pos(&q->v[1])), add3(pos(&q->v[2]), pos(&q->v[3]))), 0.25f), d = sub3(c, p); float l = sqrtf(dot3(d, d));
    return add3(add3(p, mul3(q->n, q->layer == 0 ? 0.11f - fminf(0.1f, p.y) : 0.03f)), mul3(d, fminf(0.06f, l * 0.3f) / (l + 1e-6f)));
}
static void corners(int i, Rng *r) {
    Quad *q = &quad_[i]; if (q->glow || q->planar) return;
    for (int k = 0; k < 4; k++) { float o; q->L[k] = lightAt_(inset(q, pos(&q->v[k])), q->n, 8, hemi, r, &o); }
}
static float needs(const Quad *q, Rng *r) {                   /* is light at the corners alone good enough? */
    float worst = 0; static const float at[5][2] = {{0.5f,0.5f},{0.25f,0.5f},{0.75f,0.5f},{0.5f,0.25f},{0.5f,0.75f}};
    for (int k = 0; k < 5; k++) { float s = at[k][0], t = at[k][1], o;
        V3 L = lightAt_(inset(q, quadPoint(q, s, t)), q->n, 6, hemi / 2, r, &o);
        V3 e = t <= s ? add3(add3(mul3(q->L[0], 1 - s), mul3(q->L[1], s - t)), mul3(q->L[2], t)) : add3(add3(mul3(q->L[0], 1 - t), mul3(q->L[3], t - s)), mul3(q->L[2], s));
        worst = fmaxf(worst, fabsf(lum(L) - lum(e)) / (lum(e) + 0.12f)); }
    return worst;
}
static float *need_;
static void judge(int i, Rng *r) { Quad *q = &quad_[i]; need_[i] = 0; if (!q->glow && !q->planar && q->lu * q->lv > 0.5f && fminf(q->lu, q->lv) > 0.18f) need_[i] = needs(q, r); }

static V3 *wallL, *floorL_; static unsigned char *floorOk;
static void patch(int i, Rng *r) {
    Quad *q = &quad_[i]; if (!q->w) return;
    for (int y = 0; y < q->h; y++) for (int x = 0; x < q->w; x++) { float o;
        wallL[(q->y + y) * BK_TEX + q->x + x] = lightAt_(inset(q, quadPoint(q, x / (q->w - 1.0f), y / (q->h - 1.0f))), q->n, 8, hemi, r, &o); }
}
#define FPX 1008                                              /* rows below this hold plain white for everything else */
static void floorRow(int y, Rng *r) {
    for (int x = 0; x < FPX; x++) {
        V3 p = v3(fx0 + (x + 0.5f) * fspan / FPX, 0.11f, fz0 + (y + 0.5f) * fspan / FPX), n = v3(0, 1, 0); float o;
        floorL_[y * BK_TEX + x] = lightAt_(p, n, 10, hemi, r, &o); floorOk[y * BK_TEX + x] = o > 0.07f;
    }
}
/* smooth out ray noise without washing over real edges */
static void denoise(V3 *img, int w, int h, int x0, int y0, unsigned char *ok, int rad_) {
    V3 *tmp = malloc(w * h * sizeof(V3));
    for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) {
        V3 c = img[(y0 + y) * BK_TEX + x0 + x], s = {0, 0, 0}; float W = 0, lc = lum(c);
        for (int j = -rad_; j <= rad_; j++) for (int i = -rad_; i <= rad_; i++) { int X = x + i, Y = y + j; if (X < 0 || Y < 0 || X >= w || Y >= h) continue;
            if (ok && !ok[(y0 + Y) * BK_TEX + x0 + X]) continue;
            V3 q = img[(y0 + Y) * BK_TEX + x0 + X]; float e = (lum(q) - lc) / (0.10f * lc + 0.02f), g = expf(-e * e * 0.5f - (i * i + j * j) * 0.22f); s = add3(s, mul3(q, g)); W += g; }
        tmp[y * w + x] = W > 0 ? mul3(s, 1 / W) : c;
    }
    for (int y = 0; y < h; y++) memcpy(&img[(y0 + y) * BK_TEX + x0], &tmp[y * w], w * sizeof(V3));
    free(tmp);
}
static float h2(int x, int y) { unsigned h = (unsigned)x * 374761393u + (unsigned)y * 668265263u; h = (h ^ h >> 13) * 1274126177u; return ((h ^ h >> 16) & 65535) / 65535.0f; }
static float vnoise(float x, float y) { int i = (int)floorf(x), j = (int)floorf(y); float a = x - i, b = y - j; a = a * a * (3 - 2 * a); b = b * b * (3 - 2 * b);
    return (h2(i, j) * (1 - a) + h2(i + 1, j) * a) * (1 - b) + (h2(i, j + 1) * (1 - a) + h2(i + 1, j + 1) * a) * b; }
#include "dress.h"
static float fbm(float x, float y, int o) { float s = 0, a = 0.5f; for (; o--; a *= 0.5f, x = x * 2.03f + 7.1f, y = y * 2.03f + 3.7f) s += a * vnoise(x, y); return s; }
static float grainAt(float x, float z) {                       /* wear and stains, worked into the floor light */
    if (M->grain == 1) return 1 + 0.26f * (fbm(x * 0.35f, z * 0.35f, 5) - 0.48f) + 0.10f * (h2((int)(x * 11), (int)(z * 11)) - 0.5f) - 0.10f * fmaxf(0, 1 - fabsf(fbm(x * 0.22f + 9, z * 0.22f, 5) - 0.48f) * 40);
    if (M->grain == 2) return 1 + 0.20f * (fbm(x * 5.5f, z * 0.45f, 4) - 0.47f) + 0.10f * (fbm(x * 0.3f, z * 0.3f, 3) - 0.45f);
    if (M->grain == 3) return 1 + 0.16f * (fbm(x * 0.5f, z * 0.5f, 5) - 0.48f) + 0.07f * (h2((int)(x * 10), (int)(z * 10)) - 0.5f);
    return 1;
}
static float soft1(float x) { return x < 0.75f ? x : 0.75f + 0.25f * (1 - expf(-(x - 0.75f) / 0.25f)); }   /* bright things roll off instead of clipping */
static unsigned char b8(float x) { return x <= 0 ? 0 : (x >= 1 ? 255 : (unsigned char)(x * 255 + 0.5f)); }
static unsigned pack(V3 c, unsigned keep) { float m = max3(c); if (m > 1) c = mul3(c, 1 / m);      /* too bright: keep the hue */
    return b8(c.x) | (unsigned)b8(c.y) << 8 | (unsigned)b8(c.z) << 16 | (keep & 0xFF000000u); }

static unsigned char *out_[BK_BLOCKS]; static int outN[BK_BLOCKS];
static void dxt(unsigned char *rgba, int w, int h, unsigned char *dst) {
    for (int y = 0; y < h; y += 4) for (int x = 0; x < w; x += 4, dst += 8) { unsigned char b[64]; for (int j = 0; j < 4; j++) memcpy(b + j * 16, rgba + ((y + j) * w + x) * 4, 16); stb_compress_dxt_block(dst, b, 0, STB_DXT_HIGHQUAL); }
}
/* LZ4 block format, greedy with a hash chain */
static int lz4(const unsigned char *s, int n, unsigned char *d) {
    enum { HB = 16 }; static int head[1 << HB]; int *prev = malloc(n * sizeof(int) + 4); memset(head, -1, sizeof(head)); unsigned char *o = d; int i = 0, lit0 = 0;
#define H4(p) ((*(unsigned *)(s + (p)) * 2654435761u) >> (32 - HB))
    while (i < n - 12) {
        int best = 0, at = 0, c = head[H4(i)];
        for (int t = 0; t < 48 && c >= 0 && i - c < 65536; t++, c = prev[c]) { if (s[c + best] != s[i + best]) continue; int l = 0; while (i + l < n - 5 && s[c + l] == s[i + l]) l++; if (l > best) { best = l; at = c; } }
        if (best < 5) { prev[i] = head[H4(i)]; head[H4(i)] = i; i++; continue; }
        int L = i - lit0, m = best - 4; *o++ = (L < 15 ? L : 15) << 4 | (m < 15 ? m : 15);
        if (L >= 15) { int k = L - 15; for (; k >= 255; k -= 255) *o++ = 255; *o++ = k; }
        memcpy(o, s + lit0, L); o += L; *o++ = (i - at) & 255; *o++ = (i - at) >> 8;
        if (m >= 15) { int k = m - 15; for (; k >= 255; k -= 255) *o++ = 255; *o++ = k; }
        for (int e = i + best; i < e; i++) if (i < n - 12) { prev[i] = head[H4(i)]; head[H4(i)] = i; }
        lit0 = i;
    }
    int L = n - lit0; *o++ = (L < 15 ? L : 15) << 4; if (L >= 15) { int k = L - 15; for (; k >= 255; k -= 255) *o++ = 255; *o++ = k; } memcpy(o, s + lit0, L); o += L;
    free(prev); return o - d;
}

/* ---------- painted sky ---------- */
static int skyMap;
static void skyRow(int y, Rng *r) {
    unsigned char *px = out_[BK_SKY] + y * BK_SKYW * 4; const float e = (-6 + 96.0f * (y + 0.5f) / BK_SKYH) * PI / 180;     /* -6 degrees to straight up */
    V3 hz = skyC[0], sunC = M->sun;
    for (int x = 0; x < BK_SKYW; x++) {
        float a = (x + 0.5f) * 2 * PI / BK_SKYW; V3 d = v3(cosf(a) * cosf(e), sinf(e), sinf(a) * cosf(e));
        float t = tanf(fmaxf(-0.1f, fminf(1.5f, e))) * 200, k;                     /* same heights as the game's old sky bands */
        V3 c; if (t < 12) { k = fmaxf(0, (t + 10) / 22); c = add3(mul3(skyC[0], 1 - k), mul3(skyC[1], k)); }
        else if (t < 55) { k = (t - 12) / 43; c = add3(mul3(skyC[1], 1 - k), mul3(skyC[2], k)); }
        else { k = fminf(1, (t - 55) / 160); k = k * (2 - k); c = add3(mul3(skyC[2], 1 - k), mul3(skyC[3], k)); }
        V3 glowDir = skyMap == 0 ? norm3(v3(-192, 20, 0)) : norm3(v3(SUN.x, 0.30f, SUN.z)); float g = fmaxf(0, dot3(d, glowDir));
        float heat = night ? 0.05f : 0.30f; c = add3(c, mul3(mulc(sunC, add3(hz, v3(0.15f,0.12f,0.1f))), heat * (powf(g, 6) * 0.45f + powf(g, 40) * 0.6f + (skyMap == 0 ? powf(g, 400) * 0.9f : 0))));
        if (e > 0.01f) {                                                            /* clouds: layers seen in perspective */
            float s = 1 / (sinf(e) + 0.12f), u = cosf(a) * cosf(e) * s, v = sinf(a) * cosf(e) * s, w = fbm(u * 0.9f + 3, v * 0.9f + skyMap * 5.3f, 4);
            float n = fbm(u * 1.5f + w * 1.6f + skyMap * 3.1f, v * 2.4f + w * 1.1f, 6), up = fbm((u + glowDir.x * 0.12f) * 1.5f + w * 1.6f + skyMap * 3.1f, (v + glowDir.z * 0.12f) * 2.4f + w * 1.1f, 6);
            int storm = skyMap == 17 || skyMap == 11 || skyMap == 16; float cover = fminf(1, fmaxf(0, (n - (storm ? 0.28f : 0.47f)) * 5)) * fminf(1, e * 9) * (night ? 0.5f : 0.85f), lightn = fminf(1, fmaxf(0, 0.55f + (n - up) * 7));
            V3 under = add3(mul3(skyC[1], 0.55f), mul3(skyC[2], 0.45f)), top = night ? add3(mul3(skyC[1], 1.5f), v3(0.02f,0.02f,0.03f)) : add3(mul3(hz, 0.55f), mul3(sunC, 0.42f + 0.25f * g * g));
            if (storm) { under = mul3(skyC[2], 0.72f); top = mul3(hz, 0.92f); }
            V3 cl = add3(mul3(under, 1 - lightn), mul3(top, lightn)); c = add3(mul3(c, 1 - cover), mul3(cl, cover));
        }
        px[x * 4] = b8(soft1(c.x)); px[x * 4 + 1] = b8(soft1(c.y)); px[x * 4 + 2] = b8(soft1(c.z)); px[x * 4 + 3] = 255;
    }
}
static void probeCell(int i, Rng *r) {                         /* the light a character standing here catches */
    int l = i / (BK_PROBE * BK_PROBE), x = i % BK_PROBE, z = i / BK_PROBE % BK_PROBE; float X = x * 2 + 1, Z = z * 2 + 1, o, y = l ? roofH[x * 2 + 1][z * 2 + 1] : height[x * 2 + 1][z * 2 + 1];
    if (l && y <= 0) y = height[x * 2 + 1][z * 2 + 1];
    V3 s = {0, 0, 0}; static const V3 dir[5] = {{0,1,0},{0.9f,0.3f,0},{-0.9f,0.3f,0},{0,0.3f,0.9f},{0,0.3f,-0.9f}};
    for (int k = 0; k < 5; k++) s = add3(s, lightAt_(v3(X, y + 1.1f, Z), norm3(dir[k]), 4, hemi, r, &o));
    s = mul3(s, 0.2f); float L = lum(s); s = add3(mul3(s, 0.7f), mul3(v3(L, L, L), 0.3f));
    for (int c = 0; c < 3; c++) out_[BK_PROBES][i * 4 + c] = b8(fmaxf(0.34f, fminf(1, 0.10f + (&s.x)[c] * 1.05f)));
    out_[BK_PROBES][i * 4 + 3] = 255;
}

static int chunkTag(const Quad *q) {                         /* the station: insides and small things are kept apart, so the game can leave them out */
    if (mapId != 19) return 0;
    float x = 0, y = 0, z = 0, big_ = 0; for (int k = 0; k < 4; k++) { x += q->v[k].x / 4; y += q->v[k].y / 4; z += q->v[k].z / 4; for (int j = 0; j < 3; j++) big_ = fmaxf(big_, fabsf((&q->v[k].x)[j] - (&q->v[(k + 1) & 3].x)[j])); }
    int in = roomAt(x, y, z, 0.55f); return in ? in * 16 : q->layer == 1 && big_ < 0.6f && x > 24 && x < 120 && z > 24 && z < 120 ? 256 : 0;
}
static int chunkKey(const Quad *q) {
    float x = 0, z = 0; for (int k = 0; k < 4; k++) { x += q->v[k].x / 4; z += q->v[k].z / 4; } int tag = chunkTag(q); if (tag) return q->layer * 1000000 + tag * 1000 + (tag < 256 ? 0 : (int)(z / 24) * 8 + (int)(x / 24));
    int i, j; if (x > -24 && z > -24 && x < 168 && z < 168) { i = (int)((x + 24) / 24); j = (int)((z + 24) / 24); return q->layer * 1000000 + j * 8 + i; }
    i = (int)((x + 200) / 90); j = (int)((z + 200) / 90); i = i < 0 ? 0 : (i > 9 ? 9 : i); j = j < 0 ? 0 : (j > 9 ? 9 : j); return q->layer * 1000000 + 100 + j * 10 + i;
}
static int byChunk(const void *a, const void *b) { int d = chunkKey(a) - chunkKey(b); return d ? d : (((const Quad *)a)->t0 > ((const Quad *)b)->t0 ? 1 : -1); }
static int *big; static int byH(const void *a, const void *b) { const Quad *p = &quad_[*(int *)a], *q = &quad_[*(int *)b]; return q->h != p->h ? q->h - p->h : (q->w != p->w ? q->w - p->w : *(int *)a - *(int *)b); }
static int place(int n) {                                     /* shelf packing in whole 4x4 blocks; row 0 is kept plain white */
    int x = 0, y = 4, sh = 0; qsort(big, n, sizeof(int), byH);
    for (int i = 0; i < n; i++) { Quad *q = &quad_[big[i]]; if (x + q->w > BK_TEX) { x = 0; y += sh; sh = 0; } if (y + q->h > BK_TEX) return 0; q->x = x; q->y = y; x += q->w; if (q->h > sh) sh = q->h; }
    return 1;
}
/* colour grading: how much of the cartoon colour each map keeps, and the cast it takes on */
static const struct { float sat; V3 cast; } grade_[20] = {{0.60f,{1.03f,1.0f,0.95f}},{0.72f,{1,1,1}},{0.62f,{1.04f,1.0f,0.94f}},{0.78f,{1,1,0.98f}},{0.70f,{0.96f,1,1.05f}},{0.80f,{1.02f,1.0f,0.97f}},{1,{1,1,1}},{0.70f,{1,0.99f,0.98f}},{0.80f,{1,1,1}},{0.66f,{1,1,0.97f}},
    {0.78f,{1,1,1}},{0.58f,{1,1,0.98f}},{0.72f,{1.03f,1,0.95f}},{0.62f,{1.04f,1,0.95f}},{0.66f,{0.98f,1,1.03f}},{0.58f,{1.02f,1,0.97f}},{0.55f,{0.96f,1.02f,0.98f}},{0.56f,{0.98f,1,1.01f}},{0.85f,{1,1,1}},{0.74f,{0.97f,1,1.04f}}};
static V3 graded(int m, V3 c) {
    int toy = m == 1 || m == 7 || m == 8 || m == 10 || m == 3 || m == 6;
    if (!toy && m != 18 && c.y > c.x * 1.12f && c.y > c.z * 1.12f) { float g = c.y * 0.78f; c = add3(mul3(c, 0.35f), mul3(v3(g * 0.80f, g * 0.86f, g * 0.50f), 0.65f)); }      /* real grass and leaves are olive, not mint */
    if (m == 0 && c.x > 0.72f && c.x > c.z * 1.12f && c.y > c.z) c = mul3(c, 0.86f);                                                                                     /* sand that is not snow-white in the sun */
    float l = lum(c); V3 g = mulc(add3(mul3(c, grade_[m].sat), mul3(v3(l, l, l), 1 - grade_[m].sat)), grade_[m].cast); return v3(fminf(1, g.x), fminf(1, g.y), fminf(1, g.z)); }
static void bake(int m, const char *dir) {
    setSky(m); load(m, 0); region(m); gather_();
    int n = worldN / 3; triN = n;
    tri = realloc(tri, n * sizeof(Tri)); order = realloc(order, n * sizeof(int)); node = realloc(node, (2 * n + 2) * sizeof(Node)); cent = realloc(cent, n * sizeof(V3)); rad = realloc(rad, n * sizeof(V3)); alb = realloc(alb, n * sizeof(V3)); glowT = realloc(glowT, n);
    quad_ = realloc(quad_, n * sizeof(Quad)); quadN = 0; memset(quad_, 0, n * sizeof(Quad));
    for (int i = 0; i < n; i++) { Vert *v = &sbuf[i * 3]; Tri *t = &tri[i]; t->a = pos(v); t->e1 = sub3(pos(v + 1), t->a); t->e2 = sub3(pos(v + 2), t->a); t->n = norm3(cross3(t->e1, t->e2));
        cent[i] = mul3(add3(add3(pos(v), pos(v + 1)), pos(v + 2)), 1 / 3.0f); alb[i] = mul3(add3(add3(col3(v[0].c), col3(v[1].c)), col3(v[2].c)), 1 / 3.0f); glowT[i] = emits(v[0].c, cent[i]); order[i] = i; }
    V3 *raw_ = malloc(n * sizeof(V3)); memcpy(raw_, alb, n * sizeof(V3));
    for (int i = 0; i < n; i++) if (!glowT[i]) { alb[i] = graded(m, alb[i]); for (int k = 0; k < 3; k++) sbuf[i * 3 + k].c = pack(graded(m, col3(sbuf[i * 3 + k].c)), sbuf[i * 3 + k].c); }
    nodeN = 1; build(0, 0, n);
    for (int i = 0; i < n;) {
        Vert *v = &sbuf[i * 3]; Quad *q = &quad_[quadN++]; int two = i + 1 < n && same(&v[0], &v[3]) && same(&v[2], &v[4]) && v[0].c == v[3].c && v[2].c == v[4].c && dot3(tri[i].n, tri[i + 1].n) > 0.999f;
        q->v[0] = v[0]; q->v[1] = v[1]; q->v[2] = v[2]; q->v[3] = two ? v[5] : v[2]; q->t0 = i; q->t1 = two ? i + 1 : i; q->n = tri[i].n;
        if (dot3(tri[i].e1, tri[i].e1) < 1e-10f && two) q->n = tri[i + 1].n;
        q->paint = raw_[i]; q->glow = glowT[i]; q->layer = -1; i += two ? 2 : 1;
        float lo = 1e9f, hi = -1e9f; for (int k = 0; k < 4; k++) { lo = fminf(lo, q->v[k].y); hi = fmaxf(hi, q->v[k].y); }
        q->layer = lo >= -0.06f && hi <= 0.09f ? 0 : (lo >= -0.06f ? 1 : 2);
        int in = 1; for (int k = 0; k < 4; k++) in &= q->v[k].x >= fx0 && q->v[k].z >= fz0 && q->v[k].x <= fx0 + fspan && q->v[k].z <= fz0 + fspan;
        q->planar = q->layer == 0 && in && fabsf(q->n.y) > 0.7f && !q->glow;
        V3 a = sub3(pos(&q->v[1]), pos(&q->v[0])), b = sub3(pos(&q->v[3]), pos(&q->v[0])); q->lu = sqrtf(dot3(a, a)); q->lv = two ? sqrtf(dot3(b, b)) : 0;
    }
    run(orient, quadN); skyMapOf = m; gone = realloc(gone, quadN);
    for (int i = 0; i < quadN; i++) { Quad *q = &quad_[i]; tri[q->t0].n = tri[q->t1].n = q->n; }
    run(hidden, quadN); int lost = 0; { int k = 0; for (int i = 0; i < quadN; i++) if (gone[i]) lost++; else quad_[k++] = quad_[i]; quadN = k; }
    run(firstLight, n); run(corners, quadN);
    need_ = realloc(need_, quadN * sizeof(float)); run(judge, quadN);
    /* give a patch of texture to every surface that needs one, as sharp as will fit */
    big = realloc(big, quadN * sizeof(int)); float dens = 9; int patches = 0;
    for (;; dens *= 0.93f) { patches = 0;
        for (int i = 0; i < quadN; i++) { Quad *q = &quad_[i]; q->w = 0; if (need_[i] < 0.09f || q->layer == 0) continue; float far = fmaxf(fabsf(q->v[0].x - 72), fabsf(q->v[0].z - 72)) > 76 ? 0.35f : 1;
            int w = (int)(q->lu * dens * far / 4 + 0.7f) * 4, h = (int)(q->lv * dens * far / 4 + 0.7f) * 4; q->w = w < 4 ? 4 : (w > 256 ? 256 : w); q->h = h < 4 ? 4 : (h > 256 ? 256 : h); big[patches++] = i; }
        if (place(patches)) break; }
    wallL = realloc(wallL, BK_TEX * BK_TEX * sizeof(V3)); floorL_ = realloc(floorL_, BK_TEX * BK_TEX * sizeof(V3)); floorOk = realloc(floorOk, BK_TEX * BK_TEX);
    run(patch, quadN); run(floorRow, FPX);
    for (int i = 0; i < quadN; i++) if (quad_[i].w) denoise(wallL, quad_[i].w, quad_[i].h, quad_[i].x, quad_[i].y, 0, 1);
    for (int pass = 0; pass < 6; pass++)                       /* under walls and furniture: borrow from the nearest open floor */
        for (int y = 0; y < FPX; y++) for (int x = 0; x < FPX; x++) { int at = y * BK_TEX + x; if (floorOk[at]) continue; V3 s = {0,0,0}; int c = 0;
            for (int j = -1; j <= 1; j++) for (int i = -1; i <= 1; i++) { int X = x + i, Y = y + j; if (X < 0 || Y < 0 || X >= FPX || Y >= FPX || floorOk[Y * BK_TEX + X] != 1) continue; s = add3(s, floorL_[Y * BK_TEX + X]); c++; }
            if (c) { floorL_[at] = mul3(s, 0.9f / c); floorOk[at] = 2; } if (x == FPX - 1 && y == FPX - 1) for (int k = 0; k < BK_TEX * FPX; k++) if (floorOk[k] == 2) floorOk[k] = 1; }
    denoise(floorL_, FPX, FPX, 0, 0, floorOk, 2);
    /* floor: one brightness scale for the whole texture, from its brightest common light */
    static int hist[3][400]; memset(hist, 0, sizeof(hist)); int tot = 0;
    for (int y = 0; y < FPX; y += 2) for (int x = 0; x < FPX; x += 2) { V3 L = floorL_[y * BK_TEX + x]; if (!floorOk[y * BK_TEX + x]) continue; tot++; for (int c = 0; c < 3; c++) { int b = (int)((&L.x)[c] * 100); hist[c][b > 399 ? 399 : b]++; } }
    V3 top; for (int c = 0; c < 3; c++) { int s = 0, b = 399; for (; b > 20 && s < tot / 60; b--) s += hist[c][b]; (&top.x)[c] = (b + 2) / 100.0f; }
    { float t = fminf(1.9f, max3(top)); top = v3(t, t, t); }
    for (int b = 0; b < BK_BLOCKS; b++) { free(out_[b]); out_[b] = 0; }
    unsigned char *img = malloc(BK_TEX * BK_TEX * 4), *q_;
    memset(img, 255, BK_TEX * BK_TEX * 4);
    for (int y = 0; y < FPX; y++) for (int x = 0; x < BK_TEX; x++) { int sx = x < FPX ? x : FPX - 1; V3 L = floorL_[y * BK_TEX + sx]; float g = 0.5f + 0.5f * grainAt(fx0 + (sx + 0.5f) * fspan / FPX, fz0 + (y + 0.5f) * fspan / FPX);
        for (int c = 0; c < 3; c++) img[(y * BK_TEX + x) * 4 + c] = b8((&L.x)[c] / (&top.x)[c] * g * 0.93f); }
    outN[BK_FLOOR] = 0; for (int k = 0; k < BK_MIPS; k++) outN[BK_FLOOR] += (BK_TEX >> k) * (BK_TEX >> k) / 2;
    q_ = out_[BK_FLOOR] = malloc(outN[BK_FLOOR]);
    for (int k = 0, w = BK_TEX; k < BK_MIPS; k++, w /= 2) { dxt(img, w, w, q_); q_ += w * w / 2;
        for (int y = 0; y < w / 2; y++) for (int x = 0; x < w / 2; x++) for (int c = 0; c < 4; c++) img[(y * (w / 2) + x) * 4 + c] = (img[(y * 2 * w + x * 2) * 4 + c] + img[(y * 2 * w + x * 2 + 1) * 4 + c] + img[((y * 2 + 1) * w + x * 2) * 4 + c] + img[((y * 2 + 1) * w + x * 2 + 1) * 4 + c] + 2) / 4; }
    memset(img, 255, BK_TEX * BK_TEX * 4); top = mul3(top, 1 / 0.93f);
    for (int i = 0; i < quadN; i++) {
        Quad *q = &quad_[i]; V3 al = mul3(add3(alb[q->t0], alb[q->t1]), 0.5f); 
        if (q->glow) { for (int k = 0; k < 4; k++) q->v[k].c = pack(mul3(col3(q->v[k].c), M->glow), q->v[k].c); continue; }
        if (q->planar) { for (int k = 0; k < 4; k++) q->v[k].c = pack(mulc(col3(q->v[k].c), top), q->v[k].c); continue; }
        if (!q->w) { for (int k = 0; k < 4; k++) { V3 c = mulc(col3(q->v[k].c), q->L[k]); q->v[k].c = pack(v3(soft1(c.x), soft1(c.y), soft1(c.z)), q->v[k].c); } continue; }
        V3 mx = {0.02f, 0.02f, 0.02f};
        for (int y = 0; y < q->h; y++) for (int x = 0; x < q->w; x++) { V3 L = wallL[(q->y + y) * BK_TEX + q->x + x]; for (int c = 0; c < 3; c++) (&mx.x)[c] = fmaxf((&mx.x)[c], (&L.x)[c]); }
        V3 hi; for (int c = 0; c < 3; c++) (&hi.x)[c] = fmaxf(1e-4f, soft1((&al.x)[c] * (&mx.x)[c] + 1e-4f));
        for (int y = 0; y < q->h; y++) for (int x = 0; x < q->w; x++) { V3 L = wallL[(q->y + y) * BK_TEX + q->x + x]; float g = 1 - 0.05f * h2(q->x + x, q->y + y);
            for (int c = 0; c < 3; c++) img[((q->y + y) * BK_TEX + q->x + x) * 4 + c] = b8(soft1((&al.x)[c] * (&L.x)[c] + 1e-4f) / (&hi.x)[c] * g); }
        for (int k = 0; k < 4; k++) { V3 c = mulc(col3(q->v[k].c), mx); q->v[k].c = pack(v3(soft1(c.x), soft1(c.y), soft1(c.z)), q->v[k].c); }
    }
    outN[BK_WALL] = BK_TEX * BK_TEX / 2; out_[BK_WALL] = malloc(outN[BK_WALL]); dxt(img, BK_TEX, BK_TEX, out_[BK_WALL]); free(img);
    /* mesh: sorted into chunks the game can skip when they are off screen */
    qsort(quad_, quadN, sizeof(Quad), byChunk);
    static BChunk ch[700]; int chN = 0, last = -1, bn = 0, bcap = quadN * 8 + 400000; BVert *bv = malloc(bcap * sizeof(BVert)); int used[17] = {0};
    for (int i = 0; i < quadN; i++) {
        Quad *q = &quad_[i]; int key = chunkKey(q);
        if (key != last) { BChunk c = {{1e9f,1e9f,1e9f}, {-1e9f,-1e9f,-1e9f}, bn, 0, q->layer | chunkTag(q)}; ch[chN++] = c; last = key; }
        BChunk *c = &ch[chN - 1]; int mat = pickMat(m, q, q->paint), np = cutQuad(q, mat); if (np < 0) { mat = M_PLAIN; np = cutQuad(q, mat); } used[mat + 1] += np;
        if (bn + np * 4 > bcap) { fprintf(stderr, "too many pieces\n"); exit(1); }
        c->count += np * 4;
        for (int p = 0; p < np; p++) for (int k = 0; k < 4; k++) { const Piece *o = &piece_[p]; V3 at = o->p[k]; float u, w, s = o->s[k][0], t = o->s[k][1], mu, mv;
            if (q->planar) { u = (at.x - fx0) / fspan * FPX; w = (at.z - fz0) / fspan * FPX; } else if (q->w) { u = q->x + 0.5f + s * (q->w - 1); w = q->y + 0.5f + t * (q->h - 1); } else { u = 2; w = q->layer == 0 ? BK_TEX - 4 : 2; }
            if (mat < 0) mu = mv = BK_MATS - 2; else { mu = mat % 4 * 512 + 8 + o->m[k][0] * 124; mv = mat / 4 * 512 + 8 + o->m[k][1] * 124; }
            V3 a = add3(mul3(col3(q->v[0].c), 1 - s), mul3(col3(q->v[1].c), s)), b = add3(mul3(col3(q->v[3].c), 1 - s), mul3(col3(q->v[2].c), s)); unsigned col = np == 1 ? q->v[k].c : pack(add3(mul3(a, 1 - t), mul3(b, t)), q->v[0].c);
            BVert r = {at.x, at.y, at.z, col, (short)lrintf(u * BK_UV / BK_TEX), (short)lrintf(w * BK_UV / BK_TEX), (short)lrintf(mu * BK_UV / BK_MATS), (short)lrintf(mv * BK_UV / BK_MATS)}; bv[bn++] = r;
            for (int x = 0; x < 3; x++) { float f = (&at.x)[x]; c->lo[x] = fminf(c->lo[x], f); c->hi[x] = fmaxf(c->hi[x], f); } }
    }
    printf("  %d unseen surfaces dropped, %d corners; materials:", lost, bn); for (int i = 0; i < 17; i++) printf(" %d", used[i]); printf("\n");
    outN[BK_MESH] = chN * sizeof(BChunk) + bn * sizeof(BVert); out_[BK_MESH] = malloc(outN[BK_MESH]); memcpy(out_[BK_MESH], ch, chN * sizeof(BChunk)); memcpy(out_[BK_MESH] + chN * sizeof(BChunk), bv, bn * sizeof(BVert)); free(bv);
    outN[BK_SKY] = 0; if (!indoor) { outN[BK_SKY] = BK_SKYW * BK_SKYH * 4; out_[BK_SKY] = malloc(outN[BK_SKY]); skyMap = m; run(skyRow, BK_SKYH); }
    outN[BK_PROBES] = BK_PROBE * BK_PROBE * 2 * 4; out_[BK_PROBES] = malloc(outN[BK_PROBES]); run(probeCell, BK_PROBE * BK_PROBE * 2);
    char path[512]; snprintf(path, sizeof(path), "%s/m%02d.bin", dir, m); FILE *f = fopen(path, "wb"); if (!f) { perror(path); exit(1); }
    BHead h = {BK_MAGIC, bn, chN}; fwrite(&h, sizeof(h), 1, f); int bytes = 0;
    for (int b = 0; b < BK_BLOCKS; b++) { h.raw[b] = outN[b]; if (!outN[b]) continue; unsigned char *z = malloc(outN[b] + outN[b] / 200 + 64); h.packed[b] = lz4(out_[b], outN[b], z); fwrite(z, 1, h.packed[b], f); bytes += h.packed[b]; free(z); }
    if (outN[BK_MESH] + bytes > 14200000 || bytes > 5900000) { fprintf(stderr, "map %d is too big for the Vita's work buffer\n", m); exit(1); }
    fseek(f, 0, SEEK_SET); fwrite(&h, sizeof(h), 1, f); if (fclose(f)) { perror(path); exit(1); }
    printf("map %2d: %6d tris -> %6d quads, %4d chunks, %5d light patches at %.1f/m, floor scale %.2f %.2f %.2f, %.2f MB (mesh %.2f)\n", m, n, quadN, chN, patches, dens, top.x, top.y, top.z, bytes / 1e6, h.packed[0] / 1e6); fflush(stdout);
}
static void people(const char *dir) {
    Vert *pv = malloc(PV_MAX * sizeof(Vert)); unsigned short *pi = malloc(PI_MAX * 2); int ni, n; undeadLooks(); n = shapePeople(pv, pi, &ni);
    if (!n) { fprintf(stderr, "people: too many corners\n"); exit(1); }
    int raw = sizeof(mesh) + n * sizeof(Vert) + ni * 2; unsigned char *d = malloc(raw), *z = malloc(raw + raw / 200 + 64);
    memcpy(d, mesh, sizeof(mesh)); memcpy(d + sizeof(mesh), pv, n * sizeof(Vert)); memcpy(d + sizeof(mesh) + n * sizeof(Vert), pi, ni * 2);
    int h[5] = {BK_MAGIC, n, ni, raw, lz4(d, raw, z)}; char path[512]; snprintf(path, sizeof(path), "%s/people.bin", dir); FILE *f = fopen(path, "wb"); if (!f) { perror(path); exit(1); }
    fwrite(h, sizeof(h), 1, f); fwrite(z, 1, h[4], f); if (fclose(f)) { perror(path); exit(1); }
    printf("people: %d corners, %d triangles, %.2f MB (%.2f unpacked)\n", n, ni / 3, h[4] / 1e6, raw / 1e6);
    free(pv); free(pi); free(d); free(z);
}
/* the recorded voices: tools/bake/voices/<group>_<name>.wav, 24 kHz 16-bit mono, packed into one file */
#include <dirent.h>
static int byName(const void *a, const void *b) { return strcmp(a, b); }
static void voices(const char *dir) {
    static char name[64][64]; static short pcm[2400000]; int n = 0, at = 0, head[2 + 64 * 2] = {BK_MAGIC}; struct dirent *e; DIR *d = opendir("tools/bake/voices"); if (!d) { perror("voices"); exit(1); }
    while ((e = readdir(d))) if (strstr(e->d_name, ".wav") && n < 64) snprintf(name[n++], 64, "%.63s", e->d_name);
    closedir(d); qsort(name, n, 64, byName); head[1] = n; char path[512];
    for (int i = 0; i < n; i++) {
        snprintf(path, sizeof(path), "tools/bake/voices/%s", name[i]); FILE *f = fopen(path, "rb"); unsigned char c[8]; int got = 0; if (!f) { perror(path); exit(1); }
        fseek(f, 12, SEEK_SET);
        while (fread(c, 8, 1, f) == 1) { int s = c[4] | c[5] << 8 | c[6] << 16 | c[7] << 24; if (!memcmp(c, "data", 4)) { got = s / 2; if (at + got > 2400000 || fread(pcm + at, 2, got, f) != (size_t)got) got = 0; break; } fseek(f, s + (s & 1), SEEK_CUR); }
        fclose(f); if (!got) { fprintf(stderr, "bad voice %s\n", path); exit(1); }
        head[2 + i * 2] = name[i][0] - '0'; head[3 + i * 2] = got; at += got;
    }
    snprintf(path, sizeof(path), "%s/voices.bin", dir); FILE *f = fopen(path, "wb"); if (!f) { perror(path); exit(1); }
    fwrite(head, 4, 2 + n * 2, f); fwrite(pcm, 2, at, f); if (fclose(f)) { perror(path); exit(1); }
    printf("voices: %d, %.2f MB\n", n, at * 2 / 1e6);
}
static void sounds(const char *dir) {
    makeAllSound(); char path[512]; snprintf(path, sizeof(path), "%s/sound.bin", dir); FILE *f = fopen(path, "wb"); if (!f) { perror(path); exit(1); }
    int h[6] = {BK_MAGIC}, all = 0; for (int i = 0; i < 5; i++) all += h[i + 1] = sndSize[i]; fwrite(h, sizeof(h), 1, f); for (int i = 0; i < 5; i++) fwrite(sndBlock[i], 1, sndSize[i], f); if (fclose(f)) { perror(path); exit(1); }
    printf("sound: %.2f MB\n", all / 1e6);
}
int main(int c, char **v) {
    if (c < 2) { fprintf(stderr, "usage: bake outdir [map|all] [quality]\n"); return 1; }
    float q = c > 3 ? atof(v[3]) : 1; hemi = (int)(96 * q); if (hemi < 8) hemi = 8;
    int one = c > 2 && strcmp(v[2], "all") ? atoi(v[2]) : -1;
    if (one < 0 || one == 99) { people(v[1]); sounds(v[1]); voices(v[1]); }
    for (int m = 0; m < 20; m++) if (one < 0 || one == m) bake(m, v[1]);
    return 0;
}
