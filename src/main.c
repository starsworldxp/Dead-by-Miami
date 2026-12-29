/* VICE DEAD - first-person zombie survival, Miami sunset (PS Vita, vitaGL)
 * Left stick move | Right stick look | R fire | L aim | Square reload
 * Cross jump | Circle sprint | Triangle swap gun | D-pad left/right skin | up medkit | down grenade | Square opens chests | Start pause */
#include <vitaGL.h>
#include <psp2/ctrl.h>
#include <psp2/audioout.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/kernel/processmgr.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <stddef.h>

#define PI 3.14159265f
#define G 144           /* 1m cells */
#define CHESTS 64
#define N 72                /* map is N x N cells of 2m = 144m */
#define MAXZ 20
#define SUNX 0.65f          /* shadow offset per metre of height */
#define SUNZ 0.3f
#define SHADOW RGBA(25,5,50,120)
#define RGBA(r,g,b,a) ((unsigned)(r)|(unsigned)(g)<<8|(unsigned)(b)<<16|(unsigned)(a)<<24)
#define RGB(r,g,b) RGBA(r,g,b,255)

typedef struct { float x, y, z; unsigned c; } Vert;
static Vert sbuf[320000], dbuf[160000], *buf = sbuf;
static int nv, cap = 320000;
static float height[G][G];          /* floor or obstacle height */
static int flow[G][G];
static struct { float x, y, z; int open, pot; } chest[CHESTS];
static struct { float x, z, h; } lift[40];
static int liftN;
static int chestN;
static float oy;
static Vert shad[90000], spill[4000];    /* baked shadows and neon light pools */
static int shadN, spillN;              /* path distance to the player */
static float ox, oz, oc = 1, os, tall = 1; /* model transform */

/* ---------- Sound: synthesized at startup, mixed on its own thread ---------- */
enum { S_RIFLE, S_MP7, S_HURT, S_CLICK, S_BOOM, S_CHEST, S_HUM, S_GROAN, S_DIE, S_GULP, S_DING, S_STEP, S_GULL, S_RELOAD, S_COUNT };
#define SLEN 48000                      /* 1 s at 48 kHz */
static volatile float music, tone = 0.05f; /* club loudness and muffling */
#define BEAT 23226                        /* 124 bpm */
static short mus[BEAT * 16];
static void makeMusic(void) {
    static const float root[4] = {55, 55, 43.65f, 49};          /* A A F G */
    for (int i = 0; i < BEAT * 16; i++) {
        int beat = i / BEAT;
        float t = (i % BEAT) / 48000.0f, off = t - BEAT / 96000.0f, f = root[beat / 4];
        float n = rand() / (float)RAND_MAX * 2 - 1;
        static float last;
        float hiss = n - last; last = n;
        float v = sinf(2*PI*(48*t + 3.2f*(1 - expf(-t*32)))) * expf(-t*9) * 0.8f;        /* kick */
        if (beat & 1) v += hiss * expf(-t*28) * 0.22f;                                  /* clap */
        if (off > 0) {
            v += hiss * expf(-off*25) * 0.14f;                                          /* open hat */
            v += (sinf(2*PI*f*off) + 0.35f*sinf(4*PI*f*off)) * expf(-off*9) * 0.45f;    /* bass */
            v += (sinf(2*PI*f*8*off) + sinf(2*PI*f*9.51f*off) + sinf(2*PI*f*12*off)) * expf(-off*14) * 0.09f;
        }
        mus[i] = (short)(fmaxf(-1, fminf(1, v)) * 20000);
    }
}
static short snd[S_COUNT][SLEN];
static struct { const short *d; volatile int pos; float vol; } voice[12];

static void playv(int id, float vol) {
    static int v;
    voice[v].pos = SLEN;                /* stop before swapping the sample */
    voice[v].d = snd[id]; voice[v].vol = vol;
    voice[v].pos = 0;
    v = (v + 1) % 12;
}
static void play(int id) { playv(id, 1); }
static void makeSounds(void) {
    float low = 0;
    for (int i = 0; i < SLEN; i++) {
        float t = i / 48000.0f, n = rand() / (float)RAND_MAX * 2 - 1;
        low += (n - low) * 0.12f;
        float v[S_COUNT];
        static float low2;
        low2 += (low - low2) * 0.3f;
        float attack = fminf(1, t * 900), clack = t > 0.045f ? expf(-(t - 0.045f) * 160) : 0;
        v[S_RIFLE] = attack * ((n - low) * 0.12f * expf(-t * 70) + low2 * 2.2f * expf(-t * 38)   /* suppressed */
                   + sinf(2*PI*(110*t - 200*t*t)) * expf(-t * 45) * 0.3f) + clack * sinf(2*PI*2400*t) * 0.1f;
        v[S_MP7] = attack * ((n - low) * 0.26f * expf(-t * 75) + low2 * 2.0f * expf(-t * 45)
                 + sinf(2*PI*170*t) * expf(-t * 50) * 0.35f) + clack * sinf(2*PI*3400*t) * 0.12f;
        /* glassy shield crack plus a body thud */
        v[S_HURT] = (sinf(2*PI*2100*t) + sinf(2*PI*3170*t) + sinf(2*PI*4430*t)) * 0.16f * expf(-t * 11)
                  + n * 0.5f * expf(-t * 40) + sinf(2*PI*(190*t - 170*t*t)) * expf(-t * 9) * 0.7f;
        v[S_CLICK] = n * expf(-t * 250) * 0.6f + (t > 0.12f ? n * expf(-(t - 0.12f) * 200) * 0.6f : 0);
        v[S_BOOM] = (low * 3 + sinf(2*PI*(70*t - 50*t*t))) * expf(-t * 8);
        static const float note[5] = {523, 659, 784, 1047, 1319};
        v[S_CHEST] = low * expf(-t * 14) * 1.5f;                      /* lid thud, then rising sparkle */
        for (int k = 0; k < 5; k++) {
            float u = t - 0.07f * k;
            if (u > 0) v[S_CHEST] += (sinf(2*PI*note[k]*u) + 0.3f * sinf(4*PI*note[k]*u)) * expf(-u * 6) * 0.17f;
        }
        float swell = sinf(PI * t);
        v[S_HUM] = (sinf(2*PI*523*t) + sinf(2*PI*787*t) + sinf(2*PI*1049*t)) * swell * (0.6f + 0.4f * sinf(2*PI*9*t)) * 0.12f;
        float ph = 2*PI*(95*t - 18*t*t) + 2.5f * sinf(2*PI*6*t);
        v[S_GROAN] = (sinf(ph) + 0.6f * sinf(2*ph) + 0.4f * sinf(5*ph) + low * 2) * swell * 0.3f;
        v[S_DIE] = (sinf(2*PI*(220*t - 110*t*t)) + 0.5f * sinf(2*PI*(440*t - 220*t*t)) + low * 3) * expf(-t * 4) * 0.35f;
        v[S_GULP] = sinf(2*PI*(300*t + 500*t*t)) * fabsf(sinf(PI*5*t)) * (1 - t) * 0.5f;
        v[S_DING] = (sinf(2*PI*1568*t) + sinf(2*PI*2093*t)) * expf(-t * 4) * 0.25f;
        v[S_STEP] = low * expf(-t * 45) * 1.6f;
        float cry = fmodf(t, 0.33f);
        v[S_GULL] = sinf(2*PI*(1500*cry - 1100*cry*cry) + sinf(2*PI*35*t)) * sinf(PI*cry/0.33f) * (1 - t) * 0.22f;
        v[S_RELOAD] = n * (expf(-t * 90) + (t > 0.3f ? expf(-(t - 0.3f) * 90) : 0)
                    + (t > 0.65f ? expf(-(t - 0.65f) * 60) : 0)) * 0.35f;
        for (int k = 0; k < S_COUNT; k++)
            snd[k][i] = (short)(fmaxf(-1, fminf(1, v[k])) * 22000);
    }
}
static int audioThread(SceSize args, void *argp) {
    static short out[2][256];
    int port = sceAudioOutOpenPort(SCE_AUDIO_OUT_PORT_TYPE_MAIN, 256, 48000, SCE_AUDIO_OUT_MODE_MONO);
    for (int b = 0;; b ^= 1) {
        for (int i = 0; i < 256; i++) {
            int mix = 0;
            static int mp; static float lp;
            lp += (mus[mp] - lp) * tone; mp = (mp + 1) % (BEAT * 16);
            mix += lp * music;
            for (int v = 0; v < 12; v++)
                if (voice[v].d && voice[v].pos < SLEN) mix += voice[v].d[voice[v].pos++] * voice[v].vol;
            out[b][i] = mix > 32767 ? 32767 : (mix < -32768 ? -32768 : mix);
        }
        sceAudioOutOutput(port, out[b]);
    }
    return 0;
}

static void add(float x, float y, float z, unsigned c) {
    if (nv < cap) { Vert v = {x, y, z, c}; buf[nv++] = v; }
}
static void model(float x, float z, float yaw) { ox = x; oz = z; oy = 0; oc = cosf(yaw); os = sinf(yaw); }
static void local(float x, float y, float z, unsigned c) {
    add(ox + x * oc + z * os, oy + y * tall, oz - x * os + z * oc, c);
}
static unsigned shade(unsigned c, float s) {
    return RGBA((c & 255) * s, ((c >> 8) & 255) * s, ((c >> 16) & 255) * s, c >> 24);
}
static void quad(const float *a, const float *b, const float *c, const float *d, unsigned col) {
    const float *v[6] = {a, b, c, a, c, d};
    for (int i = 0; i < 6; i++) local(v[i][0], v[i][1], v[i][2], col);
}
/* Box with fake sunset lighting per face */
static void box(float x, float y, float z, float hx, float hy, float hz, unsigned c) {
    static const int F[5][4] = {{0,4,6,2},{1,3,7,5},{2,6,7,3},{0,2,3,1},{4,5,7,6}};
    static const float S[5][3] = {{1.28f,1.04f,0.84f},{0.42f,0.45f,0.74f},{1.16f,1.05f,0.96f},
                                  {0.88f,0.72f,0.75f},{0.66f,0.57f,0.75f}};
    float p[8][3];
    for (int i = 0; i < 8; i++) {
        p[i][0] = x + ((i & 1) ? hx : -hx);
        p[i][1] = y + ((i & 2) ? hy : -hy);
        p[i][2] = z + ((i & 4) ? hz : -hz);
    }
    for (int f = 0; f < 5; f++)
        for (int k = 0; k < 6; k++) {
            static const int o[6] = {0,1,2,0,2,3};
            int id = F[f][o[k]];
            float ao = (id & 2) ? (hy > 1 ? 1.1f : 1.04f) : (hy > 1 ? 0.52f : (hy > 0.1f ? 0.8f : 1));
            float r = (c & 255) * S[f][0] * ao, g = ((c >> 8) & 255) * S[f][1] * ao,
                  b = ((c >> 16) & 255) * S[f][2] * ao;
            local(p[id][0], p[id][1], p[id][2], RGBA(fminf(r,255), fminf(g,255), fminf(b,255), c >> 24));
        }
}
static void flat(float x0, float z0, float x1, float z1, float y, unsigned c) {
    float a[3] = {x0, y, z0}, b[3] = {x1, y, z0}, d[3] = {x0, y, z1}, e[3] = {x1, y, z1};
    quad(a, b, e, d, c);
}

/* ---------- City ---------- */
static void cast(const Vert *src, int from, int to, Vert *dst, int *n, int max, float floor) {
    for (int i = from; i < to && *n < max; i++) {
        Vert v = src[i];
        float up = v.y - floor; v.x += up * SUNX; v.z += up * SUNZ; v.y = floor + 0.045f; v.c = SHADOW;
        dst[(*n)++] = v;
    }
}
static void soften(const Vert *src, int from, int to, Vert *dst, int *n, int max, float floor) {
    for (int i = from; i < to && *n < max; i++) {        /* wider, fainter penumbra */
        Vert v = src[i];
        float up = v.y - floor; v.x += up * SUNX * 1.12f; v.z += up * SUNZ * 1.12f; v.y = floor + 0.052f;
        v.c = RGBA(25,5,50,55); dst[(*n)++] = v;
    }
}
static void ground(Vert *dst, int *n, float x, float z, unsigned c) {
    Vert v = {x, 0.05f, z, c};
    dst[(*n)++] = v;
}

static void palm(float x, float z) {
    int start = nv;
    float lean = (rand() % 100 - 50) * 0.004f;
    model(x, z, rand() % 628 * 0.01f);
    for (int i = 0; i < 5; i++)
        box(lean * i * i * 0.5f, 0.6f + i * 1.15f, 0, 0.17f - i * 0.015f, 0.6f, 0.17f - i * 0.015f,
            RGB(110 + (i & 1) * 25, 70, 55));
    float tx = lean * 8, ty = 5.9f;
    for (int i = 0; i < 7; i++) {
        float a = i * 2 * PI / 7, c = cosf(a), s = sinf(a);
        unsigned g = RGB(20, 100 + (i & 1) * 35, 80);
        local(tx, ty, 0, g); local(tx + c * 1.5f - s * 0.45f, ty + 0.5f, s * 1.5f + c * 0.45f, g);
        local(tx + c * 2.9f, ty - 0.7f, s * 2.9f, g);
        local(tx, ty, 0, g); local(tx + c * 2.9f, ty - 0.7f, s * 2.9f, g);
        local(tx + c * 1.5f + s * 0.45f, ty + 0.5f, s * 1.5f - c * 0.45f, g);
    }
    cast(buf, start, nv, shad, &shadN, 90000, 0);
    soften(buf, start, nv, shad, &shadN, 90000, 0);
}

static void building(int cx, int cz, int w, int d, float h) {
    static const unsigned pastel[5] = {RGB(235,130,160), RGB(110,200,185), RGB(240,170,125),
                                       RGB(125,165,220), RGB(175,140,210)};
    static const unsigned neon[3] = {RGB(255,40,170), RGB(30,240,255), RGB(190,90,255)};
    for (int i = cx * 2; i < (cx + w) * 2; i++)
        for (int j = cz * 2; j < (cz + d) * 2; j++) height[i][j] = h;
    float hx = w, hz = d, x = cx * 2 + hx, z = cz * 2 + hz;
    unsigned c = pastel[rand() % 5], n = neon[rand() % 3];
    model(0, 0, 0);
    {   /* footprint swept away from the sun */
        float x0 = x - hx, x1 = x + hx, z0 = z - hz, z1 = z + hz, a = h * SUNX, b = h * SUNZ;
        float p[6][2] = {{x0,z0},{x1,z0},{x1+a,z0+b},{x1+a,z1+b},{x0+a,z1+b},{x0,z1}};
        for (int i = 1; i < 5; i++) {
            const int t[3] = {0, i, i + 1};
            for (int k = 0; k < 3; k++) ground(shad, &shadN, p[t[k]][0], p[t[k]][1], SHADOW);
        }
        unsigned in = (n & 0xFFFFFF) | 0x66000000, out = n & 0xFFFFFF;
        float q[4][2] = {{x0,z0},{x1,z0},{x1,z1},{x0,z1}}, r[4][2] = {{x0-3,z0-3},{x1+3,z0-3},{x1+3,z1+3},{x0-3,z1+3}};
        for (int i = 0; i < 4; i++) {
            int j = (i + 1) % 4;
            ground(spill, &spillN, q[i][0], q[i][1], in);  ground(spill, &spillN, q[j][0], q[j][1], in);
            ground(spill, &spillN, r[j][0], r[j][1], out); ground(spill, &spillN, q[i][0], q[i][1], in);
            ground(spill, &spillN, r[j][0], r[j][1], out); ground(spill, &spillN, r[i][0], r[i][1], out);
        }
    }
    for (int i = 0; i < 4; i++) {                   /* ambient occlusion skirt */
        int j = (i + 1) % 4;
        float q[4][2] = {{x-hx,z-hz},{x+hx,z-hz},{x+hx,z+hz},{x-hx,z+hz}};
        float r[4][2] = {{x-hx-1.6f,z-hz-1.6f},{x+hx+1.6f,z-hz-1.6f},{x+hx+1.6f,z+hz+1.6f},{x-hx-1.6f,z+hz+1.6f}};
        unsigned in = RGBA(20,5,35,130), o = RGBA(20,5,35,0);
        ground(shad,&shadN,q[i][0],q[i][1],in); ground(shad,&shadN,q[j][0],q[j][1],in); ground(shad,&shadN,r[j][0],r[j][1],o);
        ground(shad,&shadN,q[i][0],q[i][1],in); ground(shad,&shadN,r[j][0],r[j][1],o);  ground(shad,&shadN,r[i][0],r[i][1],o);
    }
    box(x, h / 2, z, hx, h / 2, hz, c);
    box(x, h + 0.15f, z, hx + 0.15f, 0.15f, hz + 0.15f, n);        /* neon roofline */
    if (h < 6) box(x, 3.0f, z, hx + 0.5f, 0.1f, hz + 0.5f, n);     /* awning */
    for (int side = 0; side < 4; side++) {
        float half = side < 2 ? hx : hz, out = (side < 2 ? hz : hx) + 0.03f;
        model(x, z, side < 2 ? side * PI : (side == 2 ? PI / 2 : -PI / 2));
        for (float wy = 1.5f; wy < h - 0.8f; wy += 2.8f)
            for (float u = -half + 1.5f; u < half - 0.8f; u += 2.6f) {
                unsigned wc = rand() % 3 ? RGB(45,40,85) : (rand() & 1 ? RGB(255,215,130) : RGB(150,235,255));
                float a[3] = {u - 0.6f, wy - 0.7f, out}, b[3] = {u + 0.6f, wy - 0.7f, out};
                float e[3] = {u + 0.6f, wy + 0.7f, out}, f[3] = {u - 0.6f, wy + 0.7f, out};
                float a2[3] = {u - 0.72f, wy - 0.84f, out - 0.012f}, b2[3] = {u + 0.72f, wy - 0.84f, out - 0.012f};
                float e2[3] = {u + 0.72f, wy + 0.8f, out - 0.012f}, f2[3] = {u - 0.72f, wy + 0.8f, out - 0.012f};
                quad(a2, b2, e2, f2, RGB(245,225,220));
                local(a[0], a[1], a[2], shade(wc, 0.75f)); local(b[0], b[1], b[2], shade(wc, 0.75f)); local(e[0], e[1], e[2], wc);
                local(a[0], a[1], a[2], shade(wc, 0.75f)); local(e[0], e[1], e[2], wc); local(f[0], f[1], f[2], wc);
                box(u, wy, out, 0.025f, 0.7f, 0.012f, RGB(90,70,100));
            }
    }
}

static void tower(int x, int z, int h);
/* a solid box that also blocks movement up to its top */
static void prop(int x0, int z0, int x1, int z1, float y0, float h, unsigned c) {
    model(0, 0, 0);
    box((x0 + x1) / 2.0f, (y0 + h) / 2, (z0 + z1) / 2.0f, (x1 - x0) / 2.0f, (h - y0) / 2, (z1 - z0) / 2.0f, c);
    for (int i = x0; i < x1; i++)
        for (int j = z0; j < z1; j++) height[i][j] = h;
}
static void addChest(float x, float y, float z) {
    if (chestN < CHESTS) { chest[chestN].x = x; chest[chestN].y = y; chest[chestN].z = z; chestN++; }
}
/* stairs round three sides, roof terrace, and a lift on the front */
static void tower(int x, int z, int h) {
    for (int k = 0; k < 42; k++) {
        float t = fminf(h, 0.5f * (k + 1));
        unsigned c = k & 1 ? RGB(205,190,205) : RGB(180,162,185);
        if (k < 14) prop(x+22, z+10+k, x+24, z+11+k, 0, t, c);
        else if (k < 28) prop(x+35-k, z+22, x+36-k, z+24, 0, t, c);
        else prop(x+8, z+49-k, x+10, z+50-k, 0, t, c);
    }
    for (int i = 10; i < 22; i++)                   /* parapet, open beside stairs and at gaps */
        for (int j = 10; j < 22; j++) {
            int oi = i == 10 ? -1 : (i == 21 ? 1 : 0), oj = j == 10 ? -1 : (j == 21 ? 1 : 0);
            if ((!oi && !oj) || height[x+i+oi][z+j+oj] >= h || i == 15 || i == 16 || j == 15 || j == 16) continue;
            prop(x+i, z+j, x+i+1, z+j+1, h, h + 0.7f, RGB(90,210,230));
        }
    prop(x+14, z+9, x+15, z+10, 0, 3, RGB(70,60,90));       /* lift shaft, bottom */
    prop(x+17, z+9, x+18, z+10, 0, 3, RGB(70,60,90));
    prop(x+14, z+10, x+15, z+11, h, h + 2.6f, RGB(70,60,90)); /* and top */
    prop(x+17, z+10, x+18, z+11, h, h + 2.6f, RGB(70,60,90));
    model(0, 0, 0);
    box(x+16, 2.9f, z+9.5f, 2, 0.12f, 0.6f, RGB(255,200,60));
    box(x+16, h + 2.65f, z+10.5f, 2, 0.1f, 0.6f, RGB(255,200,60));
    prop(x+12, z+17, x+14, z+19, h, h + 0.5f, RGB(255,90,150));  /* lounger */
    if (liftN < 40) { lift[liftN].x = x+16; lift[liftN].z = z; lift[liftN++].h = h; }
    addChest(x+19, h, z+19);
}
/* enterable house, with stairs up to a sun deck beside it */
static void villa(int x, int z) {
    unsigned wall = RGB(240,215,205), trim = RGB(40,215,225), wood = RGB(150,100,75);
    int start = nv;
    model(0, 0, 0);
    flat(x + 9, z + 9, x + 18, z + 18, 0.04f, RGB(175,120,85));
    for (int i = 0; i < 9; i++)
        for (int j = 0; j < 9; j++) {
            int edge = i == 0 || j == 0 || i == 8 || j == 8;
            int door = (i == 3 || i == 4) && (j == 0 || j == 8);
            if (edge && !door) prop(x+9+i, z+9+j, x+10+i, z+10+j, 0, 3.4f, wall);
        }
    model(0, 0, 0);
    box(x + 13.5f, 3.5f, z + 13.5f, 4.8f, 0.12f, 4.8f, trim);              /* roof */
    flat(x + 9, z + 9, x + 18, z + 18, 3.37f, RGB(150,120,140));          /* ceiling */
    box(x + 13.5f, 3.3f, z + 13.5f, 0.5f, 0.05f, 0.5f, RGB(255,240,190)); /* lamp */
    prop(x + 15, z + 11, x + 17, z + 12, 0, 1.0f, RGB(210,50,110));        /* sofa */
    prop(x + 11, z + 14, x + 12, z + 16, 0, 0.9f, wood);                   /* table */
    for (int i = 0; i < 6; i++)                                            /* stairs */
        prop(x + 19, z + 9 + i, x + 23, z + 10 + i, 0, 0.5f * (i + 1), RGB(185,165,180));
    prop(x + 19, z + 15, x + 23, z + 23, 0, 3.0f, RGB(225,150,135));       /* deck */
    cast(buf, start, nv, shad, &shadN, 90000, 0);
    soften(buf, start, nv, shad, &shadN, 90000, 0);
    addChest(x + 16, 0, z + 16);
    addChest(x + 21, 3.0f, z + 21);
}
static void car(int x, int z, unsigned paint) {
    int start = nv;
    prop(x, z, x + 2, z + 4, 0.25f, 0.95f, paint);
    model(0, 0, 0);
    box(x + 1, 1.18f, z + 2.3f, 0.85f, 0.25f, 0.95f, RGB(45,60,105));      /* glass */
    box(x + 1, 1.46f, z + 2.4f, 0.8f, 0.04f, 0.65f, paint);
    for (int i = 0; i < 4; i++) {
        float wx = x + (i & 1 ? 2.02f : -0.02f), wz = z + (i & 2 ? 3.2f : 0.8f);
        box(wx, 0.36f, wz, 0.12f, 0.36f, 0.36f, RGB(28,24,34));
        box(wx, 0.36f, wz, 0.14f, 0.17f, 0.17f, RGB(200,200,215));
    }
    box(x + 1, 0.7f, z + 4.02f, 0.8f, 0.07f, 0.02f, RGB(255,245,200));
    box(x + 1, 0.7f, z - 0.02f, 0.8f, 0.07f, 0.02f, RGB(255,30,60));
    cast(buf, start, nv, shad, &shadN, 90000, 0);
    soften(buf, start, nv, shad, &shadN, 90000, 0);
}
static void lamp(float x, float z) {
    int start = nv;
    model(0, 0, 0);
    box(x, 2.3f, z, 0.07f, 2.3f, 0.07f, RGB(60,55,80));
    box(x, 4.65f, z, 0.3f, 0.12f, 0.3f, RGB(255,225,160));
    cast(buf, start, nv, shad, &shadN, 90000, 0);
    soften(buf, start, nv, shad, &shadN, 90000, 0);
    for (int i = 0; i < 10; i++) {                   /* pool of light */
        float a = i * PI / 5, b = a + PI / 5;
        ground(spill, &spillN, x, z, RGBA(255,190,100,95));
        ground(spill, &spillN, x + cosf(a) * 3.5f, z + sinf(a) * 3.5f, RGBA(255,190,100,0));
        ground(spill, &spillN, x + cosf(b) * 3.5f, z + sinf(b) * 3.5f, RGBA(255,190,100,0));
    }
}

static float clubX, clubZ;               /* inside corner of the nightclub */
static void club(int x, int z) {
    int X = x + 9, Z = z + 9;
    unsigned wall = RGB(65,35,105), pink = RGB(255,40,170), cyan = RGB(30,240,255), gold = RGB(255,200,60);
    clubX = X; clubZ = Z;
    prop(X+13, Z, X+14, Z+14, 0, 5, wall);
    prop(X, Z, X+13, Z+1, 0, 5, wall);
    prop(X, Z+13, X+13, Z+14, 0, 5, wall);
    prop(X, Z+1, X+1, Z+5, 0, 5, wall);
    prop(X, Z+9, X+1, Z+13, 0, 5, wall);
    model(0, 0, 0);
    box(X+0.5f, 4.1f, Z+7, 0.5f, 0.9f, 2, wall);                  /* over the door */
    box(X+7, 5.15f, Z+7, 7.2f, 0.15f, 7.2f, pink);
    flat(X, Z, X+14, Z+14, 4.95f, RGB(30,15,50));                 /* ceiling */
    flat(X, Z, X+14, Z+14, 0.04f, RGB(40,22,60));
    flat(X-6, Z+5.5f, X, Z+8.5f, 0.045f, RGB(170,20,60));         /* red carpet */
    static const int sign[4] = {074447, 044447, 055557, 065656};  /* CLUB */
    for (int l = 0; l < 4; l++)
        for (int p = 0; p < 15; p++)
            if (sign[l] >> (14 - p) & 1)
                box(X - 0.1f, 4.75f - (p / 3) * 0.3f, Z + 4.9f + l * 1.15f + (p % 3) * 0.3f,
                    0.08f, 0.14f, 0.14f, l & 1 ? cyan : pink);
    prop(X+11, Z+4, X+12, Z+10, 0, 1.1f, cyan);                   /* DJ booth */
    prop(X+12, Z+1, X+13, Z+3, 0, 2.4f, RGB(20,20,28));           /* speakers */
    prop(X+12, Z+11, X+13, Z+13, 0, 2.4f, RGB(20,20,28));
    prop(X+2, Z+12, X+10, Z+13, 0, 0.5f, pink);                   /* VIP sofa */
    prop(X+5, Z+10, X+7, Z+11, 0, 0.7f, gold);                    /* table */
    model(0, 0, 0);
    for (int i = 0; i < 18; i++)                                  /* cash stacks */
        box(X + 5.25f + (i % 4) * 0.5f, 0.75f + (i / 8) * 0.09f, Z + 10.3f + (i / 4 % 2) * 0.4f,
            0.18f, 0.04f, 0.1f, i & 1 ? RGB(80,185,100) : RGB(130,220,140));
    addChest(X+2, 0, Z+2);
}
static void city(void) {
    srand(7);                                   /* same city every run */
    model(0, 0, 0);
    for (int i = 0; i < 48; i++)                                    /* mottled asphalt */
        for (int j = 0; j < 48; j++) {
            int v = rand() % 9;
            flat(i * 3, j * 3, i * 3 + 3, j * 3 + 3, 0, RGB(52 + v, 43 + v, 70 + v));
        }
    flat(-14, -100, 0, 250, -0.02f, RGB(215,165,125));              /* beach */
    flat(-250, -100, -14, 250, -0.05f, RGB(40,110,145));            /* ocean */
    flat(144, -100, 250, 250, -0.02f, RGB(60,45,70));
    for (int i = 0; i < 9; i++) {                   /* umbrellas and towels */
        float z = 10 + i * 15, x = -5 - (i % 3) * 2;
        box(x, 1.1f, z, 0.05f, 1.1f, 0.05f, RGB(240,240,240));
        box(x, 2.25f, z, 1.2f, 0.08f, 1.2f, i & 1 ? RGB(255,70,120) : RGB(40,210,220));
        flat(x + 0.6f, z - 1, x + 1.8f, z + 1, 0.02f, RGB(250,210,90));
        flat(-14, z - 7, -13.6f, z + 7, 0.01f, RGB(225,245,250));   /* surf */
    }
    addChest(-9, 0, 40); addChest(-9, 0, 100);
    for (int bx = 0; bx < 6; bx++)
        for (int bz = 0; bz < 6; bz++) {
            int cx = bx * 12, cz = bz * 12;
            float x = cx * 2, z = cz * 2;
            int park = (bx == 2 && bz == 2) || (bx == 4 && bz == 1) || (bx == 1 && bz == 4);
            model(0, 0, 0);
            flat(x + 8, z + 8, x + 24, z + 24, 0.02f, park ? RGB(45,120,90) : RGB(150,115,135));
            for (int k = 0; k < 24; k += 4) {       /* lane markings */
                flat(x + 3.9f, z + k, x + 4.1f, z + k + 2, 0.03f, RGB(255,200,90));
                flat(x + k, z + 3.9f, x + k + 2, z + 4.1f, 0.03f, RGB(255,200,90));
            }
            for (int k = 10; k < 23; k += 2)           /* sidewalk seams */
                flat(x + k, z + 8, x + k + 0.06f, z + 24, 0.035f, RGB(105,80,105));
            for (int k = 0; k < 6; k++)                /* crosswalk */
                flat(x + 8.5f + k, z + 0.6f, x + 9 + k, z + 3, 0.032f, RGB(215,200,215));
            lamp(x + 7.7f, z + 16);
            if ((bx + bz * 2) % 3 == 0) car(cx * 2 + 1, cz * 2 + 12, (bx & 1) ? RGB(255,45,120) : RGB(250,250,250));
            if ((bx + bz) % 4 == 1) addChest(x + 16, 0, z + 6.5f);
            if (bx == 3 && bz == 2) club(cx * 2, cz * 2);
            else if (park) villa(cx * 2, cz * 2);
            else {
                if (rand() % 3 == 0) {              /* two small houses */
                    building(cx + 5, cz + 5, 6, 2, 4.5f);
                    building(cx + 5, cz + 9, 6, 2, 4.5f);
                } else {
                    int h = 7 + rand() % 12;
                    building(cx + 5, cz + 5, 6, 6, h); tower(cx * 2, cz * 2, h);
                }
            }
            palm(x + 8.6f, z + 8.6f); palm(x + 23.4f, z + 23.4f);
                    }
    model(0, 0, 0);
    for (int i = 0; i < 14; i++) {                  /* distant skyline */
        float h = 12 + rand() % 28;
        box(165 + rand() % 20, h / 2, i * 11, 4, h / 2, 4, RGB(75,45,100));
        box(i * 11, h / 2, 170, 4, h / 2, 4, RGB(75,45,100));
        box(i * 11, h / 2, -28, 4, h / 2, 4, RGB(75,45,100));
    }
}

static void sky(float px, float pz) {
    static const float Y[4] = {-10, 12, 55, 160};
    static const unsigned C[4] = {RGB(255,150,110), RGB(240,90,150), RGB(95,45,135), RGB(30,18,70)};
    model(px, pz, 0);
    for (int i = 0; i < 16; i++)
        for (int k = 0; k < 3; k++) {
            float a = i * PI / 8, b = a + PI / 8;
            float p[4][3] = {{cosf(a)*200, Y[k], sinf(a)*200}, {cosf(b)*200, Y[k], sinf(b)*200},
                             {cosf(b)*200, Y[k+1], sinf(b)*200}, {cosf(a)*200, Y[k+1], sinf(a)*200}};
            const int o[6] = {0,1,2,0,2,3};
            for (int v = 0; v < 6; v++)
                local(p[o[v]][0], p[o[v]][1], p[o[v]][2], C[o[v] < 2 ? k : k + 1]);
        }
    for (int i = 0; i < 70; i++)                    /* stars */
        { float a = i * 2.4f, y = 90 + i * 37 % 60, q = 0.35f + (i % 3) * 0.15f, x = cosf(a) * 190, z = sinf(a) * 190;
          local(x - q, y, z, RGB(235,225,255)); local(x + q, y, z, RGB(235,225,255)); local(x, y + q * 2, z, RGB(235,225,255)); }
    for (int i = 0; i < 14; i++) {                  /* soft streaked clouds */
        float a = i * 1.7f, y = 30 + i * 13 % 35, w = 0.13f + (i % 4) * 0.04f;
        float l[3] = {cosf(a - w) * 195, y, sinf(a - w) * 195}, t[3] = {cosf(a) * 195, y + 3.5f, sinf(a) * 195};
        float r[3] = {cosf(a + w) * 195, y, sinf(a + w) * 195}, d[3] = {cosf(a) * 195, y - 1.5f, sinf(a) * 195};
        quad(l, d, r, t, i & 1 ? RGB(255,140,160) : RGB(190,85,170));
    }
    for (int i = 0; i < 24; i++) {                  /* glow round the sun */
        float a = i * PI / 12, c = a + PI / 12;
        local(-192, 26, 0, RGB(255,190,110));
        local(-192, 26 + sinf(a) * 36, cosf(a) * 36, RGB(235,95,150));
        local(-192, 26 + sinf(c) * 36, cosf(c) * 36, RGB(235,95,150));
    }
    for (int i = 0; i < 24; i++) {                  /* setting sun over the ocean */
        float a = i * PI / 12, b = a + PI / 12;
        local(-190, 26, 0, RGB(255,235,140));
        local(-190, 26 + sinf(a) * 24, cosf(a) * 24, RGB(255,90,130));
        local(-190, 26 + sinf(b) * 24, cosf(b) * 24, RGB(255,90,130));
    }
}

/* ---------- Collision and pathfinding ---------- */
static float floorAt(float x, float z) {
    if (x < -13.5f || z < 0.5f || x >= 143.5f || z >= 143.5f) return 99;
    if (x < 0) return 0;
    return height[(int)x][(int)z];
}
static float under(float x, float z) {       /* highest floor under a body */
    const float r = 0.3f;
    return fmaxf(fmaxf(floorAt(x - r, z - r), floorAt(x + r, z - r)),
                 fmaxf(floorAt(x - r, z + r), floorAt(x + r, z + r)));
}
static void walk(float *x, float *z, float feet, float dx, float dz) {
    if (under(*x + dx, *z) <= feet + 0.55f) *x += dx;
    if (under(*x, *z + dz) <= feet + 0.55f) *z += dz;
}
static void pathfind(float px, float pz) {          /* flood that respects steps */
    static int q[G * G];
    int head = 0, tail = 0, sx = px < 0 ? 0 : px, sz = pz;
    memset(flow, 0, sizeof(flow));
    flow[sx][sz] = 1; q[tail++] = sx * G + sz;
    while (head < tail) {
        int x = q[head] / G, z = q[head++] % G;
        const int d[4][2] = {{1,0},{-1,0},{0,1},{0,-1}};
        for (int i = 0; i < 4; i++) {
            int a = x + d[i][0], b = z + d[i][1];
            if (a < 0 || b < 0 || a >= G || b >= G || flow[a][b] || fabsf(height[a][b] - height[x][z]) > 0.55f) continue;
            flow[a][b] = flow[x][z] + 1; q[tail++] = a * G + b;
        }
    }
}
static void disc(float x, float y, float z, float r, unsigned c) {
    model(x, z, 0);
    for (int i = 0; i < 12; i++) {
        float a = i * PI / 6, b = a + PI / 6;
        local(0, y, 0, c);
        local(cosf(a) * r, y, sinf(a) * r, c & 0xFFFFFF);
        local(cosf(b) * r, y, sinf(b) * r, c & 0xFFFFFF);
    }
}

/* ---------- HUD: rectangles, tiny 3x5 font ---------- */
static void rect(float x, float y, float w, float h, unsigned c) {
    add(x, y, 0, c); add(x + w, y, 0, c); add(x + w, y + h, 0, c);
    add(x, y, 0, c); add(x + w, y + h, 0, c); add(x, y + h, 0, c);
}
static void text(float x, float y, float s, const char *t, unsigned c) {
    static const char *keys = "0123456789ACDEGLMOPRSTVWFIQUN<>";
    static const int font[] = {075557,026227,071747,071717,055711,074717,074757,071111,075757,075717,
        025755,034443,065556,074747,034553,044447,057755,025552,065644,065655,034216,072222,055552,055775,074744,072227,025563,055557,065555,012421,042124};
    for (; *t; t++, x += 4 * s) {
        const char *k = strchr(keys, *t);
        if (!k) continue;
        for (int i = 0; i < 15; i++)
            if (font[k - keys] >> (14 - i) & 1) rect(x + (i % 3) * s, y + (i / 3) * s, s, s, c);
    }
}
static void number(float x, float y, float s, int v, unsigned c) {
    char t[12]; int i = 11; t[11] = 0;
    do { t[--i] = '0' + v % 10; v /= 10; } while (v);
    text(x, y, s, t + i, c);
}

typedef struct { float x, z, yaw, t, hit, atk, die, y; int hp; } Zombie;
static Zombie zed[MAXZ];

static float dance;                     /* raises arms for clubbers */
static int sides = 8;                   /* fewer for distant zombies */
/* Smooth-lit tapered tube from a to b. depth squashes the cross-section. */
static void tube(float ax, float ay, float az, float ar, float bx, float by, float bz, float br,
                 float depth, unsigned c) {
    int along = fabsf(bz - az) > fabsf(by - ay);        /* arm (Z) or upright (Y) */
    float p[2][13][3]; unsigned col[13];
    for (int i = 0; i <= sides; i++) {
        float a = i * 2 * PI / sides, u = cosf(a), v = sinf(a);
        float nx = u, ny = along ? v : 0, nz = along ? 0 : v;
        float d = fmaxf(0, -(nx * oc + nz * os) * 0.75f + ny * 0.55f - (nz * oc - nx * os) * 0.35f);
        float r = (c & 255) * (0.72f + 0.42f * d), g = ((c >> 8) & 255) * (0.70f + 0.38f * d),
              b = ((c >> 16) & 255) * (0.72f + 0.30f * d);
        r += 28 * d * d * d * d; g += 26 * d * d * d * d; b += 22 * d * d * d * d;
        float rim = powf(fmaxf(0, nx * oc + nz * os), 4); r += 45 * rim; g += 22 * rim;
        col[i] = RGB(fminf(r,255), fminf(g,255), fminf(b,255));
        for (int e = 0; e < 2; e++) {
            float rad = e ? br : ar;
            p[e][i][0] = (e ? bx : ax) + u * rad;
            p[e][i][1] = (e ? by : ay) + (along ? v * rad * depth : 0);
            p[e][i][2] = (e ? bz : az) + (along ? 0 : v * rad * depth);
        }
    }
    #define V(e,i) local(p[e][i][0], p[e][i][1], p[e][i][2], col[i])
    for (int i = 0; i < sides; i++) {
        V(0,i); V(0,i+1); V(1,i+1); V(0,i); V(1,i+1); V(1,i);
        local(bx, by, bz, col[i]); V(1,i); V(1,i+1);     /* end cap */
    }
    #undef V
}

static void ball(float x, float y, float z, float r, unsigned c) {
    for (int s = -1; s <= 1; s += 2) {
        tube(x, y, z, r, x, y + s * r * 0.7f, z, r * 0.72f, 1, c);
        tube(x, y + s * r * 0.7f, z, r * 0.72f, x, y + s * r, z, r * 0.2f, 1, c);
    }
}
static void zombie(const Zombie *e, int i) {
    static const unsigned skins[3] = {RGB(250,212,184), RGB(242,198,168), RGB(253,222,200)};
    static const unsigned blondes[3] = {RGB(250,215,120), RGB(255,232,165), RGB(215,170,90)};
    static const unsigned outfits[4] = {RGB(200,35,60), RGB(245,245,248), RGB(40,35,52), RGB(70,150,215)};
    static const unsigned suits[3] = {RGB(45,45,58), RGB(40,55,100), RGB(195,180,155)};
    int man = i & 1, k = i / 2, glam = i == 0;
    unsigned skin = skins[man ? 1 + k % 2 : k % 3], hair = man ? RGB(42,30,30) : blondes[k % 3];
    unsigned wear = man ? suits[k % 3] : outfits[k % 4];
    unsigned legs = man ? shade(wear, 0.8f) : (k & 1 ? RGB(60,85,140) : skin);   /* jeans or skirt */
    unsigned shoes = man ? RGB(70,42,30) : outfits[(k + 2) % 4];
    if (glam) { hair = RGB(255,225,140); wear = RGB(225,20,60); legs = RGB(55,85,150); shoes = RGB(250,250,250); }
    if (e->hit > 0) skin = wear = legs = RGB(255,255,255);
    float w = sinf(e->t * 7), x = sinf(e->t * 3.5f) * 0.05f, b = man ? 1.2f : 1;  /* build */
    model(e->x, e->z, e->yaw); oy = e->y;
    tall = e->hp > 0 ? 1 : fmaxf(0.08f, e->die / 0.6f);
    for (int s = -1; s <= 1; s += 2) {
        float step = w * s * 0.18f, arm = w * s * 0.07f, l = s * 0.11f, a = s * 0.25f * b + x;
        tube(l, 0.50f, step * 0.7f, 0.065f * b, l, 0.93f, 0, 0.095f * b, 1, legs);
        tube(l, 0.07f, step, 0.045f * b, l, 0.52f, step * 0.7f, 0.07f * b, 1, legs);
        tube(l, 0.05f, step - 0.05f, 0.06f, l, 0.04f, step + 0.19f, 0.04f, 0.7f, shoes);
        tube(a, 1.50f, 0.11f, 0.055f * b, a + s * 0.04f, 1.36f + dance * 0.1f, 0.30f, 0.042f * b, 1, man ? wear : skin);
        tube(a + s * 0.04f, 1.36f + dance * 0.1f, 0.30f, 0.042f * b, a, 1.34f + arm + dance * 0.5f, 0.66f - dance * 0.3f, 0.028f, 1, man ? wear : skin);
        tube(a, 1.34f + arm + dance * 0.5f, 0.65f - dance * 0.3f, 0.032f, a, 1.33f + arm + dance * 0.62f, 0.77f - dance * 0.32f, 0.02f, 0.6f, skin);
        if (!man) {            /* fitted top has a bust shape; face-framing hair */
            if (glam) {     /* scoop neckline: skin above, red cups below */
                tube(s * 0.08f + x, 1.405f, 0.17f, 0.094f, s * 0.085f + x, 1.40f, 0.315f, 0.06f, 1, skin);
                tube(s * 0.083f + x, 1.355f, 0.18f, 0.09f, s * 0.088f + x, 1.35f, 0.33f, 0.052f, 1, wear);
            } else tube(s * 0.082f + x, 1.39f, 0.16f, 0.092f, s * 0.082f + x, 1.375f, 0.295f, 0.045f, 1, wear);
            tube(s * 0.14f + x, 1.55f, 0.20f, 0.03f, s * 0.13f + x, 1.93f, 0.22f, 0.05f, 1, hair);
        }
        box(s * 0.05f + x, 1.815f, 0.308f, 0.016f, 0.015f, 0.006f, RGB(8,8,10));   /* black eyes */
    }
    if (glam) box(x, 1.425f, 0.268f, 0.007f, 0.05f, 0.004f, shade(skin, 0.62f));
    tube(0, 0.86f, 0.02f, man ? 0.19f : 0.205f, 0, 1.04f, 0.04f, man ? 0.18f : 0.135f, 0.68f, man ? legs : wear);
    if (!man && !(k & 1)) tube(0, 0.70f, 0.02f, 0.21f, 0, 0.95f, 0.02f, 0.19f, 0.7f, wear);
    tube(0, 1.03f, 0.04f, man ? 0.18f : 0.13f, x, 1.29f, 0.09f, man ? 0.2f : 0.14f, 0.65f, man ? wear : skin);
    if (glam) {
        tube(x, 1.28f, 0.09f, 0.155f, x, 1.36f, 0.10f, 0.175f, 0.68f, wear);
        tube(x, 1.36f, 0.10f, 0.175f, x, 1.46f, 0.11f, 0.2f, 0.68f, skin);
    } else tube(x, 1.28f, 0.09f, man ? 0.2f : 0.155f, x, 1.46f, 0.11f, 0.2f * b, 0.68f, wear);
    tube(x, 1.46f, 0.11f, 0.2f * b, x, 1.57f, 0.12f, 0.085f, 0.6f, man ? wear : skin);
    tube(x, 1.55f, 0.13f, 0.048f * b, x, 1.69f, 0.17f, 0.046f * b, 1, skin);
    {   /* rounded skull, jaw and chin */
        static const float Y[6] = {1.66f, 1.71f, 1.77f, 1.85f, 1.91f, 1.945f}, Rm[6] = {0.085f, 0.12f, 0.135f, 0.138f, 0.112f, 0.05f};
        for (int k2 = 0; k2 < 5; k2++)
            tube(x, Y[k2], 0.17f, k2 == 0 && !man ? 0.055f : Rm[k2], x, Y[k2+1], 0.17f, Rm[k2+1], 1, skin);
    }
    if (sides > 5)
        for (int s = -1; s <= 1; s += 2) {
            ball(x + s * 0.136f, 1.795f, 0.17f, 0.026f, skin);                                  /* ears */
            ball(x + s * 0.25f * b, 1.49f, 0.11f, 0.068f * b, wear);                            /* shoulders */
            ball(x + s * 0.11f, 0.52f, w * s * 0.126f, 0.066f * b, legs);                       /* knees */
            box(x + s * 0.052f, 1.846f, 0.306f, 0.03f, 0.006f, 0.006f, shade(hair, 0.7f));      /* brows */
            box(x + s * (0.25f * b - 0.03f), 1.34f + w * s * 0.07f + dance * 0.55f, 0.73f - dance * 0.3f, 0.012f, 0.012f, 0.035f, skin);
            if (!man) ball(x + s * 0.145f, 1.755f, 0.18f, 0.014f, RGB(255,205,70));             /* earrings */
        }
    if (sides > 5) {
        tube(x * 0.5f, 1.02f, 0.04f, man ? 0.187f : 0.138f, x * 0.5f, 1.065f, 0.043f, man ? 0.189f : 0.14f, 0.68f, RGB(35,28,32));  /* belt */
        box(x * 0.5f, 1.043f, 0.04f + (man ? 0.132f : 0.098f), 0.028f, 0.02f, 0.006f, RGB(255,205,70));
    }
    if (man && sides > 5) {
        box(x, 1.46f, 0.256f, 0.017f, 0.085f, 0.004f, RGB(170,25,50));                          /* tie */
        for (int s = -1; s <= 1; s += 2) box(x + s * 0.062f, 1.55f, 0.235f, 0.02f, 0.05f, 0.008f, shade(wear, 0.7f));
    }
    if (man) {
        box(x, 1.54f, 0.245f, 0.045f, 0.1f, 0.008f, RGB(240,240,240));          /* shirt */
        box(x, 1.815f, 0.312f, 0.115f, 0.03f, 0.008f, RGB(12,12,18));           /* shades */
        for (int s = -1; s <= 1; s += 2)
            box(s * 0.135f + x, 1.825f, 0.23f, 0.006f, 0.008f, 0.085f, RGB(12,12,18));
        if (sides > 4) box(x - 0.05f, 1.825f, 0.321f, 0.022f, 0.005f, 0.001f, RGB(140,160,200));
        tube(x, 1.88f, 0.17f, 0.148f, x, 1.99f, 0.11f, 0.095f, 1, hair);        /* slicked back */
        tube(x, 1.72f, 0.07f, 0.09f, x, 1.93f, 0.08f, 0.135f, 0.7f, hair);
        box(x, 1.54f, 0.245f, 0.045f, 0.1f, 0.008f, RGB(240,240,240));          /* shirt */
    } else {
        tube(x, 1.88f, 0.15f, 0.165f, x, 2.03f, 0.14f, 0.08f, 1, hair);
        tube(x - w * 0.04f, 1.30f, -0.02f, 0.11f, x, 1.93f, 0.05f, 0.165f, 0.55f, hair);
    }
    box(x, 1.775f, 0.312f, 0.016f, 0.028f, 0.012f, shade(skin, 0.92f));         /* nose */
    if (sides > 4)
        box(x, 1.722f, 0.29f, 0.04f, 0.011f, 0.008f, man ? RGB(150,85,75) : RGB(205,70,90));
    tall = 1;
}

static void clubbers(float t, float d2) {
    static const struct { float x, z, yaw; int who; } c[7] = {{12.5f,7,-PI/2,3}, {4,11.5f,PI,1},
        {8,11.5f,PI,5}, {9,10.5f,-2.4f,7}, {5,4,-1.2f,0}, {7,7,-2,2}, {5,7,1,9}};
    model(0, 0, 0);
    for (int i = 0; i < 48; i++) {                                /* light-up dance floor */
        int k = (i + i / 6 + (int)(t * 2.07f)) % 3;
        float x = clubX + 3 + i / 8, z = clubZ + 2 + i % 8;
        flat(x + 0.05f, z + 0.05f, x + 0.95f, z + 0.95f, 0.06f,
             k == 0 ? RGB(255,40,170) : (k == 1 ? RGB(30,200,255) : RGB(130,60,230)));
    }
    box(clubX + 6, 4.3f, clubZ + 6, 0.35f, 0.35f, 0.35f, (int)(t * 8) & 1 ? RGB(240,245,255) : RGB(160,180,210));
    for (int i = 0; i < 16; i++)                                  /* raining cash */
        box(clubX + 3 + (i * 37 % 70) * 0.1f, 4.5f - fmodf(t * 0.8f + i * 0.29f, 4.4f),
            clubZ + 8 + (i * 23 % 40) * 0.1f, 0.09f, 0.008f, 0.05f, RGB(130,220,140));
    for (int i = 0; i < 7; i++) {
        Zombie e = {clubX + c[i].x, clubZ + c[i].z, c[i].yaw, t * 0.6f + i, 0, 0, 0, 0, 1};
        dance = 0.5f + 0.5f * sinf(t * 2 * PI * 2.067f + i);
        e.y = dance * 0.06f;
        sides = d2 < 144 ? 8 : 5;
        zombie(&e, c[i].who);
    }
    dance = 0;
}
static void draw(const Vert *base, int first, int count) {
    for (; count > 0; first += 30000, count -= 30000) {
        const char *p = (const char *)base + first * sizeof(Vert);
        glVertexPointer(3, GL_FLOAT, sizeof(Vert), p);
        glColorPointer(4, GL_UNSIGNED_BYTE, sizeof(Vert), p + offsetof(Vert, c));
        glDrawArrays(GL_TRIANGLES, 0, count > 30000 ? 30000 : count);
    }
}

/* ---------- Gun skins: each face is split into small shimmering facets ---------- */
static int skin;                        /* 0 steel, 1 gold, 2 diamond */
static float clockT;
static void skinBox(float x, float y, float z, float hx, float hy, float hz, unsigned base) {
    box(x, y, z, hx, hy, hz, base);
    if (!skin) return;
    for (int f = 0; f < 4; f++) {       /* left, right, top, back */
        float o[3] = {x - hx, y - hy, z - hz}, u[3] = {0, 0, 2 * hz}, v[3] = {0, 2 * hy, 0};
        float light = f == 2 ? 1.1f : (f == 3 ? 0.75f : 0.9f);
        if (f < 2) o[0] = x + (f ? hx + 0.0005f : -hx - 0.0005f);
        if (f == 2) { o[1] = y + hy + 0.0005f; v[0] = 2 * hx; v[1] = 0; }
        if (f == 3) { o[2] = z + hz + 0.0005f; u[0] = 2 * hx; u[2] = 0; }
        int nu = 1 + (int)((u[0] + u[2]) / 0.022f), nw = 1 + (int)((v[0] + v[1]) / 0.022f);
        for (int i = 0; i < nu; i++)
            for (int j = 0; j < nw; j++) {
                float p[4][3];
                for (int c = 0; c < 4; c++) {
                    float a = (float)(i + (c == 1 || c == 2)) / nu, b = (float)(j + (c > 1)) / nw;
                    for (int d = 0; d < 3; d++) p[c][d] = o[d] + u[d] * a + v[d] * b;
                }
                for (int t = 0; t < 6; t++) {
                    static const int id[6] = {0,1,2,0,2,3};
                    float h = sinf(i * 12.9f + j * 78.2f + f * 37.0f + (t / 3) * 5.1f) * 437.5f;
                    h -= floorf(h);
                    float along = p[id[t]][2] * 16 + p[id[t]][1] * 20;
                    float glint = powf(fmaxf(0, sinf(along - clockT * 3)), 14);
                    float r, g, b;
                    if (skin == 1) {            /* polished gold with engraved swirls */
                        float swirl = sinf(p[id[t]][2] * 110 + sinf(p[id[t]][1] * 130) * 2.5f);
                        float k = fabsf(swirl) < 0.3f ? 0.62f : 1;
                        float sheen = 0.5f + 0.5f * sinf(along * 0.7f);
                        r = (200 + 55 * sheen) * k; g = (145 + 65 * sheen) * k; b = (25 + 55 * sheen) * k;
                    } else {                    /* diamond: hard-edged ice facets */
                        float k = h * h;
                        r = 75 + 180 * k; g = 140 + 115 * k; b = 190 + 65 * h;
                        if (sinf(clockT * 6 + h * 60) > 0.9f) glint = 1.3f;
                    }
                    r = fminf(255, r * light + glint * 120); g = fminf(255, g * light + glint * 120);
                    b = fminf(255, b * light + glint * 140);
                    local(p[id[t]][0], p[id[t]][1], p[id[t]][2], RGB(r, g, b));
                }
            }
    }
}

/* ---------- Game ---------- */
int main(void) {
    vglInitExtended(0x100000, 960, 544, 0x1000000, SCE_GXM_MULTISAMPLE_4X);
    sceCtrlSetSamplingMode(SCE_CTRL_MODE_ANALOG);

    makeSounds(); makeMusic();
    SceUID th = sceKernelCreateThread("audio", audioThread, 0x10000100, 0x10000, 0, 0, NULL);
    sceKernelStartThread(th, 0, NULL);
    int gun = 0, paused = 0, choice = 0, mags[2], res[2];
    float hitX = 0, hitZ = 0, hitT = 0;     /* where the last damage came from */
    float shield = 0, gx3 = 0, gy3 = 0, gz3 = 0, vx3 = 0, vy3 = 0, vz3 = 0, fuse = 0, boom = 0;
    float ride = 0; int up = 0, at = -1;
    int meds = 1, nades = 2, near = -1, lastWave = 1;
    city();
    int worldN = nv;
    memcpy(sbuf + nv, spill, spillN * sizeof(Vert)); nv += spillN;
    memcpy(sbuf + nv, shad, shadN * sizeof(Vert)); nv += shadN;
    GLuint vbo;
    glGenBuffers(1, &vbo);
    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    glBufferData(GL_ARRAY_BUFFER, nv * sizeof(Vert), sbuf, GL_STATIC_DRAW);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    buf = dbuf; cap = 160000;

    const GLfloat fog[4] = {0.75f, 0.32f, 0.55f, 1};
    glFogi(GL_FOG_MODE, GL_EXP2);
    glFogf(GL_FOG_DENSITY, 0.011f);
    glFogfv(GL_FOG_COLOR, fog);

    float px = 52, pz = 52, py = 0, vy = 0, yaw = 0, pitch = 0, health, hurt, cool, reload;
    float spawnT, recoil = 0, marker = 0, bob = 0;
    int wave, left, score, frame = 0, dead = 0, restart = 1;
    unsigned prev = 0;
    float fps = 60;
    SceUInt64 last = sceKernelGetProcessTimeWide();

    for (;;) {
        if (restart) {
            memset(zed, 0, sizeof(zed));
            px = 52; pz = 52; health = 100; hurt = cool = reload = 0; spawnT = 3;
            for (int i = 0; i < chestN; i++) chest[i].open = chest[i].pot = 0;
            ride = 0; shield = 0; meds = 1; nades = 2; fuse = boom = 0; py = 0; lastWave = 1;
            mags[0] = 30; res[0] = 180; mags[1] = 40; res[1] = 240;
            gun = paused = 0; hitT = 0; wave = 1; left = 8; score = dead = restart = 0;
            pathfind(px, pz);
        }
        SceUInt64 now = sceKernelGetProcessTimeWide();
        float dt = fminf((now - last) / 1000000.0f, 0.05f);
        last = now;
        clockT += dt;
        fps += (1.0f / fmaxf(dt, 0.001f) - fps) * 0.05f;

        SceCtrlData pad;
        sceCtrlPeekBufferPositive(0, &pad, 1);
        unsigned hit = pad.buttons & ~prev;
        if (paused || dead) music = 0;
        prev = pad.buttons;
        float lx = (pad.lx - 128) / 127.0f, ly = (pad.ly - 128) / 127.0f;
        float rx = (pad.rx - 128) / 127.0f, ry = (pad.ry - 128) / 127.0f;
        if (lx * lx + ly * ly < 0.05f) lx = ly = 0;
        if (fabsf(rx) < 0.18f) rx = 0;
        if (fabsf(ry) < 0.18f) ry = 0;
        int aim = (pad.buttons & SCE_CTRL_LTRIGGER) != 0;
        int alive = 0;

        if (dead) {
            if (hit & SCE_CTRL_START) restart = 1;
        } else if (paused) {
            if (hit & SCE_CTRL_UP) choice = (choice + 3) % 4;
            if (hit & SCE_CTRL_DOWN) choice = (choice + 1) % 4;
            if (choice == 1 && (hit & (SCE_CTRL_LEFT | SCE_CTRL_RIGHT | SCE_CTRL_CROSS)))
                skin = (skin + (hit & SCE_CTRL_LEFT ? 2 : 1)) % 3;
            if (hit & SCE_CTRL_START) paused = 0;
            if (hit & SCE_CTRL_CROSS) {
                if (choice == 0) paused = 0;
                else if (choice == 2) restart = 1;
                else if (choice == 3) break;
            }
        } else if (hit & SCE_CTRL_START) { paused = 1; choice = 0; }
        else {
            /* look: squared response for fine aiming */
            yaw -= rx * fabsf(rx) * (aim ? 1.4f : 3.2f) * dt;
            pitch = fminf(1.2f, fmaxf(-1.2f, pitch - ry * fabsf(ry) * (aim ? 1.0f : 2.2f) * dt));
            float sp = (pad.buttons & SCE_CTRL_CIRCLE) && !aim ? 8 : (aim ? 2.5f : 5);
            float fx = sinf(yaw), fz = cosf(yaw);
            if (ride <= 0) walk(&px, &pz, py, (-fx * ly - fz * lx) * sp * dt, (-fz * ly + fx * lx) * sp * dt);
            bob += (fabsf(lx) + fabsf(ly)) * sp * dt * 1.6f;
            if (ride <= 0 && (hit & SCE_CTRL_CROSS) && py <= under(px, pz) + 0.01f) vy = 4.5f;
            vy -= 13 * dt; py += vy * dt;
            if (py <= under(px, pz)) { py = under(px, pz); vy = 0; }

            /* lift */
            if (ride <= 0) {
                at = -1;
                for (int i = 0; i < liftN; i++) {
                    int top = py > 3;
                    if (fabsf(px - lift[i].x) < 0.9f && fabsf(pz - lift[i].z - (top ? 10.5f : 9.5f)) < 0.6f &&
                        fabsf(py - (top ? lift[i].h : 0)) < 0.3f) { at = i; up = !top; }
                }
                if (at >= 0 && (hit & SCE_CTRL_TRIANGLE)) {
                    ride = 2.4f; hit &= ~SCE_CTRL_TRIANGLE; play(S_CLICK);
                    px = lift[at].x; pz = lift[at].z + (up ? 9.5f : 10.5f); yaw = up ? PI : 0; pitch = 0;
                }
            } else {
                float old = ride; ride -= dt; hit &= ~SCE_CTRL_TRIANGLE;
                if (old > 1.2f && ride <= 1.2f) {
                    py = up ? lift[at].h : 0; vy = 0; yaw = up ? 0 : PI;
                    pz = lift[at].z + (up ? 10.5f : 9.5f); play(S_DING);
                }
            }

            /* chests, medkits, grenades */
            for (int i = 0; i < chestN; i++) {
                float dx = chest[i].x - px, dz = chest[i].z + 0.8f - pz;
                if (chest[i].pot && shield < 100 && dx * dx + dz * dz < 1.2f && fabsf(chest[i].y - py) < 1) {
                    chest[i].pot = 0; shield = fminf(100, shield + 50); play(S_GULP);
                }
            }
            near = -1;
            for (int i = 0; i < chestN; i++) {
                float dx = chest[i].x - px, dz = chest[i].z - pz;
                if (!chest[i].open && dx * dx + dz * dz < 4 && fabsf(chest[i].y - py) < 1) near = i;
            }
            if (near >= 0 && (hit & SCE_CTRL_SQUARE)) {
                chest[near].open = 1; hit &= ~SCE_CTRL_SQUARE; play(S_CHEST);
                res[0] += 60; res[1] += 80; chest[near].pot = 1;
                if (rand() & 1) meds++; else nades++;
            }
            if (hit & SCE_CTRL_LEFT) skin = (skin + 2) % 3;
            if ((hit & SCE_CTRL_UP) && meds > 0 && health < 100) { meds--; health = fminf(100, health + 60); play(S_CLICK); }
            if ((hit & SCE_CTRL_DOWN) && nades > 0 && fuse <= 0) {
                nades--; fuse = 1.6f;
                gx3 = px; gy3 = py + 1.5f; gz3 = pz;
                vx3 = fx * cosf(pitch) * 13; vz3 = fz * cosf(pitch) * 13; vy3 = sinf(pitch) * 13 + 3;
            }
            if (fuse > 0) {
                fuse -= dt; vy3 -= 13 * dt;
                float nx = gx3 + vx3 * dt, nz = gz3 + vz3 * dt;
                if (floorAt(nx, gz3) > gy3) vx3 *= -0.5f; else gx3 = nx;
                if (floorAt(gx3, nz) > gy3) vz3 *= -0.5f; else gz3 = nz;
                gy3 += vy3 * dt;
                float f = floorAt(gx3, gz3) + 0.08f;
                if (gy3 < f) { gy3 = f; vy3 *= -0.4f; vx3 *= 0.7f; vz3 *= 0.7f; }
                if (fuse <= 0) {
                    boom = 0.45f; play(S_BOOM);
                    for (int i = 0; i < MAXZ; i++) {
                        Zombie *e = &zed[i];
                        float dx = e->x - gx3, dz = e->z - gz3;
                        if (e->hp > 0 && dx * dx + dz * dz < 25 && fabsf(e->y - gy3) < 2.5f) {
                            e->hp -= 30; e->hit = 0.15f;
                            if (e->hp <= 0) { e->die = 0.6f; score += 60; play(S_DIE); }
                        }
                    }
                }
            }

            /* weapon */
            cool -= dt; hitT -= dt;
            if (hit & SCE_CTRL_RIGHT) skin = (skin + 1) % 3;
            int size = gun ? 40 : 30;
            if (hit & SCE_CTRL_TRIANGLE) { gun ^= 1; reload = 0; cool = 0.25f; play(S_CLICK); }
            else if (reload > 0) {
                reload -= dt;
                if (reload <= 0) {
                    int take = size - mags[gun] < res[gun] ? size - mags[gun] : res[gun];
                    mags[gun] += take; res[gun] -= take;
                }
            } else if (((hit & SCE_CTRL_SQUARE) || mags[gun] == 0) && mags[gun] < size && res[gun] > 0) {
                reload = gun ? 1.2f : 1.5f; play(S_RELOAD);
            } else if ((pad.buttons & SCE_CTRL_RTRIGGER) && cool <= 0 && mags[gun] > 0) {
                mags[gun]--; cool = gun ? 0.065f : 0.11f; recoil = 1;
                play(gun ? S_MP7 : S_RIFLE);
                float dx = fx * cosf(pitch), dy = sinf(pitch), dz = fz * cosf(pitch);
                float reach = 0;               /* how far before a wall or floor */
                for (; reach < 60; reach += 0.25f) {
                    float x = px + dx * reach, y = 1.7f + py + dy * reach, z = pz + dz * reach;
                    if (y < 0 || (x >= 0 && z >= 0 && x < 144 && z < 144 && y < height[(int)x][(int)z])) break;
                }
                Zombie *best = 0; int head = 0;
                for (int i = 0; i < MAXZ; i++) {
                    Zombie *e = &zed[i];
                    if (e->hp <= 0) continue;
                    float t = ((e->x - px) * dx + (e->z - pz) * dz) / (dx * dx + dz * dz);
                    float ex = px + dx * t - e->x, ez = pz + dz * t - e->z, y = 1.7f + py + dy * t - e->y;
                    if (t > 0 && t < reach && ex * ex + ez * ez < 0.22f && y > 0 && y < 2.05f) {
                        reach = t; best = e; head = y > 1.6f;
                    }
                }
                if (best) {
                    best->hp -= (head ? 3 : 1) * (gun ? 1 : 2); best->hit = 0.08f; marker = 0.12f;
                    if (best->hp <= 0) { play(S_DIE); best->die = 0.6f; score += head ? 100 : 60; res[gun] += 5; }
                }
                pitch += (gun ? 0.6f : 1.0f) * (aim ? 0.004f : 0.01f);
            }

            /* zombies: spawn, path to player, attack */
            if (++frame % 20 == 0) pathfind(px, pz);
            spawnT -= dt;
            for (int i = 0; i < MAXZ; i++) {
                Zombie *e = &zed[i];
                if (e->hp <= 0) {
                    e->die -= dt;
                    if (e->die > 0) continue;
                    if (left > 0 && spawnT <= 0) {
                        float x = 1 + rand() % 142, z = 1 + rand() % 142;
                        float d = (x - px) * (x - px) + (z - pz) * (z - pz);
                        if (floorAt(x, z) == 0 && d > 400 && d < 2500) {
                            e->x = x; e->z = z; e->y = 0; e->hp = 4 + wave; e->hit = 0; e->atk = 0.5f;
                            e->t = rand() % 100; left--; spawnT = 0.5f;
                        }
                    }
                    continue;
                }
                alive++;
                e->y += (under(e->x, e->z) - e->y) * fminf(1, dt * 12);
                e->t += dt; e->hit -= dt; e->atk -= dt;
                float tx = px, tz = pz, dx = px - e->x, dz = pz - e->z;
                int cx = e->x < 0 ? 0 : e->x, cz = e->z;
                if (dx * dx + dz * dz > 2.5f && px >= 1 && e->x >= 1) {       /* follow the flow field */
                    int best = flow[cx][cz] ? flow[cx][cz] : 99999;
                    for (int a = -1; a <= 1; a += 2) {
                        if (cx + a >= 0 && cx + a < G && flow[cx+a][cz] && flow[cx+a][cz] < best)
                            { best = flow[cx+a][cz]; tx = cx + a + 0.5f; tz = cz + 0.5f; }
                        if (cz + a >= 0 && cz + a < G && flow[cx][cz+a] && flow[cx][cz+a] < best)
                            { best = flow[cx][cz+a]; tx = cx + 0.5f; tz = cz + a + 0.5f; }
                    }
                }
                float far = dx * dx + dz * dz;
                if (far < 500 && rand() % 350 == 0) playv(S_GROAN, 1 - far / 600);
                e->yaw = atan2f(tx - e->x, tz - e->z);
                float s = fminf(4.2f, 1.5f + wave * 0.25f + (i % 4) * 0.2f) * dt;
                if (dx * dx + dz * dz > 1.4f) walk(&e->x, &e->z, e->y, sinf(e->yaw) * s, cosf(e->yaw) * s);
                else if (fabsf(py - e->y) < 1 && e->atk <= 0) {
                    { float soak = fminf(shield, 14); shield -= soak; health -= 14 - soak; }
                    hurt = 4; e->atk = 0.9f;
                    hitX = e->x; hitZ = e->z; hitT = 1.2f; play(S_HURT);
                }
            }
            if (left == 0 && alive == 0) { wave++; left = 5 + wave * 3; spawnT = 5; res[0] += 90; res[1] += 120; }
            hurt -= dt;
            if (hurt <= 0) health = fmaxf(health, fminf(50, health + 25 * dt));
            if (wave != lastWave) {                  /* chests refill each wave */
                lastWave = wave;
                for (int i = 0; i < chestN; i++) chest[i].open = chest[i].pot = 0;
            }
            boom -= dt;
            {
                float dx = px - clubX - 7, dz = pz - clubZ - 7, d = sqrtf(dx * dx + dz * dz);
                int inside = fabsf(dx) < 6 && fabsf(dz) < 6 && py < 4;
                float nearby = fmaxf(0, 1 - d / 60);
                music = inside ? 1 : nearby * nearby * 0.9f;
                tone = inside ? 1 : 0.02f + 0.2f * nearby * nearby;
            }
            static float humT;
            if ((humT -= dt) <= 0) {                 /* unopened chests shimmer nearby */
                float best = 12;
                for (int i = 0; i < chestN; i++) {
                    float dx = chest[i].x - px, dz = chest[i].z - pz, dy = chest[i].y - py;
                    if (!chest[i].open) best = fminf(best, dx * dx + dz * dz + dy * dy * 4);
                }
                if (best < 12) { playv(S_HUM, 0.22f * (1 - best / 16)); humT = 0.95f; }   /* about 3 m */
            }
            if (health <= 0) dead = 1;
        }
        recoil = fmaxf(0, recoil - dt * 9); marker -= dt;

        /* ---------- Render ---------- */
        glDepthMask(GL_TRUE);
        glClearColor(0.12f, 0.07f, 0.27f, 1);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        glEnableClientState(GL_VERTEX_ARRAY);
        glEnableClientState(GL_COLOR_ARRAY);
        glMatrixMode(GL_PROJECTION); glLoadIdentity();
        gluPerspective(aim ? 45 : 68, 960.0f / 544.0f, 0.1f, 450);
        glMatrixMode(GL_MODELVIEW); glLoadIdentity();
        float ey = 1.7f + py + sinf(bob) * 0.04f;
        float lookX = sinf(yaw) * cosf(pitch), lookY = sinf(pitch), lookZ = cosf(yaw) * cosf(pitch);
        gluLookAt(px, ey, pz, px + lookX, ey + lookY, pz + lookZ, 0, 1, 0);

        nv = 0;
        sky(px, pz);
        int skyN = nv;
        static Vert zshad[90000];
        int zs = 0;
        for (int i = 0; i < MAXZ; i++) {
            if (zed[i].hp <= 0 && zed[i].die <= 0) continue;
            float dx = zed[i].x - px, dz = zed[i].z - pz, d2 = dx * dx + dz * dz;
            if (d2 > 8100 || dx * sinf(yaw) + dz * cosf(yaw) < -3) continue;   /* not visible */
            sides = d2 < 100 ? 10 : (d2 < 400 ? 7 : 5);
            int from = nv;
            zombie(&zed[i], i);
            if (d2 < 900) cast(dbuf, from, nv, zshad, &zs, 90000, zed[i].y);
        }
        {
            float dx = clubX + 7 - px, dz = clubZ + 7 - pz, d2 = dx * dx + dz * dz;
            if (d2 < 900) clubbers(clockT, d2);
        }
        for (int i = 0; i < chestN; i++) {
            model(chest[i].x, chest[i].z, 0); oy = chest[i].y;
            box(0, 0.25f, 0, 0.5f, 0.25f, 0.32f, RGB(150,90,45));
            box(0, chest[i].open ? 0.8f : 0.57f, chest[i].open ? -0.34f : 0, 0.52f,
                chest[i].open ? 0.3f : 0.09f, chest[i].open ? 0.06f : 0.34f, RGB(255,200,50));
            box(0, 0.3f, 0.33f, 0.07f, 0.1f, 0.02f, RGB(255,230,90));
            for (int s = -1; s <= 1; s += 2) box(s * 0.36f, 0.25f, 0, 0.045f, 0.265f, 0.335f, RGB(225,170,45));
        }
        for (int i = 0; i < chestN; i++)
            if (chest[i].pot) {                          /* shield potion */
                model(chest[i].x, chest[i].z + 0.8f, clockT * 2); oy = chest[i].y + 0.15f + sinf(clockT * 3) * 0.07f;
                box(0, 0.2f, 0, 0.14f, 0.17f, 0.14f, RGB(40,140,255));
                box(0, 0.42f, 0, 0.06f, 0.06f, 0.06f, RGB(190,230,255));
                box(0, 0.5f, 0, 0.08f, 0.03f, 0.08f, RGB(250,210,60));
            }
        if (ride > 0) {                                  /* sliding lift doors */
            float t = 2.4f - ride, shut = fminf(1, fminf(t, ride) / 0.8f);
            model(lift[at].x, lift[at].z, 0); oy = py;
            for (int s = -1; s <= 1; s += 2)
                box(s * (1 - 0.5f * shut), 1.3f, py > 3 ? 10.95f : 9.05f, 0.5f * shut + 0.01f, 1.3f, 0.04f, RGB(190,195,215));
        }
        if (fuse > 0) { model(gx3, gz3, fuse * 9); oy = gy3; box(0, 0, 0, 0.08f, 0.1f, 0.08f, RGB(90,160,70)); }
        int zedN = nv - skyN;
        int fxAt = nv;                                  /* additive effects */
        for (int i = 0; i < chestN; i++)
            if (!chest[i].open)
                disc(chest[i].x, chest[i].y + 0.07f, chest[i].z, 1.3f + sinf(clockT * 3) * 0.15f, RGBA(255,200,40,150));
        if (boom > 0) {
            float r = (0.45f - boom) * 12 + 0.5f;
            for (int k = 0; k < 5; k++)
                disc(gx3, gy3 + k * 0.35f, gz3, r * (1 - k * 0.15f), RGBA(255,170 - k * 20,50, boom * 500));
        }
        model(0, 0, 0);
        for (int i = 0; i < 120; i++) {
            float x = -16 - (i * 47 % 160), z = pz + (i * 31 % 41 - 20) * (1 - x * 0.02f);
            float a = fmaxf(0, sinf(clockT * 2.5f + i * 1.9f));
            flat(x, z, x + 0.25f, z + 1.3f, 0.02f, RGBA(255,200,130, a * 170));
        }
        int fxN = nv - fxAt;

        glDisable(GL_BLEND);
        glEnable(GL_DEPTH_TEST);
        glDisable(GL_FOG);
        glDepthMask(GL_FALSE);
        draw(dbuf, 0, skyN);
        glDepthMask(GL_TRUE);
        glEnable(GL_FOG);
        glBindBuffer(GL_ARRAY_BUFFER, vbo);
        draw(0, 0, worldN);
        glBindBuffer(GL_ARRAY_BUFFER, 0);
        draw(dbuf, skyN, zedN);

        /* shadows: depth test stops overlaps from darkening twice */
        glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        glBindBuffer(GL_ARRAY_BUFFER, vbo);
        draw(0, worldN + spillN, shadN);
        glBindBuffer(GL_ARRAY_BUFFER, 0);
        draw(zshad, 0, zs);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE); glDepthMask(GL_FALSE);    /* neon light pools */
        glBindBuffer(GL_ARRAY_BUFFER, vbo);
        draw(0, worldN, spillN);
        glBindBuffer(GL_ARRAY_BUFFER, 0);
        draw(dbuf, fxAt, fxN);
        glDepthMask(GL_TRUE); glDisable(GL_BLEND);

        /* gun, drawn in view space on top of the world */
        glDisable(GL_FOG);
        glClear(GL_DEPTH_BUFFER_BIT);
        glLoadIdentity();
        int gunAt = nv;
        model(0, 0, 0);
        float gx = aim ? 0 : 0.2f;               /* aiming lines the sights up with center */
        float gy = (aim ? -0.1f : -0.22f) - (reload > 0 ? 0.18f : 0) + (aim ? 0 : sinf(bob) * 0.006f);
        float gz = -0.6f + recoil * 0.04f, muzzle;
        unsigned metal = RGB(62,60,78), black = RGB(32,30,42), glove = RGB(75,55,60);
        if (gun) {                               /* MP7 */
            skinBox(gx, gy, gz, 0.04f, 0.055f, 0.15f, metal);
            skinBox(gx, gy + 0.005f, gz - 0.19f, 0.032f, 0.038f, 0.045f, black);
            box(gx, gy + 0.01f, gz - 0.26f, 0.014f, 0.014f, 0.03f, black);
            skinBox(gx, gy - 0.1f, gz + 0.04f, 0.028f, 0.065f, 0.038f, black);   /* grip */
            skinBox(gx, gy - 0.2f, gz + 0.04f, 0.022f, 0.05f, 0.028f, metal);    /* magazine */
            box(gx, gy - 0.095f, gz - 0.13f, 0.021f, 0.05f, 0.022f, black);  /* foregrip */
            skinBox(gx, gy + 0.01f, gz + 0.19f, 0.024f, 0.028f, 0.05f, black);   /* stock */
            box(gx, gy + 0.01f, gz - 0.34f, 0.023f, 0.023f, 0.06f, black);  /* suppressor */
            muzzle = gz - 0.41f;
        } else {                                 /* SCAR */
            unsigned tan = RGB(188,158,102), dk = RGB(148,122,80);
            skinBox(gx, gy + 0.018f, gz - 0.07f, 0.035f, 0.036f, 0.27f, tan);     /* upper + handguard */
            skinBox(gx, gy - 0.038f, gz + 0.04f, 0.031f, 0.024f, 0.13f, dk);      /* lower */
            for (int i = 0; i < 12; i++)                                          /* top rail */
                box(gx, gy + 0.059f, gz + 0.16f - i * 0.04f, 0.018f, 0.006f, 0.012f, black);
            for (int i = 0; i < 3; i++)                                           /* side vents */
                box(gx - 0.036f, gy + 0.012f, gz - 0.19f - i * 0.055f, 0.002f, 0.012f, 0.018f, black);
            skinBox(gx, gy - 0.095f, gz - 0.045f, 0.022f, 0.04f, 0.036f, dk);     /* curved magazine */
            skinBox(gx, gy - 0.158f, gz - 0.065f, 0.022f, 0.03f, 0.036f, dk);
            box(gx, gy - 0.095f, gz + 0.09f, 0.022f, 0.052f, 0.026f, black);      /* grip */
            skinBox(gx, gy + 0.022f, gz + 0.26f, 0.022f, 0.02f, 0.065f, tan);     /* stock */
            skinBox(gx, gy - 0.05f, gz + 0.27f, 0.02f, 0.012f, 0.055f, tan);
            skinBox(gx, gy - 0.015f, gz + 0.33f, 0.028f, 0.066f, 0.016f, tan);
            box(gx, gy + 0.012f, gz - 0.39f, 0.014f, 0.014f, 0.06f, black);       /* barrel */
            box(gx, gy + 0.012f, gz - 0.55f, 0.031f, 0.031f, 0.11f, black);       /* suppressor */
            for (int i = 0; i < 4; i++)
                box(gx, gy + 0.012f, gz - 0.47f - i * 0.055f, 0.033f, 0.033f, 0.006f, RGB(70,66,80));
            box(gx + 0.037f, gy + 0.022f, gz - 0.01f, 0.002f, 0.014f, 0.04f, black);   /* ejection port */
            box(gx - 0.044f, gy + 0.035f, gz - 0.1f, 0.012f, 0.007f, 0.007f, black);    /* charging handle */
            box(gx, gy - 0.092f, gz + 0.04f, 0.006f, 0.005f, 0.032f, black);            /* trigger guard */
            box(gx, gy - 0.07f, gz + 0.045f, 0.004f, 0.018f, 0.004f, black);
            muzzle = gz - 0.68f;
        }
        for (int s = -1; s <= 1; s += 2) {       /* two rear posts */
            box(gx + s * 0.022f, gy + 0.077f, gz + 0.12f, 0.007f, 0.023f, 0.008f, black);
            box(gx + s * 0.022f, gy + 0.095f, gz + 0.129f, 0.003f, 0.003f, 0.001f, RGB(60,255,120));
        }
        box(gx, gy + 0.077f, gz - 0.19f, 0.005f, 0.023f, 0.006f, black);     /* front post */
        box(gx, gy + 0.096f, gz - 0.183f, 0.004f, 0.004f, 0.001f, RGB(255,70,50));
        box(gx + 0.03f, gy - 0.11f, gz + 0.07f, 0.045f, 0.045f, 0.06f, glove);
        for (int i = 0; i < 4; i++)                                       /* fingers and sleeves */
            box(gx - 0.038f, gy - 0.052f, gz - 0.2f + i * 0.026f, 0.014f, 0.022f, 0.011f, shade(glove, 1.25f));
        box(gx + 0.075f, gy - 0.16f, gz + 0.17f, 0.045f, 0.045f, 0.09f, RGB(45,45,58));
        box(gx - 0.09f, gy - 0.14f, gz - 0.08f, 0.04f, 0.04f, 0.09f, RGB(45,45,58));
        box(gx - 0.04f, gy - 0.08f, gz - 0.16f, 0.038f, 0.038f, 0.055f, glove);
        if (recoil > 0.5f) {
            box(gx, gy + 0.012f, muzzle, 0.022f, 0.004f, 0.004f, RGB(255,190,90));
            box(gx, gy + 0.012f, muzzle, 0.004f, 0.022f, 0.004f, RGB(255,190,90));
            box(gx, gy + 0.012f, muzzle, 0.01f, 0.01f, 0.01f, RGB(255,230,180));
        }
        draw(dbuf, gunAt, nv - gunAt);

        /* HUD */
        glMatrixMode(GL_PROJECTION); glLoadIdentity();
        glOrtho(0, 960, 544, 0, -1, 1);
        glMatrixMode(GL_MODELVIEW); glLoadIdentity();
        glDisable(GL_DEPTH_TEST);
        glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        int hudAt = nv;
        unsigned white = RGB(255,255,255), cross = marker > 0 ? RGB(255,60,60) : white;
        if (!aim || marker > 0) {
            rect(466, 271, 9, 2, cross); rect(485, 271, 9, 2, cross);
            rect(479, 258, 2, 9, cross); rect(479, 277, 2, 9, cross);
        }
        if (hitT > 0) {                          /* curved arc pointing at the attacker */
            float dir = atan2f(hitX - px, hitZ - pz) - yaw;
            for (int i = -10; i < 10; i++) {
                float a = dir + i * 0.065f, b = a + 0.065f;
                unsigned al = (unsigned)(235 * fminf(1, hitT) * (1 - fabsf(i + 0.5f) / 11));
                unsigned in = RGBA(255,30,40,al), out = RGBA(255,0,20,0);
                float ax = -sinf(a), ay = -cosf(a), bx = -sinf(b), by = -cosf(b);
                add(480 + ax*150, 272 + ay*150, 0, in);  add(480 + bx*150, 272 + by*150, 0, in);
                add(480 + bx*215, 272 + by*215, 0, out); add(480 + ax*150, 272 + ay*150, 0, in);
                add(480 + bx*215, 272 + by*215, 0, out); add(480 + ax*215, 272 + ay*215, 0, out);
            }
        }
        if (health < 100) rect(0, 0, 960, 544, RGBA(200, 0, 30, (100 - health) * 1.2f));
        rect(24, 505, 204, 18, RGBA(0,0,0,140));
        rect(26, 507, fmaxf(0, health) * 2, 14, RGB(40,240,200));
        rect(24, 482, 204, 18, RGBA(0,0,0,140));
        rect(26, 484, shield * 2, 14, RGB(60,150,255));
        text(26, 458, 4, "MED", white);   number(80, 458, 4, meds, white);
        text(120, 458, 4, "NADE", white); number(190, 458, 4, nades, white);
        if (near >= 0 && !dead) text(420, 340, 6, "OPEN", RGB(255,210,60));
        if (at >= 0 && ride <= 0 && !dead) text(350, 380, 5, "TRIANGLE LIFT", white);
        if (ride > 0.8f && ride < 1.6f) rect(0, 0, 960, 544, RGBA(0,0,0, 200 * (1 - fabsf(ride - 1.2f) / 0.4f)));
        number(790, 495, 7, mags[gun], mags[gun] > 5 ? white : RGB(255,80,80));
        number(860, 505, 5, res[gun], RGB(190,180,220));
        text(790, 465, 5, gun ? "MP7" : "SCAR", RGB(40,240,200));
        text(790, 440, 4, skin == 0 ? "STANDARD" : (skin == 1 ? "GOLD" : "DIAMOND"), white);
        if (reload > 0) text(430, 320, 5, "RELOAD", white);
        text(410, 18, 5, "WAVE", RGB(255,60,170));
        number(500, 18, 5, wave, white);
        number(840, 18, 5, score, RGB(255,220,100));
        number(175, 18, 3, (int)(fps + 0.5f), RGB(120,255,120));      /* frame rate */
        rect(14, 14, 144, 144, RGBA(10,5,30,150));              /* minimap */
        for (int i = 0; i < G; i += 2)
            for (int j = 0; j < G; j += 2)
                if (height[i][j] > 2.5f) rect(155 - i, 155 - j, 2, 2, RGBA(170,140,210,170));
        for (int i = 0; i < chestN; i++)
            if (!chest[i].open) rect(155 - chest[i].x, 155 - chest[i].z, 3, 3, RGB(255,200,40));
        for (int i = 0; i < MAXZ; i++)
            if (zed[i].hp > 0) rect(156 - zed[i].x, 156 - zed[i].z, 4, 4, RGB(255,50,50));
        {
            float mx = fminf(156, fmaxf(16, 157 - px)), my = fminf(156, fmaxf(16, 157 - pz));
            float fx = -sinf(yaw), fy = -cosf(yaw);
            for (int o = 0; o < 2; o++) {               /* dark outline, then the arrow */
                float k = o ? 1 : 1.35f;
                unsigned c = o ? RGB(255,225,60) : RGB(20,15,30);
                float tx = mx + fx * 11 * k, ty = my + fy * 11 * k;
                float nx = mx - fx * 2 * k, ny = my - fy * 2 * k;
                for (int s = -1; s <= 1; s += 2) {
                    add(tx, ty, 0, c); add(nx, ny, 0, c);
                    add(mx - fx * 7 * k - s * fy * 7 * k, my - fy * 7 * k + s * fx * 7 * k, 0, c);
                }
            }
        }
        if (dead) {
            rect(0, 0, 960, 544, RGBA(40,0,30,170));
            text(312, 200, 10, "GAME OVER", RGB(255,60,120));
            text(348, 300, 6, "PRESS START", white);
        }
        if (paused) {
            const char *items[4] = {"RESUME", skin == 0 ? "< STANDARD >" : (skin == 1 ? "< GOLD >" : "< DIAMOND >"), "RESTART", "QUIT"};
            rect(0, 0, 960, 544, RGBA(12,4,35, choice == 1 ? 90 : 190));
            text(366, 110, 10, "PAUSED", RGB(40,240,255));
            for (int i = 0; i < 4; i++) {
                if (i == choice) rect(340, 225 + i * 70, 280, 50, RGBA(255,40,170,200));
                text(480 - (strlen(items[i]) * 20 - 5) / 2.0f, 237 + i * 70, 5, items[i], white);
            }
        }
        draw(dbuf, hudAt, nv - hudAt);
        glDisableClientState(GL_VERTEX_ARRAY);
        glDisableClientState(GL_COLOR_ARRAY);
        vglSwapBuffers(GL_FALSE);
    }
    sceKernelExitProcess(0);
    return 0;
}
