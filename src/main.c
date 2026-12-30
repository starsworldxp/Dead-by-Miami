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
static Vert sbuf[900000], dbuf[220000], *buf = sbuf;
static int nv, cap = 420000;
static float height[G][G];          /* floor or obstacle height */
static int flow[G][G];
static float roofH[G][G], probe;    /* second floor level, solid only from above */
static void roof(int x0, int z0, int x1, int z1, float h) {
    for (int i = x0; i < x1; i++)
        for (int j = z0; j < z1; j++) roofH[i][j] = h;
}
static struct { float x, y, z; int open, pot; } chest[CHESTS];
static struct { float x, z, h, bz, tz, db, dt, fb, ft; } lift[40];
static int liftN;
static int chestN;
static float oy;
static Vert shad[90000], spill[20000];    /* baked shadows and neon light pools */
static int shadN, spillN;              /* path distance to the player */
static float ox, oz, oc = 1, os, tall = 1; /* model transform */

/* ---------- Sound: synthesized at startup, mixed on its own thread ---------- */
enum { S_RIFLE, S_MP7, S_HURT, S_CLICK, S_BOOM, S_GULP, S_DING, S_RELOAD, S_THWIP, S_COUNT };
#define SLEN 48000                      /* 1 s at 48 kHz */
static volatile float music, tone = 0.05f; /* club loudness and muffling */
#define BEAT 21654                        /* 133 bpm */
#define BEATS 32
static short mus[BEAT * BEATS];
static void makeMusic(void) {
    static const int line[2][16] = {{0,0,1,0, 0,1,0,13, 0,0,1,0, 4,0,6,0}, {0,0,1,0, 0,1,0,13, 0,11,0,9, 0,6,0,4}};
    int step = BEAT / 4;
    float last = 0;
    for (int i = 0; i < BEAT * BEATS; i++) {
        int beat = i / BEAT, bar = beat / 4;
        float t = (i % BEAT) / 48000.0f, n = rand() / (float)RAND_MAX * 2 - 1, hiss = n - last; last = n;
        float duck = fminf(1, t * 6);                       /* sidechain pump */
        float v = sinf(2*PI*(46*t + 5.5f*(1 - expf(-t*28)))) * expf(-t*6) * 1.25f;
        if (bar % 8 == 7 && beat % 4 > 1) v *= 0.2f;        /* drop the kick for the build */
        if (beat & 1) v += (hiss * 0.3f + sinf(2*PI*190*t) * 0.2f) * expf(-t*24);
        int s16 = (i % (BEAT * 4)) / step;
        float u = (i % step) / 48000.0f - ((s16 & 1) ? 0.016f : 0);        /* garage swing */
        if (u > 0) v += hiss * expf(-u * (s16 % 4 == 2 ? 30 : 110)) * (s16 % 4 == 2 ? 0.17f : 0.07f);
        int note = line[bar & 1][s16];
        if (note && u > 0) {                                /* rubbery FM bass */
            float f = 43.65f * powf(2, (note == 1 ? 0 : note) / 12.0f), env = expf(-u * 14);
            float a = 2*PI*f*(u + 0.004f * (1 - expf(-u * 60)));
            float bass = sinf(a + (1 + 5 * env) * sinf(a * (bar % 4 == 3 ? 2 : 1)));
            v += fmaxf(-0.85f, fminf(0.85f, bass * 2.4f)) * duck * expf(-u * 4) * 1.35f;
        }
        if ((s16 == 3 || s16 == 6 || s16 == 11) && bar % 4 >= 2)          /* organ stabs */
            v += (sinf(2*PI*349*u) + sinf(2*PI*415*u) + sinf(2*PI*523*u) + sinf(2*PI*698*u) * 0.5f) * expf(-u*18) * 0.11f * duck;
        if (beat % 8 == 6) {                                /* chopped "hey" */
            float ph = fmodf(t * (260 - 90 * t), 1);
            v += sinf(2*PI*ph*3) * expf(-ph*4) * expf(-t*9) * fminf(1, t*60) * 0.35f;
        }
        if (bar % 8 == 7 && beat % 4 > 1) v += hiss * expf(-((i % (step / 2)) / 48000.0f) * 90) * 0.25f;   /* snare roll */
        mus[i] = (short)(tanhf(v * 1.15f) * 22000);
    }
}
static short alt[2][BEAT * 8];
static volatile int track;              /* 0 garage, 1 synthwave, 2 dembow */
static void makeAlt(void) {
    static const float root[4] = {55, 43.65f, 65.4f, 49}, arp[4] = {1, 1.5f, 2, 2.4f};
    for (int i = 0; i < BEAT * 8; i++) {
        float t = (i % BEAT) / 48000.0f, n = rand() / (float)RAND_MAX * 2 - 1, f = root[i / (BEAT * 2)];
        float u = (i % (BEAT / 4)) / 48000.0f, kick = sinf(2*PI*(48*t + 5*(1 - expf(-t*28)))) * expf(-t*7);
        float saw = fmodf(i * f * arp[(i / (BEAT / 4)) % 4] * 4 / 48000.0f, 1) * 2 - 1;
        float a = kick + saw * expf(-u * 14) * 0.3f + sinf(2*PI*f*i/48000.0f) * fminf(1, t*5) * 0.5f
                + ((i / BEAT) & 1) * n * expf(-t * 18) * 0.35f;
        int step = (i % (BEAT * 2)) / (BEAT / 4);
        float d = kick * 1.2f + ((step == 3 || step == 6) ? n * expf(-u * 35) * 0.5f + sinf(2*PI*210*u) * expf(-u*25) * 0.4f : 0)
                + sinf(2*PI*f*i/48000.0f) * ((step % 4 == 0 || step == 3 || step == 6) ? expf(-u * 6) : 0) * 0.8f;
        alt[0][i] = (short)(tanhf(a) * 21000); alt[1][i] = (short)(tanhf(d) * 21000);
    }
}
static volatile float engHz = 45, engVol;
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
        v[S_GULP] = sinf(2*PI*(300*t + 500*t*t)) * fabsf(sinf(PI*5*t)) * (1 - t) * 0.5f;
        v[S_DING] = (sinf(2*PI*1568*t) + sinf(2*PI*2093*t)) * expf(-t * 4) * 0.25f;
        v[S_RELOAD] = n * (expf(-t * 90) + (t > 0.3f ? expf(-(t - 0.3f) * 90) : 0)
                    + (t > 0.65f ? expf(-(t - 0.65f) * 60) : 0)) * 0.35f;
        /* MW3 suppressed ACR thwip hitmarker */
        v[S_THWIP] = (sinf(2*PI*(1800*t - 900*t*t)) * expf(-t * 28) * 0.45f
                    + (n - low) * 0.18f * expf(-t * 55)) * (t < 0.08f ? 1 : 0);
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
            lp += ((track ? alt[track - 1][mp % (BEAT * 8)] : mus[mp]) - lp) * tone; mp = (mp + 1) % (BEAT * BEATS);
            mix += lp * music;
            static float ph, hz = 45, ev;
            hz += (engHz - hz) * 0.0008f; ev += (engVol - ev) * 0.001f;
            ph += hz / 48000; if (ph >= 2) ph -= 2;
            if (ev > 0.01f)          /* firing pulses plus a half-rate burble */
                mix += ev * 7000 * (sinf(2*PI*ph) * 0.55f + sinf(4*PI*ph) * 0.3f + sinf(PI*ph) * 0.45f + sinf(9*PI*ph) * 0.08f)
                       * (0.75f + 0.25f * sinf(PI*ph));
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
    static const int F[6][4] = {{0,4,6,2},{1,3,7,5},{2,6,7,3},{0,2,3,1},{4,5,7,6},{0,1,5,4}};
    static const float S[6][3] = {{1.28f,1.04f,0.84f},{0.42f,0.45f,0.74f},{1.16f,1.05f,0.96f},
                                  {0.88f,0.72f,0.75f},{0.66f,0.57f,0.75f},{0.55f,0.45f,0.65f}};
    float p[8][3];
    for (int i = 0; i < 8; i++) {
        p[i][0] = x + ((i & 1) ? hx : -hx);
        p[i][1] = y + ((i & 2) ? hy : -hy);
        p[i][2] = z + ((i & 4) ? hz : -hz);
    }
    for (int f = 0; f < (y - hy > 2.2f ? 6 : 5); f++)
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

static unsigned bcol;                   /* plain paint for the non-Miami maps */
static void building(int cx, int cz, int w, int d, float h) {
    static const unsigned pastel[5] = {RGB(235,130,160), RGB(110,200,185), RGB(240,170,125),
                                       RGB(125,165,220), RGB(175,140,210)};
    static const unsigned neon[3] = {RGB(255,40,170), RGB(30,240,255), RGB(190,90,255)};
    float hx = w, hz = d, x = cx * 2 + hx, z = cz * 2 + hz;
    for (int i = cx * 2; i < (cx + w) * 2; i++)
        for (int j = cz * 2; j < (cz + d) * 2; j++) {
            height[i][j] = h;
        }
    unsigned c = pastel[rand() % 5], n = neon[rand() % 3];
    if (bcol) { c = bcol; n = shade(bcol, 0.7f); }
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
static unsigned wallC[G][G];
static void prop(int x0, int z0, int x1, int z1, float y0, float h, unsigned c) {
    model(0, 0, 0);
    box((x0 + x1) / 2.0f, (y0 + h) / 2, (z0 + z1) / 2.0f, (x1 - x0) / 2.0f, (h - y0) / 2, (z1 - z0) / 2.0f, c);
    for (int i = x0; i < x1; i++)
        for (int j = z0; j < z1; j++) { height[i][j] = h; wallC[i][j] = c; }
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
    if (liftN < 40) { lift[liftN].x = x+16; lift[liftN].h = h; lift[liftN].bz = z+9.5f; lift[liftN].tz = z+10.5f;
                       lift[liftN].db = z+9.05f; lift[liftN].dt = z+10.95f; lift[liftN].fb = PI; lift[liftN++].ft = 0; }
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
    box(x + 13.5f, 3.5f, z + 13.5f, 4.8f, 0.12f, 4.8f, trim); roof(x+9, z+9, x+18, z+18, 3.62f);              /* roof */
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
static struct { float x, z, yaw, v; unsigned paint; } cars[16];
static int carN;
static int mapId;
static float floorAt(float x, float z);
static void car(int x, int z, unsigned paint) {
    if (carN < 16) { cars[carN].x = x + 1; cars[carN].z = z + 2; cars[carN].yaw = 0; cars[carN].v = 0; cars[carN++].paint = paint; }
}
static int map;
static char isBike[16];
static void addBike(float x, float z) {
    if (carN < 16) { cars[carN].x = x; cars[carN].z = z; cars[carN].yaw = 0; cars[carN].v = 0; isBike[carN] = 1; cars[carN++].paint = RGB(120,230,40); }
}
static void drawCar(int i) {
    if (map == 8 && !isBike[i]) {                                 /* RC buggy */
        model(cars[i].x, cars[i].z, cars[i].yaw);
        for (int k = 0; k < 4; k++) box(k & 1 ? 0.36f : -0.36f, 0.16f, k & 2 ? 0.4f : -0.4f, 0.1f, 0.16f, 0.16f, RGB(25,25,30));
        box(0, 0.28f, 0, 0.27f, 0.09f, 0.55f, cars[i].paint); box(0, 0.44f, -0.05f, 0.2f, 0.08f, 0.22f, RGB(120,210,240));
        box(0.18f, 0.8f, -0.45f, 0.012f, 0.45f, 0.012f, RGB(200,200,210)); box(0.18f, 1.27f, -0.45f, 0.05f, 0.05f, 0.05f, RGB(255,60,60));
        return;
    }
    if (isBike[i]) {
        model(cars[i].x, cars[i].z, cars[i].yaw);
        for (int k = -1; k <= 1; k += 2) { box(0, 0.38f, k * 0.75f, 0.08f, 0.38f, 0.38f, RGB(28,26,34)); box(0, 0.38f, k * 0.75f, 0.1f, 0.14f, 0.14f, RGB(200,205,215)); }
        box(0, 0.72f, 0, 0.17f, 0.2f, 0.5f, cars[i].paint); box(0, 0.95f, -0.35f, 0.13f, 0.06f, 0.42f, RGB(30,30,38));
        box(0, 0.8f, 0.68f, 0.05f, 0.38f, 0.05f, RGB(190,195,205)); box(0, 1.17f, 0.62f, 0.42f, 0.03f, 0.03f, RGB(40,40,48));
        box(0, 1.0f, 0.82f, 0.14f, 0.15f, 0.04f, cars[i].paint);
        return;
    }
    unsigned paint = cars[i].paint;
    model(cars[i].x, cars[i].z, cars[i].yaw);
    box(0, 0.6f, 0, 0.98f, 0.28f, 2.05f, paint);
    box(0, 0.9f, 1.4f, 0.9f, 0.05f, 0.62f, paint);                     /* hood */
    box(0, 1.18f, -0.15f, 0.82f, 0.25f, 0.95f, RGB(55,85,140));         /* glass */
    box(0, 1.46f, -0.25f, 0.8f, 0.05f, 0.68f, paint);
    for (int w = 0; w < 4; w++) {
        float x = w & 1 ? 1 : -1, z = w & 2 ? 1.3f : -1.3f;
        box(x, 0.36f, z, 0.14f, 0.36f, 0.36f, RGB(28,24,34));
        box(x * 1.04f, 0.36f, z, 0.12f, 0.17f, 0.17f, RGB(205,205,220));
    }
    for (int s = -1; s <= 1; s += 2) {
        box(s * 0.62f, 0.7f, 2.06f, 0.2f, 0.08f, 0.02f, RGB(255,245,200));
        box(s * 0.62f, 0.7f, -2.06f, 0.2f, 0.08f, 0.02f, RGB(255,30,60));
        box(s * 1.04f, 1.02f, 0.75f, 0.1f, 0.06f, 0.05f, paint);
    }
}
static void drawHeli(float x, float y, float z, float yaw, float spin) {
    model(x, z, yaw); oy = y;
    unsigned body = RGB(40,50,75), trim = RGB(255,50,140), glass = RGB(110,190,235), metal = RGB(150,155,170);
    box(0, 1.3f, 0, 0.95f, 0.75f, 1.5f, body);
    box(0, 1.25f, 1.9f, 0.75f, 0.55f, 0.45f, glass);
    box(0, 1.0f, 2.45f, 0.5f, 0.28f, 0.2f, body);
    box(0, 1.05f, 0, 0.97f, 0.08f, 1.52f, trim);
    box(0, 1.55f, -3, 0.2f, 0.2f, 1.6f, body);
    box(0, 2.1f, -4.5f, 0.08f, 0.7f, 0.3f, trim);
    box(0, 2.25f, 0, 0.2f, 0.25f, 0.2f, metal);
    for (int s = -1; s <= 1; s += 2) {
        box(s * 0.9f, 0.08f, 0.2f, 0.08f, 0.08f, 1.8f, metal);
        box(s * 0.75f, 0.35f, 0.8f, 0.06f, 0.3f, 0.06f, metal); box(s * 0.75f, 0.35f, -0.6f, 0.06f, 0.3f, 0.06f, metal);
    }
    for (int i = 0; i < 4; i++) {
        float a = spin + i * PI / 2;
        float p[4][3] = {{0,2.55f,0}, {cosf(a)*4.2f, 2.55f, sinf(a)*4.2f}, {cosf(a+0.09f)*4.2f, 2.55f, sinf(a+0.09f)*4.2f}, {0,2.55f,0}};
        quad(p[0], p[1], p[2], p[3], RGB(30,30,40));
    }
}
static int carFree(float x, float z, float yaw) {
    for (int k = 0; k < 6; k++) {
        float u = k & 1 ? 0.95f : -0.95f, v = (k / 2 - 1) * 2.0f;
        if (floorAt(x + u * cosf(yaw) + v * sinf(yaw), z - u * sinf(yaw) + v * cosf(yaw)) > 0.55f) return 0;
    }
    return 1;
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
    box(X+7, 5.15f, Z+7, 7.2f, 0.15f, 7.2f, pink); roof(X, Z, X+14, Z+14, 5.3f);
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
static float minX = 0.5f;
static void house(int x, int z, int w, int d, unsigned c, unsigned roof_);
static void blob(float x, float y, float z, float r, float ry, unsigned c);
static void glowPool(float x, float z, float r, unsigned c) {
    for (int i = 0; i < 10; i++) {
        float a = i * PI / 5, b = a + PI / 5;
        ground(spill, &spillN, x, z, c);
        ground(spill, &spillN, x + cosf(a) * r, z + sinf(a) * r, c & 0xFFFFFF);
        ground(spill, &spillN, x + cosf(b) * r, z + sinf(b) * r, c & 0xFFFFFF);
    }
}
static void plant(float x, float y, float z) {
    model(0, 0, 0);
    box(x, y + 0.3f, z, 0.25f, 0.3f, 0.25f, RGB(230,190,80));
    blob(x, y + 1.05f, z, 0.45f, 0.55f, RGB(45,140,80));
    blob(x + 0.15f, y + 1.55f, z, 0.3f, 0.35f, RGB(70,165,90));
}
static void sofa(int x, int z, int len) {               /* runs along Z */
    unsigned v = RGB(35,110,110), c = RGB(55,145,140);
    prop(x, z, x + 1, z + len, 0, 0.6f, v);
    model(0, 0, 0);
    box(x + 0.12f, 0.95f, z + len * 0.5f, 0.12f, 0.35f, len * 0.5f, v);
    for (int i = 0; i < len; i++) { box(x + 0.6f, 0.68f, z + i + 0.5f, 0.36f, 0.09f, 0.44f, c);
        box(x + 0.32f, 0.95f, z + i + 0.5f, 0.09f, 0.22f, 0.3f, i & 1 ? RGB(240,190,80) : RGB(220,80,110)); }
}
/* grand hotel: furnished marble lobby, indoor lift, rooftop pool lounge */
static void hotel(int bx, int bz) {
    int x = bx + 8, z = bz + 8, start = nv;
    unsigned cream = RGB(245,232,212), gold = RGB(235,190,70), wood = RGB(115,65,45), glass = RGB(120,190,230);
    for (int i = 0; i < 16; i++)                        /* shell, door on the +Z side */
        for (int j = 0; j < 16; j++)
            if ((i == 0 || i == 15 || j == 0 || j == 15) && !(j == 15 && i >= 6 && i < 10))
                prop(x + i, z + j, x + i + 1, z + j + 1, 0, 7.2f, cream);
    model(0, 0, 0);
    for (int i = 1; i < 15; i += 3) {                   /* tall windows and pilasters, both sides */
        for (int k = 0; k < 2; k++) {
            float wx = k ? x + 16.02f : x - 0.02f, ix = k ? x + 14.98f : x + 1.02f, wz = z + i + 1;
            box(wx, 3.2f, wz, 0.04f, 2.3f, 0.9f, glass); box(wx, 3.2f, wz, 0.07f, 2.3f, 0.05f, gold);
            box(ix, 3.2f, wz, 0.03f, 2.0f, 0.8f, RGB(255,170,130)); box(ix, 5.35f, wz, 0.12f, 0.15f, 1.0f, RGB(160,30,60));
            box(ix, 3.2f, wz - 0.95f, 0.1f, 2.1f, 0.18f, RGB(160,30,60)); box(ix, 3.2f, wz + 0.95f, 0.1f, 2.1f, 0.18f, RGB(160,30,60));
            box(ix, 4.4f, wz + 1.45f, 0.1f, 0.18f, 0.1f, RGB(255,235,170));                      /* sconce */
        }
    }
    cast(buf, start, nv, shad, &shadN, 90000, 0);
    for (int i = 1; i < 15; i++)                        /* checkered marble */
        for (int j = 1; j < 16; j++)
            flat(x + i, z + j, x + i + 1, z + j + 1, 0.04f, (i + j) & 1 ? RGB(235,228,220) : RGB(120,105,125));
    flat(x + 6.5f, z + 3, x + 9.5f, z + 18, 0.055f, RGB(165,25,50));            /* red runner */
    flat(x + 6.6f, z + 3, x + 6.75f, z + 18, 0.062f, gold); flat(x + 9.25f, z + 3, x + 9.4f, z + 18, 0.062f, gold);
    box(x + 8, 4.7f, z + 15.5f, 2, 1.4f, 0.5f, cream);                          /* over the door */
    box(x + 8, 3.35f, z + 17, 3.2f, 0.15f, 1.3f, RGB(160,30,60)); box(x + 8, 3.52f, z + 17, 3.25f, 0.04f, 1.35f, gold);
    for (int s = -1; s <= 1; s += 2) { box(x + 8 + s * 3, 1.6f, z + 18.1f, 0.07f, 1.6f, 0.07f, gold); plant(x + 8 + s * 2.6f, 0, z + 16.6f); }
    static const int word[5] = {055755, 025552, 072222, 074747, 044447};        /* HOTEL */
    for (int l = 0; l < 5; l++)
        for (int p = 0; p < 15; p++)
            if (word[l] >> (14 - p) & 1)
                box(x + 5.2f + l * 1.2f + (p % 3) * 0.3f, 5.7f - (p / 3) * 0.3f, z + 16.08f, 0.14f, 0.14f, 0.06f, RGB(255,215,90));
    for (int i = 0; i < 4; i++) {                       /* columns */
        int cx = x + (i & 1 ? 11 : 4), cz = z + (i & 2 ? 11 : 5);
        prop(cx, cz, cx + 1, cz + 1, 0, 6.0f, RGB(250,245,235));
        model(0, 0, 0);
        box(cx + 0.5f, 0.2f, cz + 0.5f, 0.65f, 0.2f, 0.65f, gold); box(cx + 0.5f, 5.75f, cz + 0.5f, 0.68f, 0.25f, 0.68f, gold);
    }
    prop(x + 11, z + 2, x + 12, z + 6, 0, 1.15f, wood);                          /* reception */
    model(0, 0, 0);
    box(x + 11.5f, 1.2f, z + 4, 0.65f, 0.05f, 2.1f, RGB(240,235,225)); box(x + 10.97f, 0.6f, z + 4, 0.02f, 0.06f, 2, gold);
    box(x + 11.5f, 1.32f, z + 3, 0.1f, 0.07f, 0.1f, gold);                       /* bell */
    box(x + 11.5f, 1.5f, z + 5, 0.03f, 0.25f, 0.03f, gold); box(x + 11.5f, 1.8f, z + 5, 0.18f, 0.12f, 0.18f, RGB(90,190,130));
    for (int r = 0; r < 4; r++) { box(x + 14.85f, 1.3f + r * 0.5f, z + 4, 0.14f, 0.03f, 2, wood);   /* key wall */
        for (int k = 0; k < 9; k++) box(x + 14.85f, 1.45f + r * 0.5f, z + 2.3f + k * 0.42f, 0.04f, 0.1f, 0.05f, gold); }
    sofa(x + 1, z + 7, 3); sofa(x + 1, z + 12, 3);
    prop(x + 3, z + 8, x + 4, z + 9, 0, 0.5f, wood); model(0, 0, 0);
    box(x + 3.5f, 0.68f, z + 8.5f, 0.12f, 0.18f, 0.12f, RGB(60,120,200)); blob(x + 3.5f, 1.0f, z + 8.5f, 0.22f, 0.18f, RGB(240,90,140));
    prop(x + 12, z + 8, x + 15, z + 9, 0, 0.9f, RGB(30,25,35)); model(0, 0, 0);  /* grand piano */
    box(x + 13.5f, 0.93f, z + 8.5f, 1.45f, 0.03f, 0.55f, RGB(55,50,65)); box(x + 13.5f, 0.82f, z + 9.12f, 1.3f, 0.04f, 0.14f, RGB(245,245,240));
    for (int i = 0; i < 4; i++) plant(x + (i & 1 ? 14.4f : 1.6f), 0, z + (i & 2 ? 14.3f : 1.7f));
    for (int s = -1; s <= 1; s += 2) {                  /* paintings */
        float px_ = x + 8 + s * 4.2f;
        model(0, 0, 0); box(px_, 3, z + 1.05f, 1.3f, 0.95f, 0.05f, gold); box(px_, 3, z + 1.12f, 1.15f, 0.8f, 0.02f, RGB(250,130,120));
        box(px_, 2.6f, z + 1.15f, 1.15f, 0.4f, 0.01f, RGB(50,140,170)); box(px_ + s * 0.4f, 3.25f, z + 1.16f, 0.22f, 0.22f, 0.01f, RGB(255,225,120));
    }
    for (int r = 0; r < 3; r++)                         /* chandelier */
        for (int i = 0; i < 12; i++) {
            float a = i * PI / 6, q = 1.7f - r * 0.5f, lx = x + 8 + cosf(a) * q, lz = z + 9 + sinf(a) * q;
            model(0, 0, 0); box(lx, 5.1f - r * 0.45f, lz, 0.09f, 0.06f, 0.09f, gold);
            box(lx, 4.88f - r * 0.45f, lz, 0.045f, 0.16f, 0.045f, i & 1 ? RGB(255,250,225) : RGB(190,230,255));
        }
    box(x + 8, 5.6f, z + 9, 0.05f, 0.4f, 0.05f, gold);
    glowPool(x + 8, z + 9, 6, RGBA(255,200,120,80)); glowPool(x + 12, z + 4, 3, RGBA(255,190,110,70)); glowPool(x + 3, z + 10, 3.5f, RGBA(255,190,110,60));
    for (int k = 0; k < 2; k++) { int sx = x + (k ? 9 : 6); prop(sx, z + 1, sx + 1, z + 3, 0, 7.2f, RGB(200,170,120)); }  /* lift shaft */
    model(0, 0, 0);
    box(x + 8, 1.4f, z + 1.06f, 1, 1.4f, 0.03f, gold); box(x + 8, 1.4f, z + 1.1f, 0.02f, 1.4f, 0.01f, wood);
    box(x + 8, 3.15f, z + 1.1f, 0.6f, 0.2f, 0.03f, RGB(20,20,30)); box(x + 8, 3.15f, z + 1.15f, 0.08f, 0.14f, 0.01f, RGB(255,90,60));
    /* ---- rooftop lounge ---- */
    box(x + 8, 6.15f, z + 8, 8, 0.14f, 8, cream); roof(x, z, x + 16, z + 16, 6.3f);
    box(x + 8, 8.0f, z + 0.6f, 2.1f, 0.8f, 0.6f, RGB(160,30,60));              /* lift house */
    box(x + 8, 7.3f, z + 1.1f, 1, 1.0f, 0.04f, gold);
    flat(x + 3, z + 6, x + 10, z + 13, 6.32f, RGB(240,240,235)); flat(x + 3.4f, z + 6.4f, x + 9.6f, z + 12.6f, 6.34f, RGB(40,190,225));
    for (int i = 0; i < 6; i++) flat(x + 3.8f + i, z + 7 + (i * 5) % 5, x + 4.4f + i, z + 7.12f + (i * 5) % 5, 6.36f, RGB(190,240,255));
    for (int i = 0; i < 3; i++) {                       /* loungers and umbrellas */
        float lz = z + 6.5f + i * 3;
        box(x + 12, 6.55f, lz, 1, 0.08f, 0.45f, RGB(250,250,250)); box(x + 12.9f, 6.8f, lz, 0.12f, 0.25f, 0.45f, RGB(250,250,250));
        box(x + 12, 6.65f, lz, 0.6f, 0.03f, 0.35f, i & 1 ? RGB(255,80,140) : RGB(40,200,210));
        box(x + 13.6f, 7.4f, lz + 1.4f, 0.04f, 1.1f, 0.04f, gold); box(x + 13.6f, 8.5f, lz + 1.4f, 1, 0.07f, 1, RGB(255,120,90));
    }
    box(x + 4, 6.85f, z + 2.5f, 2.2f, 0.55f, 0.4f, wood); box(x + 4, 7.45f, z + 2.5f, 2.35f, 0.05f, 0.5f, gold);   /* bar */
    for (int i = 0; i < 9; i++) box(x + 2.2f + i * 0.45f, 7.7f, z + 2.3f, 0.07f, 0.2f, 0.07f, i % 3 == 0 ? RGB(80,200,110) : (i % 3 == 1 ? RGB(240,160,50) : glass));
    for (int i = 0; i < 4; i++) box(x + 2.5f + i, 6.75f, z + 3.6f, 0.2f, 0.45f, 0.2f, RGB(160,30,60));
    for (int i = 0; i < 16; i++) { box(x + 0.5f + i, 7.35f, z + 0.5f, 0.07f, 0.07f, 0.07f, RGB(255,230,150)); box(x + 0.5f + i, 7.35f, z + 15.5f, 0.07f, 0.07f, 0.07f, RGB(255,230,150)); }
    plant(x + 1.8f, 6.3f, z + 14); plant(x + 14.2f, 6.3f, z + 2);
    if (liftN < 40) {
        lift[liftN].x = x + 8; lift[liftN].h = 6.3f; lift[liftN].bz = lift[liftN].tz = z + 2.3f;
        lift[liftN].db = lift[liftN].dt = z + 1.2f; lift[liftN].fb = lift[liftN].ft = PI; liftN++;
    }
    addChest(x + 13, 0, z + 3); addChest(x + 7, 6.3f, z + 3);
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
            else if ((bx == 1 && bz == 0) || (bx == 0 && bz == 3) || (bx == 4 && bz == 4)) hotel(cx * 2, cz * 2);
            else {
                if (rand() % 3 == 0) {              /* walk-in house */
                    house(cx * 2 + 10, cz * 2 + 10, 12, 12, RGB(240,170,150), RGB(70,160,175));
                    addChest(x + 16, 0, z + 16);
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

static void slab(int x0, int z0, int x1, int z1, float h, unsigned c) {   /* solid + shadow */
    int start = nv;
    prop(x0, z0, x1, z1, 0, h, c);
    cast(buf, start, nv, shad, &shadN, 90000, 0);
}
static void house(int x, int z, int w, int d, unsigned c, unsigned roof_) {  /* doors front and back */
    int m = x + w / 2;
    slab(x, z, m - 1, z + 1, 3.4f, c); slab(m + 1, z, x + w, z + 1, 3.4f, c);
    slab(x, z + d - 1, m - 1, z + d, 3.4f, c); slab(m + 1, z + d - 1, x + w, z + d, 3.4f, c);
    slab(x, z + 1, x + 1, z + d - 1, 3.4f, c); slab(x + w - 1, z + 1, x + w, z + d - 1, 3.4f, c);
    model(0, 0, 0);
    float cx = x + w / 2.0f, cz = z + d / 2.0f;
    unsigned trim = RGB(248,244,235), dark = shade(c, 0.82f), pane = RGB(130,190,230);
    box(cx, 3.55f, cz, w / 2.0f + 0.3f, 0.15f, d / 2.0f + 0.3f, roof_);
    roof(x, z, x + w, z + d, 3.7f);
    for (int sd = -1; sd <= 1; sd += 2) {
        float fz = sd < 0 ? z - 0.03f : z + d + 0.03f, fx = sd < 0 ? x - 0.03f : x + w + 0.03f, side = (w / 2.0f - 1) / 2;
        for (float y = 0.45f; y < 3.3f; y += 0.45f) {                /* siding */
            box(cx - 1 - side, y, fz, side, 0.015f, 0.012f, dark); box(cx + 1 + side, y, fz, side, 0.015f, 0.012f, dark);
            box(fx, y, cz, 0.012f, 0.015f, d / 2.0f, dark);
        }
        box(cx, 2.75f, fz, 1.15f, 0.1f, 0.08f, trim);                /* door frame and porch */
        box(cx - 1.08f, 1.35f, fz, 0.09f, 1.35f, 0.06f, trim); box(cx + 1.08f, 1.35f, fz, 0.09f, 1.35f, 0.06f, trim);
        box(cx, 3.0f, fz + sd * 0.6f, 1.7f, 0.07f, 0.7f, roof_);
        for (int k = -1; k <= 1; k += 2) {                           /* shuttered windows */
            float wx = cx + k * (1 + side), wz = cz + k * d * 0.25f;
            box(wx, 1.8f, fz + sd * 0.02f, 1.02f, 0.77f, 0.02f, trim); box(wx, 1.8f, fz + sd * 0.05f, 0.9f, 0.65f, 0.02f, pane);
            box(wx, 1.8f, fz + sd * 0.08f, 0.03f, 0.65f, 0.01f, trim); box(wx, 1.8f, fz + sd * 0.08f, 0.9f, 0.03f, 0.01f, trim);
            box(wx - 1.25f, 1.8f, fz + sd * 0.04f, 0.2f, 0.75f, 0.03f, roof_); box(wx + 1.25f, 1.8f, fz + sd * 0.04f, 0.2f, 0.75f, 0.03f, roof_);
            box(wx, 0.98f, fz + sd * 0.12f, 1.05f, 0.09f, 0.14f, RGB(150,100,70));                              /* flower box */
            for (int m = -4; m <= 4; m++) box(wx + m * 0.2f, 1.14f, fz + sd * 0.14f, 0.07f, 0.08f, 0.07f, m & 1 ? RGB(235,70,110) : RGB(90,165,80));
            box(fx + sd * 0.02f, 1.8f, wz, 0.02f, 0.75f, 0.9f, trim); box(fx + sd * 0.05f, 1.8f, wz, 0.02f, 0.63f, 0.78f, pane);
        }
        box(cx, 3.85f, sd < 0 ? z - 0.2f : z + d + 0.2f, w / 2.0f + 0.3f, 0.14f, 0.09f, trim);                /* roof edge */
    }
    box(x + 2, 4.3f, z + 2, 0.45f, 0.65f, 0.45f, RGB(165,85,70)); roof(x + 1, z + 1, x + 3, z + 3, 4.95f);    /* chimney */
    prop(x + 1, z + d - 3, x + 4, z + d - 2, 0, 0.9f, RGB(70,110,170));                                        /* sofa, counter */
    prop(x + w - 3, z + 2, x + w - 2, z + 5, 0, 1.0f, RGB(220,215,205));
    flat(x + 1, z + 1, x + w - 1, z + d - 1, 0.04f, RGB(165,120,85));
}
static float noise(float x, float z) {
    return sinf(x * 0.13f + sinf(z * 0.07f) * 2) * 0.5f + sinf(z * 0.19f - x * 0.05f) * 0.3f + sinf((x + z) * 0.41f) * 0.2f;
}
static float hillY(float x, float z, float amp) {
    float dx = fmaxf(0, fmaxf(-x, x - 144)), dz = fmaxf(0, fmaxf(-z, z - 144));
    float k = fminf(1, fmaxf(0, (sqrtf(dx * dx + dz * dz) - 8) / 60));
    return -0.04f + k * amp * (0.7f + 0.5f * noise(x * 0.35f, z * 0.35f));
}
static void land(float x0, float z0, float st, unsigned c, float amp) {
    static const int o[6][2] = {{0,0},{1,0},{1,1},{0,0},{1,1},{0,1}};
    for (int k = 0; k < 6; k++) {
        float x = x0 + o[k][0] * st, z = z0 + o[k][1] * st, y = amp > 0 ? hillY(x, z, amp) : 0;
        float l = 0.95f + 0.09f * noise(x, z) + (amp > 0 ? (y - hillY(x - 6, z - 6, amp)) * 0.03f : 0);
        add(x, y, z, shade(c, fminf(1.12f, fmaxf(0.6f, l))));
    }
}
static unsigned floorC;
static void arena(unsigned ground, unsigned far, float amp, unsigned speck) {
    floorC = ground;
    for (int i = 0; i < 48; i++)
        for (int j = 0; j < 48; j++) land(i * 3, j * 3, 3, ground, 0);
    for (int x = -144; x < 288; x += 8)
        for (int z = -144; z < 288; z += 8)
            if (x < 0 || z < 0 || x >= 144 || z >= 144) land(x, z, 8, far, amp);
    model(0, 0, 0);
    for (int i = 0; i < 7000; i++) {                /* tufts and pebbles */
        float x = rand() % 1440 * 0.1f, z = rand() % 1440 * 0.1f;
        local(x - 0.15f, 0.02f, z, speck); local(x + 0.15f, 0.02f, z, speck); local(x, 0.22f, z + 0.1f, shade(speck, 1.15f));
    }
}
static void blob(float x, float y, float z, float r, float ry, unsigned c) {
    int n = r < 0.5f ? 8 : 16, h = n / 4;                     /* big shapes get 4x the faces */
    for (int i = 0; i < n; i++)
        for (int k = -h; k < h; k++) {
            float a = i * 2 * PI / n, b = a + 2 * PI / n, e = k * PI / (2 * h), g = e + PI / (2 * h);
            float p[4][3] = {{x+cosf(a)*cosf(e)*r, y+sinf(e)*ry, z+sinf(a)*cosf(e)*r}, {x+cosf(b)*cosf(e)*r, y+sinf(e)*ry, z+sinf(b)*cosf(e)*r},
                             {x+cosf(b)*cosf(g)*r, y+sinf(g)*ry, z+sinf(b)*cosf(g)*r}, {x+cosf(a)*cosf(g)*r, y+sinf(g)*ry, z+sinf(a)*cosf(g)*r}};
            quad(p[0], p[1], p[2], p[3], shade(c, 0.82f + 0.2f * sinf((e + g) / 2) - 0.14f * cosf(a - 0.6f)));
        }
}
static void rock(int x, int z, int r) {
    slab(x, z, x + r, z + r, r, RGB(165,130,95));
    model(0, 0, 0); blob(x + r * 0.5f, r * 0.45f, z + r * 0.5f, r * 0.8f, r * 0.6f, RGB(180,145,105));
}
static void tree(int x, int z) {
    int start = nv;
    prop(x, z, x + 1, z + 1, 0, 2.4f, RGB(115,80,55));
    model(0, 0, 0);
    blob(x + 0.5f, 3.6f, z + 0.5f, 2, 1.6f, RGB(75,150,70));
    blob(x + 1.2f, 4.5f, z + 0.2f, 1.3f, 1.2f, RGB(95,170,75));
    cast(buf, start, nv, shad, &shadN, 90000, 0);
}
static void drum(int x, int z, int r, float h, unsigned c) {       /* storage tank */
    int start = nv;
    for (int i = x - r; i < x + r; i++)
        for (int j = z - r; j < z + r; j++) height[i][j] = h;
    model(0, 0, 0);
    for (int i = 0; i < 16; i++) {
        float a = i * PI / 8, b = a + PI / 8;
        float p[4][3] = {{x+cosf(a)*r, 0, z+sinf(a)*r}, {x+cosf(b)*r, 0, z+sinf(b)*r}, {x+cosf(b)*r, h, z+sinf(b)*r}, {x+cosf(a)*r, h, z+sinf(a)*r}};
        float top[3] = {x, h + 0.5f, z};
        quad(p[0], p[1], p[2], p[3], shade(c, 0.8f - 0.2f * cosf(a - 0.7f)));
        quad(p[3], p[2], top, top, shade(c, 0.95f));
    }
    cast(buf, start, nv, shad, &shadN, 90000, 0);
}
static int planeN;
static struct { float x, z, h, y, v, hx, hz; } plane[4];
static void crate(int x, int z) { slab(x, z, x+2, z+2, 1.3f, RGB(150,110,65)); }
static float startX = 52, startZ = 52;
static int worldN;

/* ========== NEW FUN MAPS (basic scaffolding) ========== */
static void walls(unsigned c, float h) {           /* big 116 m arenas */
    slab(14, 14, 130, 15, h, c); slab(14, 129, 130, 130, h, c); slab(13, 14, 14, 130, h, c); slab(130, 14, 131, 130, h, c);
}
/* Neon Alley: rain-slick night city. Signs use raw colours so they glow against dim walls */
static void halo(float ax, float az, float bx, float bz, float y, float r, unsigned c) {   /* soft light on a wall */
    unsigned o = c & 0xFFFFFF;
    for (int s = -1; s <= 1; s += 2) {
        Vert a = {ax, y, az, c}, b = {bx, y, bz, c}, d = {bx, y + s * r, bz, o}, e = {ax, y + s * r, az, o};
        Vert q[6] = {a, b, d, a, d, e};
        for (int i = 0; i < 6; i++) spill[spillN++] = q[i];
    }
}
static void streakLight(float x, float z, float dx, float dz, float len, unsigned c) {      /* wet reflection */
    unsigned in = (c & 0xFFFFFF) | 0x70000000, o = c & 0xFFFFFF;
    float sx = -dz * 0.7f, sz = dx * 0.7f;
    ground(spill, &spillN, x + sx, z + sz, in); ground(spill, &spillN, x - sx, z - sz, in);
    ground(spill, &spillN, x + dx * len, z + dz * len, o);
}
static void neonCat(float x, float y, float z) {
    model(0, 0, 0);
    box(x, y + 0.22f, z, 0.14f, 0.18f, 0.24f, RGB(190,100,40));
    box(x, y + 0.48f, z + 0.2f, 0.14f, 0.12f, 0.11f, RGB(210,115,45));
    for (int s = -1; s <= 1; s += 2) {
        box(x + s * 0.09f, y + 0.64f, z + 0.2f, 0.035f, 0.05f, 0.03f, RGB(210,115,45));
        flat(x + s * 0.06f - 0.025f, z + 0.312f, x + s * 0.06f + 0.025f, z + 0.34f, y + 0.51f, RGB(150,255,120));
    }
    box(x, y + 0.4f, z - 0.3f, 0.03f, 0.2f, 0.03f, RGB(190,100,40));
}
static void neonalley(void) {
    static const unsigned neon[4] = {RGB(255,40,170), RGB(30,240,255), RGB(170,80,255), RGB(255,160,40)};
    static const int X[5] = {19, 39, 61, 83, 103}, Z[5] = {19, 39, 63, 83, 103};
    model(0, 0, 0);
    for (int x = 14; x < 130; x += 4)                              /* dark wet paving */
        for (int z = 14; z < 130; z += 4) { int v = rand() % 7; flat(x, z, x + 4, z + 4, 0, RGB(16 + v, 18 + v, 30 + v)); }
    walls(RGB(24,22,40), 9);
    for (int i = 0; i < 5; i++)
        for (int j = 0; j < 5; j++) {
            int x = X[i], z = Z[j];
            if (i == 2 && j == 1) continue;                        /* spawn plaza */
            unsigned n = neon[(i + j * 3) % 4], m = neon[(i + j * 3 + 1) % 4];
            float h = 7 + rand() % 9;
            prop(x, z, x + 14, z + 14, 0, h, RGB(30 + rand() % 14, 28, 46 + rand() % 14));
            for (int f = 0; f < 4; f++) {
                int alongX = f < 2;
                float fx = alongX ? x : (f == 2 ? x - 0.06f : x + 14.06f), fz = alongX ? (f ? z + 14.06f : z - 0.06f) : z;
                float dx = alongX ? 1 : 0, dz = 1 - dx;
                float nx = alongX ? 0 : (f == 2 ? -1 : 1), nz = alongX ? (f ? 1 : -1) : 0;
                unsigned col = f & 1 ? n : m;
                #define SIGN(u0, u1, y0, y1, k) do { \
                    float a_[3] = {fx + dx * (u0), y0, fz + dz * (u0)}, b_[3] = {fx + dx * (u1), y0, fz + dz * (u1)}, \
                          c_[3] = {fx + dx * (u1), y1, fz + dz * (u1)}, d_[3] = {fx + dx * (u0), y1, fz + dz * (u0)}; \
                    model(0, 0, 0); quad(a_, b_, c_, d_, k); } while (0)
                SIGN(0.3f, 13.7f, 3.1f, 3.22f, col);                /* tube strip */
                halo(fx + nx * 0.02f, fz + nz * 0.02f, fx + dx * 14 + nx * 0.02f, fz + dz * 14 + nz * 0.02f, 3.16f, 0.9f, (col & 0xFFFFFF) | 0x50000000);
                float u = 2 + rand() % 7;                           /* shop sign with glyphs */
                SIGN(u, u + 3.6f, 3.6f, 4.9f, shade(col, 0.3f));
                fx += nx * 0.03f; fz += nz * 0.03f;
                for (int g = 0; g < 4; g++) {
                    float a = u + 0.3f + g * 0.8f;
                    SIGN(a, a + 0.5f, 4.6f, 4.7f, col);
                    SIGN(a + (rand() % 3) * 0.2f, a + (rand() % 3) * 0.2f + 0.1f, 3.85f, 4.6f, col);
                    SIGN(a, a + 0.5f, 3.85f + (rand() % 3) * 0.25f, 3.95f + (rand() % 3) * 0.25f, col);
                }
                for (float wy = 5.8f; wy < h - 1; wy += 2.4f)        /* a few lit windows */
                    for (float w = 1.2f; w < 12; w += 2.6f)
                        if (rand() % 4 == 0) SIGN(w, w + 1.1f, wy, wy + 1.1f, rand() & 1 ? RGB(205,150,80) : RGB(60,150,170));
                #undef SIGN
                for (float a = u + 0.8f; a < u + 3; a += 1.8f)
                    streakLight(fx + dx * a + nx * 0.1f, fz + dz * a + nz * 0.1f, nx, nz, 5.5f, col);
            }
            if ((i + j) % 2 == 0) glowPool(x - 3, z - 3, 4, (m & 0xFFFFFF) | 0x55000000);
            if ((i * 3 + j) % 5 == 0) neonCat(x + 3, 0, z + 14.5f);
        }
    for (int i = 0; i < 4; i++) {                                  /* noodle stalls and crates in the plaza */
        int x = i & 1 ? 77 : 58, z = i & 2 ? 56 : 40;
        unsigned n = neon[i];
        slab(x, z, x + 3, z + 2, 1.1f, RGB(55,35,50));
        model(0, 0, 0); box(x + 1.5f, 2.5f, z + 1, 1.8f, 0.08f, 1.3f, shade(n, 0.55f));
        flat(x - 0.3f, z - 0.3f, x + 3.3f, z + 2.3f, 2.41f, n);
        box(x, 1.25f, z + 1, 0.05f, 1.25f, 0.05f, RGB(60,60,75)); box(x + 3, 1.25f, z + 1, 0.05f, 1.25f, 0.05f, RGB(60,60,75));
        glowPool(x + 1.5f, z + 1, 4.5f, (n & 0xFFFFFF) | 0x60000000);
    }
    for (int i = 0; i < 12; i++)                                   /* cables with lanterns */
        { float z = 42 + (i % 4) * 3, x = 62 + i * 1.1f; model(0, 0, 0); box(x, 5.5f - (i % 4) * 0.1f, z, 0.18f, 0.22f, 0.18f, RGB(255,90,60)); }
    neonCat(59, 1.1f, 41); neonCat(70, 0, 56);
    addChest(72, 0, 42); addChest(35, 0, 35); addChest(99, 0, 79); addChest(57, 0, 121);
}
static void tube(float ax, float ay, float az, float ar, float bx, float by, float bz, float br,
                 float depth, unsigned c);
/* ---------- Rebuilt maps: per-vertex baked lighting ---------- */
static struct { float x, z, r; unsigned c; } lamp_[24];
static int lampN;
static void light(float x, float z, float r, unsigned c) { lamp_[lampN].x = x; lamp_[lampN].z = z; lamp_[lampN].r = r; lamp_[lampN++].c = c; }
static unsigned lit(unsigned base, float x, float z, float amb) {
    float L[3] = {amb, amb, amb * 1.15f}, o[3];
    for (int i = 0; i < lampN; i++) {
        float dx = x - lamp_[i].x, dz = z - lamp_[i].z, k = 1 - (dx * dx + dz * dz) / (lamp_[i].r * lamp_[i].r);
        if (k > 0) for (int c = 0; c < 3; c++) L[c] += k * k * ((lamp_[i].c >> (c * 8)) & 255) / 255.0f;
    }
    for (int c = 0; c < 3; c++) o[c] = fminf(255, ((base >> (c * 8)) & 255) * L[c]);
    return RGB(o[0], o[1], o[2]);
}
static void solid(int x0, int z0, int x1, int z1, float h) {
    for (int i = x0; i < x1; i++) for (int j = z0; j < z1; j++) height[i][j] = h;
}
static void shadow(float x, float z, float r) {                  /* soft contact shadow */
    for (int i = 0; i < 12; i++) {
        float a = i * PI / 6, b = a + PI / 6;
        ground(shad, &shadN, x, z, RGBA(5,0,15,150));
        ground(shad, &shadN, x + cosf(a) * r, z + sinf(a) * r, RGBA(5,0,15,0));
        ground(shad, &shadN, x + cosf(b) * r, z + sinf(b) * r, RGBA(5,0,15,0));
    }
}
static void block3(float x0, float z0, float x1, float z1, float y0, float y1, unsigned c) {
    model(0, 0, 0); box((x0 + x1) / 2, (y0 + y1) / 2, (z0 + z1) / 2, (x1 - x0) / 2, (y1 - y0) / 2, (z1 - z0) / 2, c);
}
static void room(unsigned floor_, unsigned wall, int planks, float amb) {   /* 64 m hall, x and z 40..104 */
    for (int x = 40; x < 104; x++)
        for (int z = 40; z < 104; z++) {
            float k = planks ? 0.85f + ((x * 7 + (z + x * 3) / 5 * 13) % 9) * 0.035f : ((x / 4 + z / 4) & 1 ? 0.94f : 1.04f);
            float px_[4] = {x, x + 0.97f, x + 0.97f, x}, pz_[4] = {z, z, z + 1, z + 1};
            const int o[6] = {0,1,2,0,2,3};
            for (int v = 0; v < 6; v++) add(px_[o[v]], 0, pz_[o[v]], lit(shade(floor_, k), px_[o[v]], pz_[o[v]], amb));
        }
    for (int s = 0; s < 4; s++)
        for (int u = 40; u < 104; u += 2)
            for (int y = 0; y < 10; y += 2) {
                float e = s & 1 ? 104 : 40, x0 = s < 2 ? u : e, z0 = s < 2 ? e : u, x1 = s < 2 ? u + 2 : e, z1 = s < 2 ? e : u + 2;
                unsigned w = shade(wall, (y == 0 ? 0.6f : 1 - y * 0.05f) * (u % 8 ? 1 : 0.8f));
                unsigned c0 = lit(w, x0, z0, amb), c1 = lit(w, x1, z1, amb);
                add(x0, y, z0, c0); add(x1, y, z1, c1); add(x1, y + 2, z1, shade(c1, 0.92f));
                add(x0, y, z0, c0); add(x1, y + 2, z1, shade(c1, 0.92f)); add(x0, y + 2, z0, shade(c0, 0.92f));
            }
    solid(39, 39, 105, 40, 10); solid(39, 104, 105, 105, 10); solid(39, 40, 40, 104, 10); solid(104, 40, 105, 104, 10);
    model(0, 0, 0);
    flat(40, 40, 104, 104, 10, shade(wall, 0.3f));
    for (int z = 46; z < 104; z += 10) block3(40, z, 104, z + 0.4f, 9.3f, 10, RGB(45,45,55));
}
static void trampolinePark(void) {
    static const unsigned pad[2] = {RGB(30,95,200), RGB(235,120,30)};
    lampN = 0;
    for (int i = 0; i < 9; i++) light(52 + (i % 3) * 20, 52 + (i / 3) * 20, 17, i == 4 ? RGB(255,240,220) : RGB(170,160,145));
    light(40, 72, 14, RGB(30,120,200)); light(104, 72, 14, RGB(200,40,130));
    room(RGB(75,78,92), RGB(62,66,90), 0, 0.45f);
    for (int i = 0; i < 5; i++)
        for (int j = 0; j < 4; j++) {
            float x = 52 + i * 8, z = 58 + j * 8;
            solid(x, z, x + 8, z + 8, 0.35f);
            block3(x, z, x + 8, z + 8, 0, 0.3f, pad[(i + j) & 1]);                  /* padded frame */
            model(0, 0, 0);
            flat(x + 0.9f, z + 0.9f, x + 7.1f, z + 7.1f, 0.32f, lit(RGB(38,40,48), x + 4, z + 4, 0.6f));   /* mat */
            flat(x + 3.2f, z + 3.9f, x + 4.8f, z + 4.1f, 0.33f, RGB(200,205,215));
            flat(x + 3.9f, z + 3.2f, x + 4.1f, z + 4.8f, 0.331f, RGB(200,205,215));
        }
    for (int k = 0; k <= 8; k++) for (int e = 0; e < 2; e++) {                      /* safety net */
        float x = e ? 92.3f : 51.7f, z = 58 + k * 4;
        model(0, 0, 0); tube(x, 0, z, 0.09f, x, 3, z, 0.09f, 1, RGB(190,195,205));
        if (k < 8) for (float y = 1; y <= 3; y += 0.5f) tube(x, y, z, y == 3 ? 0.06f : 0.012f, x, y, z + 4, y == 3 ? 0.06f : 0.012f, 1, y == 3 ? RGB(60,200,255) : RGB(110,115,135));
    }
    model(0, 0, 0);
    for (int i = 0; i < 260; i++) {                                                 /* foam pit */
        float x = 43 + rand() % 120 * 0.1f, z = 91 + rand() % 110 * 0.1f, y = 0.2f + rand() % 4 * 0.12f;
        model(x, z, rand() % 63 * 0.1f); box(0, y, 0, 0.32f, 0.22f, 0.32f, i % 3 == 0 ? RGB(40,110,190) : i % 3 == 1 ? RGB(200,70,140) : RGB(225,180,50));
    }
    block3(42.4f, 90, 56, 90.5f, 0, 0.7f, RGB(30,95,200)); block3(55.5f, 90, 56, 103, 0, 0.7f, RGB(30,95,200));
    for (int i = 0; i < 9; i++) { float x = 52 + (i % 3) * 20, z = 52 + (i / 3) * 20;   /* high bay lamps */
        model(0, 0, 0); tube(x, 10, z, 0.04f, x, 8.4f, z, 0.04f, 1, RGB(30,30,35)); tube(x, 8.4f, z, 0.25f, x, 7.8f, z, 0.9f, 1, RGB(60,65,75));
        flat(x - 0.65f, z - 0.65f, x + 0.65f, z + 0.65f, 7.82f, RGB(255,248,225)); }
    halo(40.05f, 40, 40.05f, 104, 4, 1.6f, RGBA(40,190,255,110)); halo(103.95f, 40, 103.95f, 104, 4, 1.6f, RGBA(255,50,160,110));
    block3(40, 40, 40.15f, 104, 3.9f, 4.1f, RGB(150,235,255)); block3(103.85f, 40, 104, 104, 3.9f, 4.1f, RGB(255,150,210));
    block3(70, 40, 74, 40.2f, 0, 3.4f, RGB(25,25,30)); block3(70.7f, 40.1f, 73.3f, 40.3f, 3.7f, 4.4f, RGB(60,240,130));
    addChest(72, 0.35f, 74); addChest(46, 0, 46); addChest(98, 0, 98);
}
static void moonMap(void) {
    static const float C[10][3] = {{38,40,9},{104,34,13},{112,96,8},{34,104,12},{72,116,6},{58,28,4},{124,62,5},{20,70,5},{90,78,3},{50,78,3}};
    model(0, 0, 0);
    for (int i = -20; i < 116; i++)
        for (int k = -20; k < 116; k++) {
            float P[4][3], S[4];
            for (int v = 0; v < 4; v++) {
                float x = (i + (v == 1 || v == 2)) * 1.5f, z = (k + (v >= 2)) * 1.5f, y = 0, s = 0.86f + 0.07f * sinf(x * 0.21f + sinf(z * 0.13f) * 2) + 0.05f * sinf(z * 0.57f + x * 0.31f);
                for (int c = 0; c < 10; c++) {
                    float dx = x - C[c][0], dz = z - C[c][1], d = sqrtf(dx * dx + dz * dz) / C[c][2];
                    if (d < 1) { s *= 0.55f + 0.4f * d + (dx + dz > 0 ? 0.18f * d : -0.1f); }
                    else if (d < 1.35f) { float r = 1 - fabsf(d - 1.15f) / 0.2f; if (r > 0) { y += r * 0.25f; s *= 1 + r * 0.3f; } }
                }
                if (x < 0 || z < 0 || x > 144 || z > 144) { float out = fmaxf(fmaxf(-x, x - 144), fmaxf(-z, z - 144)); y += out * (0.3f + 0.2f * sinf(x * 0.11f) * sinf(z * 0.09f)); }
                P[v][0] = x; P[v][1] = y; P[v][2] = z; S[v] = s;
            }
            const int o[6] = {0,1,2,0,2,3};
            for (int v = 0; v < 6; v++) add(P[o[v]][0], P[o[v]][1], P[o[v]][2], shade(RGB(168,166,162), fminf(1.4f, S[o[v]])));
        }
    for (int i = 0; i < 90; i++) {                                                  /* boulders */
        float x = 14 + rand() % 116, z = 14 + rand() % 116, r = 0.25f + rand() % 100 * (i % 9 ? 0.005f : 0.022f);
        if (fabsf(x - 72) < 12 && fabsf(z - 60) < 14) continue;
        model(0, 0, 0); blob(x, r * 0.35f, z, r, r * 0.7f, RGB(125,122,118)); shadow(x + r * 0.5f, z + r * 0.3f, r * 1.8f);
        if (r > 1) solid(x - 1, z - 1, x + 1, z + 1, r);
    }
    model(0, 0, 0);                                                                 /* lander */
    for (int i = 0; i < 8; i++) { float a = i * PI / 4, b = a + PI / 4;
        float p[4][3] = {{72+cosf(a)*3,1.6f,68+sinf(a)*3}, {72+cosf(b)*3,1.6f,68+sinf(b)*3}, {72+cosf(b)*3,3.6f,68+sinf(b)*3}, {72+cosf(a)*3,3.6f,68+sinf(a)*3}};
        float t[3] = {72, 3.6f, 68};
        quad(p[0], p[1], p[2], p[3], shade(RGB(215,165,55), 0.65f + 0.35f * (i & 1))); quad(p[3], p[2], t, t, RGB(150,150,160)); }
    for (int i = 0; i < 4; i++) { float a = i * PI / 2 + PI / 4, x = 72 + cosf(a) * 4.8f, z = 68 + sinf(a) * 4.8f;
        tube(x, 0.1f, z, 0.12f, 72 + cosf(a) * 2.8f, 2.8f, 68 + sinf(a) * 2.8f, 0.14f, 1, RGB(190,190,200));
        tube(x, 0, z, 0.65f, x, 0.18f, z, 0.45f, 1, RGB(215,165,55)); }
    block3(70.5f, 66.8f, 73.5f, 69.2f, 3.6f, 5.6f, RGB(205,208,216)); block3(71.3f, 66.7f, 72.7f, 66.85f, 4.4f, 5.1f, RGB(30,45,80));
    for (int k = 0; k < 8; k++) tube(71.5f, 0.3f + k * 0.4f, 63.8f + k * 0.17f, 0.05f, 72.5f, 0.3f + k * 0.4f, 63.8f + k * 0.17f, 0.05f, 1, RGB(200,200,210));
    tube(73, 5.6f, 68, 0.05f, 74, 6.8f, 68.5f, 0.05f, 1, RGB(200,200,210)); blob(74, 6.9f, 68.5f, 0.9f, 0.25f, RGB(225,228,235));
    solid(70, 66, 74, 70, 5.6f); shadow(73.5f, 69, 7);
    tube(62, 0, 62, 0.06f, 62, 4, 62, 0.06f, 1, RGB(210,210,215));                  /* flag */
    for (int s = 0; s < 6; s++) block3(62.05f, 61.97f, 64.6f, 62.03f, 2.4f + s * 0.25f, 2.65f + s * 0.25f, s & 1 ? RGB(235,235,240) : RGB(190,45,55));
    block3(86, 60, 90, 63, 0.7f, 1.2f, RGB(190,192,200)); block3(87, 60.8f, 88, 62.2f, 1.2f, 2, RGB(60,62,75)); solid(86, 60, 90, 63, 1.2f);
    for (int i = 0; i < 4; i++) { float x = 86.4f + (i & 1) * 3.2f, z = 59.8f + (i / 2) * 3.4f; model(0, 0, 0); tube(x, 0.6f, z - 0.25f, 0.6f, x, 0.6f, z + 0.25f, 0.6f, 1, RGB(50,50,58)); }
    shadow(88.5f, 62, 3.5f);
    for (int z = 16; z < 62; z++) { float x = 88 - sinf(z * 0.09f) * 6 * (60 - z) / 40.0f; flat(x - 1.6f, z, x - 1.1f, z + 0.6f, 0.04f, RGB(105,102,100)); flat(x + 1.1f, z, x + 1.6f, z + 0.6f, 0.04f, RGB(105,102,100)); }
    model(0, 0, 0); blob(120, 70, 190, 18, 18, RGB(45,105,200)); blob(112, 76, 176, 7, 5, RGB(70,150,95)); blob(128, 63, 175, 6, 4, RGB(230,238,250));
    addChest(72, 0, 74); addChest(40, 0.1f, 90); addChest(104, 0.1f, 40);
}
static void catMap(void) {                               /* a giant's living room at night */
    lampN = 0;
    light(46, 46, 26, RGB(255,170,80)); light(98, 46, 22, RGB(230,150,90)); light(72, 101, 28, RGB(255,110,40));
    light(72, 68, 24, RGB(130,120,130)); light(100, 80, 24, RGB(70,100,190));
    room(RGB(155,100,60), RGB(105,85,95), 1, 0.4f);
    model(0, 0, 0);
    for (int r = 0; r < 5; r++)                                                     /* round rug */
        for (int i = 0; i < 32; i++) { float a = i * PI / 16, b = a + PI / 16, q = 13 - r * 2.6f, y = 0.02f + r * 0.004f;
            unsigned c = lit(r & 1 ? RGB(225,205,170) : RGB(150,45,60), 72, 68, 0.55f);
            add(72, y, 68, c); add(72 + cosf(a) * q, y, 68 + sinf(a) * q, shade(c, 0.85f)); add(72 + cosf(b) * q, y, 68 + sinf(b) * q, shade(c, 0.85f)); }
    block3(58, 84, 86, 91, 0.3f, 1.2f, RGB(45,100,105)); block3(58, 89.5f, 86, 91.5f, 1.2f, 3.6f, RGB(40,90,95));   /* sofa */
    block3(56, 84, 58.5f, 91.5f, 0, 2.2f, RGB(40,90,95)); block3(85.5f, 84, 88, 91.5f, 0, 2.2f, RGB(40,90,95));
    for (int i = 0; i < 3; i++) { model(0, 0, 0); blob(63 + i * 9, 1.4f, 86.7f, 4.3f, 0.45f, RGB(60,125,128)); blob(63 + i * 9, 2.4f, 89.3f, 3.6f, 1.2f, RGB(55,115,120)); }
    blob(60, 2.2f, 87, 1.2f, 1, RGB(225,165,60)); solid(58, 84, 86, 91, 1.2f); solid(56, 84, 58, 91, 2.2f); solid(86, 84, 88, 91, 2.2f); shadow(72, 85, 14);
    static const float T_[4][2] = {{52,56},{92,56},{50,80},{94,76}};
    for (int i = 0; i < 4; i++) { float x = T_[i][0], z = T_[i][1];                 /* cat trees */
        block3(x - 2, z - 2, x + 2, z + 2, 0, 0.3f, RGB(170,140,110));
        model(0, 0, 0); tube(x, 0, z, 0.45f, x, 6, z, 0.45f, 1, RGB(195,160,110));
        for (int k = 0; k < 14; k++) tube(x, 0.4f + k * 0.28f, z, 0.49f, x, 0.48f + k * 0.28f, z, 0.49f, 1, RGB(150,115,75));
        for (int k = 0; k < 3; k++) { float px_ = x + (k == 1 ? -1.3f : 1.1f), y = 2.4f + k * 1.7f; blob(px_, y, z, 1.5f, 0.22f, RGB(120,95,130)); blob(px_, y + 0.15f, z, 1.1f, 0.2f, RGB(175,145,185)); }
        tube(x + 2.2f, 2.3f, z, 0.02f, x + 2.2f, 1.3f, z, 0.02f, 1, RGB(230,230,230)); blob(x + 2.2f, 1.15f, z, 0.22f, 0.22f, RGB(220,60,70));
        solid(x, z, x + 1, z + 1, 6); shadow(x, z, 3.5f); }
    static const float Y_[3][3] = {{64,54,1.3f},{84,72,0.9f},{58,70,0.7f}};
    for (int i = 0; i < 3; i++) { float x = Y_[i][0], z = Y_[i][1], r = Y_[i][2]; unsigned c = i == 1 ? RGB(60,140,210) : RGB(205,55,85);
        model(0, 0, 0); blob(x, r, z, r, r, c); shadow(x, z, r * 1.7f);
        for (int k = 0; k < 24; k++) { float a = k * PI / 12, t = k % 3 * 0.9f;     /* wound strands and a trailing end */
            tube(x + cosf(a) * r * 1.02f, r + sinf(a) * r * cosf(t), z + sinf(a) * r * sinf(t), 0.04f, x + cosf(a + PI / 12) * r * 1.02f, r + sinf(a + PI / 12) * r * cosf(t), z + sinf(a + PI / 12) * r * sinf(t), 0.04f, 1, shade(c, 1.25f));
            tube(x + k * 0.3f, 0.06f, z + r + sinf(k * 0.6f), 0.05f, x + (k + 1) * 0.3f, 0.06f, z + r + sinf((k + 1) * 0.6f), 0.05f, 1, c); } }
    for (int i = 0; i < 2; i++) { float x = 45 + i * 4, z = 96;                     /* food bowls */
        model(0, 0, 0); tube(x, 0, z, 1.5f, x, 0.6f, z, 1.8f, 1, i ? RGB(60,130,200) : RGB(200,70,80));
        for (int k = 0; k < 40; k++) blob(x + cosf(k * 2.4f) * k * 0.035f, 0.62f, z + sinf(k * 2.4f) * k * 0.035f, 0.16f, 0.12f, i ? RGB(80,170,230) : RGB(140,90,50));
        shadow(x, z, 2.5f); solid(x - 1, z - 1, x + 1, z + 1, 0.5f); }
    block3(64, 102.6f, 80, 104, 0, 5, RGB(120,60,50)); block3(63, 102.2f, 81, 104, 5, 5.5f, RGB(80,50,35)); block3(67, 102.4f, 77, 102.6f, 0, 3, RGB(15,8,8));
    model(0, 0, 0); for (int i = 0; i < 9; i++) tube(68 + i, 0.2f, 102, 0.45f, 68.3f + i, 1.2f + i % 3 * 0.5f, 102.1f, 0.02f, 1, i & 1 ? RGB(255,200,60) : RGB(255,110,30));
    glowPool(72, 99, 7, RGBA(255,110,30,90));
    block3(103.7f, 70, 104, 90, 3, 8, RGB(60,95,165)); for (int k = 0; k <= 4; k++) block3(103.5f, 70 + k * 5 - 0.2f, 104, 70 + k * 5 + 0.2f, 3, 8, RGB(225,220,210));
    model(0, 0, 0); blob(103.4f, 6.8f, 76, 0.9f, 0.9f, RGB(255,250,220)); glowPool(98, 80, 8, RGBA(80,130,255,70));
    for (int s = 0; s < 4; s++) { block3(40, 58, 41.5f, 82, s * 1.8f, s * 1.8f + 0.15f, RGB(85,55,35));   /* bookshelf */
        for (int k = 0; k < 40; k++) block3(40.2f, 58.3f + k * 0.58f, 41.2f, 58.75f + k * 0.58f, s * 1.8f + 0.15f, s * 1.8f + 1.1f + k * 7 % 5 * 0.1f, k % 4 == 0 ? RGB(150,50,55) : k % 4 == 1 ? RGB(50,90,120) : k % 4 == 2 ? RGB(185,140,70) : RGB(70,110,75)); }
    solid(40, 58, 42, 82, 7);
    addChest(72, 1.2f, 87); addChest(46, 0, 46); addChest(98, 0, 98);
}
#define K(x0,z0,x1,z1,y0,y1,c) block3(x0,z0,x1,z1,y0,y1,c)
#define S(x0,z0,x1,z1,h,c) (block3(x0,z0,x1,z1,0,h,c), solid(x0,z0,x1,z1,h))
#define O(x,y,z,r,c) blob(x,y,z,r,r,c)
#define T(x,y,z,X,Y,Z,r,c) tube(x,y,z,r,X,Y,Z,r,1,c)
static const unsigned hue[5] = {RGB(225,65,80), RGB(55,140,220), RGB(240,185,50), RGB(70,175,110), RGB(150,90,200)};
static void grid(unsigned c, float amb) {                      /* nine warm-white overhead lights */
    for (int i = 0; i < 9; i++) light(52 + i % 3 * 20, 52 + i / 3 * 20, 18, c);
    (void)amb;
}
static void field(unsigned a, unsigned b, float amb, unsigned edge, float h) {   /* open air, 30..114 */
    model(0, 0, 0);
    for (int x = -20; x < 164; x += 2)
        for (int z = -20; z < 164; z += 2) {
            float n = 0.5f + 0.5f * sinf(x * 0.17f + sinf(z * 0.11f) * 2) * cosf(z * 0.14f);
            unsigned c = shade(n > 0.5f ? a : b, 0.9f + ((x * 7 + z * 3) & 15) * 0.012f);
            const int o[6][2] = {{0,0},{2,0},{2,2},{0,0},{2,2},{0,2}};
            for (int v = 0; v < 6; v++) add(x + o[v][0], 0, z + o[v][1], lit(c, x + o[v][0], z + o[v][1], amb));
        }
    for (int u = 30; u < 114; u += 2) { K(u, 29.5f, u + 1.8f, 30, 0, h, edge); K(u, 114, u + 1.8f, 114.5f, 0, h, edge);
        K(29.5f, u, 30, u + 1.8f, 0, h, edge); K(114, u, 114.5f, u + 1.8f, 0, h, edge); }
    solid(29, 29, 115, 30, 9); solid(29, 114, 115, 115, 9); solid(29, 30, 30, 114, 9); solid(114, 30, 115, 114, 9);
}
static void spaceStation(void) {
    grid(RGB(150,170,200), 0); room(RGB(100,110,130), RGB(150,160,178), 0, 0.35f);
    for (int s = 0; s < 2; s++) { float x = s ? 103.8f : 40.2f;                     /* big windows to space */
        for (int z = 46; z < 98; z += 13) { K(x - 0.1f, z, x + 0.1f, z + 10, 1.5f, 6.5f, RGB(8,10,28));
            for (int k = 0; k < 18; k++) K(x - 0.13f, z + k * 37 % 97 * 0.1f, x + 0.13f, z + k * 37 % 97 * 0.1f + 0.08f, 1.8f + k * 29 % 44 * 0.1f, 1.88f + k * 29 % 44 * 0.1f, RGB(255,255,255));
            K(x - 0.2f, z - 0.3f, x + 0.2f, z + 10.3f, 1.2f, 1.5f, RGB(215,220,232)); K(x - 0.2f, z - 0.3f, x + 0.2f, z + 10.3f, 6.5f, 6.8f, RGB(215,220,232)); } }
    S(68, 68, 76, 76, 1, RGB(70,80,100)); model(0, 0, 0); T(72,1,72, 72,8,72, 1.2f, RGB(80,230,255)); O(72,4.5f,72, 2, RGB(170,250,255)); glowPool(72, 72, 12, RGBA(40,200,255,80));
    for (int i = 0; i < 4; i++) { int x = i & 1 ? 88 : 50, z = i & 2 ? 86 : 56; S(x, z, x + 6, z + 2, 1.2f, RGB(55,62,82));
        for (int k = 0; k < 3; k++) K(x + 0.4f + k * 1.9f, z + 0.9f, x + 1.8f + k * 1.9f, z + 1.1f, 1.3f, 2.3f, k & 1 ? RGB(90,255,160) : RGB(80,180,255)); }
    for (int x = 42; x < 104; x += 3) { model(0, 0, 0); T(x,8.6f,42, x + 3,8.6f,42, 0.3f, RGB(200,130,60)); K(x, 94, x + 1.5f, 95, 0.02f, 0.05f, RGB(240,195,40)); }
    addChest(72, 0, 92); addChest(44, 0, 44); addChest(99, 0, 72);
}
static void aquarium(void) {
    for (int i = 0; i < 4; i++) { light(43, 50 + i * 16, 14, RGB(40,170,220)); light(101, 50 + i * 16, 14, RGB(40,150,230)); }
    light(72, 72, 30, RGB(60,100,140)); room(RGB(40,60,85), RGB(25,45,75), 0, 0.3f);
    for (int s = 0; s < 2; s++) for (int t = 0; t < 4; t++) { int x = s ? 96 : 40, z = 46 + t * 14; float f = s ? 95.9f : 48.1f;
        S(x, z, x + 8, z + 11, 0.8f, RGB(28,30,40)); solid(x, z, x + 8, z + 11, 6); K(x, z, x + 8, z + 11, 6, 6.6f, RGB(28,30,40));
        K(f - (s ? -0.3f : 0.3f) - 0.05f, z, f - (s ? -0.3f : 0.3f) + 0.05f, z + 11, 0.8f, 6, RGB(25,120,175));
        model(0, 0, 0);
        for (int k = 0; k < 9; k++) { float w = z + 0.8f + k * 1.15f; blob(f, 1, w, 0.15f, 0.3f, RGB(150,130,110)); T(f,1,w, f,2 + k % 4 * 0.6f,w + 0.3f, 0.07f, RGB(45,165,95));
            float y = 2.2f + k * 17 % 33 * 0.1f; blob(f, y, w, 0.12f, 0.22f, hue[(k + t) % 3]); T(f,y,w - 0.2f, f,y,w - 0.5f, 0.06f, hue[(k + t) % 3]); } }
    for (int i = 0; i < 2; i++) { int z = i ? 92 : 68; S(66, z, 78, z + 4, 0.6f, RGB(60,70,90)); model(0, 0, 0);
        for (int k = 0; k < 14; k++) { float x = 66.5f + k * 0.8f; blob(x, 0.8f, z + 2, 0.6f, 0.4f, RGB(95,100,110)); T(x,1,z + 2, x + sinf(k) * 0.6f,2 + k % 3 * 0.5f,z + 2, 0.12f, hue[k % 5]); } }
    model(0, 0, 0); blob(72,7,76, 1.6f, 0.9f, RGB(90,125,155)); blob(76,7,76, 2.6f, 1.3f, RGB(100,135,165)); T(70.5f,7,76, 69,8.6f,76, 0.2f, RGB(80,110,140)); T(76,8,76, 75,9.4f,76, 0.3f, RGB(80,110,140));
    addChest(72, 0, 84); addChest(56, 0, 44); addChest(88, 0, 100);
}
static void pinball(void) {
    grid(RGB(130,60,170), 0); room(RGB(45,25,75), RGB(30,18,55), 0, 0.45f);
    for (int i = 0; i < 7; i++) { float x = i == 6 ? 72 : 52 + i % 3 * 20, z = i == 6 ? 72 : 62 + i / 3 * 24; unsigned c = hue[i % 5];
        solid(x - 2, z - 2, x + 2, z + 2, 2); model(0, 0, 0); T(x,0,z, x,0.5f,z, 2.6f, RGB(220,225,235)); T(x,0.5f,z, x,2,z, 1.6f, RGB(240,240,245)); T(x,2,z, x,2.6f,z, 2.4f, c); O(x,2.8f,z, 0.8f, RGB(255,250,200)); glowPool(x, z, 6, (c & 0xFFFFFF) | 0x60000000); }
    for (int s = -1; s <= 1; s += 2) { model(0, 0, 0);
        for (int k = 0; k < 12; k++) { T(72 + s * (3 + k),0.6f,95 - k * 0.45f, 72 + s * (4 + k),0.6f,94.55f - k * 0.45f, 0.9f - k * 0.04f, RGB(240,70,90)); T(72 + s * 30,3,45 + k * 4, 72 + s * 30,3,49 + k * 4, 0.25f, RGB(120,230,255)); T(72 + s * 30,0,45 + k * 4, 72 + s * 30,3,45 + k * 4, 0.12f, RGB(180,185,200)); } }
    for (int k = 0; k < 60; k++) { float a = k * PI / 30; K(72 + cosf(a) * 14, 72 + sinf(a) * 14, 72.6f + cosf(a) * 14, 72.6f + sinf(a) * 14, 0.02f, 0.06f, hue[k % 5]); }
    for (int k = 0; k < 24; k++) K(44 + k * 2.4f, 103.7f, 45.6f + k * 2.4f, 104, 4, 5.6f, k & 1 ? RGB(255,210,60) : RGB(255,60,150));
    model(0, 0, 0); O(84,1.2f,80, 1.2f, RGB(215,222,235));
    addChest(72, 0, 100); addChest(44, 0, 44); addChest(99, 0, 99);
}
static void rollerRink(void) {
    for (int i = 0; i < 9; i++) light(52 + i % 3 * 20, 52 + i / 3 * 20, 17, hue[i % 5]);
    room(RGB(175,135,95), RGB(75,45,110), 1, 0.55f);
    for (int k = 0; k < 96; k++) { float a = k * PI / 48; for (int r = 0; r < 2; r++) { float q = r ? 14 : 24; K(71.8f + cosf(a) * q, 71.8f + sinf(a) * q, 72.3f + cosf(a) * q, 72.3f + sinf(a) * q, 0.01f, 0.04f, r ? RGB(60,220,255) : RGB(255,60,160)); } }
    model(0, 0, 0); O(72,7,72, 1.4f, RGB(205,212,230)); T(72,8,72, 72,10,72, 0.05f, RGB(30,30,30));
    for (int k = 0; k < 40; k++) { float a = k * 2.4f; O(72 + cosf(a) * 1.42f, 6 + k % 6 * 0.4f, 72 + sinf(a) * 1.42f, 0.12f, RGB(255,255,255)); float q = 4 + k % 9 * 2.6f; K(72 + cosf(a) * q, 72 + sinf(a) * q, 72.4f + cosf(a) * q, 72.4f + sinf(a) * q, 0.03f, 0.05f, RGB(255,245,215)); }
    for (int z = 46; z < 98; z += 2) { S(40, z, 42, z + 2, 2.4f, z & 2 ? RGB(45,150,170) : RGB(220,80,120)); K(42, z + 0.8f, 42.1f, z + 1.2f, 1.4f, 1.6f, RGB(230,230,235)); }
    S(96, 56, 99, 88, 1.2f, RGB(120,60,45)); K(95.7f, 56, 99, 88, 1.2f, 1.35f, RGB(225,190,130)); K(103.8f, 60, 104, 84, 4, 6, RGB(255,200,70));
    addChest(72, 0, 72); addChest(46, 0, 100); addChest(100, 0, 44);
}
static void toyStore(void) {
    grid(RGB(185,170,145), 0); room(RGB(215,185,140), RGB(120,180,215), 1, 0.5f);
    for (int s = 0; s < 2; s++) for (int r = 0; r < 3; r++) { int x = s ? 80 : 48, z = 62 + r * 12;
        S(x, z, x + 16, z + 2, 0.4f, RGB(235,235,230)); solid(x, z, x + 16, z + 2, 3); K(x, z + 0.9f, x + 16, z + 1.1f, 0.4f, 3, RGB(235,235,230));
        for (int y = 0; y < 3; y++) { float h = 0.5f + y * 0.95f; K(x, z, x + 16, z + 2, h - 0.12f, h, RGB(200,60,70));
            for (int k = 0; k < 16; k++) { unsigned c = hue[(k + y + r) % 5]; float u = x + 0.5f + k;
                for (int f = 0; f < 2; f++) { float w = z + 0.45f + f * 1.1f; model(0, 0, 0); if ((k + y) % 3 == 0) O(u, h + 0.32f, w, 0.32f, c); else K(u - 0.35f, w - 0.3f, u + 0.35f, w + 0.3f, h, h + 0.45f + k % 3 * 0.12f, c); } } } }
    S(66, 92, 78, 98, 0.5f, RGB(90,160,90)); model(0, 0, 0); O(72,2.4f,95, 2.1f, RGB(165,110,70)); O(72,5.2f,95, 1.5f, RGB(175,120,78));
    for (int s = -1; s <= 1; s += 2) { O(72 + s * 1.2f,6.6f,95, 0.6f, RGB(165,110,70)); O(72 + s * 1.9f,3,94, 0.8f, RGB(175,120,78)); O(72 + s * 1.3f,1.1f,93.5f, 0.9f, RGB(175,120,78)); O(72 + s * 0.5f,5.6f,93.6f, 0.18f, RGB(20,15,10)); }
    O(72,5,93.6f, 0.55f, RGB(230,200,160));
    for (int i = 0; i < 12; i++) K(44 + i % 4 * 0.6f, 90 + i / 4 * 1.2f, 45 + i % 4 * 0.6f, 91 + i / 4 * 1.2f, 0, 1 + i % 3 * 0.3f, hue[i % 5]);
    addChest(72, 0, 70); addChest(44, 0, 44); addChest(99, 0, 99);
}
static void musicFest(void) {
    light(72, 100, 34, RGB(255,60,170)); light(52, 80, 22, RGB(50,180,255)); light(92, 80, 22, RGB(255,170,50)); light(72, 50, 24, RGB(150,130,110));
    field(RGB(75,105,60), RGB(105,85,60), 0.35f, RGB(150,155,170), 1.2f);
    S(54, 100, 90, 110, 1.4f, RGB(40,38,50)); K(54, 109, 90, 110, 1.4f, 10, RGB(20,18,30));
    for (int k = 0; k < 20; k++) K(58 + k * 1.4f, 108.8f, 59 + k * 1.4f, 109, 4, 5 + k * 7 % 11 * 0.3f, hue[k % 5]);
    for (int s = 0; s < 2; s++) { int x = s ? 90 : 50; S(x, 98, x + 4, 102, 6, RGB(22,22,28)); model(0, 0, 0);
        for (int k = 0; k < 4; k++) blob(x + 2, 0.9f + k * 1.4f, 97.9f, 1.2f, 0.55f, RGB(90,95,105)); T(x + 2,6,100, x + 2,11,100, 0.2f, RGB(170,175,190)); }
    model(0, 0, 0); T(52,11,100, 92,11,100, 0.25f, RGB(170,175,190));
    for (int k = 0; k < 9; k++) { float x = 56 + k * 4; O(x,10.4f,100, 0.45f, hue[k % 5]); T(x,10.4f,100, x + (k - 4),1.5f,103, 0.05f, hue[k % 5]); }
    for (int i = 0; i < 4; i++) { int x = i & 1 ? 100 : 36, z = i & 2 ? 70 : 40; S(x, z, x + 8, z + 5, 1.1f, RGB(130,90,60));
        K(x, z, x + 0.3f, z + 0.3f, 0, 3.4f, RGB(220,220,220)); K(x + 7.7f, z, x + 8, z + 0.3f, 0, 3.4f, RGB(220,220,220));
        for (int k = 0; k < 8; k++) K(x + k, z - 0.5f, x + k + 1, z + 5.5f, 3.4f, 3.7f, k & 1 ? RGB(245,240,230) : hue[i]); shadow(x + 4, z + 3, 6); }
    addChest(72, 1.4f, 104); addChest(34, 0, 108); addChest(108, 0, 34);
}
static void candyLand(void) {
    field(RGB(255,185,210), RGB(190,240,215), 1, RGB(255,250,245), 1.5f);
    for (int z = -20; z < 164; z++) { float x = 92 + sinf(z * 0.07f) * 9; model(0, 0, 0); flat(x - 3.4f, z, x + 3.4f, z + 1, 0.03f, RGB(150,90,50)); flat(x - 2.6f, z, x + 2.6f, z + 1, 0.04f, RGB(95,52,28)); }
    for (int i = 0; i < 10; i++) { float x = i & 1 ? 104 : 40, z = 38 + i / 2 * 17; model(0, 0, 0);
        for (int k = 0; k < 12; k++) T(x,k * 0.5f,z, x,k * 0.5f + 0.5f,z, 0.5f, k & 1 ? RGB(230,40,60) : RGB(255,250,250));
        for (int k = 0; k < 6; k++) { float a = k * 0.52f; T(x + 1.2f - cosf(a) * 1.2f,6 + sinf(a) * 1.2f,z, x + 1.2f - cosf(a + 0.52f) * 1.2f,6 + sinf(a + 0.52f) * 1.2f,z, 0.5f, k & 1 ? RGB(230,40,60) : RGB(255,250,250)); }
        solid(x, z, x + 1, z + 1, 6); shadow(x, z, 2); }
    for (int i = 0; i < 6; i++) { float x = i & 1 ? 80 : 54, z = 56 + i * 9, r = 2.2f + i % 3 * 0.5f; model(0, 0, 0); blob(x, 0, z, r, r * 1.2f, hue[i % 5]); shadow(x, z, r * 1.6f); solid(x - 1, z - 1, x + 1, z + 1, r);
        for (int k = 0; k < 18; k++) { float a = k * 2.4f, e = 0.3f + k % 5 * 0.22f; O(x + cosf(a) * cosf(e) * r, sinf(e) * r * 1.2f, z + sinf(a) * cosf(e) * r, 0.14f, RGB(255,255,255)); } }
    S(64, 100, 80, 110, 6, RGB(190,120,65)); for (int s = 0; s < 8; s++) K(63 + s, 99 + s * 0.7f, 81 - s, 111 - s * 0.7f, 6 + s * 0.6f, 6.6f + s * 0.6f, s & 1 ? RGB(255,245,240) : RGB(235,90,130));
    K(70, 99.8f, 74, 100, 0, 3.4f, RGB(100,55,30)); for (int k = 0; k < 9; k++) { model(0, 0, 0); O(64.5f + k * 1.9f, 5.8f, 99.7f, 0.45f, hue[k % 5]); }
    addChest(72, 0, 76); addChest(34, 0, 110); addChest(110, 0, 34);
}
static void baggageClaim(void) {
    grid(RGB(175,185,195), 0); room(RGB(150,152,160), RGB(185,190,200), 0, 0.4f);
    for (int b = 0; b < 2; b++) { int x = b ? 82 : 52; S(x, 62, x + 10, 92, 0.8f, RGB(175,180,192)); K(x + 0.6f, 62.6f, x + 9.4f, 91.4f, 0.8f, 0.86f, RGB(35,36,42)); S(x + 3, 68, x + 7, 86, 1.8f, RGB(150,156,170));
        for (int z = 63; z < 92; z++) K(x + 0.6f, z, x + 9.4f, z + 0.08f, 0.86f, 0.88f, RGB(75,78,88));
        for (int k = 0; k < 14; k++) { float u = k < 7 ? x + 1.6f : x + 8.4f, w = 65 + k % 7 * 4; unsigned c = hue[(k + b) % 5];
            K(u - 0.7f, w - 0.9f, u + 0.7f, w + 0.9f, 0.88f, 1.4f + k % 3 * 0.25f, c); K(u - 0.72f, w - 0.3f, u + 0.72f, w - 0.1f, 0.9f, 1.42f + k % 3 * 0.25f, shade(c, 0.6f)); K(u - 0.1f, w - 0.35f, u + 0.1f, w + 0.35f, 1.4f + k % 3 * 0.25f, 1.6f + k % 3 * 0.25f, RGB(30,30,35)); }
        K(x + 2, 76.8f, x + 8, 77.2f, 5, 6.8f, RGB(25,40,80)); for (int k = 0; k < 5; k++) K(x + 2.6f + k, 76.7f, x + 3.2f + k, 77.3f, 5.6f, 6.2f, RGB(255,205,50)); }
    for (int z = 48; z < 100; z += 16) for (int x = 44; x < 104; x += 56) { S(x, z, x + 1, z + 1, 10, RGB(215,218,225)); }
    for (int k = 0; k < 4; k++) { float x = 62 + k * 6; model(0, 0, 0); T(x,0.3f,48, x + 2,0.3f,48, 0.08f, RGB(190,195,205)); T(x,0.3f,48, x,1.2f,47.4f, 0.06f, RGB(190,195,205)); K(x + 0.3f, 47.6f, x + 1.7f, 48.4f, 0.4f, 1, hue[k]); }
    addChest(72, 0, 77); addChest(44, 0, 100); addChest(99, 0, 44);
}
static void laundromat(void) {
    grid(RGB(170,190,190), 0); room(RGB(185,215,205), RGB(215,205,180), 0, 0.4f);
    for (int r = 0; r < 4; r++) for (int i = 0; i < 9; i++) { int x = r < 2 ? (r ? 101 : 40) : 52 + i * 3 + (i > 4 ? 14 : 0), z = r < 2 ? 56 + i * 4 : (r == 2 ? 72 : 101);
        float fx = r == 0 ? 43.05f : r == 1 ? 100.95f : x + 1.5f, fz = r < 2 ? z + 1.5f : z - 0.05f, dx = r < 2, dz = !dx;
        S(x, z, x + 3, z + 3, 2.2f, RGB(232,235,240));
        for (int k = 0; k < 16; k++) { float a = k * PI / 8, b = a + PI / 8; model(0, 0, 0);
            T(fx + dz * cosf(a) * 0.85f,1.1f + sinf(a) * 0.85f,fz + dx * cosf(a) * 0.85f, fx + dz * cosf(b) * 0.85f,1.1f + sinf(b) * 0.85f,fz + dx * cosf(b) * 0.85f, 0.12f, RGB(130,140,155)); }
        blob(fx, 1.1f, fz, dx ? 0.08f : 0.72f, 0.72f, i % 3 ? RGB(60,110,165) : hue[r]);
        K(fx - 0.05f - dz * 1.2f, fz - 0.05f - dx * 1.2f, fx + 0.05f + dz * 1.2f, fz + 0.05f + dx * 1.2f, 2, 2.15f, RGB(70,190,185)); }
    for (int i = 0; i < 3; i++) { int x = 54 + i * 14; S(x, 86, x + 8, 89, 1, RGB(200,165,110));
        for (int k = 0; k < 5; k++) K(x + 0.6f + k * 1.5f, 86.8f, x + 1.7f + k * 1.5f, 88.2f, 1, 1.25f + k % 2 * 0.25f, hue[(i + k) % 5]); }
    for (int k = 0; k < 14; k++) K(46 + k * 3.8f, 103.7f, 47.4f + k * 3.8f, 104, 4, 6, hue[k % 5]);
    addChest(72, 0, 80); addChest(46, 0, 46); addChest(98, 0, 98);
}
static void trexMap(void) {
    light(72, 90, 40, RGB(255,180,100)); field(RGB(85,125,60), RGB(125,110,75), 0.75f, RGB(120,115,100), 2.5f);
    for (int i = 0; i < 12; i++) { float x = i & 1 ? 98 : 46, z = 44 + i / 2 * 11, h = 4 + i * 5 % 7; solid(x - 1, z - 1, x + 1, z + 1, h); model(0, 0, 0); T(x,0,z, x,h,z, 1.1f, RGB(185,170,135)); K(x - 1.5f, z - 1.5f, x + 1.5f, z + 1.5f, h, h + 0.5f, RGB(165,150,120)); K(x - 1.5f, z - 1.5f, x + 1.5f, z + 1.5f, 0, 0.5f, RGB(165,150,120)); shadow(x, z, 3.5f);
        for (int k = 0; k < 16; k++) { float a = k * 0.8f; model(0, 0, 0); blob(x + cosf(a) * 1.2f, k * h / 16, z + sinf(a) * 1.2f, 0.4f, 0.22f, RGB(55,135,55)); } }
    unsigned bone = RGB(232,222,192); S(66, 90, 82, 96, 0.8f, RGB(130,120,100)); model(0, 0, 0);    /* skeleton on a plinth */
    for (int k = 0; k < 20; k++) { float x = 66.5f + k * 0.8f, y = 5 + sinf(k * 0.17f) * 1.5f; O(x,y,93, 0.38f, bone); if (k > 6 && k < 15) for (int s = -1; s <= 1; s += 2) { T(x,y,93, x,y - 1.2f,93 + s * 1.5f, 0.12f, bone); T(x,y - 1.2f,93 + s * 1.5f, x,y - 2.6f,93 + s * 0.8f, 0.09f, bone); } }
    for (int s = -1; s <= 1; s += 2) { T(72,5,93 + s * 0.8f, 73.5f,3,93 + s * 1.6f, 0.35f, bone); T(73.5f,3,93 + s * 1.6f, 72.5f,0.8f,93 + s * 1.6f, 0.28f, bone); }
    blob(82.5f,6,93, 1.8f, 1.1f, bone); T(82,5,93, 85,4.6f,93, 0.4f, bone); O(83,6.4f,91.95f, 0.3f, RGB(30,20,15)); for (int k = 0; k < 7; k++) T(82 + k * 0.5f,5.3f,92.3f, 82 + k * 0.5f,4.8f,92.3f, 0.07f, bone);
    for (int i = 0; i < 40; i++) { float x = 34 + i * 37 % 76, z = 34 + i * 53 % 76; if (fabsf(x - 72) < 12) continue; model(0, 0, 0); for (int k = 0; k < 5; k++) T(x,0,z, x + cosf(k * 1.26f) * 1.1f,0.9f,z + sinf(k * 1.26f) * 1.1f, 0.09f, RGB(50,150,65)); }
    addChest(72, 0, 84); addChest(34, 0, 110); addChest(110, 0, 34);
}
static void escalatorMap(void) {                                  /* lanes must match the belt code */
    grid(RGB(180,175,165), 0); room(RGB(175,165,150), RGB(200,195,185), 0, 0.4f);
    for (int l = 0; l < 2; l++) { int x = l ? 76 : 60;
        for (int i = 0; i < 22; i++) { float h = 0.3f * (i + 1); K(x, 40 + i, x + 8, 41 + i, 0, h, RGB(105,108,120)); solid(x, 40 + i, x + 8, 41 + i, h); K(x, 40.9f + i, x + 8, 41 + i, h, h + 0.02f, RGB(245,200,50));
            for (int e = 0; e <= 8; e += 8) { K(x + e - 0.1f, 40 + i, x + e + 0.1f, 41 + i, h, h + 0.9f, RGB(150,200,215)); model(0, 0, 0); T(x + e,h + 1,40 + i, x + e,h + 1.3f,41 + i, 0.14f, RGB(30,30,34)); } } }
    S(40, 62, 104, 104, 6.6f, RGB(190,180,165));
    for (int x = 40; x < 104; x += 8) { K(x + 1, 61.9f, x + 7, 62, 1, 4.4f, x >= 56 && x < 88 ? RGB(150,140,128) : RGB(255,215,140)); K(x + 1, 103.8f, x + 7, 104, 7, 9, hue[x / 8 % 5]); }
    for (int i = 0; i < 4; i++) { float x = i & 1 ? 52 : 92, z = i & 2 ? 54 : 46; S(x - 1, z - 1, x + 1, z + 1, 0.8f, RGB(90,70,55)); model(0, 0, 0); blob(x, 2, z, 1.2f, 1.5f, RGB(60,140,70)); }
    addChest(72, 0, 58); addChest(46, 6.6f, 98); addChest(98, 6.6f, 98);
}
static void balloonMap(void) {
    field(RGB(125,205,100), RGB(150,220,110), 1, RGB(245,240,230), 1);
    for (int i = 0; i < 16; i++) { float a = i * PI / 8, x = 72 + cosf(a) * 30, z = 72 + sinf(a) * 30; model(0, 0, 0); shadow(x, z, 2); K(x - 0.4f, z - 0.4f, x + 0.4f, z + 0.4f, 0, 0.7f, RGB(150,110,70));
        for (int k = 0; k < 5; k++) { float bx = x + cosf(k * 1.26f), bz = z + sinf(k * 1.26f), y = 4 + k % 3; model(0, 0, 0); T(x,0.7f,z, bx,y - 1,bz, 0.02f, RGB(255,255,255)); blob(bx, y, bz, 0.8f, 1, hue[(i + k) % 5]); } }
    for (int i = 0; i < 3; i++) { float x = 40 + i * 32, z = 126, y = 20 + i % 2 * 7; model(0, 0, 0); blob(x, y, z, 7, 8.5f, hue[i]); K(x - 1.2f, z - 1.2f, x + 1.2f, z + 1.2f, y - 13, y - 11, RGB(160,115,70)); T(x - 1,y - 11,z, x - 4,y - 6,z, 0.1f, RGB(90,70,50)); T(x + 1,y - 11,z, x + 4,y - 6,z, 0.1f, RGB(90,70,50)); }
    S(66, 70, 78, 82, 0.5f, RGB(240,235,225)); for (int k = 0; k < 12; k++) K(66 + k, 70, 67 + k, 82, 4.5f + (k < 6 ? k : 11 - k) * 0.5f, 4.9f + (k < 6 ? k : 11 - k) * 0.5f, k & 1 ? RGB(245,245,245) : RGB(230,70,90));
    for (int s = 0; s < 4; s++) { float x = s & 1 ? 77.6f : 66, z = s & 2 ? 81.6f : 70; K(x, z, x + 0.4f, z + 0.4f, 0, 4.6f, RGB(230,70,90)); }
    addChest(72, 0.5f, 76); addChest(34, 0, 110); addChest(110, 0, 34);
}
static void playAsZombie(void) {
    for (int i = 0; i < 6; i++) light(i & 1 ? 92 : 52, 46 + i / 2 * 26, 15, RGB(255,140,50));
    field(RGB(70,68,75), RGB(58,55,60), 0.4f, RGB(75,65,70), 3);
    for (int i = 0; i < 6; i++) { int x = i & 1 ? 96 : 36, z = 36 + i / 2 * 26; float h = 9 + i * 5 % 6; S(x, z, x + 12, z + 18, h, shade(RGB(105,85,85), 0.8f + i % 3 * 0.15f));
        float f = i & 1 ? x - 0.05f : x + 12.05f;
        for (int y = 2; y < h - 2; y += 3) for (int k = 2; k < 16; k += 4) K(f - 0.03f, z + k, f + 0.03f, z + k + 2, y, y + 1.8f, (i + y + k) % 7 ? RGB(18,16,24) : RGB(255,180,80));
        for (int k = 0; k < 6; k++) K(x + k * 2, z, x + k * 2 + 1.5f, z + 18, h, h + k * 7 % 5 * 0.5f, RGB(80,65,68));
        float u = i & 1 ? 92 : 52; model(0, 0, 0); T(u,0,z + 10, u,1.2f,z + 10, 0.7f, RGB(90,60,45)); for (int k = 0; k < 4; k++) T(u - 0.3f + k * 0.2f,1.2f,z + 10, u + sinf(k) * 0.3f,2.4f + k % 2 * 0.5f,z + 10, 0.02f + 0.2f, k & 1 ? RGB(255,200,60) : RGB(255,110,30)); glowPool(u, z + 10, 6, RGBA(255,120,30,100)); }
    for (int i = 0; i < 3; i++) { float x = 60 + i * 12, z = 64 + i * 13; S(x, z, x + 5, z + 2, 1, RGB(120,55,45)); K(x + 1, z, x + 3.5f, z + 2, 1, 1.9f, RGB(90,45,40)); model(0, 0, 0);
        for (int k = 0; k < 4; k++) T(x + 0.8f + (k & 1) * 3.4f,0.45f,z - 0.1f + (k / 2) * 2.2f, x + 1 + (k & 1) * 3.4f,0.45f,z - 0.1f + (k / 2) * 2.2f, 0.45f, RGB(20,20,22)); shadow(x + 2.5f, z + 1, 4); }
    addChest(72, 0, 72); addChest(52, 0, 110); addChest(92, 0, 34);
}
static void lavaChairs(void) {
    for (int i = 0; i < 9; i++) light(46 + i % 3 * 26, 46 + i / 3 * 26, 18, RGB(255,90,20));
    field(RGB(75,42,35), RGB(55,32,30), 0.55f, RGB(50,30,28), 3);
    for (int c = 0; c < 9; c++) { float x = 40 + c * 8; for (int z = -20; z < 164; z += 2) { float u = x + sinf(z * 0.13f + c) * 2.5f, v = x + sinf((z + 2) * 0.13f + c) * 2.5f; if (c == 4) continue;
            float a[3] = {u - 0.7f, 0.03f, z}, b[3] = {u + 0.7f, 0.03f, z}, d[3] = {v + 0.7f, 0.03f, z + 2}, e[3] = {v - 0.7f, 0.03f, z + 2}; model(0, 0, 0); quad(a, b, d, e, z % 6 ? RGB(255,120,20) : RGB(255,200,50)); } }
    for (int i = 0; i < 12; i++) { float x = 46 + i % 4 * 17, z = 62 + i / 4 * 17; solid(x - 1, z - 1, x + 1, z + 1, 0.9f); model(0, 0, 0); shadow(x, z, 2.5f);
        for (int k = 0; k < 5; k++) { float a = k * 1.2566f; T(x,0.3f,z, x + cosf(a) * 1.3f,0.25f,z + sinf(a) * 1.3f, 0.12f, RGB(60,62,70)); O(x + cosf(a) * 1.35f,0.18f,z + sinf(a) * 1.35f, 0.18f, RGB(25,25,28)); }
        T(x,0.3f,z, x,0.9f,z, 0.16f, RGB(170,175,185)); blob(x, 1, z, 0.95f, 0.18f, hue[i % 5]); T(x,1,z + 0.8f, x,2,z + 1, 0.12f, RGB(60,62,70)); blob(x, 2.3f, z + 1, 0.85f, 0.8f, hue[i % 5]);
        for (int s = -1; s <= 1; s += 2) T(x + s * 0.95f,1.5f,z - 0.4f, x + s * 0.95f,1.5f,z + 0.7f, 0.1f, RGB(40,42,48)); }
    for (int i = 0; i < 30; i++) { float x = 32 + i * 37 % 80, z = 32 + (i < 15 ? i % 3 : 78 + i % 3); model(0, 0, 0); blob(x, 0, z, 1.5f + i % 3, 1 + i % 4, RGB(60,40,38)); }
    addChest(72, 0, 88); addChest(34, 0, 110); addChest(110, 0, 34);
}
#undef K
#undef S
#undef O
#undef T
static void load(int m, GLuint vbo) {
    map = mapId = m; memset(height, 0, sizeof(height)); memset(wallC, 0, sizeof(wallC)); memset(roofH, 0, sizeof(roofH)); probe = 0;
    buf = sbuf; cap = 900000; nv = shadN = spillN = chestN = liftN = carN = planeN = 0; memset(isBike, 0, sizeof(isBike));
    minX = 0.5f; lampN = 0; clubX = clubZ = -1000; srand(7);
    startX = 52; startZ = 52;   /* Miami only */
    if (m == 0) { minX = -13.5f; city(); }
    else if (m == 1) trampolinePark();
    else if (m == 2) moonMap();
    else if (m == 3) catMap();
    else if (m == 4) spaceStation();
    else if (m == 5) aquarium();
    else if (m == 6) pinball();
    else if (m == 7) rollerRink();
    else if (m == 8) toyStore();
    else if (m == 9) musicFest();
    else if (m == 10) candyLand();
    else if (m == 11) baggageClaim();
    else if (m == 12) laundromat();
    else if (m == 13) trexMap();
    else if (m == 14) escalatorMap();
    else if (m == 15) balloonMap();
    else if (m == 16) playAsZombie();
    else if (m == 17) lavaChairs(); else neonalley();
    if (m == 8) car(70, 54, RGB(235,45,60));
    if (m) { startX = 72; startZ = 52; while (startZ < 120 && height[(int)startX][(int)startZ] > 0.5f) startZ++; }
    static const float bikes[8][2] = {{47,55},{66,52},{40,100},{44,76},{77,10},{60,44},{0,0},{0,0}};
    if (m < 6 && m != 4) { addBike(bikes[m][0], bikes[m][1]); addBike(bikes[m][0] + (m == 4 ? -12 : 2), bikes[m][1]); }
    worldN = nv;
    memcpy(sbuf + nv, spill, spillN * sizeof(Vert)); nv += spillN;
    memcpy(sbuf + nv, shad, shadN * sizeof(Vert)); nv += shadN;
    glFinish();
    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    glBufferData(GL_ARRAY_BUFFER, nv * sizeof(Vert), sbuf, GL_STATIC_DRAW);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    buf = dbuf; cap = 220000;
}
static int blood;                       /* blood moon round */
static void sky(float px, float pz) {
    static const float Y[4] = {-10, 12, 55, 160};
    static const unsigned SKY[19][4] = {{RGB(255,150,110),RGB(187,110,98),RGB(97,57,82),RGB(30,18,70)},
        {RGB(45,40,70),RGB(35,31,56),RGB(21,19,37),RGB(12,10,24)},
        {RGB(12,12,26),RGB(8,8,19),RGB(3,3,10),RGB(0,0,4)},
        {RGB(255,200,150),RGB(205,179,165),RGB(139,151,185),RGB(90,130,200)},
        {RGB(14,14,40),RGB(9,9,30),RGB(4,4,17),RGB(0,0,8)},
        {RGB(30,100,140),RGB(21,76,111),RGB(11,44,73),RGB(3,20,45)},
        {RGB(80,30,110),RGB(59,22,86),RGB(31,11,54),RGB(10,4,30)},
        {RGB(110,40,110),RGB(81,30,89),RGB(43,17,61),RGB(15,8,40)},
        {RGB(255,225,190),RGB(217,211,205),RGB(167,193,225),RGB(130,180,240)},
        {RGB(250,130,110),RGB(187,98,104),RGB(103,56,96),RGB(40,25,90)},
        {RGB(255,200,225),RGB(223,197,232),RGB(181,193,242),RGB(150,190,250)},
        {RGB(190,200,215),RGB(160,173,192),RGB(120,137,162),RGB(90,110,140)},
        {RGB(200,225,235),RGB(170,202,221),RGB(130,172,203),RGB(100,150,190)},
        {RGB(230,170,110),RGB(182,152,122),RGB(118,128,138),RGB(70,110,150)},
        {RGB(200,205,215),RGB(164,172,189),RGB(116,128,155),RGB(80,95,130)},
        {RGB(190,230,255),RGB(148,197,244),RGB(92,153,230),RGB(50,120,220)},
        {RGB(110,150,90),RGB(83,115,76),RGB(47,69,58),RGB(20,35,45)},
        {RGB(200,60,20),RGB(152,43,17),RGB(88,21,13),RGB(40,5,10)},
        {RGB(70,30,90),RGB(49,21,66),RGB(23,11,35),RGB(3,3,12)}};
    static const unsigned red[4] = {RGB(255,70,50), RGB(170,20,45), RGB(70,5,40), RGB(20,0,20)};
    const unsigned *C = blood ? red : SKY[map];
    model(px, pz, 0); oy = 0;
    for (int i = 0; i < 16; i++)
        for (int k = 0; k < 3; k++) {
            float a = i * PI / 8, b = a + PI / 8;
            float p[4][3] = {{cosf(a)*200, Y[k], sinf(a)*200}, {cosf(b)*200, Y[k], sinf(b)*200},
                             {cosf(b)*200, Y[k+1], sinf(b)*200}, {cosf(a)*200, Y[k+1], sinf(a)*200}};
            const int o[6] = {0,1,2,0,2,3};
            for (int v = 0; v < 6; v++)
                local(p[o[v]][0], p[o[v]][1], p[o[v]][2], C[o[v] < 2 ? k : k + 1]);
        }
    for (int i = 0; i < (map == 0 || map == 2 || map == 4 ? 70 : 0); i++)        /* stars */
        { float a = i * 2.4f, y = 90 + i * 37 % 60, q = 0.35f + (i % 3) * 0.15f, x = cosf(a) * 190, z = sinf(a) * 190;
          local(x - q, y, z, RGB(235,225,255)); local(x + q, y, z, RGB(235,225,255)); local(x, y + q * 2, z, RGB(235,225,255)); }
    for (int i = 0; i < (map == 1 || map == 2 || map == 4 || map == 18 ? 0 : 14); i++) {                  /* soft streaked clouds */
        float a = i * 1.7f, y = 30 + i * 13 % 35, w = 0.13f + (i % 4) * 0.04f;
        float l[3] = {cosf(a - w) * 195, y, sinf(a - w) * 195}, t[3] = {cosf(a) * 195, y + 3.5f, sinf(a) * 195};
        float r[3] = {cosf(a + w) * 195, y, sinf(a + w) * 195}, d[3] = {cosf(a) * 195, y - 1.5f, sinf(a) * 195};
        quad(l, d, r, t, map ? (i & 1 ? RGB(245,245,250) : RGB(215,225,240)) : (i & 1 ? RGB(255,140,160) : RGB(190,85,170)));
    }
    for (int i = 0; i < (map ? 0 : 24); i++) {      /* glow round the sun */
        float a = i * PI / 12, c = a + PI / 12;
        local(-192, 26, 0, RGB(255,190,110));
        local(-192, 26 + sinf(a) * 36, cosf(a) * 36, RGB(235,95,150));
        local(-192, 26 + sinf(c) * 36, cosf(c) * 36, RGB(235,95,150));
    }
    for (int i = 0; i < (map ? 0 : 24); i++) {      /* setting sun over the ocean */
        float a = i * PI / 12, b = a + PI / 12;
        local(-190, 26, 0, RGB(255,235,140));
        local(-190, 26 + sinf(a) * 24, cosf(a) * 24, RGB(255,90,130));
        local(-190, 26 + sinf(b) * 24, cosf(b) * 24, RGB(255,90,130));
    }
}

/* ---------- Collision and pathfinding ---------- */
static float floorAt(float x, float z) {
    if (mapId == 99) {
        float tx, tz, g = 0;
        if (x > 1 && z > 1 && x < 143 && z < 143 && height[(int)x][(int)z] > 0) return height[(int)x][(int)z];
        if (x < -96 || x > 238 || z < 2 || z > 610) return g + 50;
        /* trees removed */
        return g;
    }
    if (x < minX || z < 0.5f || x >= 143.5f || z >= 143.5f) return 99;
    if (x < 0) return 0;
    float r = roofH[(int)x][(int)z], h = height[(int)x][(int)z];
    return r > 0 && probe >= r - 1 ? fmaxf(h, r) : h;
}
static float under(float x, float z) {       /* highest floor under a body */
    const float r = 0.3f;
    return fmaxf(fmaxf(floorAt(x - r, z - r), floorAt(x + r, z - r)),
                 fmaxf(floorAt(x - r, z + r), floorAt(x + r, z + r)));
}
static void walk(float *x, float *z, float feet, float dx, float dz) {
    probe = feet;
    if (under(*x + dx, *z) <= feet + 0.55f) *x += dx;
    if (under(*x, *z + dz) <= feet + 0.55f) *z += dz;
}
static void pathfind(float px, float pz) {          /* flood that respects steps */
    static int q[G * G];
    int head = 0, tail = 0, sx = fminf(G - 1, fmaxf(0, px)), sz = fminf(G - 1, fmaxf(0, pz));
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
static int clearLine(float x, float z, float tx, float tz) {   /* can walk straight there? */
    float dx = tx - x, dz = tz - z, d = sqrtf(dx * dx + dz * dz);
    if (d > 45 || d < 0.01f) return d < 0.01f;
    float nx = -dz / d * 0.35f, nz = dx / d * 0.35f;
    for (int side = -1; side <= 1; side += 2) {
        float last = -99;
        for (float t = 0; t <= d; t += 0.5f) {
            float h = floorAt(x + dx * t / d + nx * side, z + dz * t / d + nz * side);
            if (last > -99 && h - last > 0.55f) return 0;
            if (last > -99 && last - h > 1.2f) return 0;
            last = h;
        }
    }
    return 1;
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
    static const char *keys = "0123456789ACDEGLMOPRSTVWFIQUN<>BHJKXYZ";
    static const int font[] = {075557,026227,071747,071717,055711,074717,074757,071111,075757,075717,
        025755,034443,065556,074747,034553,044447,057755,025552,065644,065655,034216,072222,055552,055775,074744,072227,025563,055557,065555,012421,042124,065656,055755,011152,055655,055255,055222,071247};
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

typedef struct { float x, z, yaw, t, hit, atk, die, y; int hp; float tx, tz; int kind, counted; /* kind: 0 walker 1 runner 2 brute */ } Zombie;
static Zombie zed[MAXZ];

static int mannequin;
static int bikini;                      /* club swimwear (adult dancers) */
static float dance;                     /* raises arms for clubbers */
static int sides = 20;                   /* fewer for distant zombies */
/* Smooth-lit tapered tube from a to b. depth squashes the cross-section. */
static void tube(float ax, float ay, float az, float ar, float bx, float by, float bz, float br,
                 float depth, unsigned c) {
    int along = fabsf(bz - az) > fabsf(by - ay);        /* arm (Z) or upright (Y) */
    float p[2][33][3]; unsigned col[33];
    for (int i = 0; i <= sides; i++) {
        float a = i * 2 * PI / sides, u = cosf(a), v = sinf(a);
        float nx = u, ny = along ? v : 0, nz = along ? 0 : v;
        float d = fmaxf(0, -(nx * oc + nz * os) * 0.75f + ny * 0.55f - (nz * oc - nx * os) * 0.35f);
        float r = (c & 255) * (0.72f + 0.42f * d), g = ((c >> 8) & 255) * (0.70f + 0.38f * d),
              b = ((c >> 16) & 255) * (0.72f + 0.30f * d);
        r += 28 * d * d * d * d; g += 26 * d * d * d * d; b += 22 * d * d * d * d;
        float rim = powf(fmaxf(0, nx * oc + nz * os), 2.6f); r += 90 * rim; g += 50 * rim; b += 25 * rim;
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
    int keep = sides; sides = 6;
    for (int s = -1; s <= 1; s += 2) {
        tube(x, y, z, r, x, y + s * r * 0.7f, z, r * 0.72f, 1, c);
        tube(x, y + s * r * 0.7f, z, r * 0.72f, x, y + s * r, z, r * 0.2f, 1, c);
    }
    sides = keep;
}
/* women's torso front: rounded shape, with skin showing above a scoop neckline */
static void chestFront(float cx, unsigned skin, unsigned wear, int glam) {
    int W = sides > 8 ? 8 : 4, H = W;
    float low = glam ? 1.385f : 1.41f;
    for (int i = 0; i < W; i++)
        for (int j = 0; j < H; j++) {
            float p[4][3]; unsigned c[4];
            for (int k = 0; k < 4; k++) {
                float u = -0.155f + 0.31f * (i + (k == 1 || k == 2)) / W;
                float y = 1.25f + 0.24f * (j + (k > 1)) / H;
                float t = (y - 1.28f) / 0.18f, R = 0.155f + 0.045f * t;
                float z = 0.09f + 0.02f * t + 0.68f * sqrtf(fmaxf(0, R*R - u*u)) + 0.003f;
                float a = (fabsf(u) - 0.064f) / 0.05f, v = (y - 1.365f) / (y < 1.365f ? 0.042f : 0.085f);
                float bump = expf(-(a*a*a*a * 0.6f + v*v));
                float boost = bikini ? 1.9f : 1.0f;          /* hot topless clubbers */
                z += (glam ? 0.062f : 0.05f) * bump * boost;
                float n = fminf(1, fabsf(u) / 0.125f), neck = low + (1.49f - low) * n * n;
                float cleft = expf(-u*u / 0.00018f) * (y > 1.33f && y < 1.43f ? 1 : 0);
                float light = 0.86f + 0.2f * bump - 0.22f * cleft - (y < 1.34f ? 0.12f * bump : 0);
                unsigned col = bikini ? skin : ((y > neck) ? skin : wear);   /* always skin when topless */
                float r = (col & 255) * light, g = ((col >> 8) & 255) * light, bl = ((col >> 16) & 255) * light;
                c[k] = RGB(fminf(r,255), fminf(g,255), fminf(bl,255));
                p[k][0] = cx + u; p[k][1] = y; p[k][2] = z;
            }
            static const int o[6] = {0,1,2,0,2,3};
            for (int k = 0; k < 6; k++) local(p[o[k]][0], p[o[k]][1], p[o[k]][2], c[o[k]]);
        }
}
static void catZombie(const Zombie *e) {        /* big enough that body and head shots line up */
    static const unsigned furs[3] = {RGB(225,130,45), RGB(70,70,80), RGB(230,220,200)};
    unsigned f = e->hit > 0 ? RGB(255,255,255) : furs[e->kind], d = shade(f, 0.7f);
    float w = sinf(e->t * 9);
    model(e->x, e->z, e->yaw); oy = e->y;
    tall = (e->kind == 2 ? 1.22f : 1) * (e->hp > 0 ? 1 : fmaxf(0.08f, e->die / 0.6f));
    tube(0, 0.95f, -0.55f, 0.28f, 0, 1.05f, 0.25f, 0.33f, 1, f);
    for (int s = -1; s <= 1; s += 2) {
        tube(s * 0.2f, 0.02f, 0.25f + w * s * 0.2f, 0.08f, s * 0.2f, 0.95f, 0.2f, 0.12f, 1, d);
        tube(s * 0.2f, 0.02f, -0.45f - w * s * 0.2f, 0.08f, s * 0.2f, 0.9f, -0.45f, 0.14f, 1, d);
        tube(s * 0.17f, 1.72f, 0.42f, 0.09f, s * 0.22f, 1.98f, 0.42f, 0.01f, 1, d);       /* ears */
        box(s * 0.11f, 1.59f, 0.73f, 0.055f, 0.045f, 0.02f, RGB(140,255,90));
        box(s * 0.11f, 1.59f, 0.755f, 0.012f, 0.045f, 0.005f, RGB(10,10,10));
    }
    ball(0, 1.52f, 0.45f, 0.3f, f);
    box(0, 1.45f, 0.75f, 0.05f, 0.03f, 0.02f, RGB(240,120,140));
    tube(0, 1.05f, -0.55f, 0.07f, w * 0.2f, 1.75f, -0.9f, 0.04f, 1, f);                  /* tail */
    tall = 1;
}
static void zombie(const Zombie *e, int i) {
    if (map == 3) { catZombie(e); return; }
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
    if (bikini) { wear = outfits[k % 4]; legs = skin; }
    if (mannequin) skin = wear = legs = shoes = hair = RGB(228,205,175);
    if (map == 2) { wear = legs = RGB(235,238,245); shoes = RGB(150,155,170); hair = wear; }
    if (e->hit > 0) skin = wear = legs = RGB(255,255,255);
    float w = sinf(e->t * 7), x = sinf(e->t * 3.5f) * 0.05f, b = man ? 1.2f : 1;  /* build */
    model(e->x, e->z, e->yaw); oy = e->y + (map == 2 && e->hp > 0 ? fabsf(sinf(e->t * 2)) * 0.45f : 0);
    tall = (e->kind == 2 ? 1.22f : 1) * (e->hp > 0 ? 1 : fmaxf(0.08f, e->die / 0.6f));
    if (map == 2) {                                   /* helmet rim, visor, air pack */
        box(0, 1.99f, 0.1f, 0.22f, 0.05f, 0.22f, RGB(235,238,245));
        box(0, 1.56f, 0.1f, 0.2f, 0.04f, 0.2f, RGB(255,150,40));
        box(0, 1.82f, -0.12f, 0.2f, 0.2f, 0.05f, RGB(235,238,245));
        for (int s = -1; s <= 1; s += 2) box(s * 0.21f, 1.8f, 0.12f, 0.03f, 0.18f, 0.2f, RGB(235,238,245));
        box(0, 1.91f, 0.32f, 0.19f, 0.035f, 0.02f, RGB(255,200,60));
        box(0, 1.3f, -0.22f, 0.22f, 0.3f, 0.13f, RGB(170,175,190));
    }
    if (e->kind == 2) { b *= 1.45f; wear = shade(wear, 0.55f); }
    for (int s = -1; s <= 1; s += 2) {
        float step = w * s * 0.18f, arm = w * s * 0.07f - (dance == 0 && i % 3 == s + 1 ? 0.22f : 0), l = s * 0.11f, a = s * 0.25f * b + x;
        tube(l, 0.50f, step * 0.7f, 0.065f * b, l, 0.93f, 0, 0.095f * b, 1, legs);
        tube(l, 0.07f, step, 0.045f * b, l, 0.52f, step * 0.7f, 0.07f * b, 1, legs);
        tube(l, 0.05f, step - 0.05f, 0.06f, l, 0.04f, step + 0.19f, 0.04f, 0.7f, shoes);
        tube(a, 1.50f, 0.11f, 0.055f * b, a + s * 0.04f, 1.36f + dance * 0.1f, 0.30f, 0.042f * b, 1, man ? wear : skin);
        tube(a + s * 0.04f, 1.36f + dance * 0.1f, 0.30f, 0.042f * b, a, 1.34f + arm + dance * 0.5f, 0.66f - dance * 0.3f, 0.028f, 1, man ? wear : skin);
        tube(a, 1.34f + arm + dance * 0.5f, 0.65f - dance * 0.3f, 0.032f, a, 1.33f + arm + dance * 0.62f, 0.77f - dance * 0.32f, 0.02f, 0.6f, skin);
        if (!man) {            /* fitted top has a bust shape; face-framing hair */
            tube(s * 0.14f + x, 1.55f, 0.20f, 0.03f, s * 0.13f + x, 1.93f, 0.22f, 0.05f, 1, hair);
        }
        box(s * 0.05f + x, 1.815f, 0.308f, 0.016f, 0.015f, 0.006f, RGB(8,8,10));   /* black eyes */
    }
    tube(0, 0.86f, 0.02f, man ? 0.19f : 0.205f, 0, 1.04f, 0.04f, man ? 0.18f : 0.135f, 0.68f, man ? legs : (bikini ? skin : wear));
    if (bikini) tube(0, 0.86f, 0.02f, 0.21f, 0, 0.98f, 0.035f, 0.166f, 0.7f, wear);   /* bottoms */
    if (!man && !bikini && !(k & 1)) tube(0, 0.70f, 0.02f, 0.21f, 0, 0.95f, 0.02f, 0.19f, 0.7f, wear);
    tube(0, 1.03f, 0.04f, man ? 0.18f : 0.13f, x, 1.29f, 0.09f, man ? 0.2f : 0.14f, 0.65f, man ? wear : skin);
    tube(x, 1.28f, 0.09f, man ? 0.2f : 0.155f, x, 1.46f, 0.11f, 0.2f * b, 0.68f, wear);
    if (!man) chestFront(x, skin, wear, glam);

    tube(x, 1.46f, 0.11f, 0.2f * b, x, 1.57f, 0.12f, 0.085f, 0.6f, man ? wear : skin);
    tube(x, 1.55f, 0.13f, 0.048f * b, x, 1.69f, 0.17f, 0.046f * b, 1, skin);
    {   /* rounded skull, jaw and chin */
        static const float Y[6] = {1.66f, 1.71f, 1.77f, 1.85f, 1.91f, 1.945f}, Rm[6] = {0.085f, 0.12f, 0.135f, 0.138f, 0.112f, 0.05f};
        for (int k2 = 0; k2 < 5; k2++)
            tube(x, Y[k2], 0.17f, k2 == 0 && !man ? 0.055f : Rm[k2], x, Y[k2+1], 0.17f, Rm[k2+1], 1, skin);
    }
    if (sides > 8)
        for (int s = -1; s <= 1; s += 2) {
            ball(x + s * 0.136f, 1.795f, 0.17f, 0.026f, skin);                                  /* ears */
            ball(x + s * 0.25f * b, 1.49f, 0.11f, 0.068f * b, bikini ? skin : wear);         /* shoulders */
            ball(x + s * 0.11f, 0.52f, w * s * 0.126f, 0.066f * b, legs);                       /* knees */
            box(x + s * 0.052f, 1.846f, 0.306f, 0.03f, 0.006f, 0.006f, shade(hair, 0.7f));      /* brows */
            box(x + s * (0.25f * b - 0.03f), 1.34f + w * s * 0.07f + dance * 0.55f, 0.73f - dance * 0.3f, 0.012f, 0.012f, 0.035f, skin);
            if (!man) ball(x + s * 0.145f, 1.755f, 0.18f, 0.014f, RGB(255,205,70));             /* earrings */
        }
    if (sides > 5 && !bikini) {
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
    if (!man && sides > 5)
        for (int s = -1; s <= 1; s += 2) {
            ball(x + s * 0.15f, 1.83f, 0.14f, 0.065f, hair);
            tube(x + s * 0.15f, 1.60f, 0.12f, 0.055f, x + s * 0.14f, 1.83f, 0.14f, 0.06f, 1, hair);
            tube(x + s * 0.19f, 1.42f, 0.08f, 0.03f, x + s * 0.15f, 1.60f, 0.12f, 0.055f, 1, hair);
        }
    box(x, 1.775f, 0.312f, 0.016f, 0.028f, 0.012f, shade(skin, 0.92f));         /* nose */
    if (sides > 4)
        box(x, 1.722f, 0.29f, 0.04f, 0.011f, 0.008f, man ? RGB(150,85,75) : RGB(205,70,90));
    if (sides > 8 && !mannequin) {                      /* close-up detail */
        unsigned blood = RGB(150,15,25), ink = RGB(30,24,30);
        if (dance == 0) {
            box(x, 1.722f, 0.3f, 0.036f, 0.02f, 0.006f, ink);                                  /* open, hungry mouth */
            for (int k = -2; k <= 2; k++) box(x + k * 0.013f, 1.736f, 0.307f, 0.005f, 0.007f, 0.002f, RGB(245,240,220));
            box(x + (i & 2 ? 0.03f : -0.03f), 1.70f, 0.302f, 0.008f, 0.022f, 0.004f, blood);
            for (int k = 0; k < 5; k++)                                                        /* stains on the clothes */
                box(x + ((i * 7 + k * 5) % 9 - 4) * 0.028f, 1.08f + ((i + k * 3) % 7) * 0.052f, man ? 0.245f : 0.205f,
                    0.012f + k % 3 * 0.007f, 0.01f + k % 2 * 0.014f, 0.004f, blood);
        }
        for (int s = -1; s <= 1; s += 2) {
            box(s * 0.11f, 0.008f, w * s * 0.18f + 0.07f, 0.065f, 0.012f, 0.13f, ink);          /* soles */
            box(s * 0.11f, 0.13f, w * s * 0.18f, 0.058f, 0.012f, 0.058f, shade(legs, 0.7f));    /* cuffs */
            for (int k = -1; k <= 1; k++)                                                      /* fingers */
                box(s * 0.25f * b + x + k * 0.016f, 1.33f + w * s * 0.07f + dance * 0.6f - (dance == 0 && i % 3 == s + 1 ? 0.22f : 0),
                    0.80f - dance * 0.32f, 0.006f, 0.007f, 0.03f, skin);
        }
        if (man && i % 5 == 1) { tube(x, 1.93f, 0.17f, 0.152f, x, 2.04f, 0.17f, 0.09f, 1, RGB(200,45,50));   /* cap */
                                 box(x, 1.945f, 0.33f, 0.09f, 0.008f, 0.07f, RGB(200,45,50)); }
        else if (man && i % 5 == 3) for (int k = -3; k <= 3; k++) box(x + k * 0.03f, 2.0f - abs(k) * 0.012f, 0.16f, 0.012f, 0.05f, 0.07f, hair);
        if (man && i % 4 == 3) { box(x, 1.3f, -0.09f, 0.16f, 0.2f, 0.08f, RGB(70,85,55)); box(x, 1.2f, -0.18f, 0.11f, 0.08f, 0.02f, RGB(95,110,70)); }  /* backpack */
        if (!man && i % 4 == 2) ball(x, 1.78f, -0.03f, 0.09f, hair);                            /* ponytail bun */
    }
    tall = 1;
}

static void clubbers(float t, float d2) {
    static const struct { float x, z, yaw; int who; } c[7] = {{12.5f,7,-PI/2,3}, {4,11.5f,PI,4},
        {8,11.5f,PI,8}, {9,10.5f,-2.4f,7}, {5,4,-1.2f,0}, {7,7,-2,2}, {5,7,1,6}};
    model(0, 0, 0);
    for (int i = 0; i < 48; i++) {                                /* light-up dance floor */
        int k = (i + i / 6 + (int)(t * 2.217f)) % 3;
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
        dance = 0.5f + 0.5f * sinf(t * 2 * PI * 2.217f + i);
        e.y = dance * 0.06f;
        sides = d2 < 100 ? 10 : 6;
        bikini = !(c[i].who & 1);
        zombie(&e, c[i].who);
        bikini = 0;
    }
    dance = 0;
}
static struct { float x, y, z, vx, vy, vz, life, size, grav; unsigned c; } part[700];
static int partNext;
static float frand(float a) { return (rand() % 2001 - 1000) * 0.001f * a; }
static void emit(float x, float y, float z, int n, float spd, unsigned c, float grav, float life, float size) {
    while (n--) {
        int i = partNext = (partNext + 1) % 700;
        part[i].x = x; part[i].y = y; part[i].z = z;
        part[i].vx = frand(spd); part[i].vy = frand(spd); part[i].vz = frand(spd);
        part[i].life = life * (0.7f + frand(0.3f)); part[i].size = size; part[i].grav = grav; part[i].c = c;
    }
}
static void particles(float dt, float camYaw) {          /* update and draw as glowing quads */
    float rx = -cosf(camYaw), rz = sinf(camYaw);
    model(0, 0, 0);
    for (int i = 0; i < 700; i++) {
        if (part[i].life <= 0) continue;
        part[i].life -= dt; part[i].vy -= part[i].grav * dt;
        part[i].x += part[i].vx * dt; part[i].y += part[i].vy * dt; part[i].z += part[i].vz * dt;
        float k = part[i].size, x = part[i].x, y = part[i].y, z = part[i].z;
        unsigned c = (part[i].c & 0xFFFFFF) | (unsigned)(255 * fminf(1, fmaxf(0, part[i].life * 2))) << 24;
        float a[3] = {x - rx * k, y, z - rz * k}, b[3] = {x, y - k, z}, d[3] = {x + rx * k, y, z + rz * k}, e[3] = {x, y + k, z};
        quad(a, b, d, e, c);
    }
}
static float boom, boomX, boomY, boomZ, boomR;
static int explode(float x, float y, float z, float r, int power) {   /* returns points */
    int points = 0;
    emit(x, y + 0.5f, z, 60, 11, RGB(255,170,50), 9, 0.9f, 0.14f);
    boom = 0.45f; boomX = x; boomY = y; boomZ = z; boomR = r / 5;
    for (int i = 0; i < MAXZ; i++) {
        Zombie *e = &zed[i];
        float dx = e->x - x, dz = e->z - z;
        if (e->hp > 0 && dx * dx + dz * dz < r * r && fabsf(e->y + 1 - y) < 3) {
            e->hp -= power; e->hit = 0.15f;
            if (e->hp <= 0) { e->die = 0.6f; points += 60; }
        }
    }
    return points;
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

    makeSounds(); makeMusic(); makeAlt();
    SceUID th = sceKernelCreateThread("audio", audioThread, 0x10000100, 0x10000, 0, 0, NULL);
    sceKernelStartThread(th, 0, NULL);
    int gun = 0, paused = 0, choice = 0, mags[5], res[5];
    float hitX = 0, hitZ = 0, hitT = 0;     /* where the last damage came from */
    float shield = 0, gx3 = 0, gy3 = 0, gz3 = 0, vx3 = 0, vy3 = 0, vz3 = 0, fuse = 0;
    float ride = 0; int up = 0, at = -1;
    int fly = 0; float hx = -7, hy = 0, hz = 60, hyaw = 0, rotor = 0, bombT = 0;
    int carFP = 0, fov = 68; float lookA = 0, lookP = 0, moveA = 0;
    int pn = 0, gear = 1, riding = 0, chair = 0; int streak = 0, strikes = 0; float strikeT = 0, banner = 0, showT = 0; float svx = 0, svz = 0, svy = 0, spin = 0;
    int meds = 1, nades = 2, near = -1, lastWave = 1;
    GLuint vbo;
    glGenBuffers(1, &vbo);
    load(0, vbo);
    int menu = 1, pick = 0, drive = -1;
    const GLfloat fog[4] = {0.75f, 0.32f, 0.55f, 1};
    glFogi(GL_FOG_MODE, GL_EXP2);
    glFogf(GL_FOG_DENSITY, 0.011f);
    glFogfv(GL_FOG_COLOR, fog);
    static const GLfloat fogs[19][4] = {{1.00f,0.59f,0.43f,1},
        {0.18f,0.16f,0.27f,1},
        {0.05f,0.05f,0.10f,1},
        {1.00f,0.78f,0.59f,1},
        {0.05f,0.05f,0.16f,1},
        {0.12f,0.39f,0.55f,1},
        {0.31f,0.12f,0.43f,1},
        {0.43f,0.16f,0.43f,1},
        {1.00f,0.88f,0.75f,1},
        {0.98f,0.51f,0.43f,1},
        {1.00f,0.78f,0.88f,1},
        {0.75f,0.78f,0.84f,1},
        {0.78f,0.88f,0.92f,1},
        {0.90f,0.67f,0.43f,1},
        {0.78f,0.80f,0.84f,1},
        {0.75f,0.90f,1.00f,1},
        {0.43f,0.59f,0.35f,1},
        {0.78f,0.24f,0.08f,1},
        {0.27f,0.12f,0.35f,1}};

    float px = 52, pz = 52, py = 0, vy = 0, yaw = 0, pitch = 0, health, hurt, cool, reload;
    float spawnT, recoil = 0, marker = 0, bob = 0;
    int wave, left, score, frame = 0, dead = 0, restart = 1;
    unsigned prev = 0;
    float fps = 60;
    SceUInt64 last = sceKernelGetProcessTimeWide();

    for (;;) {
        if (restart) {
            memset(zed, 0, sizeof(zed));
            px = startX; pz = startZ; drive = -1; health = 100; hurt = cool = reload = 0; spawnT = 3;
            for (int i = 0; i < chestN; i++) chest[i].open = chest[i].pot = 0;
            for (int i = 0; i < planeN; i++) {
                /* stampPlane removed */
                plane[i].x = plane[i].hx; plane[i].z = plane[i].hz; plane[i].h = PI / 2; plane[i].y = plane[i].v = 0;
                /* stampPlane removed */
            }
            streak = strikes = blood = 0; banner = 0; memset(part, 0, sizeof(part));
            riding = chair = 0; svx = svz = svy = 0;
            if (map == 99) { yaw = PI; pitch = 0; }
            fly = 0; hy = 0; hyaw = 0; ride = 0; shield = 0;
            hx = map == 0 ? -7 : -999; hz = map == 0 ? 60 : (map == 1 ? 94 : 103); meds = 1; nades = 2; fuse = boom = 0; py = 0; lastWave = 1;
            mags[0] = 30; res[0] = 180; mags[1] = 40; res[1] = 240; mags[2] = 100; res[2] = 300; mags[3] = 20; res[3] = 80; mags[4] = 1; res[4] = 6;
            gun = paused = 0; hitT = 0; wave = 1; left = map == 99 ? 0 : 8; score = dead = restart = 0;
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
        int aim = drive < 0 && !fly && (pad.buttons & SCE_CTRL_LTRIGGER) != 0;
        int alive = 0;

        if (menu) {
            /* maps trimmed — Miami only */
            int step = (hit & (SCE_CTRL_RIGHT | SCE_CTRL_DOWN)) ? 1 : (hit & (SCE_CTRL_LEFT | SCE_CTRL_UP)) ? 18 : 0;
            if (step) { pick = (pick + step) % 19; load(pick, vbo); restart = 1; play(S_CLICK); }
            if (hit & (SCE_CTRL_CROSS | SCE_CTRL_START)) { menu = 0; restart = 1; }
            music = engVol = 0;
        } else if (dead) {
            engVol = 0;
            if (hit & SCE_CTRL_START) restart = 1;
        } else if (paused) {
            engVol = 0;
            if (hit & SCE_CTRL_UP) choice = (choice + 5) % 6;
            if (hit & SCE_CTRL_DOWN) choice = (choice + 1) % 6;
            if (choice == 1 && (hit & (SCE_CTRL_LEFT | SCE_CTRL_RIGHT | SCE_CTRL_CROSS)))
                skin = (skin + (hit & SCE_CTRL_LEFT ? 2 : 1)) % 3;
            if (choice == 2 && (hit & SCE_CTRL_LEFT) && fov > 56) fov -= 4;
            if (choice == 2 && (hit & SCE_CTRL_RIGHT) && fov < 96) fov += 4;
            if (hit & SCE_CTRL_START) paused = 0;
            if (hit & SCE_CTRL_CROSS) {
                if (choice == 0) paused = 0;
                else if (choice == 3) restart = 1;
                else if (choice == 4) { menu = 1; paused = 0; restart = 1; }
                else if (choice == 5) break;
            }
        } else if (hit & SCE_CTRL_START) { paused = 1; choice = 0; }
        else {
            /* look: squared response for fine aiming */
            if (drive >= 0 || (riding && gear == 3)) {        /* right stick looks around the cockpit */
                lookA += (-rx * 2.2f - lookA) * fminf(1, dt * 9); lookP += (-ry * 0.8f - lookP) * fminf(1, dt * 9);
                rx = ry = 0;
            } else lookA = lookP = 0;
            yaw -= rx * fabsf(rx) * (aim ? 1.4f : 3.2f) * dt;
            pitch = fminf(1.2f, fmaxf(-1.2f, pitch - ry * fabsf(ry) * (aim ? 1.0f : 2.2f) * dt));
            float sp = (pad.buttons & SCE_CTRL_CIRCLE) && !aim ? 11 : (aim ? 2.5f : 5);
            float fx = sinf(yaw), fz = cosf(yaw);
            if (ride <= 0 && drive < 0 && !fly && !riding && !chair) {
                float mx = (-fx * ly - fz * lx) * sp, mz = (-fz * ly + fx * lx) * sp;
                static float gvx, gvz;
                if (map == 7) {                                  /* roller skates: build speed, then glide */
                    float k = fminf(1, (fabsf(lx) + fabsf(ly) > 0 ? 1.8f : 0.5f) * dt), ox0 = px, oz0 = pz;
                    gvx += (mx * 1.35f - gvx) * k; gvz += (mz * 1.35f - gvz) * k;
                    walk(&px, &pz, py, gvx * dt, gvz * dt);
                    if (px == ox0) gvx *= -0.3f;                 /* bump off walls */
                    if (pz == oz0) gvz *= -0.3f;
                } else { gvx = gvz = 0; walk(&px, &pz, py, mx * dt, mz * dt); }
                if (map == 14 && pz >= 40 && pz < 62 && py <= under(px, pz) + 0.05f) {
                    if (px > 60 && px < 68) walk(&px, &pz, py, 0, 1.8f * dt);
                    if (px > 76 && px < 84) walk(&px, &pz, py, 0, -1.8f * dt);
                }
            }
            bob += (fabsf(lx) + fabsf(ly)) * sp * dt * 1.6f;
            probe = py;
            if (ride <= 0 && !fly && !riding && !chair && (hit & SCE_CTRL_CROSS) && py <= under(px, pz) + 0.01f) vy = map == 2 ? 5.0f : 4.5f;
            vy -= (map == 2 ? 3.2f : 13) * dt; py += vy * dt;
            if (py <= under(px, pz)) {
                py = under(px, pz); vy = 0;
                if (map == 1 && fabsf(py - 0.35f) < 0.01f)          /* blue mats bounce, orange mats launch */
                    vy = (((int)(px - 52) / 8 + (int)(pz - 58) / 8) & 1 ? 7.5f : 5) + ((pad.buttons & SCE_CTRL_CROSS) ? 4 : 0);
            }
            banner -= dt;
            if (strikes > 0 && (strikeT -= dt) <= 0) {          /* airstrike walks forward */
                float d = 8 + (7 - strikes) * 3.5f, x = px + fx * d + frand(3), z = pz + fz * d + frand(3);
                score += explode(x, floorAt(x, z) < 50 ? floorAt(x, z) + 0.3f : 0.3f, z, 6, 40);
                play(S_BOOM); strikes--; strikeT = 0.2f;
            }

            /* weather, snow spray and fireworks */
            if (map == 99) {
                for (int i = 0; i < 3; i++) emit(px + frand(18), py + 5 + frand(3), pz + frand(18), 1, 0.6f, RGB(230,240,255), 0.5f, 3, 0.025f);
                if (riding && fabsf(svx) + fabsf(svz) > 5 && py < 0 /*snow*/ + 0.2f)
                    emit(px - sinf(yaw) * 1.2f, py + 0.2f, pz - cosf(yaw) * 1.2f, 4, 2.5f, RGB(210,230,255), 6, 0.5f, 0.07f);
            }
            if (map == 0 && (showT -= dt) <= 0) {
                static const unsigned fw[4] = {RGB(255,60,170), RGB(60,230,255), RGB(255,210,70), RGB(150,255,120)};
                emit(px + frand(55), 32 + frand(8), pz + frand(55), 70, 9, fw[rand() % 4], 3, 1.6f, 0.3f);
                showT = 1.6f + frand(0.8f);
            }
            blood = map != 99 && wave % 5 == 0;           /* every 5th round */

            /* snow gear and chairlift */
            if (map == 99) {
                if (hit & SCE_CTRL_TRIANGLE) { gear = gear % 3 + 1; hit &= ~SCE_CTRL_TRIANGLE; play(S_CLICK); }
                if (chair) {
                    pz += 24 * dt; px = 151.2f; py = 0 /*snow*/ + 2.6f; vy = 0;
                    if (pz > 590) { chair = 0; px = 135; py = 0 /*snow*/; }
                    hit &= ~SCE_CTRL_SQUARE;
                } else if ((hit & SCE_CTRL_SQUARE) && fabsf(px - 150) < 6 && pz < 26) { chair = 1; riding = 0; pz = 16; hit &= ~SCE_CTRL_SQUARE; play(S_DING); }
                else if (hit & SCE_CTRL_SQUARE) { riding = !riding; svx = svz = svy = 0; hit &= ~SCE_CTRL_SQUARE; }
                if (riding) {
                    float gas = (pad.buttons & SCE_CTRL_RTRIGGER) ? 1 : 0, brake = (pad.buttons & SCE_CTRL_LTRIGGER) ? 1 : 0;
                    int air = py > 0 /*snow*/ + 0.25f;
                    if (air) { spin += lx * 6 * dt; }
                    else {
                        yaw -= lx * (gear == 2 ? 2.5f : 2) * dt;
                        float sx = sinf(yaw), sz = cosf(yaw), v = svx * sx + svz * sz;
                        float slope = 0; /* snow removed */
                        if (slope > 1) slope = 0;
                        v += (-(gear == 3 ? 4 : 15) * slope + gas * (gear == 3 ? 16 : 4) - brake * 14 * (v > 0)) * dt;
                        float side = -svx * cosf(yaw) + svz * sinf(yaw);
                        int drift = gear == 3 && (pad.buttons & SCE_CTRL_CIRCLE);
                        side *= 1 - fminf(1, dt * (drift ? 0.8f : 9));
                        if (drift) { yaw -= lx * 1.4f * dt; side += lx * v * 1.1f * dt; }
                        v = fminf(gear == 3 ? 24 : 28, fmaxf(-6, v * (1 - (gear == 3 ? 0.5f : 0.12f) * dt)));
                        svx = sinf(yaw) * v - cosf(yaw) * side; svz = cosf(yaw) * v + sinf(yaw) * side;
                        if (hit & SCE_CTRL_CROSS) { svy += 5; py += 0.3f; }
                    }
                    float nx = px + svx * dt, nz = pz + svz * dt;
                    probe = py;
                    if (floorAt(nx, nz) < py + 1.2f) { px = nx; pz = nz; }
                    else { svx *= -0.2f; svz *= -0.2f; }
                    float g = 0 /*snow*/, ny = py + svy * dt - 13 * dt * dt;
                    if (ny <= g) {
                        if (air && fabsf(spin) > 2.5f) { score += (int)(fabsf(spin) / PI + 0.5f) * 180; play(S_DING); }
                        spin = 0; svy = fminf(12, fmaxf(-30, (g - py) / fmaxf(dt, 0.001f))); py = g;
                    } else { py = ny; svy -= 13 * dt; }
                    vy = 0; pitch = 0;
                }
                if (riding || chair) hit &= ~(SCE_CTRL_CROSS | SCE_CTRL_SQUARE);
            }

            /* airliner: square at the cockpit to fly, square again once stopped */
            if (!fly && drive < 0 && (hit & SCE_CTRL_SQUARE))
                for (int i = 0; i < planeN; i++) {
                    float dx = px - plane[i].x, dz = pz - plane[i].z;
                    float u = dx * sinf(plane[i].h) + dz * cosf(plane[i].h);
                    if (py > 1.5f && py < 3 && u > 5.5f && dx * dx + dz * dz < 100) {
                        fly = 2; pn = i; /* stampPlane removed */ hit = 0; yaw = plane[i].h; break;
                    }
                }
            if (fly == 2) {
                float thr = (pad.buttons & SCE_CTRL_RTRIGGER ? 1 : 0) - (pad.buttons & SCE_CTRL_LTRIGGER ? 1 : 0);
                float *v = &plane[pn].v, *h = &plane[pn].h, *y = &plane[pn].y;
                *v = fminf(34, fmaxf(0, *v + (thr * 9 - (*y < 0.1f && thr <= 0 ? 3 : 0)) * dt));
                *h -= lx * fminf(1, *v / 10) * 0.9f * dt;
                float climb = *v > 16 ? ly * 11 : -6;
                *y = fminf(70, fmaxf(0, *y + climb * dt));
                float nx = plane[pn].x + sinf(*h) * *v * dt, nz = plane[pn].z + cosf(*h) * *v * dt;
                float tx = nx + sinf(*h) * 13, tz = nz + cosf(*h) * 13;
                int inMap = tx > 1 && tz > 1 && tx < 143 && tz < 143;
                probe = 0;
                if (nx > -150 && nz > -150 && nx < 290 && nz < 290 && !(inMap && height[(int)tx][(int)tz] > *y + 1)) { plane[pn].x = nx; plane[pn].z = nz; }
                else if (*y < 12) *v = 0;
                else *h += PI;
                px = plane[pn].x; pz = plane[pn].z; py = *y + 2; vy = 0; yaw = *h; pitch = 0;
                engHz = 30 + *v * 2.5f; engVol = 0.4f + *v * 0.012f;
                if ((hit & SCE_CTRL_SQUARE) && *y < 0.3f && *v < 3 && px > 14 && pz > 14 && px < 130 && pz < 130) {
                    fly = 0; *v = *y = 0; /* stampPlane removed */ engVol = 0; py = 2;
                    px += sinf(*h) * 3; pz += cosf(*h) * 3;
                }
                hit = 0;
            }

            /* helicopter, then cars: square gets in and out */
            bombT -= dt;
            if (!fly && drive < 0 && (hit & SCE_CTRL_SQUARE) && (px-hx)*(px-hx) + (pz-hz)*(pz-hz) < 12 && fabsf(py - hy) < 1) {
                fly = 1; hit = 0; yaw = hyaw;
            }
            if (fly == 1) {
                float nx = hx + (-fx * ly - fz * lx) * 14 * dt, nz = hz + (-fz * ly + fx * lx) * 14 * dt;
                float lift_ = (pad.buttons & SCE_CTRL_RTRIGGER ? 8 : 0) - (pad.buttons & SCE_CTRL_LTRIGGER ? 8 : 0);
                probe = hy;
                if (floorAt(nx, nz) <= hy + 0.3f) { hx = nx; hz = nz; }
                float ground_ = floorAt(hx, hz);
                hy = fminf(40, fmaxf(ground_, hy + lift_ * dt));
                hyaw = yaw; pitch = 0; px = hx; pz = hz; py = hy; vy = 0;
                engHz = 17 + lift_ * 0.3f; engVol = 0.9f;
                if ((hit & SCE_CTRL_CROSS) && bombT <= 0 && hy > ground_ + 3) {
                    bombT = 1; play(S_BOOM); score += explode(hx + fx * 4, ground_ + 0.3f, hz + fz * 4, 7, 40);
                }
                if ((hit & SCE_CTRL_SQUARE) && hy < ground_ + 0.6f) {
                    float x = hx - fz * 2.5f, z = hz + fx * 2.5f;
                    if (floorAt(x, z) <= hy + 0.55f) { fly = 0; px = x; pz = z; engVol = 0; }
                }
                hit = 0;
            } else if (fly == 2) {
            } else if (drive >= 0) {
                probe = 0;
                float *v = &cars[drive].v, *a = &cars[drive].yaw;
                float gas = (pad.buttons & SCE_CTRL_RTRIGGER ? 1 : 0) - (pad.buttons & SCE_CTRL_LTRIGGER ? 1 : 0);
                int bike = isBike[drive], drift = (pad.buttons & SCE_CTRL_CIRCLE) && fabsf(*v) > 7;
                if (hit & SCE_CTRL_TRIANGLE) carFP = !carFP;
                *v += gas * (gas * *v < 0 ? 28 : (bike ? 15 : 11)) * dt; *v *= 1 - (gas ? 0.25f : 1.2f) * dt - (drift ? 0.2f * dt : 0);
                *v = fminf(bike ? 27 : 22, fmaxf(-7, *v));
                *a -= lx * fminf(1, fabsf(*v) / 6) * (*v < 0 ? -1.8f : 1.8f) * (drift ? 1.6f : (bike ? 1.25f : 1)) * dt;
                moveA += remainderf(*a - moveA, 2 * PI) * fminf(1, dt * (drift ? 1.6f : 9));     /* grip */
                float nx = cars[drive].x + sinf(moveA) * *v * dt, nz = cars[drive].z + cosf(moveA) * *v * dt;
                if (carFree(nx, nz, *a)) { cars[drive].x = nx; cars[drive].z = nz; } else { *v *= -0.25f; moveA = *a; }
                if (drift) emit(cars[drive].x - sinf(*a) * 1.6f, 0.2f, cars[drive].z - cosf(*a) * 1.6f, 3, 1.5f, RGB(200,190,220), -1, 0.6f, 0.14f);
                px = cars[drive].x; pz = cars[drive].z; py = 0; vy = 0; yaw = *a; pitch = 0;
                engHz = 42 + fabsf(*v) * 2.4f + fmodf(fabsf(*v), 7.5f) * 8 + fabsf(gas) * 10; engVol = 0.55f + 0.3f * fabsf(gas);
                for (int i = 0; i < MAXZ && fabsf(*v) > 4; i++) {
                    float dx = zed[i].x - px, dz = zed[i].z - pz;
                    if (zed[i].hp > 0 && dx * dx + dz * dz < 4) { zed[i].hp = 0; zed[i].die = 0.6f; score += 60; }
                }
                if (hit & SCE_CTRL_SQUARE) {
                    for (int s = -1; s <= 1; s += 2) {
                        float x = px + s * cosf(yaw) * 1.8f, z = pz - s * sinf(yaw) * 1.8f;
                        if (under(x, z) < 0.55f) { px = x; pz = z; drive = -1; *v = 0; engVol = 0; break; }
                    }
                }
                hit = 0;
            } else {
                engVol = 0;
                int chestHere = 0;
                for (int i = 0; i < chestN; i++)
                    if (!chest[i].open && (chest[i].x-px)*(chest[i].x-px) + (chest[i].z-pz)*(chest[i].z-pz) < 4) chestHere = 1;
                for (int i = 0; i < carN; i++) {
                    float dx = px - cars[i].x, dz = pz - cars[i].z, d = sqrtf(dx * dx + dz * dz);
                    if (py < 1 && !chestHere && d < 2.8f && (hit & SCE_CTRL_SQUARE)) { drive = i; moveA = cars[i].yaw; hit = 0; break; }
                    if (py < 1 && d < 1.5f && d > 0.01f) walk(&px, &pz, py, dx / d * (1.5f - d), dz / d * (1.5f - d));
                }
            }

            /* DJ booth: change the music */
            if (map == 0 && px > clubX + 8.5f && px < clubX + 11 && pz > clubZ + 3 && pz < clubZ + 11 && (hit & SCE_CTRL_SQUARE)) {
                track = (track + 1) % 3; hit &= ~SCE_CTRL_SQUARE; play(S_CLICK);
            }

            /* lift */
            if (ride <= 0) {
                at = -1;
                for (int i = 0; i < liftN; i++) {
                    int top = py > 3;
                    if (fabsf(px - lift[i].x) < 0.9f && fabsf(pz - (top ? lift[i].tz : lift[i].bz)) < 0.6f &&
                        fabsf(py - (top ? lift[i].h : 0)) < 0.3f) { at = i; up = !top; }
                }
                if (at >= 0 && (hit & SCE_CTRL_TRIANGLE)) {
                    ride = 2.4f; hit &= ~SCE_CTRL_TRIANGLE; play(S_CLICK);
                    px = lift[at].x; pz = up ? lift[at].bz : lift[at].tz; yaw = up ? lift[at].fb : lift[at].ft; pitch = 0;
                }
            } else {
                float old = ride; ride -= dt; hit &= ~SCE_CTRL_TRIANGLE;
                if (old > 1.2f && ride <= 1.2f) {
                    py = up ? lift[at].h : 0; vy = 0; yaw = (up ? lift[at].fb : lift[at].ft) + PI;
                    pz = up ? lift[at].tz : lift[at].bz; play(S_DING);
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
                chest[near].open = 1; hit &= ~SCE_CTRL_SQUARE; 
                res[0] += 60; res[1] += 80; chest[near].pot = 1;
                if (rand() & 1) meds++; else nades++;
                res[2] += 50; res[3] += 10; res[4] += 1; play(S_DING);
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
                probe = gy3;
                float nx = gx3 + vx3 * dt, nz = gz3 + vz3 * dt;
                if (floorAt(nx, gz3) > gy3) vx3 *= -0.5f; else gx3 = nx;
                if (floorAt(gx3, nz) > gy3) vz3 *= -0.5f; else gz3 = nz;
                gy3 += vy3 * dt;
                float f = floorAt(gx3, gz3) + 0.08f;
                if (gy3 < f) { gy3 = f; vy3 *= -0.4f; vx3 *= 0.7f; vz3 *= 0.7f; }
                if (fuse <= 0) {
                    play(S_BOOM); score += explode(gx3, gy3, gz3, 5, 30);
                }
            }

            /* weapon */
            cool -= dt; hitT -= dt;
            if (hit & SCE_CTRL_RIGHT) skin = (skin + 1) % 3;
            static const int magSize[5] = {30, 40, 100, 20, 1};
            static const float reloadTime[5] = {1.5f, 1.2f, 2.8f, 1.4f, 2.5f};
            static const float fireRate[5] = {0.11f, 0.065f, 0.08f, 0.35f, 1.2f};
            static const int dmg[5] = {2, 1, 2, 4, 12};
            static const int shot[5] = {S_RIFLE, S_MP7, S_RIFLE, S_MP7, S_RIFLE};
            int size = magSize[gun];
            if (hit & SCE_CTRL_TRIANGLE) { gun = (gun + 1) % 5; reload = 0; cool = 0.25f; play(S_CLICK); }
            else if (reload > 0) {
                reload -= dt;
                if (reload <= 0) {
                    int take = size - mags[gun] < res[gun] ? size - mags[gun] : res[gun];
                    mags[gun] += take; res[gun] -= take;
                }
            } else if (((hit & SCE_CTRL_SQUARE) || mags[gun] == 0) && mags[gun] < size && res[gun] > 0) {
                reload = reloadTime[gun]; play(S_RELOAD);
            } else if (map != 99 && drive < 0 && !fly && (pad.buttons & SCE_CTRL_RTRIGGER) && cool <= 0 && mags[gun] > 0) {
                mags[gun]--; cool = fireRate[gun]; recoil = 1;
                play(shot[gun]);
                float dx = fx * cosf(pitch), dy = sinf(pitch), dz = fz * cosf(pitch);
                float reach = 0;               /* how far before a wall or floor */
                for (; reach < 60; reach += 0.25f) {
                    float x = px + dx * reach, y = 1.7f + py + dy * reach, z = pz + dz * reach;
                    if (y < 0) break;
                    if (x >= 0 && z >= 0 && x < 144 && z < 144) {
                        float r = roofH[(int)x][(int)z];
                        if (y < height[(int)x][(int)z] || (r > 0 && y < r && y > r - 0.3f)) break;
                    }
                }
                Zombie *best = 0; int head = 0;
                for (int i = 0; i < MAXZ; i++) {
                    Zombie *e = &zed[i];
                    if (e->hp <= 0) continue;
                    float t = ((e->x - px) * dx + (e->z - pz) * dz) / (dx * dx + dz * dz);
                    float ex = px + dx * t - e->x, ez = pz + dz * t - e->z, y = 1.7f + py + dy * t - e->y;
                    if (t > 0 && t < reach && ex * ex + ez * ez < 0.22f && y > 0 && y < (e->kind == 2 ? 2.5f : 2.05f)) {
                        reach = t; best = e; head = y > (e->kind == 2 ? 1.95f : 1.6f);
                    }
                }
                {   unsigned tc = gun == 3 ? RGB(80,255,120) : RGB(255,210,110);       /* tracer and sparks */
                    for (float d = 2.5f; d < reach; d += 2.5f) emit(px + dx*d, 1.62f + py + dy*d, pz + dz*d, 1, 0, tc, 0, 0.07f, 0.035f);
                    if (reach < 59) emit(px + dx*reach, 1.7f + py + dy*reach, pz + dz*reach, 8, 3, tc, 8, 0.3f, 0.045f);
                }
                if (gun >= 3) {              /* RPG: big blast, ray gun: small splash */
                    float d = fmaxf(0, reach - 0.3f);
                    score += explode(px + dx * d, 1.7f + py + dy * d, pz + dz * d, gun == 4 ? 6 : 2, gun == 4 ? 30 : 3);
                    if (gun == 4) play(S_BOOM);
                }
                if (best && best->hp > 0) {
                    best->hp -= (head ? 3 : 1) * dmg[gun]; best->hit = 0.08f; marker = 0.12f; play(S_THWIP);
                    if (best->hp <= 0) { best->die = 0.6f; score += head ? 100 : 60; if (gun != 4) res[gun] += 5; }
                }
                pitch += (gun == 2 ? 0.4f : (gun == 4 ? 1.8f : (gun ? 0.6f : 1.0f))) * (aim ? 0.004f : 0.01f);
            }

            /* zombies: spawn, path to player, attack */
            if (++frame % 10 == 0) pathfind(px, pz);
            spawnT -= dt;
            for (int i = 0; i < MAXZ; i++) {
                Zombie *e = &zed[i];
                if (e->hp <= 0) {
                    if (!e->counted && e->die > 0) {           /* neon burst on a kill */
                        static const unsigned neon[3] = {RGB(255,50,170), RGB(40,230,255), RGB(180,90,255)};
                        e->counted = 1; streak++;
                        emit(e->x, e->y + 1.2f, e->z, 28, 4, neon[i % 3], 6, 0.8f, 0.07f);
                        if (streak == 10) { streak = 0; strikes = 7; strikeT = 0.8f; banner = 2.5f; play(S_DING); }
                    }
                    e->die -= dt;
                    if (e->die > 0) continue;
                    if (left > 0 && spawnT <= 0) {
                        float x = 1 + rand() % 142, z = 1 + rand() % 142;
                        float d = (x - px) * (x - px) + (z - pz) * (z - pz);
                        probe = 0;
                        if (floorAt(x, z) == 0 && flow[(int)x][(int)z] && d > (map ? 196 : 400) && d < 2500) {
                            e->counted = 0; e->x = x; e->z = z; e->y = 0; e->kind = wave > 4 && rand() % 8 == 0 ? 2 : (wave > 2 && rand() % 4 == 0 ? 1 : 0);
                            e->hp = e->kind == 2 ? 3 * (4 + wave) : (e->kind == 1 ? 2 + wave / 2 : 4 + wave);
                            e->tx = px; e->tz = pz; e->hit = 0; e->atk = 0.5f;
                            e->t = rand() % 100; left--; spawnT = 0.5f;
                        }
                    }
                    continue;
                }
                alive++;
                probe = e->y;
                e->y += (under(e->x, e->z) - e->y) * fminf(1, dt * 12);
                e->t += dt; e->hit -= dt; e->atk -= dt;
                float tx = e->tx, tz = e->tz, dx = px - e->x, dz = pz - e->z;
                float dist = sqrtf(dx * dx + dz * dz) + 0.001f;
                probe = e->y;
                if ((frame + i) % 6 == 0) {          /* re-plan a few times a second */
                tx = px; tz = pz;
                float side = (i % 5 - 2) * fminf(5, dist * 0.3f);              /* fan out to surround */
                float ox2 = px - dz / dist * side, oz2 = pz + dx / dist * side;
                if (dist > 4 && clearLine(e->x, e->z, ox2, oz2)) { tx = ox2; tz = oz2; }
                else if (!clearLine(e->x, e->z, px, pz) && e->x >= 0 && flow[(int)e->x][(int)e->z]) {
                    int cx = e->x, cz = e->z;                      /* walk the path ahead, aim at the furthest visible cell */
                    for (int n = 0; n < 12; n++) {
                        int bx = cx, bz = cz;
                        for (int a = -1; a <= 1; a++)
                            for (int c = -1; c <= 1; c++) {
                                int u = cx + a, v = cz + c;
                                if (u < 0 || v < 0 || u >= G || v >= G || !flow[u][v] || flow[u][v] >= flow[bx][bz]) continue;
                                if (a && c && (!flow[u][cz] || !flow[cx][v])) continue;
                                bx = u; bz = v;
                            }
                        if (bx == cx && bz == cz) break;
                        cx = bx; cz = bz;
                        if (n < 2 || clearLine(e->x, e->z, cx + 0.5f, cz + 0.5f)) { tx = cx + 0.5f; tz = cz + 0.5f; }
                    }
                }
                e->tx = tx; e->tz = tz;
                }
                if (dist < 2.5f) { tx = px; tz = pz; }
                float mx = tx - e->x, mz = tz - e->z, ml = sqrtf(mx * mx + mz * mz) + 0.001f;
                mx /= ml; mz /= ml;
                for (int j = 0; j < MAXZ; j++) {                              /* don't stack up */
                    float ax = e->x - zed[j].x, az = e->z - zed[j].z, q = ax * ax + az * az;
                    if (j != i && zed[j].hp > 0 && q < 2.2f && q > 0.001f) { mx += ax / q * 0.55f; mz += az / q * 0.55f; }
                }
                float turn = atan2f(mx, mz) - e->yaw;
                while (turn > PI) turn -= 2 * PI;
                while (turn < -PI) turn += 2 * PI;
                e->yaw += turn * fminf(1, dt * 9);
                float s = fminf(4.2f, 1.5f + wave * 0.25f + (i % 4) * 0.25f) * (0.9f + 0.2f * sinf(e->t * 2.3f + i)) * dt
                          * (e->kind == 1 ? 1.45f : (e->kind == 2 ? 0.75f : 1));
                if (dist * dist > 1.4f) walk(&e->x, &e->z, e->y, sinf(e->yaw) * s, cosf(e->yaw) * s);
                else if (drive < 0 && !fly && fabsf(py - e->y) < 1 && e->atk <= 0) {
                    { float bite = e->kind == 2 ? 30 : 14, soak = fminf(shield, bite); shield -= soak; health -= bite - soak; streak = 0; }
                    hurt = 4; e->atk = 0.9f;
                    hitX = e->x; hitZ = e->z; hitT = 1.2f; play(S_HURT);
                }
            }
            if (map != 99 && left == 0 && alive == 0) { wave++; left = 5 + wave * 3; spawnT = 5; res[0] += 90; res[1] += 120; res[2] += 100; res[3] += 20; res[4] += 2; }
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
        gluPerspective(aim ? fov * 0.66f : fov, 960.0f / 544.0f, 0.1f, 450);
        glMatrixMode(GL_MODELVIEW); glLoadIdentity();
        float ey = 1.7f + py + sinf(bob) * 0.04f;
        float lookX = sinf(yaw + lookA) * cosf(pitch + lookP), lookY = sinf(pitch + lookP), lookZ = cosf(yaw + lookA) * cosf(pitch + lookP);
        int fpv = (drive >= 0 && (carFP || isBike[drive])) || (riding && gear == 3);
        { static const GLfloat redFog[4] = {0.45f, 0.04f, 0.1f, 1};
          glFogfv(GL_FOG_COLOR, blood ? redFog : fogs[map]); }
        glFogf(GL_FOG_DENSITY, map == 18 ? 0.02f : (map ? 0.006f : 0.011f));
        float cx0 = map ? 72 : 52, cz0 = map ? 72 : 52, orbit = clockT * 0.15f;
        if (menu) gluLookAt(cx0 + sinf(orbit) * 55, 34, cz0 + cosf(orbit) * 55, cx0, 2, cz0, 0, 1, 0);
        else if (fly == 2) gluLookAt(px - sinf(yaw) * 30, py + 11, pz - cosf(yaw) * 30, px, py + 2, pz, 0, 1, 0);
        else if ((riding && gear != 3) || chair) gluLookAt(px - sinf(yaw) * 6, py + 3.2f, pz - cosf(yaw) * 6, px + sinf(yaw) * 3, py + 0.8f, pz + cosf(yaw) * 3, 0, 1, 0);
        else if (fly) gluLookAt(px - sinf(yaw) * 11, py + 5.5f, pz - cosf(yaw) * 11, px, py + 1.2f, pz, 0, 1, 0);
        else if (drive >= 0 && !fpv) gluLookAt(px - sinf(yaw) * (map == 8 ? 3 : 7), map == 8 ? 1.5f : 3.6f, pz - cosf(yaw) * (map == 8 ? 3 : 7), px + sinf(yaw) * 3, 1, pz + cosf(yaw) * 3, 0, 1, 0);
        else gluLookAt(px, ey, pz, px + lookX, ey + lookY, pz + lookZ, 0, 1, 0);

        nv = 0;
        sky(menu ? cx0 : px, menu ? cz0 : pz);
        int skyN = nv;
        static Vert zshad[90000];
        int zs = 0;
        for (int i = 0; i < MAXZ; i++) {
            if (zed[i].hp <= 0 && zed[i].die <= 0) continue;
            float dx = zed[i].x - px, dz = zed[i].z - pz, d2 = dx * dx + dz * dz;
            if (nv > 150000 || d2 > 8100 || dx * sinf(yaw) + dz * cosf(yaw) < -3) continue;   /* not visible */
            sides = d2 < 40 ? 12 : (d2 < 250 ? 8 : 5);
            int from = nv;
            zombie(&zed[i], i);
            if (d2 < 250) cast(dbuf, from, nv, zshad, &zs, 90000, zed[i].y);
        }
        {
            float dx = clubX + 7 - px, dz = clubZ + 7 - pz, d2 = dx * dx + dz * dz;
            if (d2 < 900) clubbers(clockT, d2);
        }
        if (hx > -900) {
            rotor += fly == 1 ? dt * 22 : 0;
            int from = nv;
            drawHeli(hx, hy, hz, hyaw, rotor);
            if (hy < 1) cast(dbuf, from, nv, zshad, &zs, 90000, hy);
        }
        for (int i = 0; i < planeN; i++) {
            int from = nv;
            /* planeModel removed */
            if (plane[i].y < 1) cast(dbuf, from, nv, zshad, &zs, 90000, 0);
        }
        if (map == 99) {
            for (int i = 0; i < 30; i++) {
                float z = 16 + fmodf(clockT * 24 + i * 19.3f, 578);
                model(151.2f, z, 0); oy = 0 + 2.6f;
                box(0, 0.35f, 0, 0.6f, 0.08f, 0.35f, RGB(230,60,60)); box(0, 0.75f, -0.35f, 0.6f, 0.35f, 0.06f, RGB(230,60,60));
                box(0, 2.1f, 0, 0.05f, 1.4f, 0.05f, RGB(70,75,90));
            }
            if (riding && gear != 3) {
                model(px, pz, yaw + spin); oy = py;
                if (gear == 1) for (int s = -1; s <= 1; s += 2) box(s * 0.18f, 0.05f, 0.1f, 0.08f, 0.03f, 1.0f, RGB(255,60,120));
                else if (gear == 2) box(0, 0.05f, 0, 0.24f, 0.04f, 0.85f, RGB(40,220,210));
                else { box(0, 0.5f, 0, 0.45f, 0.28f, 0.95f, RGB(230,40,50)); box(0, 0.9f, 0.55f, 0.35f, 0.2f, 0.25f, RGB(35,35,45));
                       box(0, 0.12f, -0.5f, 0.35f, 0.12f, 0.75f, RGB(30,30,35));
                       for (int s = -1; s <= 1; s += 2) box(s * 0.55f, 0.06f, 0.8f, 0.09f, 0.04f, 0.6f, RGB(200,205,220)); }
                float base = gear == 3 ? 0.65f : 0.08f;
                for (int s = -1; s <= 1; s += 2) { box(s * 0.16f, base + 0.35f, 0, 0.11f, 0.35f, 0.13f, RGB(40,45,70)); box(s * 0.36f, base + 0.95f, 0.15f, 0.08f, 0.08f, 0.28f, RGB(255,140,40)); }
                box(0, base + 1.0f, 0, 0.27f, 0.33f, 0.18f, RGB(255,140,40));
                box(0, base + 1.52f, 0, 0.17f, 0.17f, 0.17f, RGB(245,200,170)); box(0, base + 1.68f, 0, 0.2f, 0.07f, 0.2f, RGB(60,120,230));
                box(0, base + 1.55f, 0.18f, 0.14f, 0.05f, 0.02f, RGB(20,25,40));
            }
        }
        for (int i = 0; i < carN; i++) {
            int from = nv;
            if (!(fpv && i == drive)) drawCar(i);
            cast(dbuf, from, nv, zshad, &zs, 90000, 0);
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
            model(lift[at].x, 0, 0); oy = py;
            for (int s = -1; s <= 1; s += 2)
                box(s * (1 - 0.5f * shut), 1.3f, py > 3 ? lift[at].dt : lift[at].db, 0.5f * shut + 0.01f, 1.3f, 0.04f, RGB(190,195,215));
        }
        if (map == 99) {                             /* Nuketown mannequins */
            static const float m[6][3] = {{60,60,0.3f},{74,61,-0.6f},{69,83,PI},{86,84,2.4f},{58,73,1.6f},{90,70,-1.8f}};
            for (int i = 0; i < 6; i++) {
                float dx = m[i][0] - px, dz = m[i][1] - pz, d2 = dx * dx + dz * dz;
                if (d2 > 2500) continue;
                Zombie q = {m[i][0], m[i][1], m[i][2], 0, 0, 0, 0, 0, 1};
                sides = d2 < 100 ? 16 : 8; mannequin = 1; zombie(&q, i + 1); mannequin = 0;
            }
        }
        if (fuse > 0) { model(gx3, gz3, fuse * 9); oy = gy3; box(0, 0, 0, 0.08f, 0.1f, 0.08f, RGB(90,160,70)); }
        int zedN = nv - skyN;
        int fxAt = nv;                                  /* additive effects */
        for (int i = 0; i < chestN; i++)
            if (!chest[i].open) {
                disc(chest[i].x, chest[i].y + 0.07f, chest[i].z, 1.8f + sinf(clockT * 3) * 0.25f, RGBA(255,220,80,220));
                disc(chest[i].x, chest[i].y + 0.12f, chest[i].z, 0.9f + sinf(clockT * 4) * 0.1f, RGBA(255,255,180,180));
            }
        if (boom > 0) {
            float r = ((0.45f - boom) * 12 + 0.5f) * boomR;
            for (int k = 0; k < 5; k++)
                disc(boomX, boomY + k * 0.35f * boomR, boomZ, r * (1 - k * 0.15f), RGBA(255,170 - k * 20,50, boom * 500));
        }
        model(0, 0, 0);
        for (int i = 0; i < (map ? 0 : 120); i++) {
            float x = -16 - (i * 47 % 160), z = pz + (i * 31 % 41 - 20) * (1 - x * 0.02f);
            float a = fmaxf(0, sinf(clockT * 2.5f + i * 1.9f));
            flat(x, z, x + 0.25f, z + 1.3f, 0.02f, RGBA(255,200,130, a * 170));
        }
        if (map == 0) {                              /* sunset path across the ocean */
            model(0, 0, 0);
            for (int i = 0; i < 34; i++) {
                float x = -16 - i * 5, w = 1.5f + i * 0.22f + sinf(clockT * 3 + i * 2.1f) * 1.2f, z = pz + sinf(clockT + i) * 1.5f;
                flat(x, z - w, x + 1.8f, z + w, 0.03f, RGBA(255, blood ? 40 : 150, 90, 130 - i * 2));
            }
        }
        if (map == 18) {                             /* rain around the player */
            float cx = menu ? 72 : px, cz = menu ? 72 : pz;
            for (int i = 0; i < 220; i++) {
                float x = cx + (i * 73 % 241) * 0.1f - 12, z = cz + (i * 151 % 239) * 0.1f - 12;
                float y = 9 - fmodf(clockT * 11 + i * 0.37f, 9);
                add(x, y, z, RGBA(150,190,255,0)); add(x + 0.012f, y, z, RGBA(150,190,255,0)); add(x, y + 0.6f, z, RGBA(150,190,255,110));
            }
        }
        if (map == 14)
            for (int l = 0; l < 2; l++)
                for (int k = 0; k < 11; k++) {
                    float z = 40 + fmodf(k * 2 + (l ? 22 - fmodf(clockT * 1.8f, 22) : clockT * 1.8f), 22), y = 0.3f * ((int)(z - 40) + 1) + 0.03f;
                    flat(l ? 76.2f : 60.2f, z, l ? 83.8f : 67.8f, z + 0.12f, y, RGBA(255,200,40,200));
                }
        particles(paused ? 0 : dt, yaw);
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
        float gz = -0.6f + recoil * 0.04f, muzzle = -1;
        unsigned metal = RGB(62,60,78), black = RGB(32,30,42), glove = RGB(75,55,60);
        if (gun == 1) {                               /* MP7 */
            skinBox(gx, gy, gz, 0.04f, 0.055f, 0.15f, metal);
            skinBox(gx, gy + 0.005f, gz - 0.19f, 0.032f, 0.038f, 0.045f, black);
            box(gx, gy + 0.01f, gz - 0.26f, 0.014f, 0.014f, 0.03f, black);
            skinBox(gx, gy - 0.1f, gz + 0.04f, 0.028f, 0.065f, 0.038f, black);   /* grip */
            skinBox(gx, gy - 0.2f, gz + 0.04f, 0.022f, 0.05f, 0.028f, metal);    /* magazine */
            box(gx, gy - 0.095f, gz - 0.13f, 0.021f, 0.05f, 0.022f, black);  /* foregrip */
            skinBox(gx, gy + 0.01f, gz + 0.19f, 0.024f, 0.028f, 0.05f, black);   /* stock */
            box(gx, gy + 0.01f, gz - 0.34f, 0.023f, 0.023f, 0.06f, black);  /* suppressor */
            muzzle = gz - 0.41f;
        } else if (gun == 0) {                     /* SCAR */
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
        } else if (gun == 2) {                     /* LMG */
            unsigned dk = RGB(70,75,85);
            skinBox(gx, gy, gz, 0.05f, 0.06f, 0.22f, dk);
            skinBox(gx, gy - 0.04f, gz + 0.02f, 0.04f, 0.03f, 0.18f, black);
            box(gx, gy - 0.15f, gz + 0.05f, 0.035f, 0.08f, 0.04f, black);   /* big mag */
            skinBox(gx, gy + 0.01f, gz + 0.22f, 0.03f, 0.03f, 0.07f, dk);
            box(gx, gy + 0.01f, gz - 0.45f, 0.018f, 0.018f, 0.12f, black);  /* long barrel */
            box(gx, gy + 0.01f, gz - 0.58f, 0.04f, 0.04f, 0.06f, black);    /* muzzle brake */
            muzzle = gz - 0.64f;
        } else if (gun == 3) {                     /* Ray Gun */
            unsigned glow = RGB(40,220,255);
            skinBox(gx, gy, gz, 0.045f, 0.05f, 0.16f, RGB(30,40,60));
            skinBox(gx, gy + 0.01f, gz - 0.22f, 0.03f, 0.03f, 0.08f, glow);
            box(gx, gy + 0.01f, gz - 0.32f, 0.02f, 0.02f, 0.04f, RGB(180,255,255));
            skinBox(gx, gy - 0.09f, gz + 0.03f, 0.025f, 0.05f, 0.03f, RGB(50,60,80));
            skinBox(gx, gy + 0.01f, gz + 0.18f, 0.02f, 0.02f, 0.04f, glow);
            muzzle = gz - 0.36f;
        } else if (gun == 4) {                     /* RPG */
            unsigned olive = RGB(90,110,70);
            skinBox(gx, gy, gz, 0.04f, 0.04f, 0.35f, olive);               /* tube */
            skinBox(gx, gy + 0.01f, gz - 0.38f, 0.035f, 0.035f, 0.04f, black);
            skinBox(gx, gy - 0.08f, gz + 0.05f, 0.03f, 0.06f, 0.035f, olive);
            box(gx, gy + 0.04f, gz + 0.05f, 0.015f, 0.015f, 0.04f, black); /* sight */
            muzzle = gz - 0.42f;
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
        if (!menu && drive < 0 && !fly && map != 99) draw(dbuf, gunAt, nv - gunAt);
        if (!menu && fpv) {          /* snowmobile cockpit */
            int sledAt = nv;
            model(0, 0, 0);
            float turn = lx * 0.07f, shake = sinf(clockT * 40) * 0.004f * fminf(1, (fabsf(svx) + fabsf(svz)) / 8);
            glRotatef(-lookP * 57.3f, 1, 0, 0); glRotatef(-lookA * 57.3f, 0, 1, 0);
            unsigned red = drive >= 0 ? cars[drive].paint : RGB(225,35,50), black = RGB(30,30,40), steel = RGB(170,175,190);
            box(0, -0.72f + shake, -1.45f, 0.42f, 0.14f, 0.55f, red);
            box(0, -0.575f + shake, -1.45f, 0.07f, 0.008f, 0.55f, RGB(245,245,250));
            box(0, -0.55f + shake, -0.95f, 0.3f, 0.1f, 0.08f, black);
            box(0, -0.43f + shake, -0.92f, 0.09f, 0.035f, 0.03f, RGB(60,240,220));
            box(0, -0.46f, -0.72f, 0.04f, 0.1f, 0.04f, black);
            for (int k = -1; k <= 1; k += 2) {
                float y = -0.36f + k * turn, z = -0.72f + k * turn;
                box(k * 0.18f, y + shake, z, 0.15f, 0.018f, 0.018f, steel);
                box(k * 0.36f, y + shake, z, 0.08f, 0.032f, 0.032f, black);
                box(k * 0.37f, y - 0.01f, z + 0.03f, 0.055f, 0.045f, 0.055f, RGB(255,140,40));
                box(k * 0.45f, y - 0.11f, z + 0.14f, 0.07f, 0.07f, 0.12f, RGB(45,60,110));
                box(k * 0.34f, -0.43f + shake, -1.05f, 0.015f, 0.14f, 0.015f, black);
            }
            if (drive >= 0 && !isBike[drive]) {              /* car: pillars and roof */
                for (int k = -1; k <= 1; k += 2) box(k * 1.0f, -0.05f, -1.2f, 0.04f, 0.55f, 0.04f, black);
                box(0, 0.56f, -1.2f, 1.05f, 0.05f, 0.05f, black); box(0, -0.66f, -1.0f, 1.1f, 0.18f, 0.2f, black);
            }
            glEnable(GL_DEPTH_TEST);
            draw(dbuf, sledAt, nv - sledAt);
        }

        /* HUD */
        glMatrixMode(GL_PROJECTION); glLoadIdentity();
        glOrtho(0, 960, 544, 0, -1, 1);
        glMatrixMode(GL_MODELVIEW); glLoadIdentity();
        glDisable(GL_DEPTH_TEST);
        glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        int hudAt = nv;
        for (int k = 0; k < 4; k++) {               /* cinematic vignette */
            float c[4][2] = {{0,0},{960,0},{960,544},{0,544}}, in[4][2] = {{130,90},{830,90},{830,454},{130,454}};
            int j = (k + 1) % 4;
            unsigned edge = blood ? RGBA(90,0,10,150) : RGBA(12,0,30,120), clear = edge & 0xFFFFFF;
            add(c[k][0], c[k][1], 0, edge); add(c[j][0], c[j][1], 0, edge); add(in[j][0], in[j][1], 0, clear);
            add(c[k][0], c[k][1], 0, edge); add(in[j][0], in[j][1], 0, clear); add(in[k][0], in[k][1], 0, clear);
        }
        if (!menu && !dead) {
            if (banner > 0) text(312, 190, 10, "AIRSTRIKE", RGB(255,200,50));
            if (blood && spawnT > 0) text(284, 200, 10, "BLOOD MOON", RGB(255,40,60));
            if (drive >= 0 || (riding && gear == 3)) number(450, 440, 8, (int)((drive >= 0 ? fabsf(cars[drive].v) : sqrtf(svx*svx + svz*svz)) * 3.6f), RGB(60,240,220));
        }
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
        if (!menu && !dead) {
            if (fly == 2) text(230, 480, 5, "R POWER  STICK DOWN CLIMB", white);
            else if (fly) text(250, 480, 5, "R UP  L DOWN  X BOMB", white);
            else if (drive < 0 && (px-hx)*(px-hx) + (pz-hz)*(pz-hz) < 12 && fabsf(py - hy) < 1) text(380, 390, 5, "SQUARE FLY", white);
            if (map == 0 && px > clubX + 8.5f && px < clubX + 11 && pz > clubZ + 3 && pz < clubZ + 11)
                text(320, 420, 5, "SQUARE NEXT TRACK", RGB(255,90,200));
        }
        if (!menu && map == 99) text(245, 505, 4, gear == 1 ? "SKIS  SQUARE RIDE  TRIANGLE GEAR" : (gear == 2 ? "SNOWBOARD  SQUARE RIDE  TRIANGLE GEAR" : "SNOWMOBILE  SQUARE RIDE  TRIANGLE GEAR"), RGB(30,40,80));
        for (int i = 0; i < planeN && !fly && !menu; i++) {
            float dx = px - plane[i].x, dz = pz - plane[i].z;
            if (py > 1.5f && py < 3 && dx * sinf(plane[i].h) + dz * cosf(plane[i].h) > 5.5f && dx * dx + dz * dz < 100) text(380, 390, 5, "SQUARE FLY", white);
        }
        if (near >= 0 && !dead) text(420, 340, 6, "OPEN", RGB(255,210,60));
        if (at >= 0 && ride <= 0 && !dead) text(350, 380, 5, "TRIANGLE LIFT", white);
        if (ride > 0.8f && ride < 1.6f) rect(0, 0, 960, 544, RGBA(0,0,0, 200 * (1 - fabsf(ride - 1.2f) / 0.4f)));
        number(790, 495, 7, mags[gun], mags[gun] > 5 ? white : RGB(255,80,80));
        number(860, 505, 5, res[gun], RGB(190,180,220));
        static const char *gname[5] = {"SCAR", "MP7", "LMG", "RAY", "RPG"};
        text(790, 465, 5, gname[gun], RGB(40,240,200));
        text(790, 440, 4, skin == 0 ? "STANDARD" : (skin == 1 ? "GOLD" : "DIAMOND"), white);
        if (reload > 0) text(430, 320, 5, "RELOAD", white);
        text(410, 18, 5, "ROUND", RGB(255,60,170));
        number(528, 18, 5, wave, white);
        number(840, 18, 5, score, RGB(255,220,100));
        number(175, 18, 3, (int)(fps + 0.5f), RGB(120,255,120));      /* frame rate */
        rect(14, 14, 144, 144, RGBA(10,5,30,150));              /* minimap */
        for (int i = 0; i < G; i += 2)
            for (int j = 0; j < G; j += 2)
                if (map != 99 && height[i][j] > 2.5f) rect(155 - i, 155 - j, 2, 2, RGBA(170,140,210,170));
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
        if (!menu && !dead && !paused && map != 99 && spawnT > 1.5f) {
            text(352, 120, 9, "ROUND", RGB(255,60,170)); number(550, 120, 9, wave, white);
        }
        if (dead) {
            rect(0, 0, 960, 544, RGBA(40,0,30,170));
            text(350, 370, 5, "ROUND", white); number(470, 370, 5, wave, white);
            text(350, 420, 5, "SCORE", white); number(470, 420, 5, score, RGB(255,220,100));
            text(312, 200, 10, "GAME OVER", RGB(255,60,120));
            text(348, 300, 6, "PRESS START", white);
        }
        if (paused) {
            const char *items[6] = {"RESUME", skin == 0 ? "< STANDARD >" : (skin == 1 ? "< GOLD >" : "< DIAMOND >"), "FOV", "RESTART", "MAPS", "QUIT"};
            rect(0, 0, 960, 544, RGBA(12,4,35, choice == 1 ? 90 : 190));
            text(366, 110, 10, "PAUSED", RGB(40,240,255));
            for (int i = 0; i < 6; i++) {
                if (i == choice) rect(340, 190 + i * 58, 280, 50, RGBA(255,40,170,200));
                text(480 - (strlen(items[i]) * 20 - 5) / 2.0f, 202 + i * 58, 5, items[i], white);
                if (i == 2) number(540, 202 + i * 58, 5, fov, white);
            }
        }
        if (menu) {
            static const char *names[19] = {"MIAMI","TRAMPOLINE","MOON","CATS","SPACE","AQUARIUM","PINBALL","ROLLER","TOYS","FESTIVAL","CANDY","BAGGAGE","LAUNDRY","TREX","ESCALATOR","BALLOONS","ZOMBIE","LAVA","NEON ALLEY"};
            nv = hudAt;
            text(300, 60, 12, "VICE DEAD", RGB(255,60,150));
            text(358, 160, 5, "CHOOSE MAP", white);
            rect(300, 420, 360, 60, RGBA(20,5,40,200));
            text(480 - (strlen(names[pick]) * 28 - 7) / 2.0f, 432, 7, names[pick], RGB(255,220,100));
            text(260, 438, 6, "<", white); text(690, 438, 6, ">", white);
            text(390, 505, 4, "CROSS START", white);
        }
        draw(dbuf, hudAt, nv - hudAt);
        glDisableClientState(GL_VERTEX_ARRAY);
        glDisableClientState(GL_COLOR_ARRAY);
        vglSwapBuffers(GL_FALSE);
    }
    sceKernelExitProcess(0);
    return 0;
}
