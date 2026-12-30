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
static Vert sbuf[420000], dbuf[220000], *buf = sbuf;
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
enum { S_RIFLE, S_MP7, S_HURT, S_CLICK, S_BOOM, S_GULP, S_DING, S_RELOAD, S_COUNT };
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
static float piste(float z) { return 72 + sinf(z * 0.018f) * 45; }
static float snowY(float x, float z) {
    float d = fmaxf(0, z - 30), y = d < 40 ? d * d * 0.004f : (d - 20) * 0.32f;
    if (z > 40 && z < 570) y += sinf(x * 0.09f) * sinf(z * 0.07f) * 0.9f;
    for (int i = 0; i < 9; i++) {                                    /* kickers down the run */
        float rz = 90 + i * 55, u = (rz - z) / 7;
        if (u > 0 && u < 1 && fabsf(x - piste(rz)) < 4) y += 2.6f * u;
    }
    return y;
}
static int treeAt(int i, int k, float *x, float *z) {     /* same forest for drawing and collision */
    float h = sinf(i * 127.1f + k * 311.7f) * 4375.85f; h -= floorf(h);
    *x = i * 10 + 2 + h * 6; *z = k * 10 + 2 + fmodf(h * 13, 1) * 6;
    return h < 0.55f && *z > 28 && fabsf(*x - piste(*z)) > 17 && fabsf(*x - 150) > 6;
}
static float floorAt(float x, float z);
static void car(int x, int z, unsigned paint) {
    if (carN < 16) { cars[carN].x = x + 1; cars[carN].z = z + 2; cars[carN].yaw = 0; cars[carN].v = 0; cars[carN++].paint = paint; }
}
static char isBike[16];
static void addBike(float x, float z) {
    if (carN < 16) { cars[carN].x = x; cars[carN].z = z; cars[carN].yaw = 0; cars[carN].v = 0; isBike[carN] = 1; cars[carN++].paint = RGB(120,230,40); }
}
static void drawCar(int i) {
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
    if (h >= 1.2f && (x1 - x0) * (z1 - z0) >= 3) {
        float mx = (x0 + x1) * 0.5f, mz = (z0 + z1) * 0.5f, hx = (x1 - x0) * 0.5f, hz = (z1 - z0) * 0.5f;
        model(0, 0, 0);
        box(mx, 0.2f, mz, hx + 0.07f, 0.2f, hz + 0.07f, shade(c, 0.55f));
        box(mx, h - 0.08f, mz, hx + 0.12f, 0.09f, hz + 0.12f, shade(c, 0.95f));
        for (float x = x0 + 0.1f; x <= x1; x += 2.2f) { box(x, h * 0.5f, z0 - 0.03f, 0.07f, h * 0.5f - 0.15f, 0.04f, shade(c, 0.72f));
                                                     box(x, h * 0.5f, z1 + 0.03f, 0.07f, h * 0.5f - 0.15f, 0.04f, shade(c, 0.72f)); }
        for (float z = z0 + 0.1f; z <= z1; z += 2.2f) { box(x0 - 0.03f, h * 0.5f, z, 0.04f, h * 0.5f - 0.15f, 0.07f, shade(c, 0.72f));
                                                     box(x1 + 0.03f, h * 0.5f, z, 0.04f, h * 0.5f - 0.15f, 0.07f, shade(c, 0.72f)); }
    }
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
static void arena(unsigned ground, unsigned far, float amp, unsigned speck) {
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
    for (int i = 0; i < 8; i++)
        for (int k = -2; k < 2; k++) {
            float a = i * PI / 4, b = a + PI / 4, e = k * PI / 4, g = e + PI / 4;
            float p[4][3] = {{x+cosf(a)*cosf(e)*r, y+sinf(e)*ry, z+sinf(a)*cosf(e)*r}, {x+cosf(b)*cosf(e)*r, y+sinf(e)*ry, z+sinf(b)*cosf(e)*r},
                             {x+cosf(b)*cosf(g)*r, y+sinf(g)*ry, z+sinf(b)*cosf(g)*r}, {x+cosf(a)*cosf(g)*r, y+sinf(g)*ry, z+sinf(a)*cosf(g)*r}};
            quad(p[0], p[1], p[2], p[3], shade(c, 0.82f + 0.1f * k - 0.14f * cosf(a - 0.6f)));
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
static void climb(int x, int z, int h, unsigned c) {                /* building with stairs and lift */
    bcol = c; building((x + 10) / 2, (z + 10) / 2, 6, 6, h); tower(x, z, h); bcol = 0;
}
/* rounded section along X: fuselage and engine pods */
static void barrel(float x0, float x1, float y0, float y1, float z, float r0, float r1, unsigned c, int stripe) {
    for (int i = 0; i < 14; i++) {
        if (stripe == 2 && i >= 6 && i <= 8) continue;
        float a = i * PI / 7, b = a + PI / 7;
        float p[4][3] = {{x0, y0 + sinf(a)*r0, z + cosf(a)*r0}, {x1, y1 + sinf(a)*r1, z + cosf(a)*r1},
                         {x1, y1 + sinf(b)*r1, z + cosf(b)*r1}, {x0, y0 + sinf(b)*r0, z + cosf(b)*r0}};
        unsigned col = stripe && (i == 0 || i == 6) ? RGB(30,90,190) : c;
        quad(p[0], p[1], p[2], p[3], shade(col, 0.78f + 0.22f * sinf(a + PI / 14)));
    }
}
static void wing(float x, float y, float z, float chord, float sweep, float span, float tip, float rise, unsigned c) {
    float a[3] = {x, y, z}, b[3] = {x + chord, y, z};
    float d[3] = {x - sweep + tip, y + rise, z + span}, e[3] = {x - sweep, y + rise, z + span};
    quad(a, b, d, e, c);
}
static struct { float x, z, h, y, v, hx, hz; } plane[4];
static int planeN;
static void stampPlane(int i, int on) {          /* cabin floor, walls and airstairs */
    float sh = sinf(plane[i].h), ch = cosf(plane[i].h);
    for (int a = (int)plane[i].x - 15; a <= plane[i].x + 15; a++)
        for (int b = (int)plane[i].z - 15; b <= plane[i].z + 15; b++) {
            if (a < 1 || b < 1 || a > G - 2 || b > G - 2) continue;
            float dx = a + 0.5f - plane[i].x, dz = b + 0.5f - plane[i].z;
            float u = dx * sh + dz * ch, v = -dx * ch + dz * sh, h = 0;
            if (u > -12 && u < 13 && fabsf(v) < 2) h = (u > -6 && u < 8 && fabsf(v) < 1) ? 2 : 5;
            if (u > 5 && u < 7 && v < -1 && v > -6) h = v > -2 ? 2 : 0.5f * floorf(v + 7);
            if (h > 0) height[a][b] = on ? h : 0;
        }
}
static void planeModel(int i) {                 /* drawn every frame: nose along local +X */
    model(plane[i].x, plane[i].z, plane[i].h - PI / 2); oy = plane[i].y;
    unsigned white = RGB(238,240,246), grey = RGB(175,182,198), dark = RGB(35,45,70), blue = RGB(30,90,190);
    barrel(-13, -6, 4.0f, 3.2f, 0, 0.25f, 1.9f, white, 0);
    barrel(-6, 5, 3.2f, 3.2f, 0, 1.9f, 1.9f, white, 1);
    barrel(5, 7, 3.2f, 3.2f, 0, 1.9f, 1.9f, white, 2);      /* doorway */
    barrel(7, 11, 3.2f, 3.1f, 0, 1.9f, 1.3f, white, 1);
    barrel(11, 13, 3.1f, 2.9f, 0, 1.3f, 0.15f, grey, 0);
    for (int s = -1; s <= 1; s += 2) {
        for (int k = -5; k < 5; k++) box(k, 3.65f, s * 1.85f, 0.18f, 0.22f, 0.03f, RGB(110,190,240));
        box(10.3f, 3.8f, s * 1.25f, 0.55f, 0.22f, 0.12f, dark);
        wing(-2, 2.0f, s * 1.6f, 5.5f, 5, s * 11, 1.8f, 0.9f, grey);
        wing(-12, 3.9f, s * 0.5f, 3, 2.5f, s * 5, 1, 0.3f, grey);
        barrel(-2, 1.5f, 1.4f, 1.4f, s * 5, 0.7f, 0.85f, RGB(60,80,130), 0);
        box(0, 0.7f, s * 1.2f, 0.12f, 0.7f, 0.12f, grey); box(0, 0.35f, s * 1.2f, 0.35f, 0.35f, 0.2f, dark);
    }
    box(9, 0.9f, 0, 0.1f, 0.9f, 0.1f, grey); box(9, 0.3f, 0, 0.3f, 0.3f, 0.25f, dark);
    float a[3] = {-12, 4.2f, 0}, b[3] = {-7, 4.6f, 0}, c[3] = {-11.2f, 9.5f, 0}, d[3] = {-13, 9.5f, 0};
    quad(a, b, c, d, blue);
    box(1, 1.95f, 0, 7, 0.05f, 1.55f, RGB(45,60,100));                      /* cabin */
    for (int k = -5; k < 5; k++)
        for (int s = -1; s <= 1; s += 2) {
            box(k, 2.45f, s * 1.25f, 0.28f, 0.1f, 0.25f, blue); box(k - 0.3f, 2.9f, s * 1.25f, 0.07f, 0.45f, 0.25f, blue);
            box(k - 0.3f, 3.45f, s * 1.25f, 0.08f, 0.1f, 0.18f, white);
        }
    for (int s = -1; s <= 1; s += 2) box(0, 4.45f, s * 1.05f, 6, 0.18f, 0.3f, grey);    /* bins */
    for (int k = -5; k < 8; k += 2) box(k, 4.98f, 0, 0.5f, 0.02f, 0.15f, RGB(255,245,210));
    box(10.2f, 2.9f, 0, 0.3f, 0.35f, 1, dark);                              /* cockpit panel */
    for (int k = -3; k <= 3; k++) box(9.88f, 3.0f, k * 0.25f, 0.02f, 0.08f, 0.08f, k & 1 ? RGB(90,255,140) : RGB(255,180,60));
    for (int k = 0; k < 4; k++) box(6, 1.75f - k * 0.5f, -2.3f - k, 0.9f, 0.08f, 0.55f, grey);   /* airstairs */
}
static void jet(int x, int z) {
    if (planeN >= 4) return;
    int i = planeN++;
    plane[i].x = plane[i].hx = x + 13; plane[i].z = plane[i].hz = z; plane[i].h = PI / 2; plane[i].y = plane[i].v = 0;
    stampPlane(i, 1);
}
static void crate(int x, int z) { slab(x, z, x+2, z+2, 1.3f, RGB(150,110,65)); }
static void walls(unsigned c, float h) {           /* big 116 m arenas */
    slab(14, 14, 130, 15, h, c); slab(14, 129, 130, 130, h, c); slab(13, 14, 14, 130, h, c); slab(130, 14, 131, 130, h, c);
}
/* multi-storey building: framed windows, shop awning, roof clutter */
static void block(int x, int z, int w, int d, float h, unsigned c, unsigned awn) {
    slab(x, z, x + w, z + d, h, c);
    int start = nv;
    model(0, 0, 0);
    for (float y = 2.0f; y < h - 1; y += 2.6f)
        for (int side = 0; side < 4; side++) {
            float len = side < 2 ? w : d;
            for (float u = 1.6f; u < len - 1; u += 2.6f) {
                float wx = side < 2 ? x + u : (side == 2 ? x - 0.09f : x + w + 0.09f);
                float wz = side < 2 ? (side ? z + d + 0.09f : z - 0.09f) : z + u;
                float ax = side < 2 ? 0.6f : 0.03f, az = side < 2 ? 0.03f : 0.6f;
                box(wx, y, wz, ax, 0.75f, az, rand() % 4 ? RGB(55,70,105) : RGB(255,215,140));
                box(wx, y - 0.82f, wz, ax * 1.2f + 0.04f, 0.07f, az * 1.2f + 0.04f, RGB(235,228,215));
                box(wx, y, wz, side < 2 ? 0.03f : 0.05f, 0.75f, side < 2 ? 0.05f : 0.03f, RGB(235,228,215));
            }
        }
    for (int i = 0; i < w; i++) box(x + i + 0.5f, 2.95f, z - 0.55f, 0.5f, 0.06f, 0.6f, i & 1 ? awn : RGB(245,240,230));
    box(x + 2, h + 0.45f, z + 2, 0.8f, 0.45f, 0.6f, RGB(170,175,185)); box(x + 2, h + 0.95f, z + 2, 0.55f, 0.05f, 0.4f, RGB(50,55,65));
    box(x + w - 2, h + 1.2f, z + d - 2, 0.7f, 0.7f, 0.7f, RGB(130,90,65)); box(x + w - 2, h + 0.25f, z + d - 2, 0.08f, 0.25f, 0.08f, RGB(60,60,65));
    cast(buf, start, nv, shad, &shadN, 90000, 0);
}
static void container(int x, int z, int alongX, unsigned c) { slab(x, z, x + (alongX ? 7 : 3), z + (alongX ? 3 : 7), 2.7f, c); }
static void stall(int x, int z, unsigned awn) {
    int start = nv;
    prop(x, z, x + 3, z + 1, 0, 1.0f, RGB(140,100,65));
    model(0, 0, 0);
    for (int i = 0; i < 9; i++) box(x + 0.25f + i * 0.31f, 1.14f, z + 0.4f + (i % 2) * 0.3f, 0.12f, 0.12f, 0.12f,
                                    i % 3 == 0 ? RGB(230,70,50) : (i % 3 == 1 ? RGB(250,180,40) : RGB(90,170,70)));
    for (int i = 0; i < 2; i++) box(x + 0.1f + i * 2.8f, 1.3f, z + 0.5f, 0.06f, 1.3f, 0.06f, RGB(90,70,55));
    for (int i = 0; i < 6; i++) box(x + 0.25f + i * 0.5f, 2.65f, z + 0.5f, 0.25f, 0.05f, 0.9f, i & 1 ? awn : RGB(245,240,225));
    cast(buf, start, nv, shad, &shadN, 90000, 0);
}
/* fills the outer band of an arena with places to explore */
static void ring(unsigned wall, unsigned accent) {
    for (int x = 17; x < 120; x += 18)
        for (int z = 17; z < 120; z += 18) {
            if (x + 14 > 38 && x < 106 && z + 14 > 36 && z < 110) continue;
            switch (rand() % 4) {
                case 0: house(x, z, 13, 11, wall, accent); break;
                case 1: block(x + 1, z + 1, 10, 9, 6 + rand() % 6, wall, accent); break;
                case 2: container(x, z + 1, 1, accent); container(x + 9, z + 4, 0, RGB(70,115,125));
                        for (int i = 0; i < 5; i++) slab(x + i, z + 4, x + i + 1, z + 6, 0.55f * (i + 1), RGB(150,115,80));
                        break;
                default: stall(x + 1, z + 2, accent); crate(x + 7, z + 3); crate(x + 9, z + 3); car(x + 3, z + 7, accent); lamp(x + 11.5f, z + 11.5f);
            }
        }
}
static void town(unsigned wallA, unsigned wallB, unsigned awn) {       /* dense streets */
    for (int gx = 0; gx < 6; gx++)
        for (int gz = 0; gz < 6; gz++) {
            int x = 22 + gx * 18, z = 22 + gz * 18;
            unsigned c = (gx + gz) & 1 ? wallA : wallB;
            if (x >= 58 && x <= 76 && z >= 58 && z <= 76) continue;          /* plaza */
            if ((gx * 3 + gz) % 4 == 0) house(x, z, 12, 12, c, awn);
            else if ((gx * 3 + gz) % 4 == 2) { stall(x + 1, z + 2, awn); stall(x + 7, z + 7, RGB(40,150,180)); crate(x + 9, z + 2); slab(x + 1, z + 8, x + 5, z + 9, 1.2f, c); }
            else block(x, z, 12, 11, 5 + rand() % 7, c, awn);
            lamp(x + 14.5f, z + 14.5f);
        }
}
static void express(void) {
    unsigned concrete = RGB(185,185,195), red = RGB(200,55,55), steel = RGB(90,100,120);
    arena(RGB(140,140,150), RGB(120,130,110), 20, RGB(100,100,110));
    walls(RGB(150,155,170), 3);
    flat(66, 15, 78, 129, 0.03f, RGB(85,75,72));
    model(0, 0, 0);
    for (int z = 16; z < 129; z += 2) box(72, 0.05f, z, 3.2f, 0.04f, 0.3f, RGB(95,65,45));
    box(70.2f, 0.12f, 72, 0.08f, 0.07f, 57, RGB(200,205,215)); box(73.8f, 0.12f, 72, 0.08f, 0.07f, 57, RGB(200,205,215));
    for (int s = 0; s < 2; s++) {
        int x = s ? 78 : 56;
        slab(x, 24, x + 10, 120, 0.5f, concrete);
        flat(s ? 78.2f : 65.3f, 24, s ? 78.7f : 65.8f, 120, 0.53f, RGB(250,200,40));
        for (int z = 28; z < 118; z += 9) {
            slab(x + 4, z, x + 5, z + 1, 4.5f, steel);
            model(0, 0, 0); box(x + 5, 4.65f, z + 0.5f, 5.2f, 0.12f, 3.4f, z % 2 ? red : RGB(235,235,240));
            box(x + 4.5f, 3.6f, z + 0.5f, 0.9f, 0.3f, 0.08f, RGB(30,40,70)); box(x + 4.5f, 3.6f, z + 0.6f, 0.7f, 0.06f, 0.01f, RGB(255,190,50));
        }
        block(s ? 96 : 34, 30, 14, 20, 9, RGB(220,205,185), red); house(s ? 96 : 34, 62, 14, 18, RGB(205,215,225), steel);
        block(s ? 96 : 34, 94, 14, 22, 7, RGB(180,120,100), steel);
        for (int z = 20; z < 120; z += 14) { stall(s ? 116 : 20, z, red); crate(s ? 90 : 52, z + 6); }
    }
    for (int i = 0; i < 7; i++) { slab(53, 63 + i, 56, 64 + i, 0.5f * (i + 1), steel); slab(88, 63 + i, 91, 64 + i, 0.5f * (i + 1), steel); }
    slab(53, 70, 56, 74, 3.5f, steel); slab(88, 70, 91, 74, 3.5f, steel);
    roof(56, 70, 88, 74, 3.5f);                                               /* footbridge */
    model(0, 0, 0);
    box(72, 3.36f, 72, 16, 0.12f, 2, concrete);
    for (int x = 56; x <= 88; x += 2) { box(x, 4.0f, 70.1f, 0.05f, 0.5f, 0.05f, steel); box(x, 4.0f, 73.9f, 0.05f, 0.5f, 0.05f, steel); }
    box(72, 4.5f, 70.1f, 16, 0.05f, 0.05f, red); box(72, 4.5f, 73.9f, 16, 0.05f, 0.05f, red);
    addChest(72, 3.5f, 72); addChest(41, 0, 59); addChest(103, 0, 88);
}
static void mission(void) {
    unsigned cream = RGB(238,222,190), terra = RGB(205,125,85);
    arena(RGB(175,150,120), RGB(120,140,90), 30, RGB(140,120,95));
    walls(terra, 3);
    town(cream, RGB(225,175,130), RGB(185,60,50));
    block(60, 76, 16, 8, 9, cream, RGB(150,60,45));                           /* chapel and bell tower */
    block(58, 76, 4, 4, 17, terra, terra);
    model(0, 0, 0);
    box(60, 18.2f, 78, 2.4f, 0.3f, 2.4f, terra); box(60, 19.4f, 78, 0.6f, 0.8f, 0.6f, RGB(215,175,60));
    box(68, 11.2f, 80, 0.15f, 1.6f, 0.15f, RGB(240,240,235)); box(68, 11.9f, 80, 0.8f, 0.15f, 0.15f, RGB(240,240,235));
    drum(64, 62, 3, 0.8f, RGB(200,190,170)); flat(62, 60, 66, 64, 0.84f, RGB(60,180,220)); slab(64, 62, 65, 63, 2.4f, cream);
    addChest(72, 0, 66); addChest(56, 0, 74); addChest(110, 0, 110); addChest(20, 0, 110);
}
static void barrakett(void) {
    unsigned tan = RGB(215,180,125), mud = RGB(180,135,95);
    arena(RGB(190,155,105), RGB(175,140,95), 26, RGB(150,120,85));
    walls(mud, 3);
    town(tan, mud, RGB(40,140,120));
    for (int i = 0; i < 4; i++) { stall(60 + i * 4, 60, i & 1 ? RGB(210,60,70) : RGB(70,90,190)); stall(60 + i * 4, 78, RGB(240,170,40)); }
    slab(62, 68, 76, 71, 2.6f, RGB(215,190,60));                              /* broken-down bus */
    model(0, 0, 0);
    for (int i = 0; i < 6; i++) { box(63.5f + i * 2.2f, 1.8f, 67.94f, 0.8f, 0.45f, 0.02f, RGB(50,65,90)); }
    for (int i = 0; i < 4; i++) box(64 + (i % 2) * 10, 0.5f, i < 2 ? 67.9f : 71.1f, 0.55f, 0.55f, 0.12f, RGB(30,28,34));
    for (int z = 40; z < 110; z += 18)                                        /* laundry and banners */
        for (int i = 0; i < 10; i++) box(34.5f + i * 0.55f, 4.4f - (i % 3) * 0.05f, z, 0.22f, 0.4f, 0.02f, i % 3 ? RGB(230,230,240) : RGB(200,70,90));
    addChest(68, 0, 74); addChest(20, 0, 20); addChest(122, 0, 20); addChest(72, 0, 118);
}
/* small debris and cracks so open ground never looks bare */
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
static void litter(int lo, int hi, int n) {
    model(0, 0, 0);
    for (int i = 0; i < n; i++) {
        int x = lo + rand() % (hi - lo), z = lo + rand() % (hi - lo);
        if (height[x][z] > 0) continue;
        float fx = x + (rand() % 90) * 0.01f, fz = z + (rand() % 90) * 0.01f;
        if (i % 4) box(fx, 0.03f, fz, 0.04f + (rand() % 10) * 0.012f, 0.035f, 0.04f + (rand() % 7) * 0.01f,
                       i % 9 == 1 ? RGB(225,220,200) : RGB(100 + i % 60, 90 + i % 50, 80 + i % 40));
        else flat(fx, fz, fx + 0.7f + (i % 3) * 0.4f, fz + 0.05f, 0.045f, RGB(65,55,60));
    }
}
static void desert(void) {
    unsigned tan = RGB(200,170,120), olive = RGB(105,112,75), hesco = RGB(165,140,100);
    arena(RGB(200,166,112), RGB(188,150,98), 28, RGB(145,130,80));
    walls(hesco, 3); ring(tan, olive);
    flat(36, 58, 108, 64, 0.03f, RGB(140,118,88));
    for (int i = 60; i < 85; i++)
        for (int j = 60; j < 85; j++)
            if ((i-71.5f)*(i-71.5f) + (j-71.5f)*(j-71.5f) < 100) height[i][j] = 9;
    int start = nv;
    model(72, 72, 0);
    for (int i = 0; i < 20; i++) {                                               /* concrete plinth */
        float a = i * PI / 10, b = a + PI / 10;
        float p[4][3] = {{cosf(a)*10,0,sinf(a)*10}, {cosf(b)*10,0,sinf(b)*10}, {cosf(b)*10,2.2f,sinf(b)*10}, {cosf(a)*10,2.2f,sinf(a)*10}};
        quad(p[0], p[1], p[2], p[3], shade(RGB(150,140,125), 0.8f - 0.2f * cosf(a)));
    }
    for (int k = 0; k < 6; k++)                                                  /* faceted geodesic shell */
        for (int i = 0; i < 20; i++) {
            float v[4][3];
            for (int c = 0; c < 4; c++) {
                int ring = k + (c > 1);
                float a = (i + (c & 1) + ring * 0.5f) * PI / 10, e = ring * PI / 13;
                v[c][0] = cosf(a) * cosf(e) * 9.8f; v[c][1] = 2.2f + sinf(e) * 9.8f; v[c][2] = sinf(a) * cosf(e) * 9.8f;
            }
            float l = 0.82f - 0.18f * cosf(i * PI / 10) + k * 0.025f;
            static const int t[6] = {0,1,2,1,3,2};
            for (int n = 0; n < 6; n++)
                local(v[t[n]][0], v[t[n]][1], v[t[n]][2], shade(RGB(240,238,228), l - (n > 2) * 0.09f));
        }
    cast(buf, start, nv, shad, &shadN, 90000, 0);
    house(42, 44, 16, 11, tan, olive);                                           /* offices */
    house(90, 86, 14, 12, tan, RGB(130,100,75));                                 /* barracks */
    slab(88, 44, 104, 52, 2.5f, olive);                                          /* loading dock */
    for (int i = 0; i < 5; i++) slab(83 + i, 46, 84 + i, 50, 0.5f * (i + 1), tan);
    slab(98, 62, 104, 65, 2.6f, RGB(70,105,120)); slab(96, 72, 99, 78, 2.6f, RGB(150,70,55));
    slab(44, 66, 50, 69, 2.6f, RGB(150,70,55));
    for (int i = 0; i < 6; i++) slab(62 + i * 4, 54, 64 + i * 4, 55, 1.1f, hesco);
    for (int i = 0; i < 4; i++) { slab(56, 72 + i * 5, 57, 75 + i * 5, 1.1f, hesco); drum(40 + i % 2 * 2, 96 + i, 1, 1.4f, RGB(165,70,45)); }
    crate(66, 92); crate(80, 96); crate(92, 70);
    flat(44, 88, 56, 100, 0.04f, RGB(80,80,88)); flat(46, 93.6f, 54, 94.4f, 0.05f, RGB(250,220,80));  /* helipad */
    car(64, 46, olive); car(84, 92, tan);
    addChest(50, 0, 49); addChest(97, 0, 92); addChest(96, 2.5f, 48); addChest(72, 0, 99); addChest(40, 0, 80);
}
static void terminal(void) {    /* airport: check-in hall, security, parked jet */
    unsigned white = RGB(215,220,230), blue = RGB(50,90,160), grey = RGB(120,125,140);
    arena(RGB(148,150,162), RGB(120,160,100), 14, RGB(125,125,135));
    flat(-144, 112, 288, 138, 0.03f, RGB(70,72,82));                     /* runway */
    for (int x = -140; x < 280; x += 9) flat(x, 124.6f, x + 4, 125.4f, 0.045f, RGB(245,245,245));
    flat(-144, 113, 288, 113.5f, 0.045f, RGB(250,205,60)); flat(-144, 136, 288, 136.5f, 0.045f, RGB(250,205,60));
    jet(8, 125); jet(96, 124); jet(10, 16); jet(52, 18);
    climb(2, 46, 16, RGB(205,210,220));                                  /* control tower */
    model(0, 0, 0); box(18, 19.5f, 62, 0.3f, 3, 0.3f, RGB(230,60,60));
    for (int h = 0; h < 2; h++) {                                        /* hangars, open to the west */
        int z = 8 + h * 32;
        slab(112, z, 140, z + 1, 7, grey); slab(112, z + 25, 140, z + 26, 7, grey); slab(139, z + 1, 140, z + 25, 7, grey);
        model(0, 0, 0); box(126, 7.3f, z + 13, 14.5f, 0.3f, 13.5f, blue); roof(112, z, 140, z + 26, 7.6f);
        crate(128, z + 6); crate(132, z + 17); addChest(136, 0, z + 12);
    }
    model(0, 0, 0);
    for (int x = 2; x < 144; x += 6) { box(x, 0.2f, 112.5f, 0.12f, 0.2f, 0.12f, RGB(80,170,255)); box(x, 0.2f, 137.5f, 0.12f, 0.2f, 0.12f, RGB(255,180,60)); }
    for (int i = 0; i < 4; i++) {                                        /* baggage train */
        slab(44 + i * 3, 100, 46 + i * 3, 101, 0.9f, i ? RGB(150,155,170) : RGB(250,190,40));
        model(0, 0, 0); box(45 + i * 3, 1.15f, 100.5f, 0.7f, 0.25f, 0.4f, i & 1 ? RGB(170,60,60) : RGB(60,80,140));
    }
    slab(72, 71, 79, 72, 0.1f, grey); model(0, 0, 0); box(72, 4.6f, 71.8f, 5, 1, 0.1f, RGB(25,30,50));   /* departures board */
    for (int i = 0; i < 15; i++) box(68.5f + (i % 3) * 3.3f, 5.3f - (i / 3) * 0.35f, 71.65f, 1.2f, 0.07f, 0.02f, i % 4 ? RGB(255,200,60) : RGB(90,230,120));
    drum(120, 92, 4, 6, white); drum(132, 92, 4, 6, white);
    for (int i = 0; i < 14; i++) slab(10 + (i % 7) * 4, 92 + (i / 7) * 8, 12 + (i % 7) * 4, 95 + (i / 7) * 8, 1.6f, i % 3 ? blue : RGB(230,150,40));
    car(34, 36, RGB(240,190,40)); car(104, 104, white);
    addChest(40, 0, 16); addChest(100, 0, 20); addChest(50, 0, 125); addChest(30, 0, 104);
    slab(41, 72, 58, 73, 3.4f, white); slab(62, 72, 80, 73, 3.4f, white); slab(84, 72, 103, 73, 3.4f, white);  /* glass front */
    model(0, 0, 0);
    for (int x = 43; x < 102; x += 3) box(x, 2, 72, 1, 0.8f, 0.05f, RGB(110,190,225));
    for (int x = 48; x < 100; x += 12) { slab(x, 50, x+1, 51, 6, white); slab(x, 63, x+1, 64, 6, white);
        model(0, 0, 0); box(x + 0.5f, 6.1f, 57, 0.3f, 0.2f, 15, grey); }
    for (int i = 0; i < 4; i++) slab(46 + i*8, 44, 51 + i*8, 46, 1.1f, blue);                 /* check-in */
    for (int x = 58; x < 86; x += 6) { slab(x, 67, x+1, 68, 2.4f, grey); slab(x+2, 67, x+3, 68, 2.4f, grey);
        model(0, 0, 0); box(x + 1.5f, 2.5f, 67.5f, 1.5f, 0.15f, 0.4f, grey); }                /* scanners */
    /* Burger King style shop */
    house(88, 52, 14, 12, RGB(220,40,40), RGB(240,200,40));
    model(0, 0, 0);
    box(95, 2.2f, 58, 3.5f, 0.8f, 0.15f, RGB(255,220,40));   /* sign */
    box(95, 2.8f, 58, 2.8f, 0.4f, 0.1f, RGB(200,30,30));
    house(88, 52, 14, 12, RGB(220,40,40), RGB(240,200,40));                                              /* shop */
    for (int i = 0; i < 6; i++) slab(46 + (i%3)*5, 56 + (i/3)*4, 49 + (i%3)*5, 57 + (i/3)*4, 0.6f, RGB(60,60,80));
    slab(52, 86, 88, 87, 3.6f, white); slab(52, 90, 70, 91, 3.6f, white); slab(74, 90, 88, 91, 3.6f, white); /* jet */
    model(0, 0, 0);
    flat(52, 87, 88, 90, 0.05f, RGB(50,60,100));
    box(70, 3.75f, 88.5f, 18, 0.2f, 2.5f, white);
    for (int x = 55; x < 87; x += 3) { box(x, 2.3f, 85.97f, 0.5f, 0.45f, 0.03f, blue); if (x < 69 || x > 75) box(x, 2.3f, 91.03f, 0.5f, 0.45f, 0.03f, blue); }
    box(89.5f, 2, 88.5f, 1.5f, 1.4f, 1.8f, white); box(92, 1.8f, 88.5f, 1, 0.8f, 1, grey);    /* nose */
    box(49, 5.5f, 88.5f, 2, 2.6f, 0.2f, blue);                                                /* tail fin */
    box(66, 1.7f, 81, 3, 0.12f, 5, white); box(66, 1.2f, 80, 0.8f, 0.5f, 1.4f, grey);         /* wing, engine */
    car(46, 78, RGB(240,190,40)); car(94, 92, RGB(240,190,40));
    addChest(47, 0, 48); addChest(97, 0, 58); addChest(56, 0, 88.5f); addChest(84, 0, 88.5f); addChest(95, 0, 68);
}
static void nuketown(void) {    /* two houses facing off across a street */
    unsigned green = RGB(120,185,130), yellow = RGB(240,205,90), fence = RGB(235,230,215);
    arena(RGB(112,162,84), RGB(100,150,80), 20, RGB(75,135,60));
    flat(-144, 64, 41, 80, 0.03f, RGB(80,80,92)); flat(103, 64, 288, 80, 0.03f, RGB(80,80,92));
    for (int x = -140; x < 280; x += 6) if (x < 40 || x > 102) flat(x, 71.8f, x + 3, 72.2f, 0.04f, RGB(250,215,90));
    for (int i = 0; i < 4; i++) {                                        /* the neighbours */
        static const unsigned paint[4] = {RGB(130,175,215), RGB(225,140,130), RGB(235,225,205), RGB(175,150,200)};
        int x = i & 1 ? 116 : 10, z = i < 2 ? 46 : 86;
        house(x, z, 18, 12, paint[i], RGB(95,85,100)); addChest(x + 9, 0, z + 6);
        house(i & 1 ? 100 : 26, i < 2 ? 12 : 120, 16, 11, paint[3 - i], RGB(120,80,65));
    }
    climb(112, 4, 9, RGB(215,195,165)); climb(4, 108, 8, RGB(190,120,100));
    for (int i = 0; i < 32; i++) {                                       /* trees and hedges */
        int t = 3 + i * 41 % 136, side = i % 4;
        int x = side == 0 ? 3 : (side == 1 ? 140 : t), z = side == 2 ? 3 : (side == 3 ? 140 : t);
        if (height[x][z] == 0 && (z < 62 || z > 82)) tree(x, z);
    }
    for (int x = 46; x < 98; x += 10) { tree(x, 30); tree(x + 3, 112); slab(x, 36, x + 7, 37, 1, fence); slab(x, 106, x + 7, 107, 1, fence); }
    model(0, 0, 0);
    for (int i = 0; i < 144; i += 4) { flat(i, 0, i + 2, 62, 0.012f, RGB(122,176,90)); flat(i, 82, i + 2, 144, 0.012f, RGB(122,176,90)); }  /* mown lawn */
    flat(0, 62, 144, 64, 0.035f, RGB(195,190,185)); flat(0, 80, 144, 82, 0.035f, RGB(195,190,185));               /* pavements */
    for (int x = 42; x < 104; x++) if (x % 16 > 3) for (int k = 0; k < 2; k++) {                                   /* picket fences */
        float z = k ? 83 : 61; box(x + 0.5f, 0.5f, z, 0.09f, 0.5f, 0.04f, fence); box(x + 0.5f, 0.65f, z, 0.5f, 0.05f, 0.03f, fence); }
    for (int i = 0; i < 4; i++) { float x = 63 + i * 3.4f; box(x, 0.38f, 67.8f, 0.45f, 0.45f, 0.18f, RGB(28,26,34)); box(x, 0.38f, 71.2f, 0.45f, 0.45f, 0.18f, RGB(28,26,34)); }
    for (int k = 0; k < 2; k++) { float z = k ? 71.05f : 67.95f;                                                   /* bus stripes */
        box(70.5f, 1.25f, z, 6.5f, 0.07f, 0.02f, RGB(30,30,35)); box(70.5f, 0.8f, z, 6.5f, 0.05f, 0.02f, RGB(30,30,35)); }
    box(77.02f, 1.3f, 69.5f, 0.03f, 0.35f, 1.3f, RGB(90,150,200)); box(63.8f, 1.9f, 71.3f, 0.35f, 0.35f, 0.04f, RGB(215,35,40));
    for (int i = 0; i < 5; i++) box(70.5f + i * 2, 1.3f, 73.95f, 0.05f, 1.2f, 0.03f, RGB(130,130,145));             /* truck ribs */
    for (int i = 0; i < 4; i++) { float x = 71 + i * 3.6f; box(x, 0.45f, 74, 0.5f, 0.5f, 0.2f, RGB(28,26,34)); box(x, 0.45f, 77, 0.5f, 0.5f, 0.2f, RGB(28,26,34)); }
    for (int i = 0; i < 8; i++) { float x = 46 + i * 7.5f, z = i & 1 ? 81.3f : 62.7f;                              /* mailboxes, lamps */
        box(x, 0.5f, z, 0.06f, 0.5f, 0.06f, RGB(110,80,55)); box(x, 1.1f, z, 0.2f, 0.15f, 0.3f, i & 2 ? RGB(60,100,180) : RGB(200,50,50));
        box(x + 3, 2.2f, z, 0.07f, 2.2f, 0.07f, RGB(60,60,70)); box(x + 3, 4.45f, z, 0.25f, 0.18f, 0.25f, RGB(255,235,170)); }
    for (int i = 0; i < 220; i++) { float x = 42 + rand() % 600 * 0.1f, z = i & 1 ? 38 + rand() % 60 * 0.1f : 102 + rand() % 35 * 0.1f;
        box(x, 0.18f, z, 0.03f, 0.18f, 0.03f, RGB(70,140,60)); box(x, 0.4f, z, 0.1f, 0.07f, 0.1f, i % 3 ? RGB(255,215,70) : RGB(240,90,140)); }
    car(20, 72, RGB(235,235,240)); car(128, 72, RGB(60,160,110));
    addChest(72, 0, 20); addChest(72, 0, 126);
    model(0, 0, 0);
    flat(41, 64, 103, 80, 0.03f, RGB(80,80,92));
    for (int x = 44; x < 102; x += 6) flat(x, 71.8f, x+3, 72.2f, 0.04f, RGB(250,215,90));
    house(58, 45, 20, 13, green, RGB(90,90,105));
    house(66, 86, 20, 13, yellow, RGB(150,80,60));
    for (int i = 0; i < 6; i++) { slab(78, 58 - i, 81, 59 - i, 0.5f * (i+1), fence); slab(63, 86 + i, 66, 87 + i, 0.5f * (i+1), fence); }
    slab(78, 45, 84, 53, 3, RGB(160,120,85)); slab(60, 91, 66, 99, 3, RGB(160,120,85));       /* rooftop decks */
    slab(64, 68, 75, 71, 2.8f, RGB(245,195,40));                                              /* school bus */
    slab(75, 68, 77, 71, 1.8f, RGB(245,195,40));
    model(0, 0, 0);
    for (int x = 65; x < 74; x += 2) { box(x + 0.5f, 2.1f, 67.97f, 0.7f, 0.4f, 0.03f, RGB(90,150,200)); box(x + 0.5f, 2.1f, 71.03f, 0.7f, 0.4f, 0.03f, RGB(90,150,200)); }
    slab(70, 74, 80, 77, 2.6f, RGB(200,200,210)); slab(80, 74, 83, 77, 2, RGB(190,50,45));    /* truck */
    for (int i = 0; i < 4; i++) { slab(48, 44 + i*5, 49, 47 + i*5, 1, fence); slab(96, 82 + i*5, 97, 85 + i*5, 1, fence); }
    slab(92, 46, 97, 51, 2.6f, RGB(150,100,70)); slab(46, 92, 51, 97, 2.6f, RGB(150,100,70));  /* sheds */
    slab(52, 62, 53, 63, 3, RGB(120,90,60));                                                  /* town sign */
    model(0, 0, 0); box(52.5f, 3.6f, 62.5f, 1.8f, 0.8f, 0.1f, RGB(245,240,220));
    car(50, 72, RGB(70,150,215)); car(92, 66, RGB(215,60,60));
    crate(88, 58); crate(54, 82);
    addChest(68, 0, 52); addChest(76, 0, 93); addChest(81, 3, 48); addChest(63, 3, 96); addChest(94.5f, 0, 54);
}
static void pine(float x, float z, float sc) {
    float y = (x > 0 && x < 144) ? snowY(x, z) : snowY(x, z) - 0.5f;
    model(x, z, 0); oy = y;
    box(0, 0.6f * sc, 0, 0.18f * sc, 0.6f * sc, 0.18f * sc, RGB(100,70,50));
    for (int k = 0; k < 3; k++) {
        float r = (1.7f - k * 0.4f) * sc, b = (1 + k * 1.1f) * sc;
        for (int i = 0; i < 7; i++) {
            float a = i * 2 * PI / 7, c = a + 2 * PI / 7;
            local(cosf(a)*r, b, sinf(a)*r, shade(RGB(40,105,85), 0.8f + 0.04f * i)); local(cosf(c)*r, b, sinf(c)*r, RGB(45,115,90));
            local(0, b + 1.7f * sc, 0, RGB(215,238,245));
        }
    }
}
static void resort(void) {
    for (float x = -102; x < 240; x += 6)
        for (float z = -18; z < 624; z += 6) {
            static const int o[6][2] = {{0,0},{1,0},{1,1},{0,0},{1,1},{0,1}};
            for (int k = 0; k < 6; k++) {
                float a = x + o[k][0] * 6, b = z + o[k][1] * 6, y = snowY(a, b);
                float l = (fabsf(a - piste(b)) < 17 ? 0.99f : 0.9f) - (snowY(a, b + 2) - y) * 0.11f + sinf(a * 0.7f + b) * 0.02f;
                add(a, y, b, shade(RGB(232,240,255), fminf(1, l)));
            }
        }
    for (int i = -10; i < 24; i++)
        for (int k = 2; k < 62; k++) { float x, z; if (treeAt(i, k, &x, &z)) pine(x, z, 1.1f); }
    model(0, 0, 0);
    for (int z = 50; z < 580; z += 16)
        for (int s = -1; s <= 1; s += 2) {
            float x = piste(z) + s * 12, y = snowY(x, z);
            box(x, y + 0.9f, z, 0.06f, 0.9f, 0.06f, RGB(40,40,50)); box(x + 0.4f, y + 1.6f, z, 0.35f, 0.22f, 0.02f, s < 0 ? RGB(230,40,60) : RGB(40,110,230));
        }
    for (int z = 16; z <= 596; z += 29) {
        float y = snowY(150, z);
        box(150, y + 3, z, 0.3f, 3, 0.3f, RGB(110,120,140)); box(150, y + 6, z, 1.4f, 0.14f, 0.22f, RGB(220,60,60));
    }
    for (int i = 0; i < 14; i++) {
        float x = -260 + i * 46, h = 250 + (i * 37 % 60), z = 760;
        local(x - 50, 0, z, RGB(105,130,175)); local(x + 50, 0, z, RGB(125,150,195)); local(x, h, z, RGB(200,215,240));
    }
    house(30, 6, 14, 10, RGB(150,95,60), RGB(235,240,250)); house(92, 6, 14, 10, RGB(140,70,55), RGB(235,240,250));
}

/* ---------- more classic-style arenas (original layouts) ---------- */
static void steps(int x, int z, float h, unsigned c) {        /* stairs rising toward +Z */
    for (int i = 0; i * 0.5f < h; i++) slab(x, z + i, x + 3, z + i + 1, 0.5f * (i + 1), c);
}
static void rust(void) {
    unsigned steel = RGB(150,95,70), dark = RGB(105,75,65);
    arena(RGB(190,140,95), RGB(175,128,85), 24, RGB(130,105,75));
    walls(RGB(140,100,75), 3); ring(RGB(180,135,100), RGB(175,75,55));
    slab(66, 66, 78, 78, 4, steel); steps(69, 58, 4, dark);
    for (int i = 0; i < 4; i++) { slab(66 + (i & 1) * 11, 66 + (i >> 1) * 11, 67 + (i & 1) * 11, 67 + (i >> 1) * 11, 11, dark); }
    model(0, 0, 0); box(72, 11.2f, 72, 6.5f, 0.25f, 6.5f, steel); box(72, 15, 72, 0.3f, 4, 0.3f, RGB(220,70,50));
    drum(52, 90, 5, 6, RGB(175,110,70)); drum(92, 52, 4, 5, RGB(190,185,170)); drum(94, 92, 3, 4, steel);
    slab(46, 58, 56, 61, 2.6f, RGB(70,110,120)); slab(86, 74, 89, 84, 2.6f, RGB(160,60,50)); slab(48, 44, 51, 52, 2.6f, RGB(190,150,60));
    for (int i = 0; i < 6; i++) crate(58 + i * 7, i & 1 ? 48 : 96);
    addChest(72, 4, 72); addChest(44, 0, 104); addChest(100, 0, 42);
}
static void highrise(void) {
    unsigned concrete = RGB(150,155,170), glass = RGB(80,120,170), yellow = RGB(240,190,40);
    flat(14, 14, 130, 130, 0, concrete);
    model(0, 0, 0);
    box(72, -30.2f, 72, 59, 30, 59, glass);                     /* the tower we stand on */
    for (int i = 0; i < 26; i++) {
        float a = i * 2 * PI / 26, h = 18 + (i * 29 % 30);
        box(72 + cosf(a) * 130, h - 60, 72 + sinf(a) * 130, 7, h, 7, i & 1 ? RGB(110,125,160) : RGB(140,120,150));
    }
    walls(RGB(190,195,205), 1.6f); ring(RGB(205,212,225), RGB(60,130,170));
    house(46, 42, 18, 12, RGB(215,220,228), glass); house(80, 92, 18, 12, RGB(215,220,228), RGB(170,90,70));
    slab(64, 68, 80, 76, 2.5f, concrete); steps(70, 63, 2.5f, concrete);
    slab(88, 46, 90, 48, 14, yellow); model(0, 0, 0); box(76, 14.3f, 47, 18, 0.35f, 0.6f, yellow); box(62, 11, 47, 0.04f, 3, 0.04f, RGB(40,40,45));
    flat(46, 90, 58, 102, 0.04f, RGB(70,75,85)); flat(48, 95.6f, 56, 96.4f, 0.05f, yellow);
    for (int i = 0; i < 5; i++) { slab(44 + i * 12, 82, 47 + i * 12, 84, 1.2f, RGB(120,130,140)); crate(98 - i * 9, 58); }
    addChest(72, 2.5f, 73); addChest(43, 0, 105); addChest(102, 0, 40);
}
static void hijacked(void) {
    unsigned white = RGB(238,240,245), wood = RGB(170,120,75), navy = RGB(35,55,95);
    flat(-200, -200, 340, 340, -5, RGB(35,110,150));
    flat(56, 36, 89, 109, 0, wood);
    for (int z = 38; z < 108; z += 2) flat(56, z, 89, z + 0.08f, 0.02f, RGB(120,80,50));
    model(0, 0, 0); box(72.5f, -2.7f, 72.5f, 16.5f, 2.55f, 36.5f, white); box(72.5f, -1.4f, 72.5f, 16.6f, 0.3f, 36.6f, navy);
    float a[3] = {56, -0.1f, 109}, b[3] = {89, -0.1f, 109}, c[3] = {72.5f, -0.1f, 126}; quad(a, b, c, c, white);
    slab(55, 36, 56, 109, 1.6f, white); slab(89, 36, 90, 109, 1.6f, white); slab(56, 35, 89, 36, 1.6f, white); slab(56, 109, 89, 110, 1.6f, white);
    house(63, 62, 18, 14, white, navy);
    slab(64, 84, 81, 96, 2.5f, white); steps(58, 84, 2.5f, wood); slab(58, 89, 64, 92, 2.5f, wood);
    flat(66, 44, 79, 53, 0.05f, white); flat(67, 45, 78, 52, 0.07f, RGB(40,190,225));
    model(0, 0, 0); box(72, 8, 86, 0.25f, 5.5f, 0.25f, white); box(72, 12, 86, 3, 0.1f, 0.1f, white);
    for (int i = 0; i < 4; i++) { crate(59 + (i & 1) * 25, 56 + (i >> 1) * 24); slab(61 + (i & 1) * 18, 99, 64 + (i & 1) * 18, 101, 1.1f, navy); }
    addChest(72, 2.5f, 92); addChest(59, 0, 39); addChest(85, 0, 106);
}
static struct { float x, z; int live; } keg[24], pad_[8];
static int kegN, padN;
static void toys(int m) {                     /* scatter them on open ground */
    kegN = padN = 0;
    if (m == 4) return;
    int lo = m == 7 ? 58 : 22, span = m == 7 ? 28 : 100;
    for (int tries = 0; tries < 3000 && (kegN < 20 || padN < 7); tries++) {
        int x = lo + rand() % span, z = (m == 7 ? 40 : lo) + rand() % (m == 7 ? 64 : span);
        if (height[x][z] > 0 || height[x+1][z] > 0 || height[x-1][z] > 0 || height[x][z+1] > 0 || height[x][z-1] > 0) continue;
        if ((x-72)*(x-72) + (z-52)*(z-52) < 64 || (m == 8 && x > 65 && x < 79)) continue;
        if (kegN < 20) { keg[kegN].x = x + 0.5f; keg[kegN].z = z + 0.5f; keg[kegN++].live = 1; height[x][z] = 1.2f; }
        else { pad_[padN].x = x + 0.5f; pad_[padN++].z = z + 0.5f; }
    }
}
static int map;                                   /* 0 Miami 1 desert 2 terminal 3 nuketown */
static float startX = 52, startZ = 52;
static int worldN;
static void load(int m, GLuint vbo) {
    map = mapId = m; memset(height, 0, sizeof(height)); memset(roofH, 0, sizeof(roofH)); probe = 0;
    buf = sbuf; cap = 420000; nv = shadN = spillN = chestN = liftN = carN = planeN = 0; memset(isBike, 0, sizeof(isBike));
    minX = 0.5f; clubX = clubZ = -1000; srand(7);
    startX = m == 8 ? 60 : m == 4 ? piste(590) : (m == 1 || m > 4 ? 72 : 52); startZ = m == 0 ? 52 : (m == 1 ? 50 : (m == 2 ? 53 : (m == 3 ? 61 : (m == 4 ? 590 : 50))));
    if (m == 0) { minX = -13.5f; city(); } else if (m == 1) desert(); else if (m == 2) terminal(); else if (m == 3) nuketown(); else if (m == 4) resort();
    else if (m == 5) rust(); else if (m == 6) highrise(); else if (m == 7) hijacked(); else if (m == 8) express(); else if (m == 9) mission(); else if (m == 10) barrakett(); else neonalley();
    if (m != 4 && m != 7) litter(16, 128, 900);
    static const float bikes[11][2] = {{47,55},{66,52},{40,100},{44,76},{77,10},{60,44},{0,0},{0,0},{92,26},{74,40},{74,40}};
    if ((m < 6 || m > 7) && m != 4 && m != 11) { addBike(bikes[m][0], bikes[m][1]); addBike(bikes[m][0] + (m == 4 ? -12 : 2), bikes[m][1]); }
    toys(m);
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
    static const unsigned SKY[12][4] = {{RGB(255,150,110), RGB(240,90,150), RGB(95,45,135), RGB(30,18,70)},
        {RGB(240,205,150), RGB(215,195,170), RGB(120,165,210), RGB(70,115,185)},
        {RGB(205,215,230), RGB(170,195,230), RGB(105,145,205), RGB(60,95,165)},
        {RGB(255,215,170), RGB(185,215,245), RGB(100,165,235), RGB(50,110,200)},
        {RGB(220,235,250), RGB(160,200,245), RGB(80,140,225), RGB(35,85,185)},
        {RGB(250,190,130), RGB(235,140,100), RGB(150,90,130), RGB(70,50,100)},
        {RGB(215,225,240), RGB(170,190,220), RGB(100,130,185), RGB(55,80,140)},
        {RGB(200,240,255), RGB(130,200,250), RGB(60,140,230), RGB(25,80,180)},
        {RGB(225,230,240), RGB(180,195,220), RGB(120,145,190), RGB(75,100,155)},
        {RGB(255,200,140), RGB(245,150,110), RGB(120,110,180), RGB(50,60,120)},
        {RGB(255,225,170), RGB(215,200,180), RGB(120,170,220), RGB(60,110,190)},
        {RGB(70,30,90), RGB(34,18,60), RGB(10,8,30), RGB(3,3,12)}};
    static const unsigned red[4] = {RGB(255,70,50), RGB(170,20,45), RGB(70,5,40), RGB(20,0,20)};
    const unsigned *C = blood ? red : SKY[map];
    model(px, pz, 0); oy = mapId == 4 ? snowY(px, pz) - 15 : 0;
    for (int i = 0; i < 16; i++)
        for (int k = 0; k < 3; k++) {
            float a = i * PI / 8, b = a + PI / 8;
            float p[4][3] = {{cosf(a)*200, Y[k], sinf(a)*200}, {cosf(b)*200, Y[k], sinf(b)*200},
                             {cosf(b)*200, Y[k+1], sinf(b)*200}, {cosf(a)*200, Y[k+1], sinf(a)*200}};
            const int o[6] = {0,1,2,0,2,3};
            for (int v = 0; v < 6; v++)
                local(p[o[v]][0], p[o[v]][1], p[o[v]][2], C[o[v] < 2 ? k : k + 1]);
        }
    for (int i = 0; i < (map ? 0 : 70); i++)        /* stars */
        { float a = i * 2.4f, y = 90 + i * 37 % 60, q = 0.35f + (i % 3) * 0.15f, x = cosf(a) * 190, z = sinf(a) * 190;
          local(x - q, y, z, RGB(235,225,255)); local(x + q, y, z, RGB(235,225,255)); local(x, y + q * 2, z, RGB(235,225,255)); }
    for (int i = 0; i < (map == 11 ? 0 : 14); i++) {   /* soft streaked clouds */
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
    if (mapId == 4) {
        float tx, tz, g = snowY(x, z);
        if (x > 1 && z > 1 && x < 143 && z < 143 && height[(int)x][(int)z] > 0) return height[(int)x][(int)z];
        if (x < -96 || x > 238 || z < 2 || z > 610) return g + 50;
        if (treeAt((int)floorf(x / 10), (int)floorf(z / 10), &tx, &tz) && (x-tx)*(x-tx) + (z-tz)*(z-tz) < 0.8f) return g + 4;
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
                z += (glam ? 0.062f : 0.05f) * bump;
                float n = fminf(1, fabsf(u) / 0.125f), neck = low + (1.49f - low) * n * n;
                float cleft = expf(-u*u / 0.00018f) * (y > 1.33f && y < 1.43f ? 1 : 0);
                float light = 0.86f + 0.2f * bump - 0.22f * cleft - (y < 1.34f ? 0.12f * bump : 0);
                unsigned col = ((y > neck || (bikini && y < 1.33f))) ? skin : wear;
                float r = (col & 255) * light, g = ((col >> 8) & 255) * light, bl = ((col >> 16) & 255) * light;
                c[k] = RGB(fminf(r,255), fminf(g,255), fminf(bl,255));
                p[k][0] = cx + u; p[k][1] = y; p[k][2] = z;
            }
            static const int o[6] = {0,1,2,0,2,3};
            for (int k = 0; k < 6; k++) local(p[o[k]][0], p[o[k]][1], p[o[k]][2], c[o[k]]);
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
    if (bikini) { wear = outfits[k % 4]; legs = skin; }
    if (mannequin) skin = wear = legs = shoes = hair = RGB(228,205,175);
    if (e->hit > 0) skin = wear = legs = RGB(255,255,255);
    float w = sinf(e->t * 7), x = sinf(e->t * 3.5f) * 0.05f, b = man ? 1.2f : 1;  /* build */
    model(e->x, e->z, e->yaw); oy = e->y;
    tall = (e->kind == 2 ? 1.22f : 1) * (e->hp > 0 ? 1 : fmaxf(0.08f, e->die / 0.6f));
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
    tube(x, 1.28f, 0.09f, man ? 0.2f : 0.155f, x, 1.46f, 0.11f, 0.2f * b, 0.68f, bikini ? skin : wear);
    if (bikini) tube(x, 1.355f, 0.1f, 0.18f, x, 1.395f, 0.102f, 0.19f, 0.69f, wear);   /* strap */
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
            ball(x + s * 0.25f * b, 1.49f, 0.11f, 0.068f * b, wear);                            /* shoulders */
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
    static const GLfloat fogs[12][4] = {{0.75f,0.32f,0.55f,1},{0.82f,0.72f,0.56f,1},{0.66f,0.73f,0.85f,1},{0.72f,0.82f,0.92f,1},{0.74f,0.83f,0.95f,1},{0.8f,0.55f,0.4f,1},{0.66f,0.73f,0.85f,1},{0.65f,0.83f,0.95f,1},{0.72f,0.75f,0.82f,1},{0.85f,0.6f,0.48f,1},{0.82f,0.75f,0.62f,1},{0.09f,0.05f,0.16f,1}};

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
                stampPlane(i, 0);
                plane[i].x = plane[i].hx; plane[i].z = plane[i].hz; plane[i].h = PI / 2; plane[i].y = plane[i].v = 0;
                stampPlane(i, 1);
            }
            streak = strikes = blood = 0; banner = 0; memset(part, 0, sizeof(part));
            for (int i = 0; i < kegN; i++) { keg[i].live = 1; height[(int)keg[i].x][(int)keg[i].z] = 1.2f; }
            riding = chair = 0; svx = svz = svy = 0;
            if (map == 4) { yaw = PI; pitch = 0; }
            fly = 0; hy = 0; hyaw = 0; ride = 0; shield = 0;
            hx = map == 0 ? -7 : (map == 1 ? 50 : (map == 2 ? 65 : -999)); hz = map == 0 ? 60 : (map == 1 ? 94 : 103); meds = 1; nades = 2; fuse = boom = 0; py = 0; lastWave = 1;
            mags[0] = 30; res[0] = 180; mags[1] = 40; res[1] = 240; mags[2] = 100; res[2] = 300; mags[3] = 20; res[3] = 80; mags[4] = 1; res[4] = 6;
            gun = paused = 0; hitT = 0; wave = 1; left = map == 4 ? 0 : 8; score = dead = restart = 0;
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
            int step = (hit & (SCE_CTRL_RIGHT | SCE_CTRL_DOWN)) ? 1 : (hit & (SCE_CTRL_LEFT | SCE_CTRL_UP)) ? 11 : 0;
            if (step) { pick = (pick + step) % 12; load(pick, vbo); restart = 1; play(S_CLICK); }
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
            if (ride <= 0 && drive < 0 && !fly && !riding && !chair) walk(&px, &pz, py, (-fx * ly - fz * lx) * sp * dt, (-fz * ly + fx * lx) * sp * dt);
            bob += (fabsf(lx) + fabsf(ly)) * sp * dt * 1.6f;
            probe = py;
            if (ride <= 0 && !fly && !riding && !chair && (hit & SCE_CTRL_CROSS) && py <= under(px, pz) + 0.01f) vy = 4.5f;
            vy -= 13 * dt; py += vy * dt;
            if (py <= under(px, pz)) { py = under(px, pz); vy = 0; }
            banner -= dt;
            if (strikes > 0 && (strikeT -= dt) <= 0) {          /* airstrike walks forward */
                float d = 8 + (7 - strikes) * 3.5f, x = px + fx * d + frand(3), z = pz + fz * d + frand(3);
                score += explode(x, floorAt(x, z) < 50 ? floorAt(x, z) + 0.3f : 0.3f, z, 6, 40);
                play(S_BOOM); strikes--; strikeT = 0.2f;
            }

            /* weather, snow spray and fireworks */
            if (map == 4) {
                for (int i = 0; i < 3; i++) emit(px + frand(18), py + 5 + frand(3), pz + frand(18), 1, 0.6f, RGB(230,240,255), 0.5f, 3, 0.025f);
                if (riding && fabsf(svx) + fabsf(svz) > 5 && py < snowY(px, pz) + 0.2f)
                    emit(px - sinf(yaw) * 1.2f, py + 0.2f, pz - cosf(yaw) * 1.2f, 4, 2.5f, RGB(210,230,255), 6, 0.5f, 0.07f);
            }
            if (map == 0 && (showT -= dt) <= 0) {
                static const unsigned fw[4] = {RGB(255,60,170), RGB(60,230,255), RGB(255,210,70), RGB(150,255,120)};
                emit(px + frand(55), 32 + frand(8), pz + frand(55), 70, 9, fw[rand() % 4], 3, 1.6f, 0.3f);
                showT = 1.6f + frand(0.8f);
            }
            blood = map != 4 && wave % 5 == 0;           /* every 5th round */

            for (int i = 0; i < kegN; i++) {         /* chain reactions */
                float dx = keg[i].x - boomX, dz = keg[i].z - boomZ;
                if (keg[i].live && boom > 0.15f && boom < 0.3f && dx * dx + dz * dz < 25) {
                    keg[i].live = 0; height[(int)keg[i].x][(int)keg[i].z] = 0;
                    score += explode(keg[i].x, 0.8f, keg[i].z, 6, 40); play(S_BOOM);
                }
            }
            for (int i = 0; i < padN; i++)           /* jump pads */
                if (drive < 0 && !fly && py < 0.3f && fabsf(px - pad_[i].x) < 0.9f && fabsf(pz - pad_[i].z) < 0.9f) { vy = 12; py = 0.35f; play(S_DING); }
            if (map == 8) {                          /* express train */
                float tz = fmodf(clockT * 26, 520) - 190;
                for (int i = 0; i < MAXZ; i++)
                    if (zed[i].hp > 0 && fabsf(zed[i].x - 72) < 2.3f && zed[i].z > tz && zed[i].z < tz + 75) { zed[i].hp = 0; zed[i].die = 0.6f; score += 60; }
                if (py < 2.5f && !fly && fabsf(px - 72) < 2.4f && pz > tz && pz < tz + 75) { health -= 45; px = 66; play(S_HURT); }
            }

            /* snow gear and chairlift */
            if (map == 4) {
                if (hit & SCE_CTRL_TRIANGLE) { gear = gear % 3 + 1; hit &= ~SCE_CTRL_TRIANGLE; play(S_CLICK); }
                if (chair) {
                    pz += 24 * dt; px = 151.2f; py = snowY(150, pz) + 2.6f; vy = 0;
                    if (pz > 590) { chair = 0; px = 135; py = snowY(px, pz); }
                    hit &= ~SCE_CTRL_SQUARE;
                } else if ((hit & SCE_CTRL_SQUARE) && fabsf(px - 150) < 6 && pz < 26) { chair = 1; riding = 0; pz = 16; hit &= ~SCE_CTRL_SQUARE; play(S_DING); }
                else if (hit & SCE_CTRL_SQUARE) { riding = !riding; svx = svz = svy = 0; hit &= ~SCE_CTRL_SQUARE; }
                if (riding) {
                    float gas = (pad.buttons & SCE_CTRL_RTRIGGER) ? 1 : 0, brake = (pad.buttons & SCE_CTRL_LTRIGGER) ? 1 : 0;
                    int air = py > snowY(px, pz) + 0.25f;
                    if (air) { spin += lx * 6 * dt; }
                    else {
                        yaw -= lx * (gear == 2 ? 2.5f : 2) * dt;
                        float sx = sinf(yaw), sz = cosf(yaw), v = svx * sx + svz * sz;
                        float slope = (snowY(px + sx, pz + sz) - snowY(px - sx, pz - sz)) / 2;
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
                    float g = snowY(px, pz), ny = py + svy * dt - 13 * dt * dt;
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
                        fly = 2; pn = i; stampPlane(i, 0); hit = 0; yaw = plane[i].h; break;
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
                    fly = 0; *v = *y = 0; stampPlane(pn, 1); engVol = 0; py = 2;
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
            } else if (map != 4 && drive < 0 && !fly && (pad.buttons & SCE_CTRL_RTRIGGER) && cool <= 0 && mags[gun] > 0) {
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
                for (int i = 0; i < kegN; i++)          /* shoot a red barrel */
                    if (keg[i].live && fabsf(px + dx*reach - keg[i].x) < 0.9f && fabsf(pz + dz*reach - keg[i].z) < 0.9f && 1.7f + py + dy*reach < 1.4f) {
                        keg[i].live = 0; height[(int)keg[i].x][(int)keg[i].z] = 0;
                        score += explode(keg[i].x, 0.8f, keg[i].z, 6, 40); play(S_BOOM);
                    }
                if (gun >= 3) {              /* RPG: big blast, ray gun: small splash */
                    float d = fmaxf(0, reach - 0.3f);
                    score += explode(px + dx * d, 1.7f + py + dy * d, pz + dz * d, gun == 4 ? 6 : 2, gun == 4 ? 30 : 3);
                    if (gun == 4) play(S_BOOM);
                }
                if (best && best->hp > 0) {
                    best->hp -= (head ? 3 : 1) * dmg[gun]; best->hit = 0.08f; marker = 0.12f;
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
            if (map != 4 && left == 0 && alive == 0) { wave++; left = 5 + wave * 3; spawnT = 5; res[0] += 90; res[1] += 120; res[2] += 100; res[3] += 20; res[4] += 2; }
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
        glFogf(GL_FOG_DENSITY, map == 11 ? 0.02f : (map ? 0.006f : 0.011f));
        float cx0 = map ? 72 : 52, cz0 = map ? 72 : 52, orbit = clockT * 0.15f;
        if (menu) gluLookAt(cx0 + sinf(orbit) * 55, 34, cz0 + cosf(orbit) * 55, cx0, 2, cz0, 0, 1, 0);
        else if (fly == 2) gluLookAt(px - sinf(yaw) * 30, py + 11, pz - cosf(yaw) * 30, px, py + 2, pz, 0, 1, 0);
        else if ((riding && gear != 3) || chair) gluLookAt(px - sinf(yaw) * 6, py + 3.2f, pz - cosf(yaw) * 6, px + sinf(yaw) * 3, py + 0.8f, pz + cosf(yaw) * 3, 0, 1, 0);
        else if (fly) gluLookAt(px - sinf(yaw) * 11, py + 5.5f, pz - cosf(yaw) * 11, px, py + 1.2f, pz, 0, 1, 0);
        else if (drive >= 0 && !fpv) gluLookAt(px - sinf(yaw) * 7, 3.6f, pz - cosf(yaw) * 7, px + sinf(yaw) * 3, 1, pz + cosf(yaw) * 3, 0, 1, 0);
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
            planeModel(i);
            if (plane[i].y < 1) cast(dbuf, from, nv, zshad, &zs, 90000, 0);
        }
        for (int i = 0; i < kegN; i++)
            if (keg[i].live) {
                model(keg[i].x, keg[i].z, i);
                box(0, 0.6f, 0, 0.36f, 0.6f, 0.36f, RGB(210,45,35)); box(0, 0.3f, 0, 0.39f, 0.05f, 0.39f, RGB(90,30,30));
                box(0, 0.9f, 0, 0.39f, 0.05f, 0.39f, RGB(90,30,30)); box(0, 0.62f, 0, 0.37f, 0.1f, 0.37f, RGB(250,200,40));
            }
        for (int i = 0; i < padN; i++) {
            model(pad_[i].x, pad_[i].z, 0);
            box(0, 0.06f, 0, 0.85f, 0.06f, 0.85f, RGB(40,45,65));
            box(0, 0.14f, 0, 0.55f + sinf(clockT * 6) * 0.06f, 0.02f, 0.55f, RGB(60,255,200));
        }
        if (map == 8) {
            float tz = fmodf(clockT * 26, 520) - 190;
            for (int i = 0; i < 5; i++) {
                model(72, tz + i * 15 + 7, 0);
                box(0, 2.0f, 0, 1.6f, 1.5f, 7, i == 4 ? RGB(230,60,50) : RGB(215,220,232)); box(0, 3.6f, 0, 1.4f, 0.15f, 6.8f, RGB(90,100,120));
                box(0, 1.3f, 0, 1.63f, 0.18f, 7.02f, RGB(230,60,50));
                for (int k = -2; k <= 2; k++) box(0, 2.4f, k * 2.6f, 1.63f, 0.5f, 0.9f, RGB(60,90,140));
                box(0, 0.4f, 0, 1.3f, 0.3f, 6, RGB(40,40,48));
            }
        }
        if (map == 4) {
            for (int i = 0; i < 30; i++) {
                float z = 16 + fmodf(clockT * 24 + i * 19.3f, 578);
                model(151.2f, z, 0); oy = snowY(150, z) + 2.6f;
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
        if (map == 3) {                              /* Nuketown mannequins */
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
        if (map == 11) {                             /* rain around the player */
            float cx = menu ? 72 : px, cz = menu ? 72 : pz;
            for (int i = 0; i < 220; i++) {
                float x = cx + (i * 73 % 241) * 0.1f - 12, z = cz + (i * 151 % 239) * 0.1f - 12;
                float y = 9 - fmodf(clockT * 11 + i * 0.37f, 9);
                add(x, y, z, RGBA(150,190,255,0)); add(x + 0.012f, y, z, RGBA(150,190,255,0)); add(x, y + 0.6f, z, RGBA(150,190,255,110));
            }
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
        if (!menu && drive < 0 && !fly && map != 4) draw(dbuf, gunAt, nv - gunAt);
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
        if (!menu && map == 4) text(245, 505, 4, gear == 1 ? "SKIS  SQUARE RIDE  TRIANGLE GEAR" : (gear == 2 ? "SNOWBOARD  SQUARE RIDE  TRIANGLE GEAR" : "SNOWMOBILE  SQUARE RIDE  TRIANGLE GEAR"), RGB(30,40,80));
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
                if (map != 4 && height[i][j] > 2.5f) rect(155 - i, 155 - j, 2, 2, RGBA(170,140,210,170));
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
        if (!menu && !dead && !paused && map != 4 && spawnT > 1.5f) {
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
            static const char *names[12] = {"MIAMI", "DOME", "TERMINAL", "NUKETOWN", "SKI RESORT", "RUST", "HIGHRISE", "HIJACKED", "EXPRESS", "MISSION", "BARRAKETT", "NEON ALLEY"};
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
