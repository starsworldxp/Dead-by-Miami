/* MIAMI BY DEAD - first-person zombie survival, Miami sunset (PS Vita, vitaGL)
 * Left stick move (flick forward twice to run) | Right stick look | R fire | L aim | Square reload
 * On a dirt bike: left/right changes the engine sound
 * Cross jump | Circle sprint | Triangle swap gun | D-pad left/right skin | up medkit | down grenade | Square opens chests | Start pause */
#ifndef BAKE                       /* tools/bake compiles this file on a PC, without these */
#include <vitaGL.h>
#include <psp2/ctrl.h>
#include <psp2/audioout.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/gxm.h>
#endif
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <stddef.h>

#define PI 3.14159265f
#define G 144           /* 1m cells */
#define CHESTS 64
#define N 72                /* map is N x N cells of 2m = 144m */
#define MAXZ 40
#define DIE 3.2f                          /* how long the fallen lie there */
#define RISE 1.3f                         /* climbing out of the ground */
#define SUNX 0.65f          /* shadow offset per metre of height */
#define SUNZ 0.3f
#define SHADOW RGBA(25,5,50,120)
static struct { float x, y, z, r, cone; unsigned c; } glow_[500];
static int glowN;
static void addGlow(float x, float y, float z, float r, unsigned c, float cone) {
    if (glowN < 500) { glow_[glowN].x = x; glow_[glowN].y = y; glow_[glowN].z = z; glow_[glowN].r = r; glow_[glowN].c = c; glow_[glowN++].cone = cone; }
}
#define RGBA(r,g,b,a) ((unsigned)(r)|(unsigned)(g)<<8|(unsigned)(b)<<16|(unsigned)(a)<<24)
#define RGB(r,g,b) RGBA(r,g,b,255)

typedef struct { float x, y, z; unsigned c; } Vert;
static Vert sbuf[900000], dbuf[220000], *buf = sbuf;
static int nv, cap = 420000;
static float height[G][G];          /* floor or obstacle height */
static int flowBuf[2][2][G][G], (*flow)[G][G] = flowBuf[0];
static int opt = 1;                 /* 0: draw everything the old way, for the speed test */           /* path distance on the ground and on upper decks */
static float roofH[G][G], probe;    /* second floor level, solid only from above */
static void roof(int x0, int z0, int x1, int z1, float h) {
    for (int i = x0; i < x1; i++)
        for (int j = z0; j < z1; j++) roofH[i][j] = h;
}
static unsigned char tramp[G][G];   /* springy mats, foam and slides: src/park.h */
static struct { unsigned char ax, az, al, bx, bz, bl; } hop_[40]; static int hopN;      /* places the dead can leap between: from a to b */
static void addHop(int ax, int az, int al, int bx, int bz, int bl) { if (hopN < 40) { hop_[hopN].ax = ax; hop_[hopN].az = az; hop_[hopN].al = al; hop_[hopN].bx = bx; hop_[hopN].bz = bz; hop_[hopN++].bl = bl; } }
static float upB[G][G];             /* top of whatever stands on the upper floor */
static unsigned char hole[G][G], pane[G][G];      /* stairwells; windows you can shoot through (1 lower, 2 upper) */
static struct { float x, y, z, r; unsigned c; } roomL[160];   /* ceiling lights, for the light baker */
static int roomN;
static struct { float x, y, z; int open, pot; } chest[CHESTS];
static struct { float x, z, h, bz, tz, db, dt, fb, ft; } lift[40];
static int liftN;
static int chestN;
static float oy;
static Vert shad[180000], spill[20000];    /* baked shadows and neon light pools */
static int shadN, spillN;              /* path distance to the player */
static float ox, oz, oc = 1, os, tall = 1; /* model transform */

/* ---------- Sound: synthesized at startup, mixed on its own thread ---------- */
enum { S_RIFLE, S_MP7, S_HURT, S_CLICK, S_BOOM, S_GULP, S_DING, S_RELOAD, S_THWIP, S_HORN, S_COUNT };
#define SLEN 48000                      /* 1 s at 48 kHz */
static volatile int beatAt;             /* where the club track has got to */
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
        int s16 = (i % (BEAT * 4)) / step & 15;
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
static volatile float engRpm = 1800, engLoad;
static volatile int engType;            /* 0 car/aircraft, 1 two-stroke, 2 four-stroke, 3 race pipe */
static short snd[S_COUNT][SLEN];
static struct { const short *d; volatile int pos; int n; float vol; } voice[20];    /* 0..11 short, the rest for longer sounds */
static const short *ambP; static volatile float ambVol;
/* recorded voices at 24 kHz: each has its own pitch, side and muffling */
static struct { const short *d; volatile unsigned pos, end; unsigned step; float l, r, lp, z; } vox[10];

static void playv(int id, float vol) {
    static int v;
    voice[v].pos = SLEN;                /* stop before swapping the sample */
    voice[v].d = snd[id]; voice[v].n = SLEN; voice[v].vol = vol;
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
        v[S_HORN] = tanhf((sinf(2*PI*233*t) + sinf(2*PI*294*t) + sinf(2*PI*349*t)) * 1.4f) * fminf(1, t*30) * fminf(1, (1 - t) * 6) * 0.7f;
        for (int k = 0; k < S_COUNT; k++)
            snd[k][i] = (short)(fmaxf(-1, fminf(1, v[k])) * 22000);
    }
}
static int map; static volatile int fsong = -1;
/* Four original festival tracks, synthesized sample by sample. 0 braindance, 1 bumpy bassline, 2 techno, 3 house */
#define SINE(x) sinf(2 * PI * (x))
static float songSample(int k, unsigned n) {
    static const int bpm[4] = {150, 136, 140, 124};
    static float last, lp;
    float spb = 48000.0f * 60 / bpm[k], sps = spb / 4;
    unsigned sn = (unsigned)(n / sps), beatN = sn / 4, bar = beatN / 4;
    int s16 = sn & 15, sect = bar % 16;                     /* 16-bar loop: 0-11 groove, 12-13 break, 14-15 build */
    float t = fmodf(n, spb) / 48000.0f, u = fmodf(n, sps) / 48000.0f, w = fmodf(n, spb * 16) / 48000.0f;
    float noise = rand() / (float)RAND_MAX * 2 - 1, hiss = noise - last; last = noise;
    float kick = tanhf(SINE(46 * t + 7 * (1 - expf(-t * 32))) * expf(-t * 6.5f) * 2.2f);
    float duck = fminf(1, t * 6.5f), drums = sect < 12, v = 0;
    if (k == 0) {                       /* BRAINDANCE: skittering breaks, glassy bells, acid and a wide soft pad */
        static const int brk[2] = {0x8221, 0x8148}, snr[2] = {0x1010, 0x1094}, bell[16] = {0,7,12,3, 15,10,19,7, 0,22,12,15, 3,19,10,24};
        static const float chord[4][3] = {{220,261.6f,329.6f},{174.6f,220,261.6f},{196,246.9f,293.7f},{164.8f,207.7f,246.9f}};
        int c = bar % 4, pat = bar & 1;
        float rt = (s16 >= 12 && (bar % 4) == 3) ? fmodf(u, sps / 48000 / (2 + (s16 - 12))) : u;   /* stutters */
        if (sect != 12) {
            if (brk[pat] >> (15 - s16) & 1) v += tanhf(SINE(48 * rt + 5 * (1 - expf(-rt * 45))) * expf(-rt * 16) * 2);
            if (snr[pat] >> (15 - s16) & 1) v += (hiss * 0.45f + SINE(195 * rt) * 0.3f) * expf(-rt * 28);
            v += hiss * expf(-rt * ((s16 & 3) == 2 ? 60 : 210)) * 0.13f;
        }
        for (int j = 0; j < 3; j++) v += (SINE(chord[c][j] * w) + SINE(chord[c][j] * 1.006f * w)) * 0.045f;
        float f = 440 * powf(2, bell[(sn * 3) & 15] / 12.0f);
        v += SINE(f * u + 0.35f * SINE(f * 3.01f * u)) * expf(-u * 22) * ((sn % 5) ? 0.13f : 0);
        float root = chord[c][0] / 4;
        v += tanhf(SINE(root * w) * 1.8f) * 0.5f * (drums ? duck : 1);
        if (sect >= 4 && sect < 12) { float env = expf(-u * 18); v += tanhf(SINE(root * 4 * u + env * 0.9f * SINE(root * 8 * u)) * 3) * env * 0.16f; }
    } else if (k == 1) {                /* BUMPY: swung 4x4, bouncing wobble bass and chopped vowels */
        static const int bass[16] = {0,0,1,1, 0,1,0,1, 0,0,1,1, 0,1,1,0}, note[16] = {0,0,0,0, 0,3,0,12, 0,0,-2,-2, 0,5,3,0};
        float root = 49 * powf(2, ((bar % 4) == 2 ? -4 : (bar % 4) == 3 ? -2 : 0) / 12.0f);
        if (drums) v += kick * 1.15f;
        if ((beatN & 1) && sect != 12) v += (hiss * 0.34f + SINE(230 * t) * 0.15f) * expf(-t * 20);
        float us = u - ((s16 & 1) ? 0.018f : 0);
        if (us > 0) v += hiss * expf(-us * ((s16 & 3) == 2 ? 28 : 130)) * ((s16 & 3) == 2 ? 0.17f : 0.08f);
        if (bass[s16] && us > 0 && sect != 12) {
            float f = root * powf(2, note[s16] / 12.0f) * (1 + 0.5f * expf(-us * 90)), env = expf(-us * 7);
            float a = f * us, wob = SINE(a + (0.6f + 2.8f * env) * SINE(a * 2) * 0.16f);
            v += tanhf(wob * (2 + 3 * env)) * env * 0.75f * (drums ? fminf(1, t * 9 + 0.25f) : 1);
            v += SINE(a * 0.5f) * env * 0.35f;
        }
        if ((s16 == 3 || s16 == 7 || s16 == 10 || s16 == 14) && (bar & 1)) {
            float f = root * ((s16 & 2) ? 8 : 6), env = expf(-u * 16);
            v += (SINE(f * u) + SINE(f * 2.5f * u) * 0.5f + SINE(f * 3.8f * u) * 0.3f) * env * fminf(1, u * 200) * 0.16f;
        }
        for (int j = 0; j < 3; j++) { static const float m[3] = {4, 4.76f, 6}; v += SINE(root * m[j] * w) * 0.028f * duck; }
    } else if (k == 2) {                /* TECHNO: driving kick, rolling sub rumble, metallic stabs, a big build */
        if (drums) v += kick * 1.3f;
        float f = 43.65f * powf(2, (bar % 8 >= 6) ? 1 / 12.0f : 0);
        float roll = (s16 & 3) ? expf(-u * 9) : 0;
        v += tanhf(SINE(f * w) * 2.4f) * roll * duck * 0.8f;
        if ((s16 & 3) == 2) v += hiss * expf(-u * 24) * 0.24f;
        v += hiss * expf(-u * 150) * 0.07f;
        if ((beatN & 1) && sect >= 4 && sect < 12) v += hiss * expf(-t * 30) * 0.22f;
        if (s16 == 3 || s16 == 6 || s16 == 11 || s16 == 14) {
            float fm = 1.5f + (sect % 8) * 0.35f;
            v += tanhf(SINE(f * 8 * u + fm * 0.16f * SINE(f * 11.3f * u)) * 2) * expf(-u * 17) * (sect >= 2 ? 0.24f : 0);
        }
        if (sect >= 14) {
            float r = (bar % 16 - 14 + fmodf(n, spb * 4) / (spb * 4)) / 2;
            float roll2 = fmodf(n, r > 0.75f ? sps / 2 : sps) / 48000.0f;
            v += hiss * expf(-roll2 * 60) * (0.1f + r * 0.35f) + SINE((200 + 900 * r) * w) * r * 0.12f;
        }
    } else {                            /* HOUSE: warm sub, off-beat organ-piano chords, claps and shaker */
        static const float chord[4][4] = {{220,261.6f,329.6f,392},{174.6f,220,261.6f,329.6f},{146.8f,174.6f,220,261.6f},{196,246.9f,293.7f,349.2f}};
        static const int bl[16] = {0,0,1,0, 0,0,1,1, 0,0,1,0, 0,1,1,0};
        int c = (bar / 2) % 4;
        if (drums) v += kick * 1.1f;
        if ((beatN & 1) && sect != 12) for (int j = 0; j < 3; j++) { float d = t - j * 0.011f; if (d > 0) v += hiss * expf(-d * 42) * 0.16f; }
        if ((s16 & 3) == 2) v += hiss * expf(-u * 17) * 0.2f;
        v += hiss * expf(-u * 90) * ((s16 & 1) ? 0.07f : 0.035f);
        if (bl[s16]) { float f = chord[c][0] / 4 * ((s16 == 7 || s16 == 14) ? 2 : 1), env = expf(-u * 6);
            v += tanhf(SINE(f * u + 0.12f * SINE(f * 2 * u)) * 2) * env * 0.75f * duck; }
        if (s16 == 2 || s16 == 5 || s16 == 8 || s16 == 11) {
            float env = expf(-u * 9) * fminf(1, u * 400);
            for (int j = 0; j < 4; j++) v += (SINE(chord[c][j] * 2 * u) + SINE(chord[c][j] * 4 * u) * 0.25f) * env * 0.085f;
        }
        if (sect >= 12) for (int j = 0; j < 4; j++) v += SINE(chord[c][j] * w) * 0.06f;
    }
    lp += (v - lp) * (k == 2 && sect == 13 ? 0.15f : 0.85f);
    return tanhf(lp * 1.15f);
}
typedef struct { float b0, a1, a2, x1, x2, y1, y2, g; } Mode;
static float ring(Mode *m, float x) {
    float y = m->b0 * (x - m->x2) - m->a1 * m->y1 - m->a2 * m->y2;
    m->x2 = m->x1; m->x1 = x; m->y2 = m->y1; m->y1 = y;
    return y * m->g;
}
/* one exhaust bang per firing: every turn for a two-stroke, every other turn for a four-stroke */
static float bikeSample(int type, float rpmNow, float loadNow) {
    static Mode mode[3][4];
    static int made, pop;
    static float ph = 1, env, amp = 1, rpm = 1800, load, jit, dc, last;
    static unsigned seed = 22222;
    static const float F[3][4][3] = {                 /* frequency, sharpness, level */
        {{105,3,2.2f}, {290,4,2.0f}, {950,4,1.3f}, {2500,3,0.8f}},       /* four-stroke: thump and bark */
        {{360,4,1.2f}, {1150,7,2.4f}, {2350,8,1.9f}, {4200,6,1.0f}},     /* two-stroke: buzz and ring */
        {{85,2.5f,2.6f}, {190,3,2.3f}, {640,2,1.8f}, {1750,2,1.3f}}};    /* open race pipe */
    if (!made) {
        for (int t = 0; t < 3; t++) for (int k = 0; k < 4; k++) {
            float w = 2 * PI * F[t][k][0] / 48000, al = sinf(w) / (2 * F[t][k][1]), a0 = 1 + al;
            Mode m = {al / a0, -2 * cosf(w) / a0, (1 - al) / a0, 0, 0, 0, 0, F[t][k][2]};
            mode[t][k] = m;
        }
        made = 1;
    }
    int t = type == 1 ? 1 : (type == 2 ? 0 : 2);
    seed = seed * 1103515245u + 12345u;
    float noise = (int)(seed >> 8 & 4095) / 2048.0f - 1;
    rpm += (rpmNow - rpm) * 0.0016f; load += (loadNow - load) * 0.002f;
    ph += rpm / (t == 1 ? 60.0f : 120.0f) * (1 + jit) / 48000;
    if (ph >= 1) {
        ph -= 1;
        float r = (seed >> 3 & 1023) / 1024.0f, r2 = (seed >> 14 & 1023) / 1024.0f, idle = rpm < 2600;
        jit = (r - 0.5f) * (idle ? 0.16f : 0.035f);
        amp = 0.8f + r2 * 0.4f;
        if (t == 1 && idle && r2 < 0.3f) amp = 0.25f;                   /* ring-ding-ding */
        if (load < 0.1f && rpm > 3800 && r2 > (t == 2 ? 0.82f : 0.93f)) { amp = 2.2f; pop = 500; }   /* overrun crackle */
        env = amp;
    }
    env *= t == 1 ? 0.978f : 0.989f;
    if (pop) pop--;
    float x = env * (0.55f + noise * (pop ? 1.4f : 0.75f));
    float out = x * 0.22f;
    for (int k = 0; k < 4; k++) out += ring(&mode[t][k], x);
    dc = out - last + 0.995f * dc; last = out;                          /* drop the offset */
    float drive = 1.5f + load * 2.6f;
    float y = dc * drive;
    y = y / (1 + fabsf(y));                                             /* overdriven, like a small loud engine */
    return y * (0.72f + 0.28f * load) * (t == 2 ? 1.12f : 1);
}
static int audioThread(SceSize args, void *argp) {
    static short out[2][512];
    int port = sceAudioOutOpenPort(SCE_AUDIO_OUT_PORT_TYPE_MAIN, 256, 48000, SCE_AUDIO_OUT_MODE_STEREO);
    for (int b = 0;; b ^= 1) {
        for (int i = 0; i < 256; i++) {
            int mix = 0;
            static float lp;
            int mp = beatAt; lp += ((track ? alt[track - 1][mp % (BEAT * 8)] : mus[mp]) - lp) * tone; beatAt = (mp + 1) % (BEAT * BEATS);
            mix += lp * music;
            static unsigned sn;
            if (fsong >= 0) mix += songSample(fsong, sn++) * (map == 1 ? 10000 : 25000);
            static float ph, hz = 45, ev;
            hz += (engHz - hz) * 0.0008f; ev += (engVol - ev) * 0.001f;
            ph += hz / 48000; if (ph >= 2) ph -= 2;
            if (ev > 0.01f && engType) mix += bikeSample(engType, engRpm, engLoad) * ev * 24000;
            else if (ev > 0.01f)     /* firing pulses plus a half-rate burble */
                mix += ev * 7000 * (sinf(2*PI*ph) * 0.55f + sinf(4*PI*ph) * 0.3f + sinf(PI*ph) * 0.45f + sinf(9*PI*ph) * 0.08f)
                       * (0.75f + 0.25f * sinf(PI*ph));
            static int ap; static float av;                  /* the air, at half rate */
            av += (ambVol - av) * 0.00004f;
            if (ambP && av > 0.002f) { int k = ap >> 1, k1 = k + 1 < 288000 ? k + 1 : 0; mix += (ap & 1 ? (ambP[k] + ambP[k1]) / 2 : ambP[k]) * av; if (++ap >= 576000) ap = 0; }
            for (int v = 0; v < 20; v++)
                if (voice[v].d && voice[v].pos < voice[v].n) mix += voice[v].d[voice[v].pos++] * voice[v].vol;
            float vl = 0, vr = 0;
            for (int v = 0; v < 10; v++) {
                unsigned p = vox[v].pos; if (p >= vox[v].end) continue;
                const short *d = vox[v].d + (p >> 12); float k = (p & 4095) / 4096.0f, x = d[0] + (d[1] - d[0]) * k;
                vox[v].z += (x - vox[v].z) * vox[v].lp; vl += vox[v].z * vox[v].l; vr += vox[v].z * vox[v].r; vox[v].pos = p + vox[v].step;
            }
            int a = mix + (int)vl, c = mix + (int)vr;
            out[b][i * 2] = a > 32767 ? 32767 : (a < -32768 ? -32768 : a); out[b][i * 2 + 1] = c > 32767 ? 32767 : (c < -32768 ? -32768 : c);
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
    return RGBA(fminf(255, (c & 255) * s), fminf(255, ((c >> 8) & 255) * s), fminf(255, ((c >> 16) & 255) * s), c >> 24);
}
static void quad(const float *a, const float *b, const float *c, const float *d, unsigned col) {
    const float *v[6] = {a, b, c, a, c, d};
    for (int i = 0; i < 6; i++) local(v[i][0], v[i][1], v[i][2], col);
}
/* Box with fake sunset lighting per face */
static int mapId;
static void box(float x, float y, float z, float hx, float hy, float hz, unsigned c) {
    static const int F[6][4] = {{0,4,6,2},{1,3,7,5},{2,6,7,3},{0,2,3,1},{4,5,7,6},{0,1,5,4}};
    static const float S[6][3] = {{1.34f,1.08f,0.84f},{0.44f,0.52f,0.84f},{1.22f,1.10f,0.96f},
                                  {0.90f,0.74f,0.76f},{0.62f,0.60f,0.82f},{0.52f,0.48f,0.72f}};
#ifdef BAKE
    const int plain = buf == sbuf;                /* the baker wants bare paint; it adds the real light itself */
#else
    const int plain = 0;
#endif
    float p[8][3];
    for (int i = 0; i < 8; i++) {
        p[i][0] = x + ((i & 1) ? hx : -hx);
        p[i][1] = y + ((i & 2) ? hy : -hy);
        p[i][2] = z + ((i & 4) ? hz : -hz);
    }
    const float bv = !(plain && mapId == 0) && buf == sbuf && hx >= 0.2f && hy >= 0.2f && hz >= 0.2f ? 0.05f : 0;
    for (int f = 0; f < (y - hy > 2.2f ? 6 : 5); f++)
        for (int k = 0; k < 6; k++) {
            static const int o[6] = {0,1,2,0,2,3};
            int id = F[f][o[k]];
            float ao = (id & 2) ? (hy > 1 ? 1.1f : 1.04f) : (hy > 1 ? 0.52f : (hy > 0.1f ? 0.8f : 1));
            if (plain) ao = 1;
            float r = (c & 255) * (plain ? 1 : S[f][0]) * ao, g = ((c >> 8) & 255) * (plain ? 1 : S[f][1]) * ao,
                  b = ((c >> 16) & 255) * (plain ? 1 : S[f][2]) * ao;
            float vx = p[id][0], vy_ = p[id][1], vz = p[id][2];
            if (bv && (id & 2)) {                 /* sides stop short, the lid is inset */
                if (f == 2) { vx += id & 1 ? -bv : bv; vz += id & 4 ? -bv : bv; } else vy_ -= bv;
            }
            local(vx, vy_, vz, RGBA(fminf(r,255), fminf(g,255), fminf(b,255), c >> 24));
        }
    if (bv) {                                     /* chamfer strip that catches the light */
        static const int E[4][2] = {{2,3},{3,7},{7,6},{6,2}};
        static const float B[4] = {1.0f, 1.38f, 0.86f, 1.2f};
        for (int e = 0; e < 4; e++) {
            float q[4][3];
            for (int k = 0; k < 4; k++) {
                int id = E[e][k == 1 || k == 2], top = k >= 2;
                q[k][0] = p[id][0] + (top ? (id & 1 ? -bv : bv) : 0); q[k][1] = p[id][1] - (top ? 0 : bv); q[k][2] = p[id][2] + (top ? (id & 4 ? -bv : bv) : 0);
            }
            quad(q[0], q[1], q[2], q[3], shade(c, plain ? 1.06f : B[e] * 1.08f));
        }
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

#ifdef BAKE
static void palmD(float x, float z, float lean);
#endif
static void palm(float x, float z) {
    int start = nv;
    float lean = (rand() % 100 - 50) * 0.004f;
    model(x, z, rand() % 628 * 0.01f);
#ifdef BAKE
    palmD(x, z, lean); return;
#endif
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
static float clockT;
static int sides = 20;                   /* fewer for distant models */
static void tube(float ax, float ay, float az, float ar, float bx, float by, float bz, float br, float depth, unsigned c);
static void sign3d(float x, float y, float z, int face, float s, const char *t, unsigned c);
static struct { float x, z, yaw, v; unsigned paint; } cars[16];
static int carN;
static float floorAt(float x, float z);
static void deco(float x0, float z0, float x1, float z1, float y0, float y1, unsigned c);
static void disc(float x, float y, float z, float r, unsigned c);
static void wallB(float x0, float z0, float x1, float z1, float h, unsigned c);
static void car(int x, int z, unsigned paint) {
    if (carN < 16) { cars[carN].x = x + 1; cars[carN].z = z + 2; cars[carN].yaw = 0; cars[carN].v = 0; cars[carN++].paint = paint; }
}
static int map;
static char isBike[16];
static float bikeY[16];
static void addBike(float x, float z) {
    if (carN < 16) { cars[carN].x = x; cars[carN].z = z; cars[carN].yaw = 0; cars[carN].v = 0; isBike[carN] = 1; cars[carN++].paint = RGB(25,85,215); }
}
#define GOLD RGB(232,184,55)
#define TYRE RGB(26,24,28)
/* a wheel standing in the Y-Z plane: knobbly tyre, gold rim, spokes and hub */
static void wheel(float y, float z, float r, float spin) {
    for (int i = 0; i < 16; i++) {
        float a = i * PI / 8 + spin, b = a + PI / 8;
        for (int s = -1; s <= 1; s += 2) {
            float x = s * 0.065f;
            float o0[3] = {x, y + sinf(a) * r, z + cosf(a) * r}, o1[3] = {x, y + sinf(b) * r, z + cosf(b) * r};
            float m0[3] = {x, y + sinf(a) * r * 0.74f, z + cosf(a) * r * 0.74f}, m1[3] = {x, y + sinf(b) * r * 0.74f, z + cosf(b) * r * 0.74f};
            float g0[3] = {x * 0.8f, y + sinf(a) * r * 0.60f, z + cosf(a) * r * 0.60f}, g1[3] = {x * 0.8f, y + sinf(b) * r * 0.60f, z + cosf(b) * r * 0.60f};
            quad(o0, o1, m1, m0, TYRE); quad(m0, m1, g1, g0, shade(GOLD, s > 0 ? 1 : 0.8f));
        }
        float t0[3] = {-0.065f, y + sinf(a) * r, z + cosf(a) * r}, t1[3] = {0.065f, y + sinf(a) * r, z + cosf(a) * r};
        float t2[3] = {0.065f, y + sinf(b) * r, z + cosf(b) * r}, t3[3] = {-0.065f, y + sinf(b) * r, z + cosf(b) * r};
        quad(t0, t1, t2, t3, i & 1 ? TYRE : RGB(52,48,56));
        if (i % 2 == 0) { float c[3] = {0, y, z}, p[3] = {0, y + sinf(a) * r * 0.62f, z + cosf(a) * r * 0.62f}, q[3] = {0, y + sinf(a + 0.09f) * r * 0.62f, z + cosf(a + 0.09f) * r * 0.62f}; quad(c, p, q, c, GOLD); }
    }
    box(0, y, z, 0.09f, 0.06f, 0.06f, RGB(200,205,215));
}
/* a flat side panel given as four (z,y) corners, on both sides of the bike */
static void panel(float x, float z0, float y0, float z1, float y1, float z2, float y2, float z3, float y3, unsigned c) {
    for (int s = -1; s <= 1; s += 2) {
        float a[3] = {s * x, y0, z0}, b[3] = {s * x, y1, z1}, d[3] = {s * x, y2, z2}, e[3] = {s * x, y3, z3};
        quad(a, b, d, e, shade(c, s > 0 ? 1.08f : 0.85f));
    }
}
/* motocross bike, nose towards +z */
static void drawDirtBike(int i) {
    unsigned blue = cars[i].paint, black = RGB(24,24,30), alu = RGB(175,180,192), white = RGB(240,242,248);
    model(cars[i].x, cars[i].z, cars[i].yaw); oy = bikeY[i];
    wheel(0.42f, 0.78f, 0.42f, 0); wheel(0.39f, -0.68f, 0.39f, 0);
    for (int s = -1; s <= 1; s += 2) {
        for (int k = 0; k < 7; k++) {                                        /* raked forks: gold tops, silver sliders */
            float t = k / 6.0f;
            box(s * 0.11f, 0.42f + t * 0.74f, 0.78f - t * 0.27f, 0.028f, 0.068f, 0.03f, k > 2 ? GOLD : alu);
        }
        box(s * 0.09f, 0.42f, -0.36f, 0.025f, 0.035f, 0.34f, alu);           /* swingarm */
        box(s * 0.44f, 1.25f, 0.47f, 0.075f, 0.033f, 0.033f, black);         /* grips */
        box(s * 0.33f, 1.22f, 0.54f, 0.1f, 0.012f, 0.012f, alu);             /* levers */
        box(s * 0.17f, 0.45f, -0.02f, 0.06f, 0.018f, 0.045f, alu);           /* pegs */
    }
    box(0, 1.23f, 0.47f, 0.37f, 0.022f, 0.022f, black);                      /* bars */
    box(0, 1.265f, 0.47f, 0.14f, 0.028f, 0.03f, blue);
    box(0, 0.52f, 0.08f, 0.1f, 0.15f, 0.17f, RGB(75,76,88));                 /* engine */
    box(0, 0.73f, 0.14f, 0.075f, 0.09f, 0.1f, alu);
    for (int k = 0; k < 4; k++) box(0, 0.66f + k * 0.045f, 0.14f, 0.105f, 0.008f, 0.125f, RGB(120,124,136));
    box(0, 0.36f, 0.08f, 0.09f, 0.025f, 0.22f, alu);                          /* skid plate */
    tube(0.12f, 0.6f, 0.22f, 0.04f, 0.14f, 0.5f, -0.08f, 0.045f, 1, RGB(190,140,90));
    tube(0.15f, 0.55f, -0.1f, 0.05f, 0.15f, 0.82f, -0.55f, 0.055f, 1, alu);  /* pipe and silencer */
    tube(0.15f, 0.82f, -0.55f, 0.075f, 0.15f, 0.9f, -0.9f, 0.075f, 1, black);
    box(0, 0.96f, 0.17f, 0.11f, 0.13f, 0.2f, blue);                           /* tank */
    panel(0.155f, -0.05f, 0.74f, 0.52f, 1.02f, 0.3f, 1.13f, -0.1f, 1.0f, blue);      /* radiator shrouds */
    panel(0.16f, 0.06f, 0.86f, 0.36f, 1.01f, 0.3f, 1.06f, 0.04f, 0.95f, white);
    panel(0.125f, -0.62f, 0.9f, -0.12f, 0.66f, -0.05f, 0.97f, -0.55f, 0.99f, white);  /* number plates */
    panel(0.13f, -0.42f, 0.83f, -0.36f, 0.83f, -0.3f, 0.95f, -0.36f, 0.95f, blue);
    box(0, 1.06f, -0.18f, 0.085f, 0.04f, 0.42f, black);                        /* long flat seat */
    box(0, 0.98f, -0.3f, 0.1f, 0.055f, 0.3f, blue);
    {   float a[3] = {-0.11f, 1.02f, -0.55f}, b[3] = {0.11f, 1.02f, -0.55f}, c[3] = {0.08f, 1.13f, -1.08f}, d[3] = {-0.08f, 1.13f, -1.08f};
        quad(a, b, c, d, blue);                                                /* kicked-up rear guard */
        float e[3] = {-0.13f, 0.97f, 0.72f}, f[3] = {0.13f, 0.97f, 0.72f}, g[3] = {0.07f, 0.9f, 1.3f}, h[3] = {-0.07f, 0.9f, 1.3f};
        float j[3] = {-0.1f, 0.91f, 0.42f}, k[3] = {0.1f, 0.91f, 0.42f};
        quad(j, k, f, e, shade(blue, 0.9f)); quad(e, f, g, h, shade(blue, 1.15f));   /* high front guard */
        float p[3] = {-0.14f, 0.98f, 0.64f}, q[3] = {0.14f, 0.98f, 0.64f}, r[3] = {0.1f, 1.22f, 0.56f}, t[3] = {-0.1f, 1.22f, 0.56f};
        quad(p, q, r, t, white);                                               /* front plate */
    }
    box(0, 1.1f, 0.62f, 0.035f, 0.055f, 0.01f, blue);
}
/* what the rider sees. drawn in view space */
static void bikeCockpit(float turn, float shake) {
    unsigned blue = RGB(25,85,215), black = RGB(24,24,30), alu = RGB(175,180,192), glove = RGB(45,60,110);
    model(0, 0, 0); oy = 0.1f;
    box(0, -0.66f + shake, -0.85f, 0.11f, 0.075f, 0.26f, blue);                    /* tank and cap */
    box(0, -0.575f + shake, -0.8f, 0.035f, 0.015f, 0.035f, black);
    box(0, -0.66f + shake, -0.55f, 0.075f, 0.06f, 0.14f, black);                   /* seat nose */
    for (int s = -1; s <= 1; s += 2) {
        float a[3] = {s * 0.11f, -0.59f + shake, -0.7f}, b[3] = {s * 0.3f, -0.7f + shake, -0.85f}, c[3] = {s * 0.22f, -0.68f + shake, -1.22f}, d[3] = {s * 0.09f, -0.6f + shake, -1.15f};
        quad(a, b, c, d, shade(blue, s > 0 ? 1.15f : 0.95f));                      /* shrouds */
        float y = -0.41f + s * turn * 0.6f, z = -0.98f + s * turn;
        box(s * 0.15f, -0.52f + shake, -1.07f, 0.024f, 0.12f, 0.024f, GOLD);       /* fork tubes */
        box(s * 0.2f, y + shake, z, 0.2f, 0.017f, 0.017f, black);                  /* bars */
        box(s * 0.43f, y + shake, z, 0.075f, 0.03f, 0.03f, black);
        box(s * 0.33f, y + 0.005f + shake, z - 0.085f, 0.11f, 0.01f, 0.01f, alu);  /* levers */
        box(s * 0.44f, y - 0.004f + shake, z + 0.012f, 0.056f, 0.046f, 0.052f, glove);
        for (int f = 0; f < 4; f++) box(s * (0.405f + f * 0.025f), y + 0.024f + shake, z - 0.045f, 0.01f, 0.018f, 0.034f, RGB(240,242,248));
        box(s * 0.53f, y - 0.11f, z + 0.17f, 0.05f, 0.055f, 0.14f, blue);          /* jersey sleeves */
    }
    box(0, -0.43f + shake, -1.02f, 0.17f, 0.022f, 0.035f, alu);                    /* top clamp */
    box(0, -0.375f + shake, -0.99f, 0.11f, 0.032f, 0.026f, blue);                  /* bar pad */
    float e[3] = {-0.14f, -0.52f + shake, -1.12f}, f[3] = {0.14f, -0.52f + shake, -1.12f}, g[3] = {0.08f, -0.53f + shake, -1.75f}, h[3] = {-0.08f, -0.53f + shake, -1.75f};
    quad(e, f, g, h, shade(blue, 1.2f));                                           /* front guard */
    model(0, -1.55f, 0); oy = -1.0f;
    wheel(0, 0, 0.34f, clockT * 9);
    oy = 0;
}
static void drawCar(int i) {
    if (map == 8 && !isBike[i]) {                                 /* RC buggy */
        model(cars[i].x, cars[i].z, cars[i].yaw);
        for (int k = 0; k < 4; k++) box(k & 1 ? 0.36f : -0.36f, 0.16f, k & 2 ? 0.4f : -0.4f, 0.1f, 0.16f, 0.16f, RGB(25,25,30));
        box(0, 0.28f, 0, 0.27f, 0.09f, 0.55f, cars[i].paint); box(0, 0.44f, -0.05f, 0.2f, 0.08f, 0.22f, RGB(120,210,240));
        box(0.18f, 0.8f, -0.45f, 0.012f, 0.45f, 0.012f, RGB(200,200,210)); box(0.18f, 1.27f, -0.45f, 0.05f, 0.05f, 0.05f, RGB(255,60,60));
        return;
    }
    if (isBike[i]) { drawDirtBike(i); return; }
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
static float floorAt(float x, float z);
static int bikeFree(float x, float z, float y) {
    float keep = probe; probe = y;
    int ok = floorAt(x, z) <= y + 0.55f;
    for (int k = 0; k < 4 && ok; k++) ok = floorAt(x + (k == 0 ? 0.4f : (k == 1 ? -0.4f : 0)), z + (k == 2 ? 0.4f : (k == 3 ? -0.4f : 0))) <= y + 0.55f;
    probe = keep;
    return ok;
}
/* nearest open ground, for a bike that has ended up inside something */
static void bikeRescue(int i) {
    for (float r = 0; r < 12; r += 0.5f)
        for (int k = 0; k < 24; k++) {
            float x = cars[i].x + cosf(k * PI / 12) * r, z = cars[i].z + sinf(k * PI / 12) * r;
            if (x < 1 || z < 1 || x > G - 2 || z > G - 2) continue;
            probe = bikeY[i];
            float y = floorAt(x, z);
            if (y <= bikeY[i] + 0.6f && bikeFree(x, z, y)) { cars[i].x = x; cars[i].z = z; bikeY[i] = y; return; }
        }
}
/* returns 2 if stopped dead, 1 if scraping along a wall */
static int bikeMove(int i, float dx, float dz) {
    if (!bikeFree(cars[i].x, cars[i].z, bikeY[i])) bikeRescue(i);
    int n = 1 + (int)(sqrtf(dx * dx + dz * dz) / 0.2f), res = 0;
    for (int k = 0; k < n; k++) {
        float x = cars[i].x + dx / n, z = cars[i].z + dz / n;
        if (!bikeFree(x, z, bikeY[i])) {
            res = 1;
            if (bikeFree(x, cars[i].z, bikeY[i])) z = cars[i].z;
            else if (bikeFree(cars[i].x, z, bikeY[i])) x = cars[i].x;
            else return 2;
        }
        cars[i].x = x; cars[i].z = z;
        probe = bikeY[i]; bikeY[i] = floorAt(x, z);
    }
    return res;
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
#ifdef BAKE
enum { bakeOnly = 1 };                        /* the baker draws some scenery its own way */
#else
enum { bakeOnly = 0 };
#endif
static void city(void) {
    srand(7);                                   /* same city every run */
    model(0, 0, 0);
    for (int i = 0; i < 48; i++)                                    /* mottled asphalt */
        for (int j = 0; j < 48; j++) {
            int v = rand() % 9;
            flat(i * 3, j * 3, i * 3 + 3, j * 3 + 3, 0, RGB(58 + v, 55 + v, 60 + v));
        }
    flat(-14, -100, 0, 250, -0.02f, RGB(215,165,125));              /* beach */
    flat(-250, -100, -14, 250, -0.05f, RGB(40,110,145));            /* ocean */
#ifdef BAKE
    for (int i = 0; i < 300; i += 12) for (int j = -78; j < 222; j += 12) if (i >= 144 || j < -6 || j >= 144) flat(i, j == -6 ? -6 : j, i + 12, j + 12 > 0 && j < 0 && i < 144 ? 0 : j + 12, -0.01f, RGB(60,57,62));
    flat(0, -6, 144, 0, -0.01f, RGB(60,57,62));
#endif
    for (int i = 0; i < (bakeOnly ? 0 : 100); i++)                  /* streets carry on beyond the border */
        for (int j = 0; j < 100; j++) {
            float x = i * 3, z = -78 + j * 3;
            if (x < 144 && z >= 0 && z < 144) continue;
            int v = rand() % 9;
            flat(x, z, x + 3, z + 3, -0.01f, RGB(58 + v, 55 + v, 60 + v));
        }
    for (int k = 0; k < 11; k++)
        for (float t = -72; t < 216; t += 4) {
            float line = k * 24 + 4;
            if (k < 6 && (t < 0 || t >= 144)) flat(line - 0.1f, t, line + 0.1f, t + 2, 0.02f, RGB(255,200,90));
            if (line > -72 && t >= 144) flat(t, line - 96 - 0.1f + 96, t + 2, line + 0.1f, 0.02f, RGB(255,200,90));
        }
    for (int bx = 0; bx < 9; bx++)
        for (int bz = -3; bz < 9; bz++) {
            if (bx < 6 && bz >= 0 && bz < 6) continue;
            float x = bx * 24 + 8, z = bz * 24 + 8, h = 8 + ((bx * 7 + bz * 5 + 40) % 9) * 2.2f;
            unsigned c = (bx + bz + 8) % 3 == 0 ? RGB(150,90,130) : ((bx + bz + 8) % 3 == 1 ? RGB(90,130,150) : RGB(170,115,110));
            flat(x, z, x + 16, z + 16, 0.01f, RGB(152,142,136));
            box(x + 8, h / 2, z + 8, 6, h / 2, 6, c);
#ifndef BAKE                                     /* the baker gives these a window material */
            for (int y = 2; y < h - 1; y += 3) box(x + 8, y, z + 8, 6.04f, 0.6f, 6.04f, (y + bx) % 2 ? RGB(255,215,140) : RGB(60,50,100));
#endif
        }
    for (int k = 0; k < 6; k++)                                     /* road-closed barriers */
        for (int u = 0; u < 8; u++) {
            unsigned c = u & 1 ? RGB(245,245,245) : RGB(230,60,60);
            float r = k * 24 + u + 0.5f;
            box(r, 0.55f, 0.15f, 0.48f, 0.55f, 0.15f, c); box(r, 0.55f, 143.85f, 0.48f, 0.55f, 0.15f, c); box(143.85f, 0.55f, r, 0.15f, 0.55f, 0.48f, c);
        }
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
            flat(x + 8, z + 8, x + 24, z + 24, 0.02f, park ? RGB(45,120,90) : RGB(152,142,136));
            for (int k = 0; k < 24; k += 4) {       /* lane markings */
                flat(x + 3.9f, z + k, x + 4.1f, z + k + 2, 0.03f, RGB(255,200,90));
                flat(x + k, z + 3.9f, x + k + 2, z + 4.1f, 0.03f, RGB(255,200,90));
            }
            for (int k = 10; k < 23; k += 2)           /* sidewalk seams */
                flat(x + k, z + 8, x + k + 0.06f, z + 24, 0.035f, RGB(104,98,96));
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
    addGlow(x, 4.2f, z, 1.5f, (c & 0xFFFFFF) | 0x3A000000, 0);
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
#ifdef BAKE
    return base;
#endif
    float L[3] = {amb, amb, amb * 1.15f}, o[3];
    for (int i = 0; i < lampN; i++) {
        float dx = x - lamp_[i].x, dz = z - lamp_[i].z, k = 1 - (dx * dx + dz * dz) / (lamp_[i].r * lamp_[i].r);
        if (k > 0) for (int c = 0; c < 3; c++) L[c] += k * k * ((lamp_[i].c >> (c * 8)) & 255) / 255.0f;
    }
    for (int c = 0; c < 3; c++) o[c] = fminf(255, ((base >> (c * 8)) & 255) * L[c]);
    return RGB(o[0], o[1], o[2]);
}
/* the same, with as many sides as its thickness deserves */
static void tubeFit(float ax, float ay, float az, float ar, float bx, float by, float bz, float br, float depth, unsigned c) {
    float r = ar > br ? ar : br; int keep = sides; sides = r < 0.05f ? 4 : r < 0.13f ? 5 : r < 0.26f ? 7 : r < 0.5f ? 10 : r < 1.3f ? 14 : 20; if (keep < sides) sides = keep;
    tube(ax, ay, az, ar, bx, by, bz, br, depth, c); sides = keep;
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
            const float gap = map == 4 ? 1 : 0.97f; float px_[4] = {x, x + gap, x + gap, x}, pz_[4] = {z, z, z + 1, z + 1};
            const int o[6] = {0,1,2,0,2,3};
            for (int v = 0; v < 6; v++) add(px_[o[v]], 0, pz_[o[v]], lit(shade(floor_, k), px_[o[v]], pz_[o[v]], amb));
        }
#ifdef BAKE
    const int open_ = map == 4;                   /* the rink opens out into stands: tools/bake/dress.h */
#else
    const int open_ = 0;
#endif
    for (int s = 0; s < (open_ ? 0 : 4); s++)
        for (int u = 40; u < 104; u += 2)
            for (int y = 0; y < 10; y += 2) {
                float e = s & 1 ? 104 : 40, x0 = s < 2 ? u : e, z0 = s < 2 ? e : u, x1 = s < 2 ? u + 2 : e, z1 = s < 2 ? e : u + 2;
                unsigned w = shade(wall, (y == 0 ? 0.6f : 1 - y * 0.05f) * (u % 8 ? 1 : 0.8f));
                unsigned c0 = lit(w, x0, z0, amb), c1 = lit(w, x1, z1, amb);
                add(x0, y, z0, c0); add(x1, y, z1, c1); add(x1, y + 2, z1, shade(c1, 0.92f));
                add(x0, y, z0, c0); add(x1, y + 2, z1, shade(c1, 0.92f)); add(x0, y + 2, z0, shade(c0, 0.92f));
            }
    solid(39, 39, 105, 40, 10); solid(39, 104, 105, 105, 10); solid(39, 40, 40, 104, 10); solid(104, 40, 105, 104, 10);
    model(0, 0, 0); if (open_) return;
    flat(40, 40, 104, 104, 10, shade(wall, 0.3f));
    for (int z = 46; z < 104; z += 10) block3(40, z, 104, z + 0.4f, 9.3f, 10, RGB(45,45,55));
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
    blob(60, 2.2f, 87, 1.2f, 1, RGB(225,165,60)); solid(58, 84, 86, 91, 1.2f); wallB(70, 82, 74, 83, 0.4f, RGB(190,70,90)); wallB(70, 83, 74, 84, 0.8f, RGB(215,95,110)); solid(56, 84, 58, 91, 2.2f); solid(86, 84, 88, 91, 2.2f); shadow(72, 85, 14);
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
static void ball(float x, float y, float z, float r, unsigned c);
static void iceRink(void) {
    lampN = 0;
    for (int i = 0; i < 9; i++) light(52 + i % 3 * 20, 52 + i / 3 * 20, 19, RGB(150,170,200));
    room(RGB(200,228,245), RGB(60,80,125), 0, 0.55f);
    model(0, 0, 0);
    for (int i = 0; i < 240; i++) { float x = 45 + i * 47 % 530 * 0.1f, z = 45 + i * 89 % 530 * 0.1f; flat(x, z, x + 0.6f + i % 4 * 0.4f, z + 0.03f, 0.015f, RGB(240,250,255)); }
    flat(44, 71.6f, 100, 72.4f, 0.02f, RGB(215,50,60)); flat(44, 57, 100, 57.5f, 0.02f, RGB(40,100,210)); flat(44, 86.5f, 100, 87, 0.02f, RGB(40,100,210));
    for (int k = 0; k < 64; k++) { float a = k * PI / 32; block3(72 + cosf(a) * 8, 72 + sinf(a) * 8, 72.4f + cosf(a) * 8, 72.4f + sinf(a) * 8, 0.01f, 0.03f, RGB(40,100,210)); }
    for (int e = 0; e < 2; e++) { float z = e ? 97 : 47, b = e ? 98.5f : 45.5f;
        model(0, 0, 0);
        for (int k = 0; k < 2; k++) tube(69 + k * 6, 0, z, 0.15f, 69 + k * 6, 2.4f, z, 0.15f, 1, RGB(230,50,50));
        tube(69, 2.4f, z, 0.15f, 75, 2.4f, z, 0.15f, 1, RGB(230,50,50));
        for (int k = 0; k <= 8; k++) tube(69 + k * 0.75f, 2.4f, z, 0.02f, 69 + k * 0.75f, 0, b, 0.02f, 1, RGB(240,240,245)); }
    for (int u = 43; u < 101; u += 2) for (int e = 0; e < 2; e++) { float w = e ? 100.5f : 43;
        block3(u, w, u + 1.9f, w + 0.5f, 0, 1.1f, RGB(240,244,250)); block3(w, u, w + 0.5f, u + 1.9f, 0, 1.1f, RGB(240,244,250));
        block3(u, w - 0.01f, u + 1.9f, w + 0.51f, 1.1f, 1.25f, RGB(230,170,30)); block3(w - 0.01f, u, w + 0.51f, u + 1.9f, 1.1f, 1.25f, RGB(230,170,30)); }
    solid(43, 43, 101, 44, 1.2f); solid(43, 100, 101, 101, 1.2f); solid(43, 44, 44, 100, 1.2f); solid(100, 44, 101, 100, 1.2f);
    for (int k = 0; k < 4; k++) { float z = 52 + k * 13.3f; model(0, 0, 0); tube(40, 8.6f, z, 0.12f, 104, 8.6f, z, 0.12f, 1, RGB(120,130,160));
        for (int j = 0; j < 8; j++) { box(46 + j * 7.6f, 8.35f, z, 0.45f, 0.18f, 0.3f, RGB(40,44,60)); box(46 + j * 7.6f, 8.14f, z, 0.36f, 0.04f, 0.22f, RGB(255,250,225)); } }
    model(0, 0, 0); tube(72, 8.6f, 72, 0.04f, 72, 7.6f, 72, 0.04f, 1, RGB(160,170,190)); blob(72, 7.1f, 72, 0.7f, 0.7f, RGB(230,236,250));
#ifndef BAKE
    for (int k = 0; k < 9; k++) { float x = 44 + k * 6.4f; for (int e = 0; e < 2; e++) { float z = e ? 103.8f : 40.2f; deco(x, z - 0.05f, x + 4.6f, z + 0.05f, 3.2f, 5.4f, hue[(k + e) % 5]); deco(x + 0.4f, z - 0.08f, x + 4.2f, z + 0.08f, 4.0f, 4.6f, RGB(245,245,250)); } }
#endif
    for (int u = 43; u < 101; u += 3) for (int e = 0; e < 2; e++) { float w = e ? 101.4f : 42.6f; deco(u, w - 0.03f, u + 0.08f, w + 0.03f, 1.25f, 2.3f, RGB(190,215,240)); deco(w - 0.03f, u, w + 0.03f, u + 0.08f, 1.25f, 2.3f, RGB(190,215,240)); }
    disc(72, 0.022f, 72, 3.2f, RGBA(255,110,170,255)); disc(72, 0.028f, 72, 2.2f, RGBA(235,246,255,255)); disc(72, 0.034f, 72, 1.0f, RGBA(70,170,235,255));
    addChest(72, 0, 66); addChest(48, 0, 48); addChest(96, 0, 96);
}
/* ---------- Vice Pinball: an original sunset table. Screen left is +x ---------- */
typedef struct { float x, z, vx, vz, held; int on; } PBall;
static PBall pb[3];
static float flipA[2], charge, flash_[3], sling, saveT, nudgeT, tiltHeat, msgT, spinV, spinA, camZ = 58;
static int saveArmed, pscore, hiscore, balls, targets, mult, lanes, sets, lit_, tilted, jack;
static const char *msg = "";
static const float SEG[11][4] = {{60,37,60,78},{60,78,66,84},{66,84,78,84},{78,84,84,78},{84,78,84,40},{62,39,62,68},
    {62,52,64,45.6f},{84,52,80,45.6f},{60,39,62,39},{66,58,67.5f,51},{78,58,76.5f,51}};      /* last two are slingshots */
static const float BUMP[3][2] = {{68,71},{76,71},{72,64.5f}};
static const float LANE[3][2] = {{79,77},{72,81},{65,77}};
#define SCOOPX 81.2f
#define SCOOPZ 66
static void say(const char *m) { msg = m; msgT = 2.2f; }
static void serve(void) { pb[0] = (PBall){61, 40, 0, 0, 0, 1}; charge = 0; }
static void pinReset(void) {
    memset(pb, 0, sizeof(pb)); pscore = 0; balls = 3; targets = lanes = sets = lit_ = tilted = jack = 0; mult = 1;
    saveT = 0; saveArmed = 1; tiltHeat = 0; serve(); say("HOLD CROSS TO LAUNCH");
}
static int bounce(PBall *b, float ax, float az, float cx, float cz, float r, float e, float kick) {
    float dx = cx - ax, dz = cz - az, t = ((b->x - ax) * dx + (b->z - az) * dz) / (dx * dx + dz * dz + 1e-6f);
    t = fminf(1, fmaxf(0, t));
    float nx = b->x - ax - dx * t, nz = b->z - az - dz * t, d = sqrtf(nx * nx + nz * nz);
    if (d >= r || d < 1e-4f) return 0;
    nx /= d; nz /= d; b->x = ax + dx * t + nx * r; b->z = az + dz * t + nz * r;
    float vn = b->vx * nx + b->vz * nz;
    if (vn < 0) { b->vx -= (1 + e) * vn * nx; b->vz -= (1 + e) * vn * nz; }
    b->vx += nx * kick; b->vz += nz * kick;
    return 1;
}
static void points(int v) { pscore += v * mult; if (pscore > hiscore) hiscore = pscore; }
static void multiball(void) {
    for (int i = 0, k = 0; i < 3; i++) if (!pb[i].on) { pb[i] = (PBall){SCOOPX - 2 - k * 2, SCOOPZ + k, -16.0f - k * 7, 10, 0, 1}; k++; }
    jack = 1; lit_ = 0; saveT = 10; say("MULTIBALL"); play(S_BOOM);
}
static void pinUpdate(unsigned held, unsigned hit, float dt) {
    msgT -= dt;
    if (balls <= 0) { if (hit & SCE_CTRL_CROSS) pinReset(); return; }
    int in[2] = {!tilted && (held & SCE_CTRL_LTRIGGER) != 0, !tilted && (held & SCE_CTRL_RTRIGGER) != 0};
    if ((hit & (SCE_CTRL_LTRIGGER | SCE_CTRL_RTRIGGER)) && !tilted) play(S_CLICK);
    tiltHeat = fmaxf(0, tiltHeat - dt * 0.5f); nudgeT -= dt;
    if ((hit & (SCE_CTRL_LEFT | SCE_CTRL_RIGHT | SCE_CTRL_UP)) && !tilted) {      /* nudge the cabinet */
        for (int i = 0; i < 3; i++) if (pb[i].on) { pb[i].vx += hit & SCE_CTRL_LEFT ? 7 : (hit & SCE_CTRL_RIGHT ? -7 : 0); pb[i].vz += hit & SCE_CTRL_UP ? 7 : 2; }
        nudgeT = 0.15f; play(S_RELOAD);
        if ((tiltHeat += 1) > 3) { tilted = 1; say("TILT"); play(S_HURT); }
        else if (tiltHeat > 2) say("CAREFUL");
    }
    for (int i = 0; i < 3; i++) flash_[i] -= dt;
    sling -= dt; saveT -= dt; spinA += spinV * dt; spinV *= 1 - dt * 1.4f;
    {   /* plunger: any ball sat in the lane. with others still in play it fires itself */
        int live = pb[0].on + pb[1].on + pb[2].on, waiting = 0;
        for (int i = 0; i < 3; i++) {
            if (!pb[i].on || pb[i].held > 0 || pb[i].x >= 62 || pb[i].z >= 41.5f || fabsf(pb[i].vz) >= 6) continue;
            if (live > 1) { pb[i].vz = 47; play(S_BOOM); }
            else if (held & SCE_CTRL_CROSS) { charge = fminf(1, charge + dt * 0.9f); waiting = 1; }
            else if (charge > 0) { pb[i].vz = 34 + charge * 18; charge = 0; if (saveArmed) { saveT = 8; saveArmed = 0; } play(S_BOOM); }
            else waiting = 1;
        }
        if (!waiting) charge = 0;
    }
    float h = dt / 8;
    for (int step = 0; step < 8; step++) {
        for (int f = 0; f < 2; f++) flipA[f] = fminf(0.5f, fmaxf(-0.5f, flipA[f] + (in[f] ? 13 : -9) * h));
        for (int q = 0; q < 3; q++) {
            PBall *b = &pb[q];
            if (!b->on) continue;
            if (b->held > 0) {                                                        /* sat in the scoop */
                if ((b->held -= h) <= 0) { b->vx = -22; b->vz = -6; b->x = SCOOPX - 2.2f; play(S_BOOM); }
                continue;
            }
            b->vz -= 22 * h; b->x += b->vx * h; b->z += b->vz * h;
            for (int i = 0; i < 9; i++) bounce(b, SEG[i][0], SEG[i][1], SEG[i][2], SEG[i][3], 0.7f, 0.45f, 0);
            for (int i = 9; i < 11; i++) if (bounce(b, SEG[i][0], SEG[i][1], SEG[i][2], SEG[i][3], 0.75f, 0.4f, 9)) { sling = 0.15f; points(10); play(S_CLICK); }
            for (int i = 0; i < 3; i++) if (bounce(b, BUMP[i][0], BUMP[i][1], BUMP[i][0], BUMP[i][1], 2.5f, 0.5f, 14)) { flash_[i] = 0.15f; points(100); play(S_DING); }
            for (int i = 0; i < 5; i++) if (!(targets >> i & 1) && bounce(b, 66.5f + i * 2.2f, 78, 67.7f + i * 2.2f, 78, 0.9f, 0.6f, 3)) {
                targets |= 1 << i; points(500); play(S_GULP);
                if (targets == 31) { targets = 0; sets++; points(5000); lit_ = 1; say("MULTIBALL LIT"); play(S_DING); }
            }
            for (int i = 0; i < 3; i++) if (!(lanes >> i & 1) && fabsf(b->x - LANE[i][0]) < 1.8f && fabsf(b->z - LANE[i][1]) < 1.2f) {
                lanes |= 1 << i; points(1000); play(S_CLICK);
                if (lanes == 7) { lanes = 0; if (mult < 8) mult++; say("MULTIPLIER UP"); play(S_DING); }
            }
            if (fabsf(b->x - 64.2f) < 1.6f && fabsf(b->z - 64) < 0.8f) { if (fabsf(spinV) < 4) play(S_CLICK); spinV = b->vz * 2; points(5); }
            float sx = b->x - SCOOPX, sz = b->z - SCOOPZ;
            if (sx * sx + sz * sz < 2.6f && b->vx * b->vx + b->vz * b->vz < 1400) {
                b->held = 1.2f; b->x = SCOOPX; b->z = SCOOPZ; b->vx = b->vz = 0; play(S_GULP);
                if (lit_) multiball();
                else if (jack) { points(25000); say("JACKPOT"); }
                else { points(2000); say("SCOOP"); }
            }
            for (int f = 0; f < 2; f++) {                                     /* 0 = left flipper */
                float px_ = f ? 64 : 80, dir = f ? 1 : -1, tx = px_ + dir * cosf(flipA[f]) * 6.4f, tz = 45 + sinf(flipA[f]) * 6.4f;
                float along = fminf(1, fabsf(b->x - px_) / 6.4f);
                bounce(b, px_, 45, tx, tz, 1.15f, 0.25f, in[f] && flipA[f] < 0.49f ? 6 + 26 * along : 0);
            }
            for (int o = q + 1; o < 3; o++) if (pb[o].on && pb[o].held <= 0) {
                float dx = pb[o].x - b->x, dz = pb[o].z - b->z, d = sqrtf(dx * dx + dz * dz);
                if (d < 1.4f && d > 0.01f) { dx /= d; dz /= d; float push = (b->vx - pb[o].vx) * dx + (b->vz - pb[o].vz) * dz;
                    if (push > 0) { b->vx -= push * dx; b->vz -= push * dz; pb[o].vx += push * dx; pb[o].vz += push * dz; } }
            }
            float sp = sqrtf(b->vx * b->vx + b->vz * b->vz);
            if (sp > 55) { b->vx *= 55 / sp; b->vz *= 55 / sp; }
            if (b->z < 36) {
                b->on = 0;
                int left_ = pb[0].on + pb[1].on + pb[2].on;
                if (left_ == 1) jack = 0;
                if (saveT > 0 && !tilted && left_ == 0) { serve(); say("BALL SAVED"); saveT = 0; play(S_DING); }
                else if (left_ == 0) { balls--; tilted = 0; tiltHeat = 0; jack = 0; mult = 1; play(S_HURT); if (balls > 0) { serve(); saveArmed = 1; say("NEXT BALL"); } }
            }
        }
    }
    float follow = 58;
    for (int i = 0; i < 3; i++) if (pb[i].on) { follow = 58 + (pb[i].z - 58) * 0.18f; break; }
    camZ += (follow - camZ) * fminf(1, dt * 3);
}
static void pinDraw(float t) {
    model(0, 0, 0);
    for (int i = 0; i < 3; i++) if (pb[i].on) ball(pb[i].x, 0.75f, pb[i].z, 0.7f, RGB(225,232,245));
    for (int f = 0; f < 2; f++) { float px_ = f ? 64 : 80, dir = f ? 1 : -1;
        tube(px_, 0.6f, 45, 0.75f, px_ + dir * cosf(flipA[f]) * 6.4f, 0.6f, 45 + sinf(flipA[f]) * 6.4f, 0.4f, 1, RGB(245,60,80)); }
    for (int i = 0; i < 3; i++) { float x = BUMP[i][0], z = BUMP[i][1]; int on = flash_[i] > 0;
        tube(x, 0, z, 1.3f, x, 1.6f, z, 1.3f, 1, RGB(230,232,240));
        tube(x, 1.6f, z, on ? 2.1f : 1.8f, x, 2.1f, z, on ? 2.1f : 1.8f, 1, on ? RGB(255,255,220) : RGB(255,140,30));
        flat(x - 0.9f, z - 0.9f, x + 0.9f, z + 0.9f, 2.14f, on ? RGB(255,255,255) : RGB(200,40,120)); }
    for (int i = 0; i < 5; i++) if (!(targets >> i & 1)) block3(66.5f + i * 2.2f, 77.8f, 67.7f + i * 2.2f, 78.2f, 0, 1.4f, RGB(60,230,255));
    for (int i = 9; i < 11; i++) tube(SEG[i][0], 0.7f, SEG[i][1], 0.3f, SEG[i][2], 0.7f, SEG[i][3], 0.3f, 1, sling > 0 ? RGB(255,255,200) : RGB(90,255,140));
    model(0, 0, 0);
    for (int i = 0; i < 3; i++) flat(LANE[i][0] - 1.2f, LANE[i][1] - 0.8f, LANE[i][0] + 1.2f, LANE[i][1] + 0.8f, 0.06f, lanes >> i & 1 ? RGB(255,240,90) : RGB(90,60,130));
    int blink = (int)(t * 5) & 1;
    for (int i = 0; i < 12; i++) { float a = i * PI / 6, b = a + PI / 6;
        float p[3] = {SCOOPX, 0.07f, SCOOPZ}, q[3] = {SCOOPX + cosf(a) * 1.8f, 0.07f, SCOOPZ + sinf(a) * 1.8f}, r[3] = {SCOOPX + cosf(b) * 1.8f, 0.07f, SCOOPZ + sinf(b) * 1.8f};
        quad(p, q, r, r, (lit_ || jack) && blink ? RGB(255,80,200) : RGB(20,10,30)); }
    box(64.2f, 1.1f, 64, 1.3f, fabsf(cosf(spinA)) * 0.8f + 0.05f, fabsf(sinf(spinA)) * 0.5f + 0.06f, RGB(255,210,60));
    if (saveT > 0 && blink) flat(70.5f, 41, 73.5f, 43, 0.05f, RGB(120,255,160));
    block3(60.3f, 37, 61.7f, 39 - charge * 1.5f, 0, 1, RGB(250,200,40));
}
static void pinball(void) {
    model(0, 0, 0);
    flat(0, 0, 144, 144, -4, RGB(16,10,30));
    for (int x = 60; x < 84; x += 2) for (int z = 36; z < 84; z += 2) {
        float k = (z - 36) / 48.0f;
        flat(x, z, x + 2, z + 2, 0, shade(RGB(60 + k * 150, 25 + k * 40, 120 - k * 20), 0.85f + ((x + z) & 2) * 0.06f));
    }
    for (int k = 0; k < 9; k++) {                                              /* striped setting sun */
        float z = 55 + k * 1.3f, w = sqrtf(fmaxf(0, 1 - (k * 1.3f - 3) * (k * 1.3f - 3) / 70)) * 8;
        flat(72 - w, z, 72 + w, z + 0.9f, 0.02f, RGB(255, 90 + k * 18, 120 - k * 9));
    }
    for (int s = -1; s <= 1; s += 2) {                                          /* palm art */
        float x = 72 + s * 8.5f;
        flat(x - 0.25f, 53, x + 0.25f, 61, 0.03f, RGB(30,12,45));
        for (int i = 0; i < 6; i++) { float a = i * PI / 3, p[3] = {x, 0.035f, 61}, q[3] = {x + cosf(a) * 3, 0.035f, 61 + sinf(a) * 2}, r[3] = {x + cosf(a + 0.35f) * 2.2f, 0.035f, 61 + sinf(a + 0.35f) * 1.6f}; quad(p, q, r, r, RGB(30,12,45)); }
    }
    for (int k = 0; k < 5; k++) flat(71.3f, 46 + k * 1.8f, 72.7f, 47 + k * 1.8f, 0.03f, RGB(80,230,255));
    for (int i = 0; i < 9; i++) { tube(SEG[i][0], 0.8f, SEG[i][1], 0.35f, SEG[i][2], 0.8f, SEG[i][3], 0.35f, 1, RGB(200,208,225)); tube(SEG[i][0], 0, SEG[i][1], 0.4f, SEG[i][0], 1.2f, SEG[i][1], 0.4f, 1, RGB(120,128,150)); }
    block3(59, 36, 59.6f, 85, -4, 1.4f, RGB(150,35,70)); block3(84.4f, 36, 85, 85, -4, 1.4f, RGB(150,35,70)); block3(59, 85, 85, 86, -4, 7, RGB(35,20,65));
    for (int k = 0; k < 40; k++) block3(60 + k % 20 * 1.2f, 84.9f, 60.6f + k % 20 * 1.2f, 85, 1.2f + k / 20 * 4.6f, 1.7f + k / 20 * 4.6f, k % 3 ? RGB(255,210,60) : RGB(255,60,150));
    sign3d(72, 2.4f, 84.8f, 0, 0.5f, "VICE PINBALL", RGB(90,240,255));
    pinReset();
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
/* ---------- Shared bits for the newer maps ---------- */
static float forgeX = -100, forgeZ;          /* weapon upgrade machine */
static float lava[24][4];
static int lavaN, ownStart;
static float trainT, trainX = -999;
static void startAt(float x, float z) { startX = x; startZ = z; ownStart = 1; }
static const char *fontKeys = "0123456789ACDEGLMOPRSTVWFIQUN<>BHJKXYZ";
static const int fontBits[] = {075557,026227,071747,071717,055711,074717,074757,071111,075757,075717,
    025755,034443,065556,074747,034553,044447,057755,025552,065644,065655,034216,072222,055552,055775,074744,072227,025563,055557,065555,012421,042124,065656,055755,011152,055655,055255,055222,071247};
/* 3D lettering. face: which way the reader is looking: 0 +z, 1 -z, 2 +x, 3 -x */
static void sign3d(float x, float y, float z, int face, float s, const char *t, unsigned c) {
    float dx = face == 0 ? -1 : (face == 1 ? 1 : 0), dz = face == 2 ? 1 : (face == 3 ? -1 : 0);
    float u = -((int)strlen(t) * 4 - 1) * s / 2;
    model(0, 0, 0);
    for (; *t; t++, u += 4 * s) {
        const char *k = strchr(fontKeys, *t);
        if (!k) continue;
        for (int i = 0; i < 15; i++)
            if (fontBits[k - fontKeys] >> (14 - i) & 1) {
                float a = u + (i % 3 + 0.5f) * s;
                box(x + dx * a, y + (2 - i / 3) * s, z + dz * a, dx ? s / 2 : 0.03f, s / 2, dz ? s / 2 : 0.03f, c);
            }
    }
}
static void wallB(float x0, float z0, float x1, float z1, float h, unsigned c) {  /* solid, drawn, shadowed */
    int from = nv;
    block3(x0, z0, x1, z1, 0, h, c); solid(x0, z0, x1, z1, h);
    cast(buf, from, nv, shad, &shadN, 90000, 0);
}
static void deco(float x0, float z0, float x1, float z1, float y0, float y1, unsigned c) { block3(x0, z0, x1, z1, y0, y1, c); }
static void paint(int x0, int z0, int x1, int z1, float y, unsigned c, int step) {   /* mottled ground */
    model(0, 0, 0);
    for (int x = x0; x < x1; x += step)
        for (int z = z0; z < z1; z += step)
            flat(x, z, fminf(x + step, x1), fminf(z + step, z1), y, shade(c, 0.92f + ((x * 13 + z * 7 + x * z) & 15) * 0.011f));
}
static void steps(int x, int z, int dx, int dz, int wide, int n, unsigned c) {   /* climb along (dx,dz), 0.5 m rise */
    for (int k = 0; k < n; k++) {
        int a = x + dx * k, b = z + dz * k;
        wallB(a, b, a + (dx ? 1 : wide), b + (dz ? 1 : wide), 0.5f * (k + 1), shade(c, k & 1 ? 1 : 0.85f));
    }
}
/* ---------- Street dressing shared by the maps ---------- */
static int freeAt(float x, float z) { return x > 1 && z > 1 && x < G - 2 && z < G - 2 && height[(int)x][(int)z] == 0; }
static void tufts(int n, int x0, int z0, int x1, int z1, unsigned c) {
    model(0, 0, 0);
    for (int i = 0; i < n; i++) {
        float x = x0 + rand() % ((x1 - x0) * 10) * 0.1f, z = z0 + rand() % ((z1 - z0) * 10) * 0.1f;
        if (!freeAt(x, z)) continue;
        for (int k = 0; k < 3; k++) {
            float a = k * 2.1f + i, h = 0.18f + (i + k) % 4 * 0.06f;
            local(x + cosf(a) * 0.09f, 0.02f, z + sinf(a) * 0.09f, shade(c, 0.75f)); local(x - cosf(a) * 0.09f, 0.02f, z - sinf(a) * 0.09f, shade(c, 0.75f));
            local(x + sinf(a) * 0.12f, h, z + cosf(a) * 0.12f, shade(c, 1.15f));
        }
    }
}
static void pebbles(int n, int x0, int z0, int x1, int z1, unsigned c) {
    model(0, 0, 0);
    for (int i = 0; i < n; i++) {
        float x = x0 + rand() % ((x1 - x0) * 10) * 0.1f, z = z0 + rand() % ((z1 - z0) * 10) * 0.1f, s = 0.08f + rand() % 10 * 0.02f;
        if (freeAt(x, z)) flat(x, z, x + s, z + s * 0.8f, 0.02f, shade(c, 0.8f + i % 5 * 0.1f));
    }
}
static void lampPost(float x, float z, unsigned glow) {
    model(0, 0, 0);
    tube(x, 0, z, 0.14f, x, 0.5f, z, 0.1f, 1, RGB(42,44,58)); tube(x, 0.5f, z, 0.07f, x, 3.6f, z, 0.05f, 1, RGB(52,54,70));
    box(x, 3.65f, z, 0.24f, 0.05f, 0.24f, RGB(42,44,58)); box(x, 3.86f, z, 0.17f, 0.17f, 0.17f, glow); box(x, 4.08f, z, 0.26f, 0.06f, 0.26f, RGB(42,44,58));
    glowPool(x, z, 3.6f, (glow & 0xFFFFFF) | 0x50000000);
    addGlow(x, 3.86f, z, 0.95f, (glow & 0xFFFFFF) | 0x80000000, 3.8f);
}
static void bulbs(float x0, float y0, float z0, float x1, float y1, float z1) {   /* sagging string of lights */
    float len = sqrtf((x1 - x0) * (x1 - x0) + (z1 - z0) * (z1 - z0));
    int n = fmaxf(3, len / 1.2f);
    model(0, 0, 0);
    float px_ = x0, py_ = y0, pz_ = z0;
    for (int i = 1; i <= n; i++) {
        float t = (float)i / n, x = x0 + (x1 - x0) * t, z = z0 + (z1 - z0) * t, y = y0 + (y1 - y0) * t - sinf(t * PI) * len * 0.05f;
        float a[3] = {px_, py_, pz_}, b[3] = {x, y, z}, c[3] = {x, y + 0.035f, z}, d[3] = {px_, py_ + 0.035f, pz_};
        quad(a, b, c, d, RGB(30,28,36));
        if (i < n) { unsigned bc = i % 3 == 0 ? RGB(255,120,170) : (i % 3 == 1 ? RGB(255,225,140) : RGB(130,225,255)); box(x, y - 0.1f, z, 0.07f, 0.09f, 0.07f, bc); addGlow(x, y - 0.1f, z, 0.36f, (bc & 0xFFFFFF) | 0x66000000, 0); }
        px_ = x; py_ = y; pz_ = z;
    }
}
static void bench(float x, float z, unsigned c) {
    deco(x, z, x + 2, z + 0.6f, 0.42f, 0.52f, c); deco(x, z + 0.52f, x + 2, z + 0.62f, 0.62f, 1.05f, c);
    for (int k = 0; k < 2; k++) deco(x + 0.15f + k * 1.6f, z + 0.05f, x + 0.25f + k * 1.6f, z + 0.6f, 0, 0.42f, RGB(50,52,64));
}
static void fence(float x0, float z0, float x1, float z1, unsigned c) {
    float len = fmaxf(fabsf(x1 - x0), fabsf(z1 - z0));
    int n = fmaxf(1, len / 1.5f);
    for (int i = 0; i <= n; i++) { float x = x0 + (x1 - x0) * i / n, z = z0 + (z1 - z0) * i / n; deco(x - 0.07f, z - 0.07f, x + 0.07f, z + 0.07f, 0, 1.0f + (i & 1) * 0.08f, c); }
    float a = fminf(x0, x1), b = fmaxf(x0, x1), d = fminf(z0, z1), e = fmaxf(z0, z1);
    for (int k = 0; k < 2; k++) deco(a - 0.03f, d - 0.03f, b + 0.03f, e + 0.03f, 0.4f + k * 0.4f, 0.48f + k * 0.4f, shade(c, 0.85f));
}
static void rubble(float x, float z, unsigned c) {
    model(0, 0, 0);
    for (int i = 0; i < 11; i++) {
        float dx = (rand() % 200 - 100) * 0.012f, dz = (rand() % 200 - 100) * 0.012f, s = 0.1f + rand() % 10 * 0.022f;
        box(x + dx, s * 0.6f, z + dz, s, s * 0.6f, s * 0.8f, shade(c, 0.75f + i % 4 * 0.13f));
    }
    shadow(x, z, 1.6f);
}
static void wreck(int x, int z, unsigned paint_) {      /* abandoned car, lengthwise along x */
    wallB(x, z, x + 4, z + 2, 0.85f, paint_);
    deco(x + 1.0f, z + 0.15f, x + 2.9f, z + 1.85f, 0.85f, 1.5f, shade(paint_, 0.85f));
    deco(x + 1.2f, z + 0.12f, x + 1.9f, z + 1.88f, 0.98f, 1.38f, RGB(70,110,140)); deco(x + 2.05f, z + 0.12f, x + 2.7f, z + 1.88f, 0.98f, 1.38f, RGB(70,110,140));
    for (int e = 0; e < 2; e++) deco(e ? x + 3.98f : x - 0.02f, z + 0.25f, e ? x + 4.03f : x + 0.03f, z + 1.75f, 0.45f, 0.65f, e ? RGB(220,60,50) : RGB(255,240,200));
    model(0, 0, 0);
    for (int k = 0; k < 4; k++) { float wx = x + (k & 1 ? 3.2f : 0.8f), wz = z + (k & 2 ? 2.05f : -0.05f);
        tube(wx, 0.38f, wz - 0.12f, 0.38f, wx, 0.38f, wz + 0.12f, 0.38f, 1, RGB(24,22,26)); tube(wx, 0.38f, wz - 0.14f, 0.16f, wx, 0.38f, wz + 0.14f, 0.16f, 1, RGB(170,175,188)); }
}
static void pine(float x, float z, float h, int block) {
    model(0, 0, 0);
    tube(x, 0, z, 0.22f, x, h * 0.3f, z, 0.18f, 1, RGB(96,66,48));
    for (int k = 0; k < 3; k++) tube(x, h * (0.22f + k * 0.22f), z, h * (0.24f - k * 0.055f), x, h * (0.56f + k * 0.22f), z, 0.04f, 1, k & 1 ? RGB(44,98,78) : RGB(34,82,68));
    tube(x, h * 0.86f, z, h * 0.06f, x, h * 1.02f, z, 0.03f, 1, RGB(238,242,250));
    if (block) { solid((int)x, (int)z, (int)x + 1, (int)z + 1, h); shadow(x, z, h * 0.28f); }
}
static void pallets(float x, float z) {
    for (int k = 0; k < 4; k++) { float y = k * 0.16f; deco(x, z, x + 1.2f, z + 1.0f, y + 0.1f, y + 0.15f, RGB(180,140,90));
        for (int j = 0; j < 3; j++) deco(x + j * 0.52f, z, x + j * 0.52f + 0.14f, z + 1.0f, y, y + 0.1f, RGB(140,104,66)); }
}
static void tyres(float x, float z) {
    model(0, 0, 0);
    for (int k = 0; k < 3; k++) { tube(x, k * 0.3f, z, 0.55f, x, k * 0.3f + 0.26f, z, 0.55f, 1, RGB(30,28,32)); tube(x, k * 0.3f + 0.26f, z, 0.28f, x, k * 0.3f + 0.28f, z, 0.28f, 1, RGB(70,68,76)); }
}
/* windows, door frames, skirting and roof clutter for walk-in buildings */
static void facade(int x0, int z0, int x1, int z1, float h, unsigned wall, int doors) {
    unsigned trim = shade(wall, 1.45f), dark = shade(wall, 0.55f), lit_ = RGB(255,214,138), cool = RGB(96,150,190);
    for (int side = 0; side < 4; side++) {
        int alongX = side < 2, door = doors & (1 << side);
        float a0 = alongX ? x0 : z0, a1 = alongX ? x1 : z1, mid = (int)((a0 + a1) / 2);
        float face = side == 0 ? z0 : (side == 1 ? z1 : (side == 2 ? x0 : x1)), out = side == 0 || side == 2 ? -1 : 1;
        #define PANEL(u0, u1, y0, y1, t, col) do { float f0 = face + out * 0.001f, f1 = face + out * (t); \
            if (alongX) deco(u0, fminf(f0, f1), u1, fmaxf(f0, f1), y0, y1, col); else deco(fminf(f0, f1), u0, fmaxf(f0, f1), u1, y0, y1, col); } while (0)
        for (int row = 0; row < (h >= 4.4f ? 2 : 1); row++)
            for (float u = a0 + 2; u <= a1 - 2; u += 3) {
                float y = row ? 2.85f : 1.0f;
                if (!row && door && fabsf(u - mid) < 2.0f) continue;
                if (y + 1.3f > h - 0.2f) continue;
                unsigned glass = ((int)(u * 3 + side + row) % 3) ? cool : lit_;
                PANEL(u - 0.72f, u + 0.72f, y, y + 1.3f, 0.05f, trim);
                PANEL(u - 0.6f, u + 0.6f, y + 0.12f, y + 1.18f, 0.07f, glass);
                PANEL(u - 0.04f, u + 0.04f, y + 0.12f, y + 1.18f, 0.09f, trim);
                PANEL(u - 0.82f, u + 0.82f, y - 0.1f, y, 0.16f, dark);
            }
        if (door) {
            PANEL(mid - 1.2f, mid - 1.0f, 0, 2.75f, 0.1f, trim); PANEL(mid + 1.0f, mid + 1.2f, 0, 2.75f, 0.1f, trim);
            PANEL(mid - 1.3f, mid + 1.3f, 2.6f, 2.85f, 0.14f, trim);
            PANEL(a0, mid - 1.2f, 0, 0.3f, 0.06f, dark); PANEL(mid + 1.2f, a1, 0, 0.3f, 0.06f, dark);
        } else PANEL(a0, a1, 0, 0.3f, 0.06f, dark);
        PANEL(a0 - 0.45f, a1 + 0.45f, h - 0.18f, h, 0.45f, trim);
        #undef PANEL
    }
    deco(x0 + 1.2f, z0 + 1.2f, x0 + 2.6f, z0 + 2.4f, h + 0.3f, h + 1.0f, RGB(176,180,192));
    deco(x1 - 2.0f, z1 - 2.0f, x1 - 1.4f, z1 - 1.4f, h + 0.3f, h + 1.2f, dark);
}
/* walk-in building with a doorway in every side listed in doors (1 south, 2 north, 4 west, 8 east) */
static void shell(int x0, int z0, int x1, int z1, float h, unsigned wall, unsigned lid, int doors) {
    int mx = (x0 + x1) / 2, mz = (z0 + z1) / 2;
    if (doors & 1) { wallB(x0, z0, mx - 1, z0 + 1, h, wall); wallB(mx + 1, z0, x1, z0 + 1, h, wall); deco(mx - 1, z0, mx + 1, z0 + 1, 2.6f, h, wall); }
    else wallB(x0, z0, x1, z0 + 1, h, wall);
    if (doors & 2) { wallB(x0, z1 - 1, mx - 1, z1, h, wall); wallB(mx + 1, z1 - 1, x1, z1, h, wall); deco(mx - 1, z1 - 1, mx + 1, z1, 2.6f, h, wall); }
    else wallB(x0, z1 - 1, x1, z1, h, wall);
    if (doors & 4) { wallB(x0, z0 + 1, x0 + 1, mz - 1, h, wall); wallB(x0, mz + 1, x0 + 1, z1 - 1, h, wall); deco(x0, mz - 1, x0 + 1, mz + 1, 2.6f, h, wall); }
    else wallB(x0, z0 + 1, x0 + 1, z1 - 1, h, wall);
    if (doors & 8) { wallB(x1 - 1, z0 + 1, x1, mz - 1, h, wall); wallB(x1 - 1, mz + 1, x1, z1 - 1, h, wall); deco(x1 - 1, mz - 1, x1, mz + 1, 2.6f, h, wall); }
    else wallB(x1 - 1, z0 + 1, x1, z1 - 1, h, wall);
    deco(x0 - 0.4f, z0 - 0.4f, x1 + 0.4f, z1 + 0.4f, h, h + 0.3f, lid);
    roof(x0, z0, x1, z1, h + 0.3f);
    facade(x0, z0, x1, z1, h, wall, doors);
    model(0, 0, 0); flat(x0 + 1, z0 + 1, x1 - 1, z1 - 1, 0.04f, shade(lid, 1.3f));
}
static void barrel(float x, float z, unsigned c) {
    model(0, 0, 0); tube(x, 0, z, 0.45f, x, 1.1f, z, 0.45f, 1, c);
    tube(x, 0.3f, z, 0.48f, x, 0.38f, z, 0.48f, 1, shade(c, 0.6f)); tube(x, 0.75f, z, 0.48f, x, 0.83f, z, 0.48f, 1, shade(c, 0.6f));
    solid((int)x, (int)z, (int)x + 1, (int)z + 1, 1.1f); shadow(x + 0.4f, z + 0.2f, 1);
}
static void deadTree(float x, float z) {
    model(0, 0, 0);
    tube(x, 0, z, 0.3f, x, 2.6f, z, 0.18f, 1, RGB(55,40,35));
    tube(x, 1.8f, z, 0.12f, x + 1.2f, 3.3f, z + 0.3f, 0.03f, 1, RGB(55,40,35));
    tube(x, 2.2f, z, 0.11f, x - 1, 3.6f, z - 0.4f, 0.03f, 1, RGB(55,40,35));
    tube(x, 2.6f, z, 0.1f, x + 0.2f, 4.2f, z - 0.2f, 0.02f, 1, RGB(55,40,35));
    solid((int)x, (int)z, (int)x + 1, (int)z + 1, 2.6f);
}
static void rimWall(unsigned c, float h) {    /* 84 m square arena edge, 30..114 */
    wallB(29, 29, 115, 30, h, c); wallB(29, 114, 115, 115, h, c); wallB(29, 30, 30, 114, h, shade(c, 0.9f)); wallB(114, 30, 115, 114, h, shade(c, 0.9f));
}
static void addLava(float x0, float z0, float x1, float z1) {
    if (lavaN >= 24) return;
    lava[lavaN][0] = x0; lava[lavaN][1] = z0; lava[lavaN][2] = x1; lava[lavaN++][3] = z1;
    model(0, 0, 0);
    flat(x0 - 0.3f, z0 - 0.3f, x1 + 0.3f, z1 + 0.3f, 0.02f, RGB(35,20,18));
    for (float x = x0; x < x1 - 0.01f; x += 1)
        for (float z = z0; z < z1 - 0.01f; z += 1) {
            int k = ((int)x * 7 + (int)z * 13) % 5;
            flat(x, z, fminf(x + 1, x1), fminf(z + 1, z1), 0.03f, k == 0 ? RGB(255,215,70) : (k < 3 ? RGB(255,120,20) : RGB(215,50,10)));
        }
    glowPool((x0 + x1) / 2, (z0 + z1) / 2, fminf(9, fmaxf(x1 - x0, z1 - z0) * 0.6f + 1.5f), RGBA(255,90,20,80));
}
static float frand(float a);
#include "park.h"
static int onLava(float x, float z) {
    for (int i = 0; i < lavaN; i++)
        if (x > lava[i][0] && x < lava[i][2] && z > lava[i][1] && z < lava[i][3]) return 1;
    return 0;
}

/* ---------- Emberton: a mining town split open by lava ---------- */
static void emberton(void) {
    field(RGB(92,74,66), RGB(70,56,54), 1, RGB(40,28,30), 0.6f);
    rimWall(RGB(62,44,42), 4);
    paint(30, 68, 114, 76, 0.01f, RGB(58,52,56), 2); paint(68, 30, 76, 114, 0.012f, RGB(58,52,56), 2);
    /* the crater: a lava ring with four stone bridges to the forge */
    paint(62, 62, 82, 82, 0.015f, RGB(84,70,70), 2);
    addLava(62, 62, 70, 66); addLava(74, 62, 82, 66); addLava(62, 78, 70, 82); addLava(74, 78, 82, 82);
    addLava(62, 66, 66, 70); addLava(62, 74, 66, 78); addLava(78, 66, 82, 70); addLava(78, 74, 82, 78);
    addLava(33, 60, 38, 62); addLava(38, 61, 46, 63); addLava(98, 86, 104, 88); addLava(104, 87, 110, 90);
    addLava(86, 34, 88, 44); addLava(87, 44, 89, 52); addLava(52, 96, 54, 108);
    forgeX = 72; forgeZ = 72;
    wallB(71, 71, 73, 73, 2.2f, RGB(62,58,78));
    deco(70.6f, 70.6f, 73.4f, 73.4f, 2.2f, 2.5f, RGB(255,190,60));
    deco(71.3f, 70.9f, 72.7f, 71, 0.7f, 1.7f, RGB(150,60,255)); deco(71.3f, 73, 72.7f, 73.1f, 0.7f, 1.7f, RGB(150,60,255));
    model(0, 0, 0); tube(72, 2.5f, 72, 0.5f, 72, 4.4f, 72, 0.12f, 1, RGB(200,205,225));
    deco(69.8f, 71.93f, 74.2f, 72.07f, 4.45f, 5.75f, RGB(34,22,44)); sign3d(72, 4.6f, 71.85f, 0, 0.19f, "FORGE", RGB(255,225,90)); sign3d(72, 4.6f, 72.15f, 1, 0.19f, "FORGE", RGB(255,225,90));
    /* two-storey tavern: bar downstairs, a balcony floor across the back */
    shell(40, 40, 60, 56, 6.6f, RGB(120,72,52), RGB(66,42,40), 2 | 4);
    sign3d(50, 5.0f, 56.5f, 1, 0.28f, "THE ASH TAP", RGB(255,180,70));
    for (int k = 0; k < 4; k++) { float x = 42.5f + k * 4.5f; deco(x, 55.95f, x + 2, 56.08f, 3.3f, 4.5f, RGB(255,205,120)); deco(x + 0.95f, 56, x + 1.05f, 56.12f, 3.3f, 4.5f, RGB(80,50,32)); }
    for (int k = 0; k < 3; k++) { float z = 43 + k * 4.5f; deco(39.92f, z, 40.05f, z + 2, 3.6f, 4.8f, RGB(255,205,120)); deco(59.95f, z, 60.08f, z + 2, 3.6f, 4.8f, RGB(255,205,120)); }
    wallB(41, 41, 59, 47, 3.0f, RGB(104,66,44));
    paint(41, 41, 59, 47, 3.02f, RGB(150,104,66), 1);
    steps(56, 52, 0, -1, 3, 6, RGB(140,96,60));
    for (int x = 41; x < 56; x++) deco(x + 0.4f, 46.85f, x + 0.5f, 46.95f, 3, 3.9f, RGB(200,160,100));
    deco(41, 46.82f, 56, 46.98f, 3.9f, 4.02f, RGB(200,160,100));
    wallB(43, 50, 45, 54, 1.1f, RGB(96,58,36)); deco(42.8f, 49.8f, 45.2f, 54.2f, 1.1f, 1.22f, RGB(190,140,80));
    for (int k = 0; k < 3; k++) { float z = 50.5f + k * 1.4f; model(0, 0, 0); tube(46.2f, 0, z, 0.08f, 46.2f, 0.75f, z, 0.08f, 1, RGB(150,150,160)); tube(46.2f, 0.75f, z, 0.35f, 46.2f, 0.85f, z, 0.35f, 1, RGB(150,40,40)); }
    for (int y = 0; y < 2; y++) { deco(41, 49.5f, 41.5f, 54.5f, 1.5f + y * 0.7f, 1.58f + y * 0.7f, RGB(80,50,32));
        for (int k = 0; k < 10; k++) deco(41.15f, 49.7f + k * 0.48f, 41.35f, 49.9f + k * 0.48f, 1.58f + y * 0.7f, 2.0f + y * 0.7f, hue[(k + y * 2) % 5]); }
    for (int k = 0; k < 2; k++) { float x = 44 + k * 9; model(0, 0, 0); tube(x, 3, 43.5f, 0.08f, x, 3.75f, 43.5f, 0.08f, 1, RGB(90,60,40)); tube(x, 3.75f, 43.5f, 0.8f, x, 3.85f, 43.5f, 0.8f, 1, RGB(170,120,75)); }
    wallB(52, 51, 54, 53, 0.9f, RGB(110,70,42));
    glowPool(50, 51, 7, RGBA(255,170,80,70));
    addChest(48, 3.0f, 43);
    /* bank, general store, chapel and two burnt cottages */
    shell(86, 54, 102, 64, 4.6f, RGB(122,112,108), RGB(70,62,70), 1 | 4);
    sign3d(94, 5.1f, 53.5f, 0, 0.3f, "BANK", RGB(235,225,190));
    for (int k = 0; k < 4; k++) deco(87.5f + k * 4.2f, 53.4f, 88.1f + k * 4.2f, 54, 0, 4.6f, RGB(196,188,176));
    wallB(90, 59, 98, 60, 1.1f, RGB(90,70,60));
    shell(40, 84, 56, 94, 3.8f, RGB(95,108,104), RGB(60,58,64), 1 | 8);
    sign3d(48, 4.3f, 83.5f, 0, 0.26f, "STORE", RGB(230,235,210));
    wallB(43, 87, 45, 91, 1.4f, RGB(120,90,60)); wallB(49, 89, 53, 90, 1.4f, RGB(120,90,60));
    shell(88, 94, 100, 108, 5, RGB(150,135,128), RGB(75,48,48), 1 | 4);
    wallB(100, 98, 104, 104, 9, RGB(140,124,118)); model(0, 0, 0); tube(102, 9, 101, 2.6f, 102, 13, 101, 0.1f, 1, RGB(75,48,48));
    for (int k = 0; k < 3; k++) { wallB(91, 98 + k * 3, 93, 99 + k * 3, 0.9f, RGB(96,62,44)); wallB(95, 98 + k * 3, 97, 99 + k * 3, 0.9f, RGB(96,62,44)); }
    wallB(58, 100, 66, 101, 2.6f, RGB(88,62,52)); wallB(58, 101, 59, 108, 1.6f, RGB(88,62,52)); wallB(65, 101, 66, 105, 2.0f, RGB(88,62,52));
    wallB(98, 36, 108, 37, 2.8f, RGB(88,62,52)); wallB(107, 37, 108, 45, 1.8f, RGB(88,62,52));
    /* wrecked ore truck, crates, barrels and dead trees */
    wallB(78, 42, 82, 50, 1.3f, RGB(150,88,40)); deco(78.3f, 47.5f, 81.7f, 50, 1.3f, 2.5f, RGB(130,70,34)); deco(78.5f, 49.9f, 81.5f, 50.1f, 1.7f, 2.3f, RGB(60,70,90));
    for (int k = 0; k < 4; k++) { model(0, 0, 0); float x = k & 1 ? 82.2f : 77.8f, z = k & 2 ? 48.5f : 43.5f; tube(x, 0.6f, z - 0.6f, 0.6f, x, 0.6f, z + 0.6f, 0.6f, 1, RGB(25,22,24)); }
    crate(34, 100); crate(36, 101); crate(108, 66); crate(62, 34);
    barrel(58.5f, 58.5f, RGB(170,50,40)); barrel(84.5f, 66.5f, RGB(60,90,110)); barrel(66.5f, 90.5f, RGB(170,50,40)); barrel(108.5f, 108.5f, RGB(60,90,110));
    deadTree(36.5f, 70.5f); deadTree(60.5f, 112); deadTree(108.5f, 78.5f); deadTree(80.5f, 32.5f); deadTree(34.5f, 34.5f);
    model(0, 0, 0);
    for (int i = 0; i < 60; i++) { float a = i * 0.1047f, q = 52 + i * 7 % 13; blob(72 + cosf(a * 1.0f) * q, -1, 72 + sinf(a) * q, 7 + i % 4, 5 + i * 5 % 7, RGB(48,32,36)); }
    /* street dressing */
    tufts(420, 31, 31, 113, 113, RGB(130,104,74)); pebbles(500, 31, 31, 113, 113, RGB(70,58,56));
    for (int k = 0; k < 5; k++) { lampPost(36 + k * 17, 66.8f, RGB(255,170,80)); if (k != 2) lampPost(77.2f, 36 + k * 17, RGB(255,170,80)); }
    for (int k = 0; k < 6; k++) { float x = 34 + k * 15; model(0, 0, 0); tube(x, 0, 78, 0.16f, x + 0.3f, 6, 78, 0.12f, 1, RGB(70,50,40)); box(x + 0.3f, 5.7f, 78, 0.08f, 0.08f, 0.7f, RGB(70,50,40));
        if (k < 5) { float a[3] = {x + 0.3f, 5.7f, 78.6f}, b[3] = {x + 15.3f, 5.7f, 78.6f}, c[3] = {x + 15.3f, 5.74f, 78.6f}, d[3] = {x + 0.3f, 5.74f, 78.6f}; quad(a, b, c, d, RGB(24,18,22)); } }
    wreck(34, 80, RGB(88,56,48)); wreck(96, 70, RGB(60,66,72)); wreck(62, 46, RGB(120,70,40));
    rubble(57, 66, RGB(120,104,100)); rubble(90, 78, RGB(120,104,100)); rubble(61, 92, RGB(130,90,70)); rubble(104, 40, RGB(120,104,100)); rubble(44, 66, RGB(130,90,70)); rubble(84, 106, RGB(120,104,100));
    fence(84, 92, 84, 108, RGB(52,38,34)); fence(34, 58, 34, 44, RGB(96,70,54)); fence(62, 112, 80, 112, RGB(96,70,54));
    for (int k = 0; k < 8; k++) { float x = 103.5f + (k & 1) * 4, z = 90 + (k / 2) * 3.4f; deco(x, z, x + 0.8f, z + 0.2f, 0, 0.9f, RGB(130,126,134)); deco(x + 0.15f, z, x + 0.65f, z + 0.2f, 0.9f, 1.1f, RGB(130,126,134)); }
    bench(88, 66.3f, RGB(96,66,46)); bench(42, 82, RGB(96,66,46)); pallets(46, 96); tyres(84.5f, 47.5f);
    addBike(68, 46); addBike(70.5f, 46);
    startAt(72, 56);
    addChest(50, 0, 49); addChest(94, 0, 62); addChest(94, 0, 101); addChest(48, 0, 92); addChest(34, 0, 110);
}

/* ---------- High Tide: a three-hulled party yacht far out at sea ---------- */
static const int armZ[3][2] = {{26, 38}, {60, 72}, {88, 96}};      /* cross decks that tie the three hulls together */
/* half width of a hull at z (0: main, 1 and 2: outriggers); 0 where it does not reach */
static float hullAt(int h, float z) {
    if (h) {
        if (z < 18 || z > 106) return 0;
        if (z < 24) return 2.6f + (z - 18) * 0.233f;
        return z < 78 ? 4 : fmaxf(0.25f, 4 * (1 - powf((z - 78) / 28, 2.0f)));
    }
    if (z < 8 || z > 134) return 0;
    if (z < 14) return 14 + (z - 8) * 0.333f;
    return z < 96 ? 16 : fmaxf(0.4f, 16 * (1 - powf((z - 96) / 38, 2.2f)));
}
static float hullX(int h) { return 72 + (h ? (h == 1 ? -28 : 28) : 0); }
#define TEAK RGB(192,140,90)
#define HULL RGB(238,241,248)
#define NAVY RGB(24,44,94)
#define TRIM RGB(222,184,92)
#define GLASS RGB(58,118,176)
#define WALNUT RGB(122,78,52)
#define CREAM RGB(232,224,210)
#define STEEL RGB(150,158,172)
/* a rail you can see through (not solid) */
static void railRun(float x0, float z0, float x1, float z1, float y) {
    int n = fmaxf(1, fmaxf(fabsf(x1 - x0), fabsf(z1 - z0)) / 2);
    for (int i = 0; i <= n; i++) { float x = x0 + (x1 - x0) * i / n, z = z0 + (z1 - z0) * i / n; deco(x - 0.04f, z - 0.04f, x + 0.04f, z + 0.04f, y, y + 1.0f, RGB(200,206,220)); }
    float a = fminf(x0, x1), b = fmaxf(x0, x1), c = fminf(z0, z1), d = fmaxf(z0, z1);
    deco(a - 0.05f, c - 0.05f, b + 0.05f, d + 0.05f, y + 1.0f, y + 1.09f, RGB(150,96,58));
    deco(a - 0.02f, c - 0.02f, b + 0.02f, d + 0.02f, y + 0.5f, y + 0.54f, RGB(216,222,234));
}
static void lounger(float x, float z, float y, int dir, unsigned c) {
    deco(x, z, x + 0.9f, z + 2, y + 0.25f, y + 0.38f, RGB(250,250,250));
    float hz_ = dir > 0 ? z + 1.6f : z;
    deco(x, hz_, x + 0.9f, hz_ + 0.4f, y + 0.38f, y + 0.75f, RGB(250,250,250));
    deco(x + 0.1f, z + 0.15f, x + 0.8f, z + 1.85f, y + 0.38f, y + 0.44f, c);
    for (int k = 0; k < 4; k++) deco(x + (k & 1) * 0.8f, z + (k / 2) * 1.8f, x + (k & 1) * 0.8f + 0.1f, z + (k / 2) * 1.8f + 0.1f, y, y + 0.25f, RGB(170,176,190));
}
static void parasol(float x, float z, float y, unsigned c) {
    model(0, 0, 0);
    tube(x, y, z, 0.05f, x, y + 2.4f, z, 0.05f, 1, RGB(210,214,226));
    for (int i = 0; i < 10; i++) {
        float a = i * PI / 5, b = a + PI / 5;
        float p[3] = {x, y + 2.75f, z}, q[3] = {x + cosf(a) * 1.7f, y + 2.2f, z + sinf(a) * 1.7f}, r[3] = {x + cosf(b) * 1.7f, y + 2.2f, z + sinf(b) * 1.7f};
        quad(p, q, r, r, i & 1 ? c : RGB(250,248,240));
    }
}
static void table(float x, float z, float y, int solid_) {
    model(0, 0, 0);
    tube(x, y, z, 0.1f, x, y + 0.75f, z, 0.1f, 1, RGB(190,194,206));
    tube(x, y + 0.75f, z, 0.75f, x, y + 0.82f, z, 0.75f, 1, HULL);
    blob(x - 0.2f, y + 0.95f, z, 0.09f, 0.14f, RGB(60,150,90)); blob(x + 0.25f, y + 0.92f, z + 0.15f, 0.07f, 0.1f, RGB(240,120,150));
    if (solid_) solid((int)x, (int)z, (int)x + 1, (int)z + 1, 0.85f);
}
/* long white sofa facing into the middle */
static void couch(float x0, float z0, float x1, float z1, int side, unsigned cush) {
    wallB(x0, z0, x1, z1, 0.5f, RGB(246,246,250));
    if (x1 - x0 < z1 - z0) { float bx = side < 0 ? x0 : x1 - 0.25f; deco(bx, z0, bx + 0.25f, z1, 0.5f, 1.0f, RGB(246,246,250));
        for (float z = z0 + 0.3f; z < z1 - 0.5f; z += 1.2f) deco(x0 + 0.3f, z, x1 - 0.3f, z + 0.8f, 0.5f, 0.62f, cush); }
    else { float bz = side < 0 ? z0 : z1 - 0.25f; deco(x0, bz, x1, bz + 0.25f, 0.5f, 1.0f, RGB(246,246,250));
        for (float x = x0 + 0.3f; x < x1 - 0.5f; x += 1.2f) deco(x, z0 + 0.3f, x + 0.8f, z1 - 0.3f, 0.5f, 0.62f, cush); }
}
/* --- building on three levels: -1 below deck, 0 main deck, 1 upstairs. Heights are measured from that level's floor --- */
static void sofaArc(float cx, float cz, float r, float a0, float a1, float y, unsigned cush);
static int lv;
static float lvY(void) { return lv > 0 ? 3.2f : (lv < 0 ? -3.0f : 0); }
static void block(float x0, float z0, float x1, float z1, float top) {
    for (int i = (int)floorf(x0 + 0.01f); i < x1 - 0.01f; i++) for (int j = (int)floorf(z0 + 0.01f); j < z1 - 0.01f; j++) {
        if (i < 0 || j < 0 || i >= G || j >= G || (lv == 0 && hole[i][j] & 1)) continue;
        if (lv > 0 || (lv == 0 && roofH[i][j] > 0 && roofH[i][j] < 1)) upB[i][j] = fmaxf(upB[i][j], lvY() + top);
        else if (lv < 0) height[i][j] = fmaxf(height[i][j], fminf(top - 3, -0.3f));
        else height[i][j] = fmaxf(height[i][j], fminf(top, 3));
    }
}
static int filled(int i, int j) { float y = lvY(), t = lv > 0 || (lv == 0 && roofH[i][j] > 0 && roofH[i][j] < 1) ? upB[i][j] : height[i][j]; return t > y + 2; }
static void dec(float x0, float z0, float x1, float z1, float y0, float y1, unsigned c) { deco(x0, z0, x1, z1, lvY() + y0, lvY() + y1, c); }
static void put(float x0, float z0, float x1, float z1, float y0, float y1, unsigned c) { dec(x0, z0, x1, z1, y0, y1, c); block(x0, z0, x1, z1, y1); }
/* one stretch of wall filling cells a..b of row f (ax 0: runs along x, 1: along z); win: big windows you can see and shoot through */
static void piece(int ax, int f, int a, int b, int jamb0, int jamb1, int win, unsigned c) {
    if (b <= a) return;
    int p0 = ax ? filled(f, a - 1) : filled(a - 1, f), p1 = ax ? filled(f, b) : filled(b, f);
    float s = a + (jamb0 ? 0 : (p0 ? -0.5f : 0.32f)), e = b - (jamb1 ? 0 : (p1 ? -0.5f : 0.32f)), lo = f + 0.32f, hi = f + 0.68f;
    #define WALLBOX(u0, u1, v0, v1, y0, y1, col) (ax ? dec(v0, u0, v1, u1, y0, y1, col) : dec(u0, v0, u1, v1, y0, y1, col))
    if (win) {
        WALLBOX(s, e, lo, hi, 0, 0.9f, c); WALLBOX(s, e, lo, hi, 2.3f, 3, c);
        int n = (int)((e - s) / 2.4f + 0.5f); if (n < 1) n = 1;
        for (int k = 0; k <= n; k++) { float u = s + (e - s - 0.24f) * k / n; WALLBOX(u, u + 0.24f, lo + 0.04f, hi - 0.04f, 0.9f, 2.3f, c); }
        WALLBOX(s, e, lo - 0.05f, hi + 0.05f, 0.88f, 0.96f, TRIM);
        for (int k = a; k < b; k++) pane[ax ? f : k][ax ? k : f] |= lv > 0 ? 2 : 1;
    } else {
        WALLBOX(s, e, lo, hi, 0, 3, c);
        WALLBOX(s, e, lo - 0.03f, hi + 0.03f, 0, 0.14f, shade(c, 0.6f));
    }
    if (ax) block(f, a, f + 1, b, 3); else block(a, f, b, f + 1, 3);
}
static void side(int ax, int f, int a0, int a1, int d0, int d1, int win, unsigned c) {      /* with a doorway at d0..d1 */
    if (d1 <= d0) { piece(ax, f, a0, a1, 0, 0, win, c); return; }
    piece(ax, f, a0, d0, 0, 1, win, c); piece(ax, f, d1, a1, 1, 0, win, c);
    WALLBOX(d0 - 0.02f, d1 + 0.02f, f + 0.32f, f + 0.68f, 2.3f, 3, c);
    for (int k = 0; k < 2; k++) { float u = k ? d1 - 0.1f : d0 - 0.02f; WALLBOX(u, u + 0.12f, f + 0.27f, f + 0.73f, 0, 2.36f, WALNUT); }
    WALLBOX(d0, d1, f + 0.27f, f + 0.73f, 2.26f, 2.36f, WALNUT);
}
/* a floor made of planks that leaves the stairwells open */
static void planks(int x0, int z0, int x1, int z1, float y, unsigned c, int bit, int wood) {
    model(0, 0, 0);
    for (int x = x0; x < x1; x++) for (int z = z0, s = z0; z <= z1; z++)
        if (z == z1 || hole[x][z] & bit) { if (z > s) flat(x, s, x + 1, z, y, wood ? shade(c, 0.92f + ((x * 5) & 3) * 0.045f) : c); s = z + 1; }
}
static void stair(int x, int z, int dz, float from, int n, unsigned c, int bit) {      /* two wide, climbing along z; the cells are cut out of the floor above */
    for (int k = 0; k < n; k++) {
        int b = z + dz * k; float y = from + 0.5f * (k + 1);
        deco(x, b, x + 2, b + 1, y - 0.5f - (k ? 0.1f : 0), y, c); deco(x, dz > 0 ? b - 0.04f : b + 0.9f, x + 2, dz > 0 ? b + 0.1f : b + 1.04f, y, y + 0.02f, TRIM);
        for (int i = x; i < x + 2; i++) { height[i][b] = y; if (bit) { hole[i][b] |= bit; roofH[i][b] = bit == 1 ? roofH[i][b] : (3.2f - y >= 2 ? 3.2f : 0); } }
    }
}
static void lampAt(float x, float z, float r, unsigned c) {         /* ceiling light: the glow itself is baked */
    dec(x - 0.3f, z - 0.3f, x + 0.3f, z + 0.3f, 2.93f, 2.99f, RGB(255,250,232));
    if (roomN < 160) { roomL[roomN].x = x; roomL[roomN].y = lvY() + 2.6f; roomL[roomN].z = z; roomL[roomN].r = r; roomL[roomN++].c = c; }
}
#define WARM RGB(255,214,160)
static void ysofa(float x0, float z0, float x1, float z1, int s, unsigned c, unsigned cush) {       /* s: which side the back is on */
    put(x0, z0, x1, z1, 0.08f, 0.48f, c);
    if (x1 - x0 < z1 - z0) { float b = s < 0 ? x0 : x1 - 0.28f; dec(b, z0, b + 0.28f, z1, 0.48f, 0.98f, c); dec(x0, z0, x1, z0 + 0.25f, 0.48f, 0.72f, c); dec(x0, z1 - 0.25f, x1, z1, 0.48f, 0.72f, c);
        for (float z = z0 + 0.3f; z < z1 - 0.9f; z += 1.0f) { dec(x0 + 0.08f, z, x1 - 0.08f, z + 0.94f, 0.48f, 0.58f, shade(c, 1.05f)); } dec(x0 + 0.3f, z0 + 0.4f, x1 - 0.3f, z0 + 0.95f, 0.58f, 0.85f, cush); }
    else { float b = s < 0 ? z0 : z1 - 0.28f; dec(x0, b, x1, b + 0.28f, 0.48f, 0.98f, c); dec(x0, z0, x0 + 0.25f, z1, 0.48f, 0.72f, c); dec(x1 - 0.25f, z0, x1, z1, 0.48f, 0.72f, c);
        for (float x = x0 + 0.3f; x < x1 - 0.9f; x += 1.0f) { dec(x, z0 + 0.08f, x + 0.94f, z1 - 0.08f, 0.48f, 0.58f, shade(c, 1.05f)); } dec(x0 + 0.4f, z0 + 0.3f, x0 + 0.95f, z1 - 0.3f, 0.58f, 0.85f, cush); }
}
static void rtable(float x, float z, float r, float h, unsigned c) {
    float y = lvY(); model(0, 0, 0);
    tube(x, y, z, 0.1f, x, y + h, z, 0.08f, 1, STEEL); tube(x, y + h, z, r, x, y + h + 0.06f, z, r, 1, c);
    blob(x - r * 0.3f, y + h + 0.16f, z, 0.08f, 0.13f, RGB(60,150,90)); blob(x + r * 0.35f, y + h + 0.13f, z + 0.1f, 0.06f, 0.09f, RGB(240,120,150));
    block((int)x, (int)z, (int)x + 1, (int)z + 1, h);
}
static void stool(float x, float z, float h, unsigned c) { float y = lvY(); model(0, 0, 0); tube(x, y, z, 0.05f, x, y + h, z, 0.05f, 1, STEEL); blob(x, y + h + 0.05f, z, 0.27f, 0.09f, c); }
static void chairAt(float x, float z, int dz, unsigned c) { dec(x - 0.28f, z - 0.28f, x + 0.28f, z + 0.28f, 0.1f, 0.48f, c); float b = dz > 0 ? z + 0.2f : z - 0.28f; dec(x - 0.28f, b, x + 0.28f, b + 0.08f, 0.48f, 1.05f, c); }
static void bedAt(float x0, float z0, float x1, float z1, unsigned quilt) {    /* headboard at x0 */
    put(x0, z0, x1, z1, 0, 0.35f, WALNUT); dec(x0 + 0.1f, z0 + 0.06f, x1 - 0.06f, z1 - 0.06f, 0.35f, 0.62f, RGB(250,250,252));
    dec(x0 + 1.0f, z0 + 0.02f, x1 - 0.02f, z1 - 0.02f, 0.5f, 0.68f, quilt); dec(x0 - 0.1f, z0 - 0.2f, x0 + 0.1f, z1 + 0.2f, 0, 1.25f, WALNUT);
    float m = (z0 + z1) / 2; dec(x0 + 0.2f, z0 + 0.2f, x0 + 0.85f, m - 0.1f, 0.62f, 0.8f, RGB(255,255,255)); dec(x0 + 0.2f, m + 0.1f, x0 + 0.85f, z1 - 0.2f, 0.62f, 0.8f, RGB(255,255,255));
}
static void counter(float x0, float z0, float x1, float z1, unsigned c, unsigned top) { put(x0, z0, x1, z1, 0, 0.95f, c); dec(x0 - 0.06f, z0 - 0.06f, x1 + 0.06f, z1 + 0.06f, 0.95f, 1.03f, top); }
static void bottles(float x0, float z0, float x1, float z1, float y) {
    int n = fmaxf(x1 - x0, z1 - z0) / 0.34f; model(0, 0, 0);
    for (int k = 0; k < n; k++) { float x = x0 + (x1 - x0) * (k + 0.5f) / n, z = z0 + (z1 - z0) * (k + 0.5f) / n; dec(x - 0.055f, z - 0.055f, x + 0.055f, z + 0.055f, y, y + 0.24f + (k * 7 % 4) * 0.03f, hue[(k * 3 + 1) % 5]); dec(x - 0.02f, z - 0.02f, x + 0.02f, z + 0.02f, y + 0.24f, y + 0.42f, shade(hue[(k * 3 + 1) % 5], 0.8f)); }
}
static void picture(int ax, float f, float a, float b, float y0, float y1, unsigned c) {
    float d = 0.04f; if (ax) { dec(f - d, a, f + d, b, y0, y1, TRIM); dec(f - d * 1.5f, a + 0.07f, f + d * 1.5f, b - 0.07f, y0 + 0.07f, y1 - 0.07f, c); }
    else { dec(a, f - d, b, f + d, y0, y1, TRIM); dec(a + 0.07f, f - d * 1.5f, b - 0.07f, f + d * 1.5f, y0 + 0.07f, y1 - 0.07f, c); }
}
static void pot(float x, float z) {
    float y = lvY(); put(x, z, x + 1, z + 1, 0, 0.55f, HULL); model(0, 0, 0);
    for (int i = 0; i < 9; i++) { float a = i * 2.4f, c = cosf(a), s = sinf(a), q = 0.5f + (i % 3) * 0.16f;
        float p[3] = {x + 0.5f, y + 0.55f, z + 0.5f}, e[3] = {x + 0.5f + c * q * 0.6f - s * 0.13f, y + 1.35f, z + 0.5f + s * q * 0.6f + c * 0.13f}, t[3] = {x + 0.5f + c * q * 1.3f, y + 1.3f + (i % 4) * 0.14f, z + 0.5f + s * q * 1.3f}, d[3] = {x + 0.5f + c * q * 0.6f + s * 0.13f, y + 1.3f, z + 0.5f + s * q * 0.6f - c * 0.13f};
        quad(p, e, t, d, i & 1 ? RGB(46,124,78) : RGB(70,156,92)); }
}
static void jetski(float x, float z, unsigned c) {
    put(x - 0.55f, z, x + 0.55f, z + 3, 0.15f, 0.55f, c); dec(x - 0.35f, z + 0.3f, x + 0.35f, z + 1.8f, 0.55f, 0.85f, RGB(36,38,50)); dec(x - 0.42f, z + 1.8f, x + 0.42f, z + 2.7f, 0.55f, 0.95f, RGB(245,246,250)); dec(x - 0.5f, z + 1.75f, x + 0.5f, z + 1.85f, 1.05f, 1.13f, RGB(30,30,38)); dec(x - 0.05f, z + 1.75f, x + 0.05f, z + 1.95f, 0.85f, 1.08f, RGB(30,30,38));
}
/* marine diesel: block, two banks of heads, pulleys, pipes */
static void engineAt(float x, float z) {
    float y = lvY();
    put(x, z, x + 3, z + 7, 0, 0.3f, RGB(58,62,72)); put(x + 0.3f, z + 0.3f, x + 2.7f, z + 6.7f, 0.3f, 1.15f, RGB(206,210,216));
    for (int s = 0; s < 2; s++) for (int k = 0; k < 6; k++) { float e = x + 0.35f + s * 1.45f; dec(e, z + 0.55f + k, e + 0.85f, z + 1.35f + k, 1.15f, 1.6f, k & 1 ? RGB(196,60,48) : RGB(206,70,54)); dec(e + 0.3f, z + 0.85f + k, e + 0.55f, z + 1.05f + k, 1.6f, 1.72f, RGB(230,190,80)); }
    block(x, z, x + 3, z + 7, 1.6f); model(0, 0, 0);
    tube(x + 1.5f, y + 1.35f, z + 0.5f, 0.16f, x + 1.5f, y + 1.35f, z + 6.6f, 0.16f, 1, STEEL);
    tube(x + 0.9f, y + 0.8f, z + 0.18f, 0.42f, x + 0.9f, y + 0.8f, z + 0.3f, 0.42f, 1, RGB(40,42,50)); tube(x + 2.1f, y + 0.9f, z + 0.18f, 0.3f, x + 2.1f, y + 0.9f, z + 0.3f, 0.3f, 1, RGB(40,42,50));
    tube(x + 1.5f, y + 1.4f, z + 6.4f, 0.24f, x + 1.5f, y + 2.75f, z + 6.4f, 0.24f, 1, RGB(168,120,76)); tube(x + 1.5f, y + 2.6f, z + 6.4f, 0.24f, x + 1.5f, y + 2.6f, z + 1.2f, 0.24f, 1, RGB(178,130,84));
}
static void pipeRun(float x0, float y0, float z0, float x1, float y1, float z1, float r, unsigned c) { model(0, 0, 0); tube(x0, lvY() + y0, z0, r, x1, lvY() + y1, z1, r, 1, c); }

static void hulls(void) {
    for (int h = 0; h < 3; h++) for (int z = 8; z < 134; z++) {
        float c = hullX(h), h0 = hullAt(h, z), h1 = hullAt(h, z + 1); if (h0 <= 0) continue; if (h1 <= 0) h1 = 0.25f;
        int half = (int)(h0 + 0.01f); solid(c - half, z, c + half, z + 1, 0);
        model(0, 0, 0);
        static const float Y[6] = {-4.9f, -3.6f, -2.9f, -1.0f, -0.75f, 0.12f}; static const unsigned C[5] = {RGB(170,40,48), HULL, NAVY, TRIM, HULL};
        float in = h ? 1.5f : 1.9f;
        for (int s = -1; s <= 1; s += 2) {
            for (int k = 0; k < 5; k++) {
                float i0 = k == 0 ? in : (k == 1 ? in * 0.35f : 0), i1 = k == 0 ? in * 0.35f : 0;
                float a[3] = {c + s * fmaxf(0.1f, h0 - i0), Y[k], z}, b[3] = {c + s * fmaxf(0.1f, h1 - i0), Y[k], z + 1}, d[3] = {c + s * fmaxf(0.1f, h1 - i1), Y[k + 1], z + 1}, e[3] = {c + s * fmaxf(0.1f, h0 - i1), Y[k + 1], z};
                quad(a, b, d, e, C[k]);
            }
            float a[3] = {c + s * (float)half, 0.01f, z}, b[3] = {c + s * h0, 0.01f, z}, d[3] = {c + s * h1, 0.01f, z + 1}, e[3] = {c + s * (float)half, 0.01f, z + 1};
            quad(a, b, d, e, HULL);
            int joined = 0; for (int k = 0; k < 3; k++) joined |= z >= armZ[k][0] && z < armZ[k][1]; joined |= z >= 38 && z < 88;      /* no rail where you can step across */
            if (joined && (h == 0 || (h == 1) == (s > 0))) continue;
            if (z % 2 == 0) { float x = c + s * (h0 - 0.1f); deco(x - 0.04f, z, x + 0.04f, z + 0.08f, 0, 1.0f, RGB(200,206,220)); }
            float p[3] = {c + s * (h0 - 0.1f), 1.0f, z}, q[3] = {c + s * (h1 - 0.1f), 1.0f, z + 1}, r[3] = {c + s * (h1 - 0.1f), 1.1f, z + 1}, t[3] = {c + s * (h0 - 0.1f), 1.1f, z};
            quad(p, q, r, t, RGB(150,96,58));
            tube(c + s * (h0 - 0.1f), 0.55f, z, 0.03f, c + s * (h1 - 0.1f), 0.55f, z + 1, 0.03f, 1, RGB(190,198,214));
            if (z % 4 == 2 && h == 0 && z < 108) { float x = c + s * (h0 + 0.02f); deco(x - 0.05f, z, x + 0.05f, z + 1.3f, -2.3f, -1.6f, RGB(150,215,255)); }
        }
    }
    deco(58, 7.8f, 86, 8.2f, -4.5f, 0.12f, HULL); for (int h = 1; h < 3; h++) deco(hullX(h) - 2.6f, 17.9f, hullX(h) + 2.6f, 18.2f, -4.5f, 0.12f, HULL);
    for (int s = 0; s < 2; s++) { int x0 = s ? 88 : 48; model(0, 0, 0);
        for (int k = 0; k < 3; k++) { int a = armZ[k][0], b = armZ[k][1]; solid(x0, a, x0 + 8, b, 0);      /* cross decks: deep box beams */
            deco(x0 - 1, a, x0 + 9, b, k == 1 && s ? -3.4f : -2.0f, -0.03f, HULL); deco(x0 - 0.5f, a - 0.05f, x0 + 8.5f, b + 0.05f, -1.0f, -0.75f, TRIM); planks(x0, a, x0 + 8, b, 0, TEAK, 1, 1); }
        railRun(x0, 26.1f, x0 + 8, 26.1f, 0); railRun(x0, 95.9f, x0 + 8, 95.9f, 0);
        for (int k = 0; k < 2; k++) { int a = armZ[k][1], b = armZ[k + 1][0]; solid(x0, a, x0 + 8, b, 0); model(0, 0, 0);       /* trampoline nets over the water */
            for (float x = x0 + 0.25f; x < x0 + 8; x += 0.5f) flat(x, a, x + 0.07f, b, -0.02f, RGB(226,230,238));
            for (float z = a + 0.25f; z < b; z += 0.5f) flat(x0, z, x0 + 8, z + 0.07f, -0.015f, RGB(212,218,230));
            deco(x0, a, x0 + 0.25f, b, -0.12f, 0.02f, NAVY); deco(x0 + 7.75f, a, x0 + 8, b, -0.12f, 0.02f, NAVY); deco(x0, (a + b) / 2 - 0.12f, x0 + 8, (a + b) / 2 + 0.12f, -0.1f, 0.02f, NAVY); } }
}
/* engine room, tunnel, crew mess and the crawlway out to the starboard hull; cut before the decks are laid */
static void belowDeck(void) {
    roof(60, 56, 84, 86, 0.01f); roof(84, 60, 103, 67, 0.01f);
    solid(60, 56, 84, 86, -0.3f); solid(84, 60, 103, 67, -0.3f);
    lv = -1;
    #define DIG(x0, z0, x1, z1) (solid(x0, z0, x1, z1, -3), flat(x0, z0, x1, z1, -3, RGB(112,118,130)))
    model(0, 0, 0);
    DIG(61, 57, 83, 69); DIG(70, 69, 74, 79); DIG(62, 79, 82, 85); DIG(63, 56, 65, 57); DIG(79, 85, 81, 86); DIG(83, 62, 97, 65); DIG(97, 61, 102, 65);
    /* stairs: two inside the houses, one up through the starboard hull */
    stair(63, 55, -1, -3, 5, STEEL, 1); stair(79, 86, 1, -3, 5, STEEL, 1); stair(99, 65, 1, -3, 5, STEEL, 1);
    for (int i = 99; i < 101; i++) for (int j = 65; j < 67; j++) roofH[i][j] = 0;
    unsigned paint_ = RGB(206,214,220), green = RGB(86,128,118);
    /* walls are drawn on the edge of what has been dug out, two tone like a real engine room */
    for (int i = 60; i < 104; i++) for (int j = 50; j < 92; j++) {
        if (height[i][j] > -0.45f || (height[i][j] > -2.9f && !(hole[i][j] & 1))) continue;
        int deep = height[i][j] < -2.9f; const int d[4][2] = {{1,0},{-1,0},{0,1},{0,-1}};
        for (int k = 0; k < 4; k++) { int u = i + d[k][0], v = j + d[k][1]; if (height[u][v] < -0.45f) continue;
            float x = d[k][0] ? i + (d[k][0] > 0) : i, z = d[k][1] ? j + (d[k][1] > 0) : j, X = d[k][0] ? x : i + 1, Z = d[k][1] ? z : j + 1, mid = -1.9f, lo = deep ? -3 : height[i][j] - 0.1f;
            model(0, 0, 0);
            if (lo < mid) { float a[3] = {x, lo, z}, b[3] = {X, lo, Z}, c[3] = {X, mid, Z}, e[3] = {x, mid, z}; quad(a, b, c, e, green); }
            { float y = fmaxf(mid, lo), a[3] = {x, y, z}, b[3] = {X, y, Z}, c[3] = {X, 0, Z}, e[3] = {x, 0, z}; quad(a, b, c, e, paint_); } }
    }
    /* ceilings (the deck above), with beams */
    model(0, 0, 0); flat(61, 56, 83, 69, -0.12f, RGB(188,196,204)); flat(70, 69, 74, 79, -0.12f, RGB(188,196,204)); flat(62, 79, 82, 86, -0.12f, RGB(188,196,204)); flat(83, 62, 97, 65, -0.12f, RGB(188,196,204)); flat(97, 61, 102, 65, -0.12f, RGB(188,196,204));
    for (int z = 59; z < 69; z += 3) dec(61, z, 83, z + 0.25f, 2.6f, 2.9f, STEEL);
    /* engine room */
    engineAt(65, 59); engineAt(76, 59);
    for (int s = 0; s < 2; s++) { float x = s ? 74.6f : 69.0f; dec(x, 58, x + 0.05f, 67, 0.95f, 1.0f, RGB(240,200,50)); dec(x, 58, x + 0.05f, 67, 0.5f, 0.54f, RGB(240,200,50)); for (int k = 0; k < 4; k++) dec(x, 58 + k * 2.95f, x + 0.06f, 58.06f + k * 2.95f, 0, 1, RGB(240,200,50)); }
    for (int z = 57; z < 69; z++) { model(0, 0, 0); flat(70, z + 0.04f, 74, z + 0.96f, -2.985f, z & 1 ? RGB(84,90,102) : RGB(94,100,112)); }      /* chequer plate walkway */
    flat(69.7f, 57, 69.95f, 69, -2.98f, RGB(236,190,40)); flat(74.05f, 57, 74.3f, 69, -2.98f, RGB(236,190,40));
    put(61, 60, 62, 67, 0, 2.1f, RGB(98,110,128)); for (int k = 0; k < 6; k++) { dec(62, 60.2f + k * 1.13f, 62.04f, 61.2f + k * 1.13f, 0.3f, 1.95f, RGB(118,130,148)); dec(62.04f, 60.5f + k * 1.13f, 62.07f, 60.75f + k * 1.13f, 1.5f, 1.7f, k & 1 ? RGB(70,255,130) : RGB(255,70,60)); }       /* switchboard */
    for (int k = 0; k < 2; k++) { pipeRun(82.2f, 0, 58.6f + k * 9, 82.2f, 2.0f, 58.6f + k * 9, 0.62f, k ? RGB(70,120,170) : RGB(196,150,60)); block(81, 58 + k * 9, 83, 59 + k * 9, 2); }        /* tanks */
    put(66, 67, 69, 68, 0, 0.9f, RGB(150,60,50)); put(75, 67, 78, 68, 0, 0.9f, RGB(150,60,50)); dec(66.2f, 67.2f, 68.8f, 67.8f, 0.9f, 1.0f, STEEL); dec(66.6f, 67.3f, 67.3f, 67.6f, 1.0f, 1.2f, RGB(220,70,50)); dec(75.2f, 67.2f, 77.8f, 67.8f, 0.9f, 1.0f, STEEL);       /* tool benches */
    for (int k = 0; k < 4; k++) { pipeRun(61.2f, 2.45f + k * 0.13f, 57.3f + k * 0.2f, 82.8f, 2.45f + k * 0.13f, 57.3f + k * 0.2f, 0.055f, k == 1 ? RGB(190,60,50) : (k == 2 ? RGB(60,110,170) : RGB(184,190,200))); }
    lampAt(67, 62.5f, 8, RGB(255,236,205)); lampAt(78, 62.5f, 8, RGB(255,236,205)); lampAt(72, 59, 7, RGB(255,226,190)); lampAt(72, 66, 7, RGB(255,120,80));
    sign3d(72, -0.55f, 57.06f, 1, 0.07f, "ENGINE ROOM", RGB(240,200,50));
    /* connecting tunnel: ribs, pipes and a strip of light */
    for (int z = 69; z < 79; z += 2) { dec(70, z + 0.3f, 70.18f, z + 0.55f, 0, 2.9f, STEEL); dec(73.82f, z + 0.3f, 74, z + 0.55f, 0, 2.9f, STEEL); dec(70, z + 0.3f, 74, z + 0.55f, 2.68f, 2.9f, STEEL); }
    for (int k = 0; k < 3; k++) { pipeRun(70.22f, 1.5f + k * 0.28f, 69, 70.22f, 1.5f + k * 0.28f, 79, 0.08f, k == 1 ? RGB(190,60,50) : RGB(184,190,200)); pipeRun(73.78f, 1.7f + k * 0.24f, 69, 73.78f, 1.7f + k * 0.24f, 79, 0.06f, k ? RGB(60,110,170) : RGB(196,150,60)); }
    for (int z = 69; z < 79; z++) { model(0, 0, 0); flat(71, z + 0.05f, 73, z + 0.95f, -2.985f, z & 1 ? RGB(84,90,102) : RGB(94,100,112)); }
    lampAt(72, 71.5f, 5.5f, RGB(180,220,255)); lampAt(72, 76.5f, 5.5f, RGB(180,220,255));
    /* crew mess and stores */
    for (int k = 0; k < 2; k++) { float y = k * 1.15f; dec(62, 80, 64, 84.8f, 0.3f + y, 0.5f + y, WALNUT); dec(62.05f, 80.05f, 63.95f, 84.75f, 0.5f + y, 0.66f + y, k ? RGB(70,110,170) : RGB(180,80,70)); dec(62.1f, 80.1f, 63.9f, 80.7f, 0.66f + y, 0.8f + y, RGB(250,250,250)); }
    dec(63.9f, 80, 64, 80.1f, 0, 2.2f, STEEL); dec(63.9f, 84.7f, 64, 84.8f, 0, 2.2f, STEEL); block(62, 80, 64, 85, 2.2f);
    put(66, 83, 69, 85, 0, 0.75f, WALNUT); put(75, 84, 78, 85, 0, 2.2f, RGB(120,128,140)); for (int k = 0; k < 3; k++) dec(75.1f + k, 83.96f, 75.95f + k, 84, 0.1f, 2.1f, RGB(84,128,150));
    put(81, 80, 82, 83, 0, 1.0f, RGB(176,128,74)); dec(81.1f, 80.2f, 81.9f, 81.6f, 1.0f, 1.8f, RGB(190,142,86));
    lampAt(67, 82, 6, WARM); lampAt(77, 82, 6, WARM);
    /* crawlway to the starboard hull and its pump room */
    for (int x = 85; x < 97; x += 3) { dec(x, 62, x + 0.25f, 62.15f, 0, 2.9f, STEEL); dec(x, 64.85f, x + 0.25f, 65, 0, 2.9f, STEEL); dec(x, 62, x + 0.25f, 65, 2.7f, 2.9f, STEEL); }
    for (int k = 0; k < 3; k++) pipeRun(83, 1.6f + k * 0.26f, 62.2f, 97, 1.6f + k * 0.26f, 62.2f, 0.07f, k == 1 ? RGB(60,110,170) : RGB(184,190,200));
    put(97, 61, 98, 62, 0, 1.3f, RGB(70,120,170)); put(101, 61, 102, 63, 0, 1.1f, RGB(196,150,60));
    lampAt(86.5f, 63.5f, 5.5f, RGB(180,220,255)); lampAt(92.5f, 63.5f, 5.5f, RGB(180,220,255)); lampAt(99.5f, 62.8f, 6, RGB(255,120,80));
    lv = 0;
    /* low walls round the three stairwells so nobody falls in */
    #define CURB(x0, z0, x1, z1) put(x0, z0, x1, z1, 0, 1.05f, WALNUT)
    CURB(62, 51, 63, 56); CURB(65, 51, 66, 56); CURB(78, 86, 79, 91); CURB(81, 86, 82, 91); CURB(98, 65, 99, 70); CURB(101, 65, 102, 70); CURB(98, 64, 102, 65);
}
static void outerWalls(int z0, int z1, int level, int da0, int da1, int db0, int db1, int dl0, int dl1, int dr0, int dr1) {  /* outside walls 60..84, doorways aft, forward, port, starboard */
    lv = level;
    side(0, z0, 60, 84, da0, da1, 1, HULL); side(0, z1 - 1, 60, 84, db0, db1, 1, HULL);
    side(1, 60, z0 + 1, z1 - 1, dl0, dl1, 1, HULL); side(1, 83, z0 + 1, z1 - 1, dr0, dr1, 1, HULL);
    for (int s = 0; s < 2; s++) { dec(s ? 83.68f : 60.27f, z0 + 0.3f, s ? 83.73f : 60.32f, z1 - 0.3f, 2.5f, 2.62f, TRIM); dec(60.3f, s ? z1 - 0.32f : z0 + 0.27f, 83.7f, s ? z1 - 0.27f : z0 + 0.32f, 2.5f, 2.62f, TRIM); }
}
static void hardtop(float x0, float z0, float x1, float z1, float y, unsigned c) {       /* a roof on slim posts */
    deco(x0, z0, x1, z1, y, y + 0.18f, c); deco(x0 - 0.06f, z0 - 0.06f, x1 + 0.06f, z1 + 0.06f, y + 0.04f, y + 0.11f, TRIM);
    for (int k = 0; k < 4; k++) { float x = k & 1 ? x1 - 0.3f : x0 + 0.15f, z = k & 2 ? z1 - 0.3f : z0 + 0.15f; deco(x, z, x + 0.15f, z + 0.15f, 0, y, STEEL); }
}
static void highTide(void) {
    solid(0, 0, G, G, 9);                                              /* everything off the boat is a wall */
    hulls(); belowDeck();
    for (int h = 0; h < 3; h++) for (int z = 8; z < 134;) {            /* teak, laid in lengths as wide as the hull there */
        int w = (int)(hullAt(h, z) + 0.01f), e = z; while (e < 134 && (int)(hullAt(h, e) + 0.01f) == w) e++;
        if (w > 0) planks(hullX(h) - w, z, hullX(h) + w, e, 0, TEAK, 1, 1); z = e; }
    sign3d(72, -2.0f, 7.6f, 0, 0.3f, "HIGH TIDE", TRIM);

    /* ======== upper decks ======== */
    roof(60, 24, 84, 56, 3.2f); roof(60, 86, 84, 108, 3.2f);           /* balcony and aft house; forward house */
    roof(56, 24, 60, 90, 3.2f); roof(84, 24, 87, 32, 3.2f); roof(84, 100, 87, 106, 3.2f);       /* port promenade, starboard landing, bridge wing */
    for (int i = 56; i < 60; i++) for (int j = 86; j < 90; j++) roofH[i][j] = 3.2f;
    roof(56, 90, 60, 94, 3.2f);
    /* outside stairs: aft deck to balcony on both sides, and the bridge wing down to the side deck */
    stair(57, 18, 1, 0, 6, HULL, 0); stair(85, 18, 1, 0, 6, HULL, 0); 
    for (int k = 0; k < 6; k++) { deco(84, 94 + k, 86, 95 + k, 0.5f * k, 0.5f * (k + 1), HULL); solid(84, 94 + k, 86, 95 + k, 0.5f * (k + 1)); deco(84, 93.96f + k, 86, 94.1f + k, 0.5f * (k + 1), 0.5f * (k + 1) + 0.02f, TRIM); }
    for (int k = 0; k < 6; k++) { for (int s = 0; s < 4; s++) { float x = s == 0 ? 56.95f : (s == 1 ? 59 : (s == 2 ? 84.95f : 87)); deco(x - 0.03f, 18 + k, x + 0.03f, 18.06f + k, 0.5f * (k + 1), 0.5f * (k + 1) + 0.95f, STEEL); } deco(85.97f, 94 + k, 86.03f, 94.06f + k, 0.5f * (k + 1), 0.5f * (k + 1) + 0.95f, STEEL); }
    /* inside stairs */
    stair(81, 36, 1, 0, 6, WALNUT, 2); stair(61, 96, 1, 0, 6, WALNUT, 2);
    hole[81][36] &= 1; hole[82][36] &= 1; hole[81][37] &= 1; hole[82][37] &= 1; hole[61][96] &= 1; hole[62][96] &= 1; hole[61][97] &= 1; hole[62][97] &= 1;
    planks(60, 24, 84, 56, 3.2f, TEAK, 2, 1); planks(60, 86, 84, 108, 3.2f, TEAK, 2, 1); planks(56, 24, 60, 94, 3.2f, TEAK, 2, 1); planks(84, 24, 87, 32, 3.2f, TEAK, 2, 1); planks(84, 100, 87, 106, 3.2f, TEAK, 2, 1);
    planks(60, 24, 84, 56, 3.0f, RGB(244,242,238), 2, 0); planks(60, 86, 84, 108, 3.0f, RGB(244,242,238), 2, 0); planks(56, 24, 60, 94, 3.0f, RGB(226,230,240), 2, 0); planks(84, 24, 87, 32, 3.0f, HULL, 2, 0); planks(84, 100, 87, 106, 3.0f, HULL, 2, 0);
    #define EDGE(x0, z0, x1, z1) (deco(x0, z0, x1, z1, 2.98f, 3.22f, HULL), deco((x0) - 0.02f, (z0) - 0.02f, (x1) + 0.02f, (z1) + 0.02f, 3.06f, 3.12f, TRIM))
    EDGE(56, 23.9f, 87, 24); EDGE(55.9f, 24, 56, 94); EDGE(87, 24, 87.1f, 32); EDGE(84, 32, 87, 32.1f); EDGE(56, 94, 60, 94.1f); EDGE(59.9f, 56, 60, 86); EDGE(60, 56, 84, 56.1f); EDGE(60, 85.9f, 84, 86); EDGE(84, 32, 84.1f, 56); EDGE(84, 86, 84.1f, 100); EDGE(60, 108, 84, 108.1f); EDGE(87, 100, 87.1f, 106); EDGE(84, 106, 87, 106.1f); EDGE(59.9f, 94, 60, 108); EDGE(86, 99.9f, 87, 100); EDGE(84, 106, 84.1f, 108);
    for (int j = 38; j < 42; j++) deco(80.95f, j, 81, j + 1, 3.0f, 3.2f, WALNUT); deco(81, 37.95f, 83, 38, 3.0f, 3.2f, WALNUT); deco(63, 98, 63.05f, 102, 3.0f, 3.2f, WALNUT); deco(61, 97.95f, 63, 98, 3.0f, 3.2f, WALNUT);
    railRun(56.1f, 24, 56.1f, 94, 3.2f); railRun(59, 24.1f, 85, 24.1f, 3.2f); railRun(86.9f, 24, 86.9f, 32, 3.2f); railRun(84, 31.9f, 87, 31.9f, 3.2f); railRun(59.9f, 56, 59.9f, 86, 3.2f); railRun(56, 93.9f, 60, 93.9f, 3.2f);
    railRun(86.9f, 100, 86.9f, 106, 3.2f); railRun(84, 105.9f, 87, 105.9f, 3.2f);
    for (int z = 58; z < 86; z += 9) { deco(56.1f, z, 56.35f, z + 0.25f, 0, 3.0f, HULL); deco(59.6f, z, 59.85f, z + 0.25f, 0, 3.0f, HULL); }
    for (int s = 0; s < 2; s++) { deco(s ? 83.5f : 60.2f, 24.3f, s ? 83.8f : 60.5f, 24.6f, 0, 3.0f, HULL); deco(s ? 76 : 67.7f, 24.3f, s ? 76.3f : 68, 24.6f, 0, 3.0f, HULL); }
    lv = 1; put(80, 37, 81, 42, 0, 0.95f, WALNUT); put(80, 37, 83, 38, 0, 0.95f, WALNUT); upB[81][38] = upB[82][38] = 0; put(63, 97, 64, 102, 0, 0.95f, WALNUT); put(61, 97, 64, 98, 0, 0.95f, WALNUT); lv = 0;

    /* ======== aft house: saloon below ======== */
    outerWalls(32, 56, 0, 68, 76, 69, 75, 43, 46, 43, 46);
    side(0, 46, 61, 68, 64, 66, 0, CREAM); side(1, 68, 46, 55, 48, 50, 0, CREAM);      /* stair lobby down to the engine room */
    model(0, 0, 0); for (int x = 61; x < 83; x += 2) for (int z = 33; z < 45; z += 2) flat(x, z, x + 2, z + 2, 0.02f, (x + z) / 2 & 1 ? RGB(214,204,188) : RGB(196,184,168));
    flat(63, 36, 72, 43, 0.035f, RGB(44,70,118)); flat(63.3f, 36.3f, 71.7f, 42.7f, 0.045f, RGB(58,88,140));
    ysofa(62, 36, 63.4f, 43, -1, RGB(240,238,234), RGB(226,110,90)); ysofa(65, 34, 71, 35.4f, -1, RGB(240,238,234), RGB(70,150,170)); rtable(67.5f, 39.5f, 0.9f, 0.45f, WALNUT); ysofa(71.5f, 37, 73, 42, 1, RGB(240,238,234), RGB(240,190,80));
    counter(74, 48, 81, 49, WALNUT, HULL); put(75, 53.6f, 82.6f, 54.4f, 0, 0.9f, WALNUT); for (int k = 0; k < 3; k++) { dec(75.2f, 54.1f, 82.6f, 54.5f, 1.25f + k * 0.55f, 1.3f + k * 0.55f, WALNUT); bottles(75.3f, 54.25f, 82.5f, 54.25f, 1.3f + k * 0.55f - (k ? 0 : 0)); }
    dec(74, 47.96f, 81, 48, 0.12f, 0.2f, RGB(80,220,255)); for (int k = 0; k < 6; k++) stool(74.6f + k * 1.15f, 47.2f, 0.72f, RGB(200,70,70));
    picture(0, 45.9f + 0.36f, 61.6f, 63.4f, 1.1f, 2.1f, RGB(60,150,190)); picture(1, 67.95f + 0.34f, 51, 53.6f, 1.1f, 2.1f, RGB(230,120,90)); pot(61, 33); pot(79, 34); pot(61, 44);
    sign3d(64.5f, 2.55f, 51.6f, 0, 0.05f, "ENGINE ROOM", RGB(240,200,50)); dec(62.2f, 51.62f, 66.8f, 51.7f, 2.35f, 2.75f, RGB(40,44,56));
    lampAt(66, 39, 8, WARM); lampAt(76, 37, 7, WARM); lampAt(74, 44, 7, WARM); lampAt(78, 50.5f, 7, RGB(255,190,130)); lampAt(64.5f, 48.5f, 6.5f, WARM); lampAt(70.5f, 52, 6, WARM);
    /* ======== upstairs aft: landing, master cabin, gym and spa ======== */
    outerWalls(32, 56, 1, 76, 79, 71, 71, 49, 51, 0, 0);
    side(1, 74, 33, 45, 36, 38, 0, CREAM); side(0, 45, 61, 69, 66, 68, 0, CREAM); side(0, 45, 69, 83, 77, 79, 0, CREAM); side(1, 69, 46, 55, 48, 50, 0, CREAM);
    model(0, 0, 0); flat(61, 33, 74, 45, 3.225f, RGB(176,160,148)); flat(63.5f, 36, 70, 42, 3.235f, RGB(150,70,76)); flat(70, 46, 83, 55, 3.225f, RGB(62,66,80)); for (int x = 61; x < 69; x += 2) for (int z = 46; z < 55; z += 2) flat(x, z, fminf(69, x + 2), fminf(55, z + 2), 3.225f, (x + z) / 2 & 1 ? RGB(190,212,214) : RGB(222,232,232));
    bedAt(61.4f, 37, 64.8f, 41, RGB(70,100,150)); put(61, 35, 62, 36, 0, 0.55f, WALNUT); put(61, 42, 62, 43, 0, 0.55f, WALNUT); put(69, 43.6f, 73, 44.6f, 0, 2.3f, WALNUT); for (int k = 0; k < 4; k++) dec(69.05f + k, 43.56f, 69.95f + k, 43.6f, 0.1f, 2.2f, shade(WALNUT, 1.25f));
    put(68, 33.5f, 72, 34.4f, 0, 0.75f, WALNUT); dec(69, 33.6f, 71, 33.7f, 0.95f, 2.0f, RGB(28,32,44)); chairAt(70, 35.2f, 1, RGB(200,190,176));
    picture(1, 74.0f + 0.29f, 39.5f, 43, 1.0f, 2.1f, RGB(60,120,170));
    ysofa(75, 39.5f, 76.4f, 43.5f, -1, RGB(236,232,226), RGB(230,110,130)); pot(75, 33);
    for (int k = 0; k < 3; k++) { float x = 71 + k * 2.1f; put(x, 52, x + 1, 54, 0, 0.25f, RGB(40,42,50)); dec(x + 0.1f, 52.1f, x + 0.9f, 53.6f, 0.25f, 0.28f, RGB(90,94,104)); for (int s = 0; s < 2; s++) dec(x + s * 0.92f, 53.5f, x + 0.08f + s * 0.92f, 53.6f, 0.2f, 1.25f, STEEL); dec(x, 53.5f, x + 1, 53.7f, 1.2f, 1.55f, RGB(34,36,46)); dec(x + 0.2f, 53.47f, x + 0.8f, 53.5f, 1.28f, 1.48f, RGB(90,230,200)); }        /* treadmills */
    put(81, 47, 82.6f, 53, 0, 0.45f, RGB(52,54,64)); for (int k = 0; k < 6; k++) { pipeRun(81.3f, 0.62f, 47.6f + k * 0.95f, 82.4f, 0.62f, 47.6f + k * 0.95f, 0.05f, STEEL); pipeRun(81.25f, 0.62f, 47.6f + k * 0.95f, 81.45f, 0.62f, 47.6f + k * 0.95f, 0.16f, RGB(30,30,38)); pipeRun(82.25f, 0.62f, 47.6f + k * 0.95f, 82.45f, 0.62f, 47.6f + k * 0.95f, 0.16f, RGB(30,30,38)); }
    put(77.6f, 50, 78.4f, 52, 0.35f, 0.5f, RGB(180,50,50)); pipeRun(77, 1.05f, 51.7f, 79, 1.05f, 51.7f, 0.035f, STEEL); pipeRun(77, 1.05f, 51.7f, 77.14f, 1.05f, 51.7f, 0.26f, RGB(30,30,38)); pipeRun(78.86f, 1.05f, 51.7f, 79, 1.05f, 51.7f, 0.26f, RGB(30,30,38));
    model(0, 0, 0); for (int i = 0; i < 20; i++) { float a = i * PI / 10, b = a + PI / 10, cx = 64.6f, cz = 51.3f, y = 3.2f;                       /* hot tub, indoors now */
        tube(cx + cosf(a) * 2.2f, y + 0.3f, cz + sinf(a) * 2.2f, 0.3f, cx + cosf(b) * 2.2f, y + 0.3f, cz + sinf(b) * 2.2f, 0.3f, 1, HULL);
        float p[3] = {cx, y + 0.42f, cz}, q[3] = {cx + cosf(a) * 2, y + 0.42f, cz + sinf(a) * 2}, r[3] = {cx + cosf(b) * 2, y + 0.42f, cz + sinf(b) * 2}; quad(p, q, r, r, i & 1 ? RGB(80,210,235) : RGB(120,230,245)); }
    block(63, 50, 66, 53, 0.55f); pot(67, 54); picture(0, 45.72f, 62, 66, 1.2f, 2.0f, RGB(90,190,200));
    lampAt(66, 39, 8, WARM); lampAt(71, 42, 6, WARM); lampAt(78, 35, 6.5f, WARM); lampAt(78, 42, 6.5f, WARM); lampAt(65, 50.5f, 7, RGB(170,230,255)); lampAt(73.5f, 50, 7, RGB(255,244,230)); lampAt(79.5f, 50, 7, RGB(255,244,230));

    /* ======== forward house: dining room and galley ======== */
    outerWalls(86, 108, 0, 69, 75, 69, 75, 91, 94, 0, 0);
    side(0, 99, 67, 83, 72, 74, 0, CREAM); side(1, 66, 99, 107, 102, 104, 0, CREAM);
    model(0, 0, 0); for (int x = 67; x < 83; x++) for (int z = 100; z < 107; z++) flat(x, z, x + 1, z + 1, 0.02f, (x + z) & 1 ? RGB(236,238,240) : RGB(70,78,92)); flat(66, 89, 77, 97, 0.03f, RGB(108,40,52)); flat(66.3f, 89.3f, 76.7f, 96.7f, 0.04f, RGB(132,52,62));
    put(67.4f, 92, 75.6f, 94, 0.66f, 0.78f, WALNUT); for (int k = 0; k < 2; k++) dec(68.4f + k * 5.6f, 92.6f, 68.8f + k * 5.6f, 93.4f, 0, 0.66f, WALNUT); for (int k = 0; k < 6; k++) { chairAt(68.3f + k * 1.3f, 91.4f, -1, RGB(222,210,190)); chairAt(68.3f + k * 1.3f, 94.6f, 1, RGB(222,210,190)); model(0, 0, 0); tube(68.3f + k * 1.3f, 0.785f, 92.45f, 0.2f, 68.3f + k * 1.3f, 0.8f, 92.45f, 0.2f, 1, RGB(252,252,252)); tube(68.3f + k * 1.3f, 0.785f, 93.55f, 0.2f, 68.3f + k * 1.3f, 0.8f, 93.55f, 0.2f, 1, RGB(252,252,252)); }
    for (int k = 0; k < 3; k++) { model(0, 0, 0); tube(69.5f + k * 2, 0.78f, 93, 0.05f, 69.5f + k * 2, 1.15f, 93, 0.03f, 1, TRIM); blob(69.5f + k * 2, 1.22f, 93, 0.05f, 0.09f, RGB(255,200,90)); }
    counter(76, 106, 81, 107, RGB(236,238,242), RGB(50,54,64)); counter(71, 102.6f, 78, 104, RGB(236,238,242), RGB(50,54,64)); put(81.4f, 101, 82.6f, 105.8f, 0, 2.2f, RGB(186,192,204)); dec(81.36f, 101.2f, 81.4f, 103.3f, 0.1f, 2.1f, RGB(206,212,222)); dec(81.36f, 103.5f, 81.4f, 105.6f, 0.1f, 2.1f, RGB(206,212,222));
    dec(77, 105.96f, 79, 106, 0.15f, 0.8f, RGB(30,32,40)); for (int k = 0; k < 4; k++) { model(0, 0, 0); tube(77.4f + (k & 1) * 1.1f, 1.035f, 106.3f + (k / 2) * 0.45f, 0.17f, 77.4f + (k & 1) * 1.1f, 1.05f, 106.3f + (k / 2) * 0.45f, 0.17f, 1, RGB(200,60,40)); } model(0, 0, 0); tube(77.4f, 1.05f, 106.3f, 0.2f, 77.4f, 1.28f, 106.3f, 0.22f, 1, STEEL); dec(73.6f, 102.9f, 74.6f, 103.6f, 1.03f, 1.07f, RGB(190,140,90)); blob(75.6f, 1.16f, 103.3f, 0.14f, 0.12f, RGB(220,60,50)); blob(75.9f, 1.15f, 103.1f, 0.12f, 0.11f, RGB(240,190,60));
    picture(0, 98.95f + 0.32f, 76, 80, 1.1f, 2.1f, RGB(50,110,150)); pot(77, 87); pot(61, 87); ysofa(61.2f, 103.5f, 62.6f, 106.6f, -1, RGB(222,210,190), RGB(70,120,160));
    sign3d(80, 2.55f, 91.2f, 1, 0.05f, "ENGINE ROOM", RGB(240,200,50)); dec(77.7f, 91.1f, 82.3f, 91.18f, 2.35f, 2.75f, RGB(40,44,56));
    lampAt(71.5f, 92, 8, WARM); lampAt(64, 91, 7, WARM); lampAt(79.5f, 95, 7, WARM); lampAt(71, 103, 7, RGB(255,246,232)); lampAt(78, 103, 7, RGB(255,246,232)); lampAt(64, 104.5f, 6.5f, WARM);
    /* ======== the bridge and the captain's cabin ======== */
    outerWalls(86, 108, 1, 0, 0, 0, 0, 90, 92, 102, 104);
    side(1, 69, 87, 97, 90, 92, 0, CREAM); side(0, 97, 66, 83, 70, 73, 0, CREAM);
    model(0, 0, 0); flat(70, 87, 83, 97, 3.225f, RGB(150,140,150)); flat(64, 98, 83, 107, 3.225f, RGB(58,66,86));
    bedAt(79.2f, 88, 82.6f, 91.4f, RGB(150,60,70)); put(74, 87, 78, 88, 0, 2.2f, WALNUT); put(75, 94.6f, 79, 95.8f, 0, 0.78f, WALNUT); chairAt(77, 94, -1, RGB(90,60,50)); dec(76, 95, 77.4f, 95.5f, 0.78f, 0.8f, RGB(240,230,200)); picture(0, 97.27f, 71.6f + 2.4f, 78.5f, 1.1f, 2.1f, RGB(200,170,120));
    put(67, 105, 81, 106.4f, 0, 0.85f, NAVY); dec(67, 104.96f, 81, 105, 0.7f, 0.8f, TRIM); for (int k = 0; k < 7; k++) { dec(67.4f + k * 1.95f, 105.6f, 69 + k * 1.95f, 106.3f, 0.85f, 1.02f, RGB(36,42,58)); dec(67.5f + k * 1.95f, 105.55f, 68.9f + k * 1.95f, 105.6f, 0.9f, 1.3f, k % 3 == 0 ? RGB(60,210,150) : (k % 3 == 1 ? RGB(70,170,230) : RGB(230,150,60))); }
    model(0, 0, 0); for (int k = 0; k < 12; k++) { float a = k * PI / 6, b = a + PI / 6; tube(74 + cosf(a) * 0.42f, 4.35f + sinf(a) * 0.42f, 104.7f, 0.04f, 74 + cosf(b) * 0.42f, 4.35f + sinf(b) * 0.42f, 104.7f, 0.04f, 1, WALNUT); if (k % 2 == 0) tube(74, 4.35f, 104.7f, 0.03f, 74 + cosf(a) * 0.5f, 4.35f + sinf(a) * 0.5f, 104.7f, 0.025f, 1, WALNUT); }
    for (int k = 0; k < 3; k++) { float x = 70 + k * 4; dec(x - 0.35f, 102.8f, x + 0.35f, 103.5f, 0.3f, 0.6f, RGB(60,46,42)); dec(x - 0.35f, 102.7f, x + 0.35f, 102.85f, 0.6f, 1.35f, RGB(60,46,42)); }
    put(72, 99.6f, 76, 101, 0, 0.9f, WALNUT); dec(72.2f, 99.8f, 75.8f, 100.8f, 0.9f, 0.92f, RGB(170,210,225)); dec(73, 100, 74.6f, 100.6f, 0.92f, 0.925f, RGB(220,200,150));
    lampAt(64.5f, 93, 6.5f, WARM); lampAt(74, 92, 7, WARM); lampAt(80, 94, 6, WARM); lampAt(68, 101, 7, RGB(190,220,255)); lampAt(76, 101, 7, RGB(190,220,255)); lampAt(81, 104, 5, RGB(190,220,255));

    /* ======== roofs, with masts and radar on top ======== */
    lv = 0;
    for (int f = 0; f < 2; f++) { float a = f ? 85 : 28, b = f ? 110 : 57;                                  /* long overhangs shade the balcony and the bridge windows */
        deco(59, a, 85, b, 6.2f, 6.5f, HULL); deco(58.9f, a - 0.1f, 85.1f, b + 0.1f, 6.28f, 6.4f, TRIM); deco(61, a + 2, 83, b - 2, 6.5f, 6.75f, RGB(226,230,240));
        for (int i = 0; i < 4; i++) for (int j = 0; j < 3; j++) { float x = 62.5f + i * 5.1f, z = a + 3.2f + j * 4.2f; deco(x, z, x + 4.4f, z + 3.6f, 6.75f, 6.82f, RGB(28,44,84)); deco(x + 2.15f, z, x + 2.25f, z + 3.6f, 6.82f, 6.84f, RGB(120,140,180)); } }        /* solar panels */
    for (int s = -1; s <= 1; s += 2) { deco(72 + s * 7 - 0.3f, 50, 72 + s * 7 + 0.3f, 51.2f, 6.7f, 9.2f, HULL); float x = 72 + s * 8.5f; model(0, 0, 0); tube(x, 6.7f, 103, 0.6f, x, 7.6f, 103, 0.45f, 1, HULL); blob(x, 8.6f, 103, 1.25f, 1.25f, RGB(246,248,255)); }
    deco(64.4f, 49.5f, 79.6f, 51.7f, 9.2f, 9.45f, HULL); model(0, 0, 0); tube(72, 9.4f, 50.6f, 0.12f, 72, 12.5f, 50.6f, 0.05f, 1, HULL); tube(72, 6.7f, 102, 0.3f, 72, 9.2f, 102, 0.18f, 1, HULL); deco(69.5f, 101.8f, 74.5f, 102.2f, 9.2f, 9.45f, HULL); tube(72, 9.4f, 102, 0.06f, 72, 13, 102, 0.02f, 1, RGB(220,224,234));
    deco(66, 84.9f, 78, 85.1f, 6.5f, 8.1f, NAVY); sign3d(72, 7.3f, 84.8f, 0, 0.24f, "HIGH TIDE", RGB(255,110,170));
    for (int s = 0; s < 2; s++) { deco(s ? 83.4f : 60.2f, 28.3f, s ? 83.7f : 60.5f, 28.6f, 3.2f, 6.2f, HULL); }

    /* ======== stern: beach club under the balcony, jet skis under their own roof ======== */
    hardtop(60.5f, 10, 66.5f, 15, 2.7f, HULL); hardtop(77.5f, 10, 83.5f, 15, 2.7f, HULL);
    jetski(62.5f, 11, RGB(236,60,90)); jetski(64.5f, 11, RGB(250,190,50)); jetski(79.5f, 11, RGB(40,190,220)); jetski(81.5f, 11, RGB(120,210,90));
    put(67.4f, 27, 76.6f, 29, 0.68f, 0.8f, WALNUT); for (int k = 0; k < 2; k++) dec(68.5f + k * 6.6f, 27.5f, 68.9f + k * 6.6f, 28.5f, 0, 0.68f, WALNUT); for (int k = 0; k < 7; k++) { chairAt(68.1f + k * 1.3f, 26.3f, -1, HULL); chairAt(68.1f + k * 1.3f, 29.7f, 1, HULL); }
    ysofa(61, 26, 62.4f, 31, -1, HULL, RGB(230,90,130)); ysofa(81.6f, 26, 83, 31, 1, HULL, RGB(60,180,200)); rtable(64.5f, 28.5f, 0.6f, 0.5f, HULL); rtable(79.5f, 28.5f, 0.6f, 0.5f, HULL);
    lampAt(66, 28, 7, WARM); lampAt(78, 28, 7, WARM); sofaArc(72, 17, 5.5f, PI + 0.35f, PI + 1.15f, 0, RGB(60,180,200)); sofaArc(72, 17, 5.5f, 2 * PI - 1.15f, 2 * PI - 0.35f, 0, RGB(230,90,130));
    for (int k = 0; k < 3; k++) { lounger(62 + k * 1.6f, 25.3f, 3.22f, -1, hue[k]); lounger(77.5f + k * 1.6f, 25.3f, 3.22f, -1, hue[k + 2]); }

    /* ======== midships: pool, covered bar, DJ under a hardtop ======== */
    deco(65.5f, 65, 78.5f, 77, 0, 0.1f, HULL);
    model(0, 0, 0); for (int x = 66; x < 78; x++) for (int z = 66; z < 76; z++) flat(x, z, x + 1, z + 1, 0.12f, shade(RGB(52,188,226), 0.9f + ((x * 7 + z * 5) % 5) * 0.05f));
    for (int k = 0; k < 14; k++) { float x = 66.4f + k * 37 % 11, z = 66.4f + k * 53 % 9; flat(x, z, x + 0.8f, z + 0.14f, 0.13f, RGB(205,245,255)); }
    for (int k = 0; k < 3; k++) { model(0, 0, 0); blob(68 + k * 4, 0.35f, 69 + k * 2.5f, 0.55f, 0.3f, k == 0 ? RGB(255,110,170) : (k == 1 ? RGB(255,215,70) : RGB(250,250,250))); }
    counter(61, 60, 62, 70, WALNUT, HULL); hardtop(60.2f, 59, 64.4f, 71, 2.8f, HULL); for (int k = 0; k < 7; k++) stool(62.8f, 60.8f + k * 1.4f, 0.72f, hue[k % 5]); bottles(61.3f, 60.4f, 61.3f, 69.6f, 1.03f);
    for (int k = 0; k < 3; k++) lounger(81, 66 + k * 3.2f, 0, 1, hue[(k + 1) % 5]); parasol(82.9f, 70, 0, RGB(40,160,210));
    hardtop(64.5f, 80, 79.5f, 84.6f, 2.95f, HULL); put(68.5f, 82, 75.5f, 83, 0, 1.15f, RGB(30,32,54)); dec(68.3f, 81.8f, 75.7f, 83.2f, 1.15f, 1.25f, HULL); for (int k = 0; k < 11; k++) dec(68.8f + k * 0.62f, 81.95f, 69.2f + k * 0.62f, 82, 0.3f, 0.5f + (k % 4) * 0.18f, hue[k % 5]);
    for (int s = -1; s <= 1; s += 2) { put(72 + s * 6 - 1, 82, 72 + s * 6 + 1, 84, 0, 2.2f, RGB(24,24,32)); model(0, 0, 0); for (int k = 0; k < 2; k++) tube(72 + s * 6, 0.6f + k * 1.0f, 81.9f, 0.42f, 72 + s * 6, 0.6f + k * 1.0f, 82.0f, 0.42f, 1, RGB(70,74,92)); }
    pot(64, 57); pot(79, 57);

    /* ======== outriggers and cross decks ======== */
    for (int s = -1; s <= 1; s += 2) { float c = 72 + s * 28;
        parasol(c, 31, 0, s < 0 ? RGB(235,80,110) : RGB(40,160,210)); rtable(c, 31, 0.7f, 0.5f, HULL); lounger(c - 2.4f, 27, 0, 1, hue[2]); lounger(c + 1.4f, 27, 0, 1, hue[3]);
        for (int k = 0; k < 2; k++) { float z = 20.5f + k * 2; model(0, 0, 0); tube(c - 1, 0.45f, z, 0.4f, c + 1, 0.45f, z, 0.4f, 1, RGB(246,246,250)); } block(c - 1, 20, c + 1, 23, 0.9f);               /* life rafts */
        float x = s < 0 ? 51 : 90; hardtop(x - 0.5f, 61, x + 4.5f, 71, 2.8f, s < 0 ? RGB(230,90,130) : RGB(60,180,200)); if (s < 0) { ysofa(x, 62, x + 1.4f, 70, -1, HULL, RGB(250,190,70)); rtable(x + 2.8f, 66, 0.6f, 0.5f, HULL); } else { ysofa(x, 68.4f, x + 4, 69.8f, 1, HULL, RGB(150,110,220)); }
        put(c - 3, 84, c - 2, 88, 0, 0.9f, TRIM); dec(c - 2.9f, 84.1f, c - 2.1f, 87.9f, 0.9f, 1.05f, hue[s < 0]);
    }
    hardtop(97.4f, 64.6f, 102.6f, 71, 2.6f, HULL);                                                            /* hatch house over the starboard stairs */

    /* ======== bow: helipad with a helicopter waiting ======== */
    model(0, 0, 0);
    for (int i = 0; i < 28; i++) { float a = i * PI / 14, b = a + PI / 14, p[3] = {72, 0.02f, 118}, q[3] = {72 + cosf(a) * 7, 0.02f, 118 + sinf(a) * 7}, r[3] = {72 + cosf(b) * 7, 0.02f, 118 + sinf(b) * 7};
        quad(p, q, r, r, RGB(62,72,98));
        float t[3] = {72 + cosf(a) * 7.5f, 0.025f, 118 + sinf(a) * 7.5f}, u[3] = {72 + cosf(b) * 7.5f, 0.025f, 118 + sinf(b) * 7.5f}; quad(q, t, u, r, RGB(250,210,60)); }
    drawHeli(72, 0.03f, 118, PI * 0.5f, 0.6f); solid(68, 117, 74, 119, 2.2f);
    crate(62, 110); crate(81, 110); barrel(64.5f, 113.5f, RGB(60,110,170)); barrel(79.5f, 113.5f, RGB(236,90,70));
    model(0, 0, 0); tube(72, 0, 130, 0.1f, 72, 3.4f, 131.5f, 0.06f, 1, HULL);
    { float a[3] = {72, 3.4f, 131.5f}, b[3] = {72, 2.6f, 131.1f}, c[3] = {74, 3.0f, 131.3f}; quad(a, b, c, c, RGB(255,90,160)); }

    startAt(72, 20);
    addChest(72, 0, 53.5f); addChest(44, 0, 92); addChest(100, 0, 40); addChest(72, 3.22f, 41); addChest(67, 3.22f, 100); addChest(70, 0, 105); addChest(72, 0, 127); addChest(72, -3, 67.5f); addChest(73, -3, 84);
}

/* ---------- Terminus: a mountain rail halt with a train that does not stop ---------- */
static void terminus(void) {
    field(RGB(135,140,148), RGB(116,122,132), 1, RGB(90,96,110), 0.8f);
    rimWall(RGB(105,100,112), 3);
    /* track bed through the middle */
    paint(30, 67, 114, 77, 0.015f, RGB(84,74,70), 2);
    for (int x = 30; x < 114; x += 2) deco(x, 69, x + 0.7f, 75, 0.02f, 0.08f, RGB(92,62,44));
    for (int s = -1; s <= 1; s += 2) deco(30, 72 + s * 1.7f - 0.1f, 114, 72 + s * 1.7f + 0.1f, 0.08f, 0.2f, RGB(190,195,205));
    /* platforms */
    for (int s = 0; s < 2; s++) { int z = s ? 77 : 59;
        wallB(38, z, 106, z + 8, 0.5f, RGB(168,160,156)); deco(38, s ? z : z + 7.6f, 106, s ? z + 0.4f : z + 8, 0.5f, 0.53f, RGB(250,205,50));
        for (int k = 0; k < 6; k++) { float x = 44 + k * 11, pz_ = z + 4; model(0, 0, 0); tube(x, 0.5f, pz_, 0.18f, x, 4, pz_, 0.18f, 1, RGB(40,110,100)); solid((int)x, (int)pz_, (int)x + 1, (int)pz_ + 1, 4); }
        deco(42, z + 1.5f, 102, z + 6.5f, 4, 4.3f, s ? RGB(150,62,54) : RGB(50,100,120)); roof(42, z + 2, 102, z + 6, 4.3f);
        for (int k = 0; k < 4; k++) wallB(49 + k * 14, s ? z + 6 : z + 1, 53 + k * 14, s ? z + 7 : z + 2, 1.0f, RGB(110,72,46)); }
    sign3d(72, 4.4f, 60.4f, 0, 0.18f, "TERMINUS", RGB(255,240,200)); sign3d(72, 4.4f, 83.6f, 1, 0.18f, "TERMINUS", RGB(255,240,200));
    /* station house, signal box, freight yard */
    shell(56, 40, 88, 52, 4.4f, RGB(166,110,88), RGB(74,60,72), 2 | 4 | 8);
    for (int k = 0; k < 4; k++) wallB(62 + k * 6, 44, 64 + k * 6, 47, 0.9f, RGB(120,86,60));
    model(0, 0, 0); tube(72, 5.6f, 52.2f, 0.9f, 72, 5.6f, 52.5f, 0.9f, 1, RGB(245,240,225));
    shell(92, 92, 102, 102, 3.4f, RGB(96,130,120), RGB(60,56,66), 1 | 4);
    wallB(40, 92, 52, 97, 2.8f, RGB(186,70,54)); wallB(46, 103, 58, 108, 2.8f, RGB(60,104,160)); wallB(68, 94, 73, 108, 2.8f, RGB(212,150,50));
    for (int k = 0; k < 6; k++) { deco(40.8f + k * 2, 91.9f, 41.2f + k * 2, 92, 0.2f, 2.6f, RGB(130,46,38)); deco(46.8f + k * 2, 102.9f, 47.2f + k * 2, 103, 0.2f, 2.6f, RGB(40,70,110)); }
    crate(84, 90); crate(86, 91); crate(34, 46); crate(36, 46); crate(106, 40); crate(60, 90);
    barrel(98.5f, 48.5f, RGB(60,120,90)); barrel(99.5f, 49.5f, RGB(170,60,44)); barrel(34.5f, 108.5f, RGB(60,120,90));
    /* mountains */
    model(0, 0, 0);
    if (!bakeOnly) for (int i = 0; i < 22; i++) { float a = i * PI / 11, q = 68 + i * 7 % 17, x = 72 + cosf(a) * q, z = 72 + sinf(a) * q, h = 16 + i * 11 % 18;
        if (fabsf(z - 72) < 14) continue;                     /* leave the cutting open for the train */
        tube(x, -1, z, 15, x, h, z, 0.3f, 1, RGB(104,112,132)); tube(x, h * 0.68f, z, 15 * 0.34f, x, h + 0.2f, z, 0.3f, 1, RGB(238,242,250)); }
    paint(-60, 70, 30, 74, -0.01f, RGB(84,74,70), 4); paint(114, 70, 200, 74, -0.01f, RGB(84,74,70), 4);
    /* footbridge: stairs to both canopies and a span over the line */
    for (int s_ = 0; s_ < 2; s_++) { int z = s_ ? 80 : 61;
        steps(109, z, -1, 0, 3, 8, RGB(70,128,118));
        for (int k = 0; k < 8; k++) deco(109 - k, z + (s_ ? 2.9f : 0), 110 - k, z + (s_ ? 3 : 0.1f), 0.5f * (k + 1), 0.5f * (k + 1) + 0.9f, RGB(240,210,90)); }
    roof(92, 65, 96, 79, 4.3f); deco(92, 65, 96, 79, 4.05f, 4.3f, RGB(70,128,118));
    for (int k = 0; k <= 7; k++) for (int s_ = 0; s_ < 2; s_++) deco(92 + s_ * 3.9f, 65 + k * 1.98f, 92.1f + s_ * 3.9f, 65.1f + k * 1.98f, 4.3f, 5.3f, RGB(240,210,90));
    for (int s_ = 0; s_ < 2; s_++) deco(91.98f + s_ * 3.9f, 65, 92.12f + s_ * 3.9f, 79, 5.3f, 5.4f, RGB(240,210,90));
    /* platform furniture */
    for (int k = 0; k < 5; k++) { bench(46 + k * 11, 63.6f, RGB(150,100,62)); bench(46 + k * 11, 80, RGB(150,100,62)); lampPost(41 + k * 13, 66.3f, RGB(255,226,160)); lampPost(41 + k * 13, 77.7f, RGB(255,226,160)); }
    for (int k = 0; k < 9; k++) { float x = 45 + k * 6.3f, z = k & 1 ? 59.6f : 83.6f; deco(x, z, x + 0.7f, z + 0.45f, 0.5f, 1.05f, hue[k % 5]); deco(x + 0.2f, z + 0.18f, x + 0.5f, z + 0.27f, 1.05f, 1.2f, RGB(40,36,40)); }
    fence(34, 56, 54, 56, RGB(226,230,238)); fence(90, 56, 108, 56, RGB(226,230,238)); fence(34, 88, 108, 88, RGB(226,230,238));
    for (int i = 0; i < 70; i++) { float x = 31 + rand() % 80, z = i & 1 ? 33 + rand() % 24 : 88 + rand() % 22, q = 0.8f + rand() % 20 * 0.1f;
        if (freeAt(x, z) && freeAt(x + q, z + q)) { model(0, 0, 0); flat(x, z, x + q * 1.6f, z + q, 0.018f, RGB(236,240,250)); } }
    pine(33.5f, 34.5f, 6, 1); pine(36.5f, 58.5f, 5, 1); pine(108.5f, 34.5f, 7, 1); pine(110.5f, 56.5f, 5, 1); pine(33.5f, 86.5f, 6, 1); pine(110.5f, 111.5f, 6, 1); pine(62.5f, 111.5f, 5, 1); pine(50.5f, 34.5f, 5, 1);
    for (int i = 0; i < 46; i++) { float t = i * 1.9f; pine(31 + i * 37 % 84, i & 1 ? 26 - i % 4 : 118 + i % 4, 6 + sinf(t) * 2, 0); if (i < 30 && (i * 2.9f < 64 || i * 2.9f > 80)) pine(i & 1 ? 26 : 118, 30 + i * 2.9f, 6 + cosf(t) * 2, 0); }
    wreck(96, 46, RGB(180,60,50)); pallets(62, 99); pallets(63.5f, 99.5f); tyres(34.5f, 98.5f);
    trainT = 0; trainX = -999;
    startAt(82, 55);
    addChest(72, 0, 48); addChest(44, 0.5f, 80); addChest(100, 0.5f, 62); addChest(97, 0, 97); addChest(40, 0, 106);
}
static void drawTrain(void) {
    if (trainX < -900) return;
    model(0, 0, 0);
    for (int k = 0; k < 6; k++) {
        float x = trainX - k * 11.5f;
        if (x < -70 || x > 210) continue;
        unsigned c = k == 0 ? RGB(228,60,60) : (k & 1 ? RGB(232,236,244) : RGB(208,214,228));
        box(x - 5.5f, 1.9f, 72, 5.4f, 1.4f, 1.55f, c);
        box(x - 5.5f, 0.55f, 72, 4.8f, 0.25f, 1.3f, RGB(45,45,55));
        box(x - 5.5f, 3.4f, 72, 5.3f, 0.12f, 1.4f, RGB(100,108,128));
        box(x - 5.5f, 1.35f, 72, 5.41f, 0.14f, 1.57f, k == 0 ? RGB(255,220,80) : RGB(225,60,60));
        for (int w = 0; w < 5; w++) box(x - 9.6f + w * 2.05f, 2.4f, 72, 0.7f, 0.42f, 1.58f, RGB(70,120,170));
        if (k == 0) for (int s = -1; s <= 1; s += 2) box(x - 0.08f, 1.0f, 72 + s * 0.9f, 0.06f, 0.14f, 0.2f, RGB(255,250,200));
    }
}

/* ---------- Dustwater: a frontier village round a dry crossroads ---------- */
static void cactus(float x, float z) {
    model(0, 0, 0); tube(x, 0, z, 0.3f, x, 2.8f, z, 0.26f, 1, RGB(70,140,82));
    for (int s = -1; s <= 1; s += 2) { float y = s < 0 ? 1.2f : 1.7f; box(x + s * 0.45f, y, z, 0.35f, 0.15f, 0.15f, RGB(70,140,82)); tube(x + s * 0.75f, y, z, 0.17f, x + s * 0.75f, y + 0.9f, z, 0.15f, 1, RGB(86,156,92)); }
    solid((int)x, (int)z, (int)x + 1, (int)z + 1, 2.8f);
}
static void dustwater(void) {
    field(RGB(216,170,108), RGB(196,148,94), 1, RGB(160,112,74), 0.7f);
    rimWall(RGB(176,124,84), 3.6f);
    paint(30, 68, 114, 76, 0.01f, RGB(168,128,86), 2); paint(68, 30, 76, 114, 0.012f, RGB(168,128,86), 2);
    /* cantina with a balcony */
    shell(46, 52, 62, 64, 3.6f, RGB(222,188,140), RGB(150,72,54), 2 | 8);
    sign3d(54, 4.1f, 64.5f, 1, 0.26f, "CANTINA", RGB(120,40,30));
    wallB(49, 56, 57, 57, 1.1f, RGB(120,80,50));
    steps(40, 52, 0, 1, 3, 8, RGB(150,108,72)); wallB(40, 60, 46, 63, 4.0f, RGB(150,108,72));
    roof(46, 52, 62, 64, 3.9f); addChest(54, 3.9f, 58);
    /* barn */
    shell(84, 84, 102, 102, 5, RGB(166,66,50), RGB(112,86,70), 1 | 4 | 2);
    for (int k = 0; k < 3; k++) { wallB(94 + k * 2, 96, 96 + k * 2, 99, 1.0f + k % 2 * 0.5f, RGB(224,190,90)); }
    deco(92.8f, 83.9f, 93.2f, 84, 2.6f, 5, RGB(240,230,210));
    /* adobe houses */
    shell(84, 46, 98, 58, 3.4f, RGB(206,160,118), RGB(128,90,66), 2 | 4);
    shell(46, 86, 58, 100, 3.4f, RGB(230,204,164), RGB(96,116,120), 1 | 8);
    /* water tower */
    for (int k = 0; k < 4; k++) { float x = 100 + (k & 1) * 6, z = 34 + (k / 2) * 6; wallB(x, z, x + 1, z + 1, 6, RGB(120,84,56)); }
    model(0, 0, 0); tube(103.5f, 6, 37.5f, 4, 103.5f, 10, 37.5f, 4, 1, RGB(152,110,74)); tube(103.5f, 10, 37.5f, 4.3f, 103.5f, 11.6f, 37.5f, 0.2f, 1, RGB(116,80,58));
    sign3d(103.5f, 7.5f, 41.6f, 1, 0.3f, "DUSTWATER", RGB(245,235,210));
    /* stalls, broken wagon, sandbags, hay */
    for (int k = 0; k < 3; k++) { float x = 62 + k * 0.1f, z = 80 + k * 8; wallB(x, z, x + 4, z + 1, 1, RGB(130,90,58));
        deco(x, z - 0.4f, x + 0.2f, z - 0.2f, 0, 2.6f, RGB(90,62,44)); deco(x + 3.8f, z - 0.4f, x + 4, z - 0.2f, 0, 2.6f, RGB(90,62,44));
        for (int j = 0; j < 4; j++) deco(x + j, z - 0.8f, x + j + 1, z + 1.4f, 2.6f, 2.75f, j & 1 ? RGB(240,232,214) : hue[k]);
        for (int j = 0; j < 6; j++) { model(0, 0, 0); blob(x + 0.5f + j * 0.6f, 1.15f, z + 0.5f, 0.22f, 0.2f, j & 1 ? RGB(230,120,40) : RGB(200,60,50)); } }
    wallB(70, 70, 74, 73, 1.1f, RGB(132,90,54)); deco(70.2f, 70.2f, 73.8f, 72.8f, 1.1f, 1.4f, RGB(100,68,44));
    for (int k = 0; k < 4; k++) { model(0, 0, 0); float x = k & 1 ? 74.2f : 69.8f, z = k & 2 ? 72.4f : 70.6f; tube(x, 0.7f, z - 0.12f, 0.7f, x, 0.7f, z + 0.12f, 0.7f, 1, RGB(70,48,34)); }
    wallB(66, 48, 72, 49, 1, RGB(184,164,120)); wallB(78, 64, 79, 68, 1, RGB(184,164,120)); wallB(65, 76, 66, 79, 1, RGB(184,164,120));
    wallB(80, 76, 82, 78, 1, RGB(226,192,88)); wallB(82, 76, 84, 78, 0.5f, RGB(226,192,88)); wallB(36, 76, 38, 78, 1, RGB(226,192,88));
    cactus(34.5f, 40.5f); cactus(108.5f, 72.5f); cactus(62.5f, 36.5f); cactus(34.5f, 104.5f); cactus(108.5f, 108.5f); cactus(80.5f, 108.5f);
    barrel(63.5f, 66.5f, RGB(140,86,50)); barrel(82.5f, 96.5f, RGB(140,86,50)); barrel(99.5f, 60.5f, RGB(140,86,50)); crate(76, 40); crate(40, 80);
    model(0, 0, 0);
    for (int i = 0; i < 40; i++) { float a = i * PI / 20, q = 60 + i * 11 % 19; blob(72 + cosf(a) * q, -1, 72 + sinf(a) * q, 9 + i % 5, 6 + i * 3 % 9, RGB(182,118,80)); }
    /* porches, lanterns and frontier clutter */
    { static const float porch[5][5] = {{84,58,98,60,3.0f}, {46,84,58,86,3.0f}, {82,86,84,100,3.2f}, {62,54,64,62,3.0f}, {82,48,84,56,3.0f}};
      for (int i = 0; i < 5; i++) { const float *p = porch[i]; unsigned c = i & 1 ? RGB(120,70,52) : RGB(150,96,60);
          deco(p[0], p[1], p[2], p[3], p[4], p[4] + 0.14f, c); deco(p[0], p[1], p[2], p[3], 0.01f, 0.09f, RGB(150,110,72));
          for (int k = 0; k < 4; k++) { float x = k & 1 ? p[2] - 0.16f : p[0], z = k & 2 ? p[3] - 0.16f : p[1]; deco(x, z, x + 0.16f, z + 0.16f, 0, p[4], RGB(100,68,46)); } } }
    bulbs(66, 4.2f, 66, 78, 4.2f, 66); bulbs(66, 4.2f, 78, 78, 4.2f, 78); bulbs(66, 4.2f, 66, 66, 4.2f, 78); bulbs(78, 4.2f, 66, 78, 4.2f, 78);
    for (int k = 0; k < 4; k++) { float x = k & 1 ? 78 : 66, z = k & 2 ? 78 : 66; model(0, 0, 0); tube(x, 0, z, 0.1f, x, 4.3f, z, 0.07f, 1, RGB(100,68,46)); }
    tufts(520, 31, 31, 113, 113, RGB(186,148,78)); pebbles(500, 31, 31, 113, 113, RGB(150,108,74));
    for (int i = 0; i < 14; i++) { float x = 34 + i * 41 % 74, z = 33 + i * 67 % 76; if (freeAt(x, z)) { model(0, 0, 0); for (int k = 0; k < 9; k++) { float a = k * 0.7f; tube(x - cosf(a) * 0.45f, 0.45f - sinf(a) * 0.4f, z - sinf(a * 2) * 0.3f, 0.025f, x + cosf(a) * 0.45f, 0.45f + sinf(a) * 0.4f, z + sinf(a * 2) * 0.3f, 0.025f, 1, RGB(150,108,66)); } shadow(x, z, 0.6f); } }
    fence(86, 61, 96, 61, RGB(110,76,50)); fence(48, 82, 56, 82, RGB(110,76,50)); fence(33, 46, 33, 62, RGB(110,76,50)); fence(105, 80, 105, 96, RGB(110,76,50));
    for (int k = 0; k < 5; k++) { lampPost(66.8f, 34 + k * 7, RGB(255,190,100)); lampPost(77.2f, 84 + k * 6, RGB(255,190,100)); }
    bench(88, 58.8f, RGB(130,88,56)); bench(49, 84.8f, RGB(130,88,56)); pallets(100, 79); tyres(42.5f, 94.5f);
    rubble(35, 66, RGB(196,148,104)); rubble(108, 62, RGB(196,148,104)); rubble(60, 108, RGB(196,148,104)); rubble(92, 34, RGB(196,148,104));
    cactus(44.5f, 108.5f); cactus(96.5f, 108.5f); cactus(33.5f, 66.5f); cactus(108.5f, 46.5f);
    addBike(77, 46); addBike(79.5f, 46);
    startAt(72, 40);
    addChest(52, 0, 93); addChest(91, 0, 52); addChest(93, 0, 90); addChest(36, 0, 36);
}

/* ---------- Derrick: an oil yard with a climbable rig ---------- */
static void derrick(void) {
    field(RGB(178,134,86), RGB(150,112,76), 1, RGB(130,92,66), 0.6f);
    rimWall(RGB(140,84,56), 3.4f);
    for (int k = 30; k < 114; k += 3) { deco(k, 29.9f, k + 0.3f, 30.1f, 0, 3.6f, RGB(96,60,44)); deco(k, 113.9f, k + 0.3f, 114.1f, 0, 3.6f, RGB(96,60,44)); }
    /* rig: platform at 3 m with stairs on two sides, lattice above */
    wallB(68, 68, 76, 76, 3, RGB(122,110,104));
    deco(68, 68, 76, 76, 3, 3.05f, RGB(150,140,130));
    steps(62, 70, 1, 0, 3, 6, RGB(160,96,58)); steps(81, 71, -1, 0, 3, 6, RGB(160,96,58));
    model(0, 0, 0);
    for (int k = 0; k < 4; k++) { float x = k & 1 ? 75.6f : 68.4f, z = k & 2 ? 75.6f : 68.4f; tube(x, 3, z, 0.22f, 72 + (x - 72) * 0.2f, 18, 72 + (z - 72) * 0.2f, 0.14f, 1, RGB(190,70,44)); }
    for (int j = 1; j < 5; j++) { float y = 3 + j * 3, h = 3.6f * (1 - j * 0.16f); for (int s = -1; s <= 1; s += 2) { box(72, y, 72 + s * h, h, 0.09f, 0.09f, RGB(205,90,54)); box(72 + s * h, y, 72, 0.09f, 0.09f, h, RGB(205,90,54)); } }
    box(72, 18.3f, 72, 1.1f, 0.3f, 1.1f, RGB(240,200,60));
    addChest(72, 3, 72);
    /* containers and a tin shed */
    wallB(40, 44, 52, 49, 2.8f, RGB(170,74,48)); wallB(92, 96, 104, 101, 2.8f, RGB(64,110,130)); wallB(40, 92, 45, 104, 2.8f, RGB(120,124,80)); wallB(98, 40, 103, 52, 2.8f, RGB(196,142,56));
    for (int k = 0; k < 6; k++) { deco(40.8f + k * 2, 49, 41.2f + k * 2, 49.1f, 0.2f, 2.6f, RGB(130,52,36)); deco(92.8f + k * 2, 95.9f, 93.2f + k * 2, 96, 0.2f, 2.6f, RGB(46,80,96)); }
    shell(84, 60, 100, 74, 3.6f, RGB(150,152,150), RGB(128,84,60), 1 | 4 | 2);
    wallB(95, 64, 98, 66, 1.1f, RGB(100,100,110));
    shell(46, 62, 56, 72, 3.2f, RGB(166,122,88), RGB(90,88,92), 2 | 8);
    /* tanks and pipework */
    drum(56, 96, 5, 4.5f, RGB(188,176,150)); drum(88, 44, 4, 3.6f, RGB(170,86,60));
    model(0, 0, 0);
    tube(61, 0.6f, 96, 0.45f, 61, 0.6f, 82, 0.45f, 1, RGB(120,80,58)); solid(61, 82, 62, 96, 1.1f);
    tube(92, 2.9f, 44, 0.35f, 92, 2.9f, 60, 0.35f, 1, RGB(120,80,58));
    for (int k = 0; k < 3; k++) { float x = 64 + k * 9; tube(x, 0.45f, 54, 0.45f, x, 0.45f, 60, 0.45f, 1, RGB(132,134,140)); solid((int)x, 54, (int)x + 1, 60, 0.9f); }
    /* pumpjack */
    wallB(74, 90, 78, 100, 0.5f, RGB(80,76,80)); wallB(75, 94, 77, 96, 3, RGB(200,160,48));
    model(0, 0, 0); tube(76, 3.2f, 90, 0.28f, 76, 3.9f, 99, 0.28f, 1, RGB(200,160,48)); box(76, 3, 89.7f, 0.4f, 0.8f, 0.5f, RGB(50,46,50));
    barrel(66.5f, 82.5f, RGB(190,56,40)); barrel(67.5f, 83.5f, RGB(190,56,40)); barrel(66.5f, 84.5f, RGB(60,100,130)); barrel(104.5f, 82.5f, RGB(190,56,40));
    barrel(52.5f, 52.5f, RGB(60,100,130)); barrel(36.5f, 66.5f, RGB(190,56,40));
    crate(58, 46); crate(60, 47); crate(106, 106); crate(34, 34);
    model(0, 0, 0);
    for (int i = 0; i < 40; i++) { float a = i * PI / 20, q = 62 + i * 11 % 19; blob(72 + cosf(a) * q, -1, 72 + sinf(a) * q, 9 + i % 5, 5 + i * 3 % 7, RGB(160,108,74)); }
    /* yard details */
    pebbles(600, 31, 31, 113, 113, RGB(100,76,60)); tufts(160, 31, 31, 113, 113, RGB(150,122,72));
    for (int i = 0; i < 22; i++) { float x = 36 + i * 29 % 70, z = 36 + i * 53 % 70; if (freeAt(x, z)) disc(x, 0.014f, z, 0.5f + i % 4 * 0.35f, RGBA(32,24,28,255)); }
    for (int k = 0; k < 4; k++) { float x = k & 1 ? 110 : 34, z = k & 2 ? 110 : 34; model(0, 0, 0); tube(x, 0, z, 0.18f, x, 9, z, 0.1f, 1, RGB(120,124,138)); box(x, 9.2f, z, 0.9f, 0.3f, 0.2f, RGB(60,62,74));
        for (int j = -1; j <= 1; j++) box(x + j * 0.55f, 9.2f, z + (k & 2 ? -0.22f : 0.22f), 0.2f, 0.18f, 0.03f, RGB(255,246,205)); glowPool(x + (k & 1 ? -5 : 5), z + (k & 2 ? -5 : 5), 9, RGBA(255,224,160,60)); }
    for (int k = 0; k < 6; k++) { float y = 3.3f, x = 68 + k * 1.6f; deco(x, 67.9f, x + 0.1f, 68, 3, y + 0.7f, RGB(240,200,60)); }
    deco(68, 67.9f, 76, 68, 3.95f, 4.05f, RGB(240,200,60));
    for (int k = 0; k < 16; k++) deco(68 + k * 0.5f, 67.96f, 68.25f + k * 0.5f, 68, 2.65f, 2.95f, k & 1 ? RGB(30,28,30) : RGB(250,196,40));
    model(0, 0, 0); tube(108, 0, 70, 0.6f, 108, 12, 70, 0.4f, 1, RGB(120,86,70)); solid(107, 69, 109, 71, 12);
    tube(108, 12, 70, 0.45f, 108, 13.6f, 70.2f, 0.05f, 1, RGB(255,140,30)); tube(108, 12, 70, 0.28f, 108, 13, 69.9f, 0.04f, 1, RGB(255,230,90)); glowPool(108, 70, 8, RGBA(255,130,30,80));
    for (int k = 0; k < 3; k++) { model(0, 0, 0); tube(30.8f, 0.8f + k * 0.55f, 34, 0.2f, 30.8f, 0.8f + k * 0.55f, 110, 0.2f, 1, k == 1 ? RGB(190,70,44) : RGB(120,124,132)); }
    wreck(62, 36, RGB(206,150,50)); wreck(88, 82, RGB(96,110,120));
    pallets(54, 80); pallets(96, 56); pallets(97.5f, 56.4f); tyres(44.5f, 56.5f); tyres(80.5f, 106.5f); tyres(81.6f, 107); rubble(66, 108, RGB(140,110,90)); rubble(108, 92, RGB(140,110,90));
    fence(40, 82, 40, 90, RGB(120,116,120)); fence(104, 56, 110, 56, RGB(120,116,120));
    addBike(80, 34); addBike(82.5f, 34);
    startAt(72, 40);
    addChest(46, 0, 42); addChest(96, 0, 70); addChest(51, 0, 66); addChest(100, 0, 108);
}

/* ---------- Skyline: a building-site rooftop above the city ---------- */
static void skyline(void) {
    paint(-60, -60, 204, 204, -45, RGB(52,56,78), 12);
    srand(11);
    model(0, 0, 0);
#ifndef BAKE                                     /* dress.h builds a whole city here */
    for (int i = 0; i < 150; i++) {
        float x = -50 + rand() % 244, z = -50 + rand() % 244, w = 4 + rand() % 6, h = 8 + rand() % 34;
        if (x > 14 && x < 130 && z > 14 && z < 130) continue;
        box(x, -45 + h / 2, z, w, h / 2, w, shade(RGB(110,130,170), 0.6f + i % 5 * 0.12f));
        for (int k = 3; k < h; k += 4) box(x, -45 + k, z, w + 0.06f, 0.5f, w + 0.06f, RGB(230,220,170));
    }
#endif
    box(72, -23, 72, 42.4f, 22.9f, 42.4f, RGB(96,110,142));             /* our own tower */
#ifndef BAKE
    for (int y = -40; y < 0; y += 4) box(72, y, 72, 42.5f, 0.6f, 42.5f, RGB(150,196,230));
#endif
    solid(0, 0, G, G, 9); solid(30, 30, 114, 114, 0);
    paint(30, 30, 114, 114, 0, RGB(150,148,152), 3);
    for (int u = 30; u < 114; u += 2) {                                    /* glass parapet */
        for (int e = 0; e < 2; e++) { float w = e ? 114 : 30;
            deco(u, w - 0.1f, u + 1.9f, w + 0.1f, 0, 1.0f, RGB(130,195,230)); deco(w - 0.1f, u, w + 0.1f, u + 1.9f, 0, 1.0f, RGB(130,195,230));
            deco(u, w - 0.14f, u + 2, w + 0.14f, 1.0f, 1.1f, RGB(225,230,240)); deco(w - 0.14f, u, w + 0.14f, u + 2, 1.0f, 1.1f, RGB(225,230,240)); }
    }
    /* two glass offices at opposite corners */
    shell(38, 76, 56, 98, 3.8f, RGB(108,160,196), RGB(70,78,104), 1 | 8);
    shell(88, 46, 106, 68, 3.8f, RGB(196,150,108), RGB(70,78,104), 2 | 4);
    for (int k = 0; k < 3; k++) { wallB(42 + k * 4, 84, 44 + k * 4, 86, 0.9f, RGB(230,230,235)); wallB(92 + k * 4, 56, 94 + k * 4, 58, 0.9f, RGB(230,230,235)); }
    /* central plant room with a walkway on top */
    wallB(66, 66, 78, 78, 2.5f, RGB(120,122,136));
    steps(61, 66, 1, 0, 3, 5, RGB(200,176,60)); steps(82, 75, -1, 0, 3, 5, RGB(200,176,60));
    for (int k = 0; k < 2; k++) { float x = 68 + k * 5; model(0, 0, 0); tube(x, 2.5f, 74, 1.2f, x, 3.3f, 74, 1.2f, 1, RGB(170,176,190)); box(x, 3.35f, 74, 1.0f, 0.05f, 0.1f, RGB(50,50,60)); box(x, 3.36f, 74, 0.1f, 0.05f, 1.0f, RGB(50,50,60)); }
    addChest(72, 2.5f, 70);
    /* helipad */
    model(0, 0, 0);
    for (int i = 0; i < 24; i++) { float a = i * PI / 12, b = a + PI / 12, p[3] = {48, 0.02f, 48}, q[3] = {48 + cosf(a) * 10, 0.02f, 48 + sinf(a) * 10}, r[3] = {48 + cosf(b) * 10, 0.02f, 48 + sinf(b) * 10}; quad(p, q, r, r, RGB(62,70,92)); }
    deco(45, 43, 46, 53, 0.02f, 0.05f, RGB(250,250,250)); deco(50, 43, 51, 53, 0.02f, 0.05f, RGB(250,250,250)); deco(46, 47.5f, 50, 48.5f, 0.02f, 0.05f, RGB(250,250,250));
    /* crane, girders, AC units, cable drums */
    wallB(97, 97, 100, 100, 3, RGB(240,190,40));
    model(0, 0, 0); tube(98.5f, 3, 98.5f, 0.5f, 98.5f, 16, 98.5f, 0.5f, 1, RGB(240,190,40));
    box(84, 16.2f, 98.5f, 18, 0.35f, 0.35f, RGB(240,190,40)); box(104, 16, 98.5f, 2, 0.9f, 0.9f, RGB(90,90,100)); box(74, 11, 98.5f, 0.03f, 5, 0.03f, RGB(40,40,45)); box(74, 5.8f, 98.5f, 2.2f, 0.2f, 0.5f, RGB(180,70,50));
    for (int k = 0; k < 4; k++) wallB(62 + k * 2, 100 + k, 72 + k * 2, 101 + k, 0.5f, RGB(178,76,52));
    static const int ac[8][2] = {{60,40},{68,40},{76,40},{100,80},{100,86},{60,90},{34,64},{84,108}};
    for (int k = 0; k < 8; k++) { int x = ac[k][0], z = ac[k][1]; wallB(x, z, x + 4, z + 3, 1.4f, RGB(196,200,210)); deco(x + 0.3f, z - 0.02f, x + 3.7f, z, 0.3f, 1.1f, RGB(80,84,96)); }
    sign3d(97, 4.6f, 68.6f, 1, 0.34f, "SKYLINE", RGB(255,240,220));
    crate(108, 34); crate(34, 108); barrel(58.5f, 58.5f, RGB(60,110,170)); barrel(86.5f, 86.5f, RGB(200,80,40));
    /* rooftop fittings */
    pebbles(350, 31, 31, 113, 113, RGB(110,108,116));
    for (int k = 0; k < 18; k++) { float x = 33 + k * 4.6f; for (int e = 0; e < 2; e++) deco(x, e ? 113.55f : 30.3f, x + 0.3f, e ? 113.7f : 30.45f, 0.1f, 0.4f, k & 1 ? RGB(90,220,255) : RGB(255,90,170)); }
    for (int k = 0; k < 2; k++) { float x = k ? 104 : 38, z = k ? 34 : 62;                     /* water tanks on legs */
        for (int j = 0; j < 4; j++) deco(x + (j & 1) * 2.6f, z + (j / 2) * 2.6f, x + 0.2f + (j & 1) * 2.6f, z + 0.2f + (j / 2) * 2.6f, 0, 2.2f, RGB(80,84,96));
        model(0, 0, 0); tube(x + 1.4f, 2.2f, z + 1.4f, 1.8f, x + 1.4f, 4.8f, z + 1.4f, 1.8f, 1, RGB(150,104,72)); tube(x + 1.4f, 4.8f, z + 1.4f, 1.9f, x + 1.4f, 5.7f, z + 1.4f, 0.1f, 1, RGB(90,70,70));
        solid((int)x, (int)z, (int)x + 3, (int)z + 3, 2.2f); }
    for (int i = 0; i < 4; i++) for (int j = 0; j < 2; j++) { float x = 56 + i * 3.4f, z = 107 + j * 2.4f; float a[3] = {x, 0.4f, z}, b[3] = {x + 3, 0.4f, z}, c[3] = {x + 3, 1.3f, z + 1.6f}, d[3] = {x, 1.3f, z + 1.6f}; model(0, 0, 0); quad(a, b, c, d, RGB(36,52,110)); deco(x + 1.45f, z, x + 1.55f, z + 0.05f, 0, 0.4f, RGB(180,184,196)); }
    for (int k = 0; k < 10; k++) { float x = 62 + k * 2.3f; model(0, 0, 0); tube(x, 0, 33, 0.35f, x, 0.7f, 33, 0.42f, 1, RGB(200,110,80)); blob(x, 1.15f, 33, 0.5f, 0.55f, k & 1 ? RGB(60,150,90) : RGB(90,170,80)); }
    for (int k = 0; k < 3; k++) { wallB(108, 74 + k * 8, 111, 77 + k * 8, 1.0f, RGB(170,176,188)); model(0, 0, 0); tube(109.5f, 1.0f, 75.5f + k * 8, 1.1f, 109.5f, 1.18f, 75.5f + k * 8, 1.1f, 1, RGB(60,64,76)); }
    deco(58, 30.4f, 58.3f, 30.7f, 0, 6, RGB(60,62,76)); deco(86, 30.4f, 86.3f, 30.7f, 0, 6, RGB(60,62,76)); deco(56, 30.3f, 88, 30.6f, 3.2f, 6.4f, RGB(26,22,48));
    sign3d(72, 4.8f, 30.7f, 1, 0.42f, "VICE FM", RGB(255,90,170));
    bench(62, 62, RGB(150,100,70)); bench(82, 82, RGB(150,100,70)); pallets(92, 90); pallets(56, 54); tyres(90.5f, 108.5f);
    bulbs(38, 4.6f, 76, 56, 4.6f, 76); bulbs(88, 4.6f, 68, 106, 4.6f, 68); fence(92, 92, 104, 92, RGB(250,150,40)); fence(92, 92, 92, 104, RGB(250,150,40));
    startAt(72, 52);
    addChest(46, 0, 94); addChest(100, 0, 50); addChest(48, 0, 48); addChest(108, 0, 108);
}

/* ---------- Ice skaters (grown-up figure skaters practising their routines) ---------- */
static struct { float x, z, yaw, spin; } skater[12];
static int tinted;                       /* people are being drawn through the character light texture */
static void actorLight(float x, float y, float z);
static void actorLightOn(int on);
static void draw(const Vert *base, int first, int count) {
    for (; count > 0; first += 30000, count -= 30000) {
        const char *p = (const char *)base + first * sizeof(Vert);
        glVertexPointer(3, GL_FLOAT, sizeof(Vert), p);
        glColorPointer(4, GL_UNSIGNED_BYTE, sizeof(Vert), p + offsetof(Vert, c));
        if (tinted) glTexCoordPointer(2, GL_FLOAT, sizeof(Vert), p);
        glDrawArrays(GL_TRIANGLES, 0, count > 30000 ? 30000 : count);
    }
}
/* ---------- High-detail people: smooth meshes built once at start-up, then posed with matrices ---------- */
enum { TOP_BLAZER, TOP_CROP, TOP_BIKINI, TOP_TEE, TOP_DRESS, TOP_SKATE };
enum { BOT_TROUSER, BOT_PENCIL, BOT_SHORTS, BOT_SKIRT, BOT_NONE };
enum { HAIR_LONG, HAIR_WAVY, HAIR_PONY, HAIR_BOB, HAIR_SHORT };
enum { SHOE_HEEL, SHOE_BOOT, SHOE_SNEAK, SHOE_SKATE };
typedef struct { int man, top, bot, hair, shades, shoe; unsigned skin, hc, tc, bc, sc, lip, iris; } Look;
#define HUMANS 14
#define LOOKS 22                          /* the last eight are the undead */
#define SK1 RGB(247,208,180)
#define SK2 RGB(226,176,138)
#define BLONDE RGB(238,203,118)
#define PLAT RGB(250,226,162)
#define BRUN RGB(92,56,36)
#define DARK RGB(48,32,28)
#define AUBURN RGB(150,72,40)
static Look looks[LOOKS] = {
    {0, TOP_BLAZER, BOT_PENCIL,  HAIR_LONG,  1, SHOE_HEEL,  SK1, BLONDE, RGB(26,26,34),    RGB(26,26,34),    RGB(14,12,18),    RGB(196,42,62),  RGB(70,130,190)},
    {0, TOP_BLAZER, BOT_TROUSER, HAIR_WAVY,  1, SHOE_HEEL,  SK2, BRUN,   RGB(24,24,30),    RGB(24,24,30),    RGB(14,12,18),    RGB(170,40,60),  RGB(100,62,38)},
    {0, TOP_BLAZER, BOT_PENCIL,  HAIR_BOB,   1, SHOE_HEEL,  SK1, PLAT,   RGB(30,38,68),    RGB(30,38,68),    RGB(14,12,18),    RGB(205,50,80),  RGB(70,130,190)},
    {0, TOP_CROP,   BOT_SHORTS,  HAIR_PONY,  0, SHOE_BOOT,  SK1, BLONDE, RGB(255,70,150),  RGB(78,118,170),  RGB(240,238,232), RGB(214,74,100), RGB(70,130,190)},
    {0, TOP_CROP,   BOT_SKIRT,   HAIR_WAVY,  0, SHOE_BOOT,  SK2, BRUN,   RGB(245,245,248), RGB(30,28,38),    RGB(36,30,34),    RGB(178,62,72),  RGB(100,62,38)},
    {0, TOP_BIKINI, BOT_SHORTS,  HAIR_WAVY,  0, SHOE_SNEAK, SK2, PLAT,   RGB(40,170,235),  RGB(96,140,190),  RGB(248,248,250), RGB(214,80,100), RGB(60,150,130)},
    {0, TOP_DRESS,  BOT_NONE,    HAIR_LONG,  0, SHOE_HEEL,  SK2, BLONDE, RGB(205,30,55),   RGB(205,30,55),   RGB(25,18,24),    RGB(160,36,52),  RGB(70,130,190)},
    {0, TOP_CROP,   BOT_TROUSER, HAIR_PONY,  0, SHOE_SNEAK, SK1, AUBURN, RGB(170,120,235), RGB(66,96,148),   RGB(248,248,250), RGB(200,70,92),  RGB(80,140,90)},
    {1, TOP_BLAZER, BOT_TROUSER, HAIR_SHORT, 1, SHOE_BOOT,  SK2, BRUN,   RGB(22,22,28),    RGB(22,22,28),    RGB(12,12,16),    RGB(176,112,100), RGB(80,50,32)},
    {1, TOP_BLAZER, BOT_TROUSER, HAIR_SHORT, 1, SHOE_BOOT,  SK1, BLONDE, RGB(28,36,62),    RGB(28,36,62),    RGB(12,12,16),    RGB(196,128,116), RGB(70,130,190)},
    {1, TOP_BLAZER, BOT_TROUSER, HAIR_SHORT, 1, SHOE_BOOT,  SK2, AUBURN, RGB(48,50,58),    RGB(48,50,58),    RGB(12,12,16),    RGB(170,108,96),  RGB(80,140,90)},
    {0, TOP_SKATE,  BOT_NONE,    HAIR_PONY,  0, SHOE_SKATE, SK1, BLONDE, RGB(240,62,140),  RGB(240,62,140),  RGB(250,250,252), RGB(206,62,90),  RGB(70,130,190)},
    {0, TOP_SKATE,  BOT_NONE,    HAIR_LONG,  0, SHOE_SKATE, SK2, BRUN,   RGB(52,160,235),  RGB(52,160,235),  RGB(250,250,252), RGB(190,56,80),  RGB(100,62,38)},
    {0, TOP_SKATE,  BOT_NONE,    HAIR_WAVY,  0, SHOE_SKATE, SK1, AUBURN, RGB(150,90,225),  RGB(150,90,225),  RGB(250,250,252), RGB(180,56,80),  RGB(80,140,90)},
};
enum { P_BODY, P_LEGL, P_LEGR, P_ARML, P_ARMR, P_SHINL, P_SHINR, P_FOREL, P_FORER, PARTS };
typedef struct { int v0, verts, first, count; } Part;       /* corners are shared, so each is worked out once */
static Part mesh[LOOKS][3][PARTS];
static GLuint cvbo, cidx;
static int lod;                                   /* 0 close, 1 middle, 2 far */
static int undead;                                /* building a zombie: grime, dried blood, dead eyes */
static float speck(float x, float y, float z) {   /* smooth blotches, 0..1 */
    return 0.5f + 0.25f * (sinf(x * 41 + y * 23 + z * 17) + sinf(y * 37 - x * 29 + z * 31 + 1.7f) * sinf(z * 43 + x * 19 - y * 11));
}
static unsigned grime(unsigned c, const float *p) {
    float n = speck(p[0], p[1], p[2]), m = speck(p[1] * 1.9f + 3, p[2] * 2.3f, p[0] * 2.1f + 5);
    float gore = fmaxf(0, n - 0.60f) * 3.2f + expf(-(p[1] - 1.655f) * (p[1] - 1.655f) / 0.0011f) * (p[2] > 0.03f && p[1] > 1.6f ? 0.55f * n * 1.6f : 0), dirt = 0.72f + 0.36f * m;
    gore = fminf(0.85f, gore);
    float q = 1 - gore;
    return RGBA(((c & 255) * q + 84 * gore) * dirt, ((c >> 8 & 255) * q + 8 * gore) * dirt, ((c >> 16 & 255) * q + 12 * gore) * dirt, 255);
}

static unsigned lite(unsigned c, float nx, float ny, float nz) {      /* warm key from above and in front */
    float d = nx * 0.28f + ny * 0.62f + nz * 0.73f;
    float k = 0.74f + 0.34f * fmaxf(0, d) + 0.06f * fminf(0, d);
    float rim = fmaxf(0, fabsf(nx) - 0.6f) * 0.8f + fmaxf(0, -nz - 0.55f) * 0.55f;   /* edge and back light */
    int warm = nx < 0 && nz > -0.55f;
    float r = (c & 255) * k + rim * (warm ? 92 : 30), g = ((c >> 8) & 255) * k + rim * (warm ? 46 : 62), b = ((c >> 16) & 255) * (k + 0.04f) + rim * (warm ? 38 : 112);
    return RGBA(fminf(r, 255), fminf(g, 255), fminf(b, 255), 255);
}
/* a grid of points becomes a smooth surface; rows may be coloured in bands or per point */
#define GR 48
#define GC 50
static float gp[GR][GC][3], gn[GR][GC][3];
static unsigned gc[GR][GC];
static void surface(int rows, int cols, int closed, int soft) {
    int w = closed ? cols : cols - 1;
    for (int i = 0; i < rows; i++) {
        float mid[3] = {0, 0, 0};
        for (int j = 0; j < cols; j++) for (int k = 0; k < 3; k++) mid[k] += gp[i][j][k] / cols;
        for (int j = 0; j < cols; j++) {
            int a = i > 0 ? i - 1 : i, b = i < rows - 1 ? i + 1 : i;
            int c = closed ? (j + cols - 1) % cols : (j > 0 ? j - 1 : j), d = closed ? (j + 1) % cols : (j < cols - 1 ? j + 1 : j);
            float u[3], v[3], n[3], out = 0;
            for (int k = 0; k < 3; k++) { u[k] = gp[b][j][k] - gp[a][j][k]; v[k] = gp[i][d][k] - gp[i][c][k]; }
            n[0] = u[1] * v[2] - u[2] * v[1]; n[1] = u[2] * v[0] - u[0] * v[2]; n[2] = u[0] * v[1] - u[1] * v[0];
            float l = sqrtf(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
            for (int k = 0; k < 3; k++) out += n[k] * (gp[i][j][k] - mid[k]);
            if (l < 1e-9f) { n[0] = n[2] = 0; n[1] = i ? 1 : -1; l = 1; out = 1; }
            for (int k = 0; k < 3; k++) gn[i][j][k] = (out < 0 ? -n[k] : n[k]) / l;
        }
    }
    for (int i = 0; i + 1 < rows; i++)
        for (int j = 0; j < w; j++) {
            int j1 = (j + 1) % cols;
            const int q[6][2] = {{i,j},{i,j1},{i+1,j1},{i,j},{i+1,j1},{i+1,j}};
            for (int k = 0; k < 6; k++) {
                int a = q[k][0], b = q[k][1];
                unsigned col = soft ? gc[a][b] : gc[i][j];
                if (undead) col = grime(col, gp[a][b]);
                add(gp[a][b][0], gp[a][b][1], gp[a][b][2], lite(col, gn[a][b][0], gn[a][b][1], gn[a][b][2]));
            }
        }
}
/* round limb or strand through a list of points */
static void limb(int n, const float p[][3], const float *r, const unsigned *col, int sides_, float flatZ) {
    int rows = 0;
    for (int i = -1; i <= n; i++) {
        int k = i < 0 ? 0 : (i >= n ? n - 1 : i), a = k > 0 ? k - 1 : k, b = k < n - 1 ? k + 1 : k;
        float t[3] = {p[b][0] - p[a][0], p[b][1] - p[a][1], p[b][2] - p[a][2]};
        float l = sqrtf(t[0] * t[0] + t[1] * t[1] + t[2] * t[2]) + 1e-6f;
        for (int q = 0; q < 3; q++) t[q] /= l;
        float ref[3] = {0, 0, 1};
        if (fabsf(t[2]) > 0.9f) { ref[0] = 0; ref[1] = 1; ref[2] = 0; }
        float u[3] = {t[1] * ref[2] - t[2] * ref[1], t[2] * ref[0] - t[0] * ref[2], t[0] * ref[1] - t[1] * ref[0]};
        float ul = sqrtf(u[0] * u[0] + u[1] * u[1] + u[2] * u[2]) + 1e-6f;
        for (int q = 0; q < 3; q++) u[q] /= ul;
        float v[3] = {u[1] * t[2] - u[2] * t[1], u[2] * t[0] - u[0] * t[2], u[0] * t[1] - u[1] * t[0]};
        float rad = r[k], push = 0;
        if (i < 0) { rad = r[0] * 0.12f; push = -r[0] * 0.8f; }              /* rounded ends */
        if (i >= n) { rad = r[n - 1] * 0.12f; push = r[n - 1] * 0.8f; }
        for (int j = 0; j < sides_; j++) {
            float an = j * 2 * PI / sides_, c = cosf(an) * rad, s = sinf(an) * rad * flatZ;
            for (int q = 0; q < 3; q++) gp[rows][j][q] = p[k][q] + u[q] * c + v[q] * s + t[q] * push;
            gc[rows][j] = col[i < 0 ? 0 : (i >= n - 1 ? n - 1 : i)];
        }
        rows++;
    }
    surface(rows, sides_, 1, 0);
}
/* a lock of hair: the same, but along a smooth curve */
static void lock(int n, const float p[][3], const float *r, const unsigned *col, int sides_, float flatZ) {
    int sub = lod == 0 ? 4 : (lod == 1 ? 2 : 1), m = 0;
    float q[40][3], qr[40]; unsigned qc[40];
    for (int i = 0; i + 1 < n; i++)
        for (int k = 0; k < sub + (i == n - 2); k++) {
            float t = (float)k / sub, t2 = t * t, t3 = t2 * t;
            int a = i ? i - 1 : 0, d = i + 2 < n ? i + 2 : n - 1;
            for (int j = 0; j < 3; j++)
                q[m][j] = 0.5f * (2 * p[i][j] + (p[i+1][j] - p[a][j]) * t + (2 * p[a][j] - 5 * p[i][j] + 4 * p[i+1][j] - p[d][j]) * t2
                                  + (3 * p[i][j] - p[a][j] - 3 * p[i+1][j] + p[d][j]) * t3);
            qr[m] = r[i] + (r[i+1] - r[i]) * t; qc[m] = col[i]; m++;
        }
    limb(m, q, qr, qc, sides_, flatZ);
}
static void seg(float ax, float ay, float az, float ar, float bx, float by, float bz, float br, unsigned c, int sides_) {
    float p[2][3] = {{ax, ay, az}, {bx, by, bz}}, r[2] = {ar, br};
    unsigned col[2] = {c, c};
    limb(2, p, r, col, sides_, 1);
}
static void orb(float x, float y, float z, float rx_, float ry_, float rz_, unsigned c) {
    int s = lod == 0 ? 12 : (lod == 1 ? 8 : 5), r = lod == 0 ? 8 : (lod == 1 ? 5 : 4);
    for (int i = 0; i < r; i++) {
        float t = -PI / 2 + PI * i / (r - 1);
        for (int j = 0; j < s; j++) {
            float a = j * 2 * PI / s;
            gp[i][j][0] = x + cosf(t) * cosf(a) * rx_; gp[i][j][1] = y + sinf(t) * ry_; gp[i][j][2] = z + cosf(t) * sinf(a) * rz_;
            gc[i][j] = c;
        }
    }
    surface(r, s, 1, 0);
}
/* torso and head profiles: {y, half width, depth in front, depth behind, centre z} */
static void profile(const float (*t)[5], int n, float y, float *out) {
    int k = 0;
    while (k < n - 2 && y > t[k + 1][0]) k++;
    float f = fminf(1, fmaxf(0, (y - t[k][0]) / (t[k + 1][0] - t[k][0])));
    for (int i = 0; i < 4; i++) out[i] = t[k][i + 1] + (t[k + 1][i + 1] - t[k][i + 1]) * f;
}
static const float femT[13][5] = {{0.86f,0.10f,0.07f,0.08f,0}, {0.91f,0.168f,0.095f,0.125f,0}, {0.99f,0.172f,0.098f,0.128f,0},
    {1.07f,0.134f,0.088f,0.098f,0}, {1.14f,0.114f,0.080f,0.080f,0}, {1.21f,0.124f,0.088f,0.084f,0}, {1.29f,0.140f,0.106f,0.094f,0},
    {1.35f,0.147f,0.130f,0.098f,0}, {1.42f,0.155f,0.108f,0.096f,0}, {1.48f,0.170f,0.078f,0.090f,0}, {1.52f,0.150f,0.064f,0.080f,0},
    {1.555f,0.072f,0.050f,0.060f,0}, {1.575f,0.040f,0.040f,0.045f,0}};
static const float manT[13][5] = {{0.86f,0.10f,0.08f,0.09f,0}, {0.91f,0.160f,0.105f,0.115f,0}, {0.99f,0.156f,0.100f,0.110f,0},
    {1.07f,0.146f,0.096f,0.098f,0}, {1.14f,0.146f,0.096f,0.096f,0}, {1.21f,0.160f,0.105f,0.104f,0}, {1.29f,0.182f,0.122f,0.116f,0},
    {1.36f,0.200f,0.128f,0.120f,0}, {1.43f,0.214f,0.116f,0.116f,0}, {1.49f,0.222f,0.092f,0.108f,0}, {1.535f,0.180f,0.074f,0.090f,0},
    {1.57f,0.090f,0.060f,0.070f,0}, {1.59f,0.052f,0.050f,0.055f,0}};
static const float headT[11][5] = {{1.618f,0.006f,0.006f,0.0f,0.058f}, {1.634f,0.040f,0.040f,0.050f,0.040f}, {1.660f,0.063f,0.082f,0.064f,0.012f},
    {1.692f,0.078f,0.096f,0.078f,0.004f}, {1.728f,0.088f,0.098f,0.094f,0}, {1.765f,0.093f,0.094f,0.104f,0}, {1.800f,0.094f,0.097f,0.108f,0},
    {1.832f,0.088f,0.092f,0.104f,0}, {1.860f,0.072f,0.073f,0.088f,-0.004f}, {1.880f,0.046f,0.044f,0.058f,-0.006f}, {1.890f,0.004f,0.004f,0.004f,-0.008f}};
static const Look *lk;
static float bodyFront(float y, float x) {             /* front surface of the chest at (x, y) */
    float o[4];
    profile(lk->man ? manT : femT, 13, y, o);
    float u = fminf(0.98f, fabsf(x) / o[0]);
    return o[3] + o[1] * sqrtf(1 - u * u);
}
static float bump(float x, float y, float cx, float cy, float sx, float sy) { x = (x - cx) / sx; y = (y - cy) / sy; return expf(-x * x - y * y); }
/* what makes an egg into a face: how far each spot stands out from the smooth head, in metres */
static float sculpt(float y, float x) {
    if (lod == 2 || y < 1.62f || y > 1.84f) return 0;
    float m = lk->man, q = fabsf(x), d = 0;
    d -= (0.0085f + 0.0015f * m) * bump(q, y, 0.034f, 1.757f, 0.019f, 0.0125f);              /* eye sockets */
    d += (0.0030f + 0.0045f * m) * bump(q, y, 0.026f, 1.7835f, 0.030f, 0.0085f);             /* brow ridge */
    d += 0.0050f * bump(q, y, 0.056f, 1.729f, 0.018f, 0.017f) - 0.0035f * bump(q, y, 0.050f, 1.690f, 0.016f, 0.018f);   /* cheekbone, hollow under it */
    d += 0.0060f * bump(x, y, 0, 1.688f, 0.026f, 0.015f) - 0.0035f * bump(x, y, 0, 1.6690f, 0.018f, 0.0045f);           /* mouth, crease under the lip */
    d += (0.0070f + 0.0030f * m) * bump(x, y, 0, 1.648f, 0.019f + 0.006f * m, 0.0125f) - 0.0022f * bump(x, y, 0, 1.7025f, 0.0032f, 0.006f);   /* chin, groove over the lip */
    if (lod == 0) {
        float t = fminf(1, fmaxf(0, (1.776f - y) / 0.054f)), w = 0.0062f + 0.0048f * t + 0.0016f * m, up = fminf(1, fmaxf(0, (y - 1.7085f) / 0.0085f));      /* nose */
        d += (0.0045f + 0.0175f * t * t) * (1 + 0.14f * m) * expf(-x * x / (w * w)) * up;
        d += 0.0062f * bump(q, y, 0.0108f + 0.0015f * m, 1.7145f, 0.0048f, 0.0058f);         /* nostrils */
    }
    if (undead) d -= 0.006f * bump(q, y, 0.052f, 1.694f, 0.020f, 0.020f) + 0.004f * bump(q, y, 0.034f, 1.757f, 0.018f, 0.012f);      /* sunken */
    return d;
}
static float jawWide(float y) { float t = (y - 1.668f) / 0.022f; return (lk->man ? 1.07f : 1.035f) * (1 + (lk->man ? 0.13f : 0.03f) * expf(-t * t)); }
static float faceFront(float y, float x) {
    float o[4];
    profile(headT, 11, y, o);
    float u = fminf(0.96f, fabsf(x) / (o[0] * jawWide(y)));
    return o[3] + o[1] * sqrtf(1 - u * u) + sculpt(y, x);
}
/* a ribbon lying on the chest or face */
static void ribbon(int face, float y0, float x0a, float x0b, float y1, float x1a, float x1b, float off, unsigned c) {
    int n = lod == 0 ? 6 : 3;
    for (int i = 0; i < n; i++) {
        float p[4][3];
        for (int k = 0; k < 4; k++) {
            float t = (float)(i + (k > 1)) / n, y = y0 + (y1 - y0) * t;
            float a = x0a + (x1a - x0a) * t, b = x0b + (x1b - x0b) * t, x = (k == 1 || k == 2) ? b : a;
            p[k][0] = x; p[k][1] = y; p[k][2] = (face ? faceFront(y, x) : bodyFront(y, x)) + off;
        }
        static const int o[6] = {0,1,2,0,2,3};
        for (int k = 0; k < 6; k++) add(p[o[k]][0], p[o[k]][1], p[o[k]][2], lite(c, 0, 0.25f, 0.95f));
    }
}
/* flat oval on the face, following its curve */
static void oval(float cx, float cy, float rx_, float ry_, float off, unsigned c, int glossy) {
    int n = lod == 0 ? 14 : 8;
    for (int i = 0; i < n; i++) {
        float a = i * 2 * PI / n, b = (i + 1) * 2 * PI / n;
        float x1 = cx + cosf(a) * rx_, y1 = cy + sinf(a) * ry_, x2 = cx + cosf(b) * rx_, y2 = cy + sinf(b) * ry_;
        add(cx, cy, faceFront(cy, cx) + off + 0.0006f, glossy ? shade(c, 1) : c);
        add(x1, y1, faceFront(y1, x1) + off, c);
        add(x2, y2, faceFront(y2, x2) + off, c);
    }
}
static unsigned blend2(unsigned a, unsigned b, float t) {
    float u = 1 - t;
    return RGB((a & 255) * u + (b & 255) * t, ((a >> 8) & 255) * u + ((b >> 8) & 255) * t, ((a >> 16) & 255) * u + ((b >> 16) & 255) * t);
}
static unsigned cloth(float y, float x, float front) {        /* what covers the torso at this height */
    const Look *L = lk;
    switch (L->top) {
    case TOP_BLAZER: return y < 1.0f ? L->bc : L->tc;
    case TOP_TEE:    return y < 1.02f ? L->bc : L->tc;
    case TOP_DRESS:  return y > 1.455f ? L->skin : L->tc;
    case TOP_SKATE:  return y > 1.47f ? L->skin : L->tc;
    case TOP_CROP:   if (y > 1.445f) return L->skin; if (y > 1.24f) return L->tc; return y < 1.035f ? L->bc : L->skin;
    default:         if (y > 1.385f) return L->skin; if (y > 1.30f) return L->tc; return y < 1.035f ? L->bc : L->skin;   /* bikini top */
    }
}
static void torso(void) {
    const Look *L = lk;
    const float (*T)[5] = L->man ? manT : femT;
    static const float cuts[20] = {0.86f,0.885f,0.91f,0.95f,0.99f,1.035f,1.07f,1.14f,1.19f,1.24f,1.30f,1.335f,1.36f,1.385f,1.42f,1.445f,1.48f,1.52f,1.555f,1.575f};
    int cols = lod == 0 ? 26 : (lod == 1 ? 12 : 7), rows = 0;
    for (int i = 0; i < 20; i++) {
        if (lod == 2 && (i == 1 || i == 3 || i == 6 || i == 8 || i == 11 || i == 13 || i == 17)) continue;
        float y = cuts[i] * (L->man ? 1.008f : 1), o[4];
        profile(T, 13, y, o);
        for (int j = 0; j < cols; j++) {
            float a = j * 2 * PI / cols, c = cosf(a), s = sinf(a), x = c * o[0];
            float z = o[3] + s * (s > 0 ? o[1] : o[2]);
            if (!L->man && s > 0) {                                    /* soft bust and collarbone */
                float u = (fabsf(x) - 0.062f) / 0.05f, v = (y - 1.352f) / 0.05f;
                z += 0.014f * s * expf(-u * u - v * v);
            }
            gp[rows][j][0] = x; gp[rows][j][1] = y; gp[rows][j][2] = z;
        }
        rows++;
    }
    for (int i = 0; i + 1 < rows; i++)
        for (int j = 0; j < cols; j++) gc[i][j] = cloth((gp[i][0][1] + gp[i + 1][0][1]) * 0.5f, 0, 0);
    for (int j = 0; j < cols; j++) gc[rows - 1][j] = gc[rows - 2][j];
    surface(rows, cols, 1, 0);
    unsigned white = RGB(246,246,250), gold = RGB(222,184,92);
    if (lod == 2) {
        if (L->top == TOP_BLAZER) ribbon(0, 1.25f, -0.004f, 0.004f, 1.53f, -0.06f, 0.06f, 0.004f, white);
        return;
    }
    if (L->top == TOP_BLAZER) {
        ribbon(0, 1.23f, -0.004f, 0.004f, 1.40f, -0.038f, 0.038f, 0.004f, white);
        ribbon(0, 1.40f, -0.038f, 0.038f, 1.53f, -0.058f, 0.058f, 0.004f, white);
        if (!L->man) ribbon(0, 1.43f, -0.003f, 0.003f, 1.535f, -0.028f, 0.028f, 0.006f, L->skin);   /* open collar */
        for (int s = -1; s <= 1; s += 2) {
            ribbon(0, 1.22f, 0, s * 0.012f, 1.41f, s * 0.036f, s * 0.072f, 0.008f, shade(L->tc, 1.75f));      /* lapels */
            ribbon(0, 1.41f, s * 0.05f, s * 0.085f, 1.51f, s * 0.056f, s * 0.072f, 0.009f, shade(L->tc, 1.55f));
            ribbon(0, 1.49f, s * 0.012f, s * 0.05f, 1.545f, s * 0.038f, s * 0.052f, 0.012f, white);          /* shirt collar */
            ribbon(0, 1.075f, s * 0.05f, s * 0.105f, 1.09f, s * 0.052f, s * 0.108f, 0.006f, shade(L->tc, 1.9f)); /* pockets */
        }
        if (L->man) ribbon(0, 1.22f, -0.006f, 0.006f, 1.52f, -0.022f, 0.022f, 0.011f, RGB(160,30,52));
        for (int q = 0; q < 2; q++) orb(0, 1.19f - q * 0.085f, bodyFront(1.19f - q * 0.085f, 0) + 0.006f, 0.009f, 0.009f, 0.005f, gold);
    } else if (L->top == TOP_CROP || L->top == TOP_DRESS || L->top == TOP_SKATE) {
        float top = L->top == TOP_CROP ? 1.445f : (L->top == TOP_DRESS ? 1.455f : 1.47f);
        for (int s = -1; s <= 1; s += 2) ribbon(0, top - 0.01f, s * 0.062f, s * 0.078f, 1.535f, s * 0.052f, s * 0.063f, 0.005f, L->tc);
        ribbon(0, top - 0.035f, -0.006f, 0.006f, top + 0.001f, -0.04f, 0.04f, 0.003f, L->skin);   /* neckline */
    } else if (L->top == TOP_BIKINI) {
        for (int s = -1; s <= 1; s += 2) {
            ribbon(0, 1.384f, s * 0.018f, s * 0.11f, 1.425f, s * 0.058f, s * 0.070f, 0.004f, L->tc);       /* triangle tops */
            ribbon(0, 1.42f, s * 0.059f, s * 0.069f, 1.545f, s * 0.038f, s * 0.046f, 0.006f, L->tc);       /* halter straps */
        }
        orb(0, 1.338f, bodyFront(1.338f, 0) + 0.004f, 0.009f, 0.012f, 0.005f, gold);
    } else if (L->top == TOP_TEE) ribbon(0, 1.50f, -0.01f, 0.01f, 1.56f, -0.045f, 0.045f, 0.004f, L->skin);
    if (L->top == TOP_CROP || L->top == TOP_BIKINI)
        orb(0, 1.115f, bodyFront(1.115f, 0) + 0.0005f, 0.006f, 0.009f, 0.003f, shade(L->skin, 0.62f));
    if (L->bot != BOT_NONE || L->top == TOP_DRESS) {                   /* belt */
        float y = 1.025f, o[4];
        if (L->top != TOP_BLAZER || L->man) {
            profile(T, 13, y, o);
            unsigned bc = L->top == TOP_DRESS ? RGB(40,22,26) : RGB(52,32,24);
            for (int j = 0; j < cols; j++) {
                float a = j * 2 * PI / cols, b = (j + 1) * 2 * PI / cols, p[2][2];
                for (int e = 0; e < 2; e++) { float t = e ? b : a; p[e][0] = cosf(t) * (o[0] + 0.004f); p[e][1] = sinf(t) * ((sinf(t) > 0 ? o[1] : o[2]) + 0.004f); }
                float q[4][3] = {{p[0][0], y - 0.016f, p[0][1]}, {p[1][0], y - 0.016f, p[1][1]}, {p[1][0], y + 0.016f, p[1][1]}, {p[0][0], y + 0.016f, p[0][1]}};
                static const int id[6] = {0,1,2,0,2,3};
                for (int k = 0; k < 6; k++) add(q[id[k]][0], q[id[k]][1], q[id[k]][2], lite(bc, cosf(a), 0.2f, sinf(a)));
            }
            orb(0, y, bodyFront(y, 0) + 0.007f, 0.022f, 0.015f, 0.006f, gold);
        }
    }
    /* skirts */
    if (L->bot == BOT_PENCIL || L->bot == BOT_SKIRT || L->top == TOP_DRESS || L->top == TOP_SKATE) {
        float hem = L->bot == BOT_PENCIL ? 0.62f : (L->top == TOP_SKATE ? 0.80f : 0.72f);
        float flare = L->top == TOP_SKATE ? 0.12f : (L->bot == BOT_PENCIL ? -0.02f : 0.035f);
        unsigned c = L->top == TOP_DRESS || L->top == TOP_SKATE ? L->tc : L->bc;
        int n = lod == 0 ? 7 : 4;
        for (int i = 0; i < n; i++) {
            float t = (float)i / (n - 1), y = 1.03f + (hem - 1.03f) * t, o[4];
            profile(femT, 13, fmaxf(0.97f, y), o);
            float shrink = y < 0.95f && L->bot == BOT_PENCIL ? (0.95f - y) * 0.05f : 0;
            for (int j = 0; j < cols; j++) {
                float a = j * 2 * PI / cols, s = sinf(a), fold = L->top == TOP_SKATE || L->bot == BOT_SKIRT ? sinf(a * 9) * 0.011f * t : 0;
                gp[i][j][0] = cosf(a) * (o[0] + 0.006f + flare * t - shrink + fold);
                gp[i][j][1] = y;
                gp[i][j][2] = s * ((s > 0 ? o[1] : o[2]) + 0.008f + flare * t - shrink * 0.5f + fold);
                gc[i][j] = i == n - 2 && L->top == TOP_SKATE ? white : c;
            }
        }
        surface(n, cols, 1, 0);
    }
}
static void shoe(float x, float zz) {
    const Look *L = lk;
    int s = lod == 0 ? 10 : (lod == 1 ? 7 : 4);
    if (L->shoe == SHOE_HEEL) {
        float p[3][3] = {{x, 0.085f, zz - 0.02f}, {x, 0.042f, zz + 0.05f}, {x, 0.018f, zz + 0.125f}}, r[3] = {0.036f, 0.038f, 0.02f};
        unsigned c[3] = {L->sc, L->sc, L->sc};
        limb(3, p, r, c, s, 0.6f);
        seg(x, 0.07f, zz - 0.035f, 0.012f, x, 0.005f, zz - 0.045f, 0.006f, L->sc, s > 6 ? 6 : 4);
    } else if (L->shoe == SHOE_BOOT) {
        seg(x, 0.20f, zz, 0.048f, x, 0.07f, zz, 0.047f, L->sc, s);
        float p[2][3] = {{x, 0.05f, zz - 0.03f}, {x, 0.042f, zz + 0.11f}}, r[2] = {0.047f, 0.038f};
        unsigned c[2] = {L->sc, L->sc};
        limb(2, p, r, c, s, 0.75f);
        if (lod < 2) seg(x, 0.015f, zz - 0.04f, 0.02f, x, 0.015f, zz + 0.12f, 0.02f, shade(L->sc, 0.45f), 6);
    } else {
        float p[2][3] = {{x, 0.055f, zz - 0.035f}, {x, 0.045f, zz + 0.11f}}, r[2] = {0.047f, 0.04f};
        unsigned c[2] = {L->sc, L->sc};
        limb(2, p, r, c, s, 0.72f);
        if (L->shoe == SHOE_SNEAK) seg(x, 0.016f, zz - 0.04f, 0.028f, x, 0.016f, zz + 0.115f, 0.026f, RGB(238,238,242), lod < 2 ? 6 : 4);
        else {
            seg(x, 0.14f, zz - 0.01f, 0.044f, x, 0.07f, zz - 0.01f, 0.043f, L->sc, s);
            seg(x, 0.004f, zz - 0.09f, 0.006f, x, 0.004f, zz + 0.16f, 0.006f, RGB(200,208,224), 4);
        }
    }
}
static void legMesh(int side, int half) {       /* 0 thigh, 1 shin and shoe */
    const Look *L = lk;
    float hx = side * (L->man ? 0.09f : 0.082f), w = L->man ? 1.12f : 1;
    int s = lod == 0 ? 16 : (lod == 1 ? 9 : 5);
    float p[9][3] = {{hx, 0.99f, 0}, {hx * 1.02f, 0.90f, 0}, {hx * 0.98f, 0.76f, 0.002f}, {hx * 0.94f, 0.60f, 0.004f}, {hx * 0.93f, 0.52f, 0.008f},
                     {hx * 0.93f, 0.45f, 0}, {hx * 0.94f, 0.34f, -0.008f}, {hx * 0.93f, 0.20f, -0.004f}, {hx * 0.92f, 0.08f, -0.006f}};
    float r[9] = {0.072f, 0.084f, 0.069f, 0.052f, 0.049f, 0.049f, 0.054f, 0.038f, 0.028f};
    unsigned c[9];
    for (int i = 0; i < 9; i++) {
        r[i] *= w;
        c[i] = L->skin;
        if (L->bot == BOT_TROUSER) { c[i] = L->bc; r[i] += i > 5 ? 0.011f : 0.005f; }
        if (L->bot == BOT_SHORTS && i < (L->man ? 4 : 2)) { c[i] = L->bc; r[i] += 0.006f; }
        if (L->bot == BOT_PENCIL) c[i] = blend2(L->skin, RGB(40,26,30), 0.28f);          /* sheer tights */
        if (L->top == TOP_SKATE) c[i] = blend2(L->skin, RGB(150,100,90), 0.16f);
    }
    if (L->bot == BOT_PENCIL || L->bot == BOT_SKIRT || L->top == TOP_DRESS || L->top == TOP_SKATE)
        for (int i = 0; i < 3; i++) r[i] *= 0.82f;                       /* thighs sit inside the skirt */
    if (!half) {
        limb(5, p, r, c, s, 1);
        if (lod < 2) orb(p[4][0], p[4][1], p[4][2], r[4] * 0.98f, r[4] * 1.05f, r[4] * 0.98f, c[4]);     /* knee */
    } else {
        limb(5, p + 4, r + 4, c + 4, s, 1);
        shoe(hx * 0.92f, -0.006f);
    }
}
static void armMesh(int side, int half) {       /* 0 upper arm, 1 forearm and hand */
    const Look *L = lk;
    float sx = side * (L->man ? 0.235f : 0.178f), w = L->man ? 1.25f : 1;
    int s = lod == 0 ? 12 : (lod == 1 ? 7 : 4);
    float p[7][3] = {{sx - side * 0.022f, 1.49f, -0.004f}, {sx + side * 0.008f, 1.44f, -0.006f}, {sx + side * 0.024f, 1.32f, -0.008f},
                     {sx + side * 0.034f, 1.185f, -0.012f}, {sx + side * 0.04f, 1.09f, 0}, {sx + side * 0.044f, 0.98f, 0.012f}, {sx + side * 0.046f, 0.90f, 0.018f}};
    float r[7] = {0.034f, 0.043f, 0.035f, 0.028f, 0.030f, 0.023f, 0.019f};
    unsigned c[7];
    for (int i = 0; i < 7; i++) {
        r[i] *= w;
        c[i] = L->skin;
        if (L->top == TOP_BLAZER) { c[i] = L->tc; r[i] += 0.007f; }
        if (L->top == TOP_TEE && i < 3) { c[i] = L->tc; r[i] += 0.005f; }
        if (L->top == TOP_SKATE) c[i] = blend2(L->tc, L->skin, i < 1 ? 0.1f : 0.35f);
    }
    if (!half) {
        limb(4, p, r, c, s, 1);
        if (lod < 2) {
            orb(sx - side * 0.004f, 1.452f, -0.006f, 0.043f * w, 0.046f, 0.046f * w, c[1]);
            orb(p[3][0], p[3][1], p[3][2], r[3], r[3] * 1.05f, r[3], c[3]);                              /* elbow */
        }
        return;
    }
    limb(4, p + 3, r + 3, c + 3, s, 1);
    float wx = sx + side * 0.047f;
    if (L->top == TOP_BLAZER && lod < 2) seg(wx - side * 0.001f, 0.912f, 0.018f, 0.025f * w, wx, 0.898f, 0.019f, 0.024f * w, RGB(246,246,250), s);
    orb(wx + side * 0.002f, 0.855f, 0.023f, 0.017f * w, 0.042f, 0.027f * w, L->skin);                /* palm */
    if (lod == 0) {
        for (int f = 0; f < 4; f++) {
            float z = 0.043f - f * 0.014f, len = f == 1 || f == 2 ? 0.066f : 0.054f;
            float q[3][3] = {{wx + side * 0.002f, 0.83f, z}, {wx + side * 0.001f, 0.83f - len * 0.55f, z + 0.003f}, {wx - side * 0.006f, 0.83f - len, z + 0.003f}};
            float fr[3] = {0.0078f * w, 0.0068f * w, 0.0056f * w};
            unsigned fc[3] = {L->skin, L->skin, L->man || L->top == TOP_TEE ? L->skin : L->lip};     /* painted nails */
            limb(3, q, fr, fc, 6, 1);
        }
        seg(wx - side * 0.004f, 0.878f, 0.04f, 0.011f * w, wx - side * 0.012f, 0.828f, 0.066f, 0.007f * w, L->skin, 6);   /* thumb */
    }
    if (lod == 0 && !L->man && L->top != TOP_BLAZER) seg(wx - side * 0.002f, 0.908f, 0.018f, 0.0225f, wx - side * 0.001f, 0.90f, 0.019f, 0.022f, RGB(230,190,90), 12);
}
static void hair(void) {
    const Look *L = lk;
    int cols = lod == 0 ? 34 : (lod == 1 ? 17 : 9), rows = lod == 0 ? 14 : (lod == 1 ? 7 : 4);
    float wide = L->man ? 1.07f : 1.035f;
    /* cap with a shaped hairline */
    for (int j = 0; j < cols; j++) {
        float a = -PI + 2 * PI * j / (cols - 1), q = fabsf(a);                  /* 0 = straight ahead */
        float line = q < 0.75f ? 1.838f + 0.012f * sinf(a * 2.6f) : (q < 1.35f ? 1.838f - (q - 0.75f) / 0.6f * (L->man ? 0.075f : 0.125f) : (L->man ? 1.71f : 1.68f));
        if (L->man && q >= 1.35f && q < 1.9f) line = 1.76f;
        for (int i = 0; i < rows; i++) {
            float t = (float)i / (rows - 1), y = line + (1.897f - line) * t, o[4];
            profile(headT, 11, fminf(1.889f, y), o);
            float puff = (L->man ? 0.008f : 0.018f) * (i == 0 ? 0.35f : 1) * (1 - fmaxf(0, t - 0.8f) * 2);
            float sa = sinf(a), ca = cosf(a);
            gp[i][j][0] = sa * (o[0] * wide + puff); gp[i][j][1] = y + (t > 0.7f ? puff * 0.5f : 0);
            gp[i][j][2] = o[3] + ca * ((ca > 0 ? o[1] : o[2]) + puff);
            float sheen = expf(-(y - 1.858f) * (y - 1.858f) / 0.00022f);
            gc[i][j] = blend2(shade(L->hc, 0.9f + 0.1f * sinf(a * 17 + i * 0.4f)), RGB(255,244,214), sheen * 0.26f);
        }
    }
    surface(rows, cols, 0, 1);
    if (L->man) return;
    int style = L->hair;
    /* the fall of hair at the sides and back */
    float low = style == HAIR_LONG ? 1.30f : (style == HAIR_WAVY ? 1.36f : (style == HAIR_BOB ? 1.625f : 1.66f));
    {
        int n = lod == 0 ? 14 : (lod == 1 ? 7 : 4);
        for (int i = 0; i < n; i++) {
            float t = (float)i / (n - 1), y = 1.80f + (low - 1.80f) * t;
            for (int j = 0; j < cols; j++) {
                float a = 1.38f + (2 * PI - 2.76f) * j / (cols - 1);
                float wave = style == HAIR_WAVY ? sinf(y * 55 + a * 5) * 0.014f * t : sinf(a * 13) * 0.003f;
                float spread = style == HAIR_BOB ? sinf(t * PI * 0.85f) * 0.022f : t * (style == HAIR_PONY ? 0 : 0.035f);
                float tip = i == n - 1 ? 0.02f * (j & 1) : 0;
                float rad = 0.108f + spread + wave;
                gp[i][j][0] = sinf(a) * rad * (1 + (y < 1.56f ? 0.35f : 0));
                gp[i][j][1] = y + tip;
                gp[i][j][2] = cosf(a) * (rad + (y < 1.56f ? 0.035f : 0.008f));
                float sheen = expf(-(y - 1.73f) * (y - 1.73f) / 0.0012f) * 0.18f;
                gc[i][j] = blend2(shade(L->hc, 0.82f + 0.14f * sinf(a * 17 + y * 9) + 0.04f * (1 - t)), RGB(255,240,205), sheen);
            }
        }
        surface(n, cols, 0, 1);
    }
    int s = lod == 0 ? 8 : (lod == 1 ? 5 : 3);
    if (style == HAIR_PONY) {
        float p[6][3] = {{0, 1.85f, -0.11f}, {0, 1.875f, -0.17f}, {0.01f, 1.80f, -0.215f}, {0.015f, 1.68f, -0.205f}, {0.01f, 1.55f, -0.18f}, {0, 1.45f, -0.165f}};
        float r[6] = {0.04f, 0.054f, 0.058f, 0.048f, 0.032f, 0.006f};
        unsigned c[6] = {L->hc, L->hc, shade(L->hc, 1.08f), L->hc, shade(L->hc, 0.9f), L->hc};
        lock(6, p, r, c, s + 4, 0.8f);
        seg(0, 1.845f, -0.105f, 0.045f, 0, 1.862f, -0.135f, 0.043f, L->tc, s + 2);
    }
    if (lod == 2) return;
    for (int e = -1; e <= 1; e += 2) {
        /* swept fringe from a side parting */
        float p[5][3] = {{0.025f, 1.885f, 0.045f}, {0.025f + e * 0.038f, 1.872f, 0.088f}, {e * 0.082f, 1.836f, 0.078f}, {e * 0.101f, 1.775f, 0.042f}, {e * 0.108f, 1.70f, 0.03f}};
        float r[5] = {0.008f, 0.018f, 0.017f, 0.012f, 0.003f};
        unsigned c[5] = {shade(L->hc, 0.96f), shade(L->hc, 1.04f), L->hc, shade(L->hc, 0.95f), L->hc};
        lock(style == HAIR_PONY ? 4 : 5, p, r, c, s + 2, 0.45f);
        if (style == HAIR_LONG || style == HAIR_WAVY) {                      /* locks over the shoulders */
            float w = style == HAIR_WAVY ? 0.016f : 0;
            float q[6][3] = {{e * 0.103f, 1.74f, 0.015f}, {e * (0.11f - w), 1.66f, 0.03f}, {e * (0.108f + w), 1.585f, 0.05f},
                             {e * (0.112f - w), 1.52f, 0.084f}, {e * (0.104f + w), 1.44f, 0.116f}, {e * 0.095f, 1.37f, 0.135f}};
            float qr[6] = {0.016f, 0.021f, 0.022f, 0.019f, 0.013f, 0.002f};
            unsigned qc[6] = {L->hc, shade(L->hc, 1.02f), shade(L->hc, 0.96f), shade(L->hc, 1.03f), L->hc, L->hc};
            lock(6, q, qr, qc, s + 2, 0.45f);
        }
    }
}
static void head(void) {
    const Look *L = lk;
    int cols = lod == 0 ? 46 : (lod == 1 ? 20 : 7), rows = lod == 0 ? 42 : (lod == 1 ? 16 : 6);
    float nr = L->man ? 0.054f : 0.037f;
    seg(0, 1.52f, -0.008f, nr * 1.08f, 0, 1.66f, -0.004f, nr, shade(L->skin, 0.9f), lod == 0 ? 16 : 7);
    for (int i = 0; i < rows; i++) {
        float f = (float)i / (rows - 1), y = 1.618f + 0.272f * f, o[4];
        if (lod == 0) y = f < 0.06f ? 1.618f + f / 0.06f * 0.014f : (f < 0.80f ? 1.632f + (f - 0.06f) / 0.74f * 0.168f : 1.800f + (f - 0.80f) / 0.20f * 0.090f);   /* most rows across the face */
        profile(headT, 11, y, o);
        for (int j = 0; j < cols; j++) {
            float v_ = 2.0f * j / cols - 1, a = lod == 2 ? j * 2 * PI / cols : PI / 2 + PI * v_ * (0.36f + 0.64f * fabsf(v_)), c = cosf(a), s = sinf(a), x = c * o[0] * jawWide(y);
            gp[i][j][0] = x; gp[i][j][1] = y; gp[i][j][2] = o[3] + s * (s > 0 ? o[1] : o[2]) + (s > 0 ? sculpt(y, x) * fminf(1, s * 3) : 0);
            unsigned col = L->skin;
            if (s > 0) {
                float u = (fabsf(x) - 0.055f) / 0.026f, v = (y - 1.718f) / 0.020f;
                if (!L->man) col = blend2(col, RGB(236,110,110), 0.24f * expf(-u * u - v * v));          /* blush */
                if (L->man) col = blend2(col, L->hc, 0.20f * fminf(1, fmaxf(0, (1.712f - y) / 0.022f)));                              /* stubble */
                float e1 = (fabsf(x) - 0.036f) / 0.024f, e2 = (y - 1.758f) / 0.017f;
                col = blend2(col, undead ? RGB(28,14,16) : RGB(110,62,58), (undead ? 0.85f : (L->man ? 0.16f : 0.20f)) * expf(-e1 * e1 - e2 * e2));  /* eye sockets */
                float h1 = (fabsf(x) - 0.050f) / 0.016f, h2 = (y - 1.688f) / 0.018f; col = blend2(col, undead ? RGB(40,34,34) : RGB(150,86,70), (undead ? 0.5f : 0.10f) * expf(-h1 * h1 - h2 * h2));
            }
            gc[i][j] = col;
        }
    }
    surface(rows, cols, 1, 1);
    if (undead) {                                          /* blank glowing eyes, slack jaw, bared teeth */
        for (int e = -1; e <= 1; e += 2) {
            oval(e * 0.0345f, 1.757f, 0.0165f, 0.0092f, 0.0042f, RGB(255,150,30), 0);
            if (lod < 2) { oval(e * 0.0345f, 1.757f, 0.0095f, 0.0066f, 0.0060f, RGB(255,236,150), 0);
                ribbon(1, 1.776f, e * 0.012f, e * 0.015f, 1.787f, e * 0.050f, e * 0.054f, 0.003f, shade(L->hc, 0.5f));
                orb(e * (L->man ? 0.101f : 0.095f), 1.748f, -0.004f, 0.013f, 0.024f, 0.016f, L->skin); }
        }
        oval(0, 1.681f, 0.0205f, lod == 2 ? 0.014f : 0.0150f, 0.0034f, RGB(38,4,8), 0);
        if (lod == 2) return;
        for (int k = -3; k <= 3; k++) { float x = k * 0.0048f, h = 0.0042f - 0.0004f * abs(k);
            ribbon(1, 1.6925f - 0.0006f * k * k * 0.5f, x - 0.0021f, x + 0.0021f, 1.6925f - h - 0.0006f * k * k * 0.5f, x - 0.0017f, x + 0.0017f, 0.0058f, k == 1 ? RGB(120,96,60) : RGB(216,204,166));
            if (k != -2) ribbon(1, 1.6705f + 0.0004f * k * k, x - 0.0019f, x + 0.0019f, 1.6705f + h * 0.8f + 0.0004f * k * k, x - 0.0016f, x + 0.0016f, 0.0056f, RGB(196,180,138)); }
        if (lod == 1) { float p[2][3] = {{0, 1.766f, faceFront(1.766f, 0) - 0.006f}, {0, 1.716f, faceFront(1.716f, 0) + 0.008f}}, rr[2] = {0.005f, 0.011f}; unsigned c[2] = {L->skin, L->skin}; limb(2, p, rr, c, 5, 0.85f); }
        return;
    }
    if (lod == 2) {
        for (int e = -1; e <= 1; e += 2) oval(e * 0.035f, 1.757f, 0.017f, L->shades ? 0.015f : 0.008f, 0.004f, RGB(20,16,20), 0);
        oval(0, 1.690f, 0.022f, 0.008f, 0.004f, L->lip, 0);
        return;
    }
    if (lod == 0 && !L->man) for (int e = -1; e <= 1; e += 2) orb(e * 0.094f, 1.745f, -0.004f, 0.012f, 0.022f, 0.015f, L->skin);
    if (L->man) for (int e = -1; e <= 1; e += 2) orb(e * 0.101f, 1.75f, -0.004f, 0.014f, 0.026f, 0.017f, L->skin);
    /* nose */
    if (lod == 1) {
        float p[3][3] = {{0, 1.766f, faceFront(1.766f, 0) - 0.006f}, {0, 1.737f, faceFront(1.737f, 0) + 0.004f}, {0, 1.718f, faceFront(1.718f, 0) + 0.011f}};
        float r[3] = {0.005f, L->man ? 0.009f : 0.0068f, L->man ? 0.014f : 0.0098f};
        unsigned c[3] = {L->skin, L->skin, blend2(L->skin, RGB(235,120,110), 0.08f)};
        limb(3, p, r, c, lod == 0 ? 10 : 5, 0.85f);
    }
    for (int e = -1; e <= 1; e += 2) oval(e * 0.0062f, 1.7088f, 0.0030f, 0.0017f, lod ? 0.008f : 0.0022f, shade(L->skin, 0.5f), 0);
    /* lips */
    float lw = L->man ? 0.027f : 0.025f, lf = L->man ? 0.6f : 1;
    for (int e = -1; e <= 1; e += 2) {
        ribbon(1, 1.688f, 0, e * lw, 1.6945f, 0, e * lw * 0.58f, 0.0035f, L->lip);
        ribbon(1, 1.6945f, e * 0.002f, e * lw * 0.58f, 1.688f + 0.0098f * lf, e * 0.0075f, e * 0.0105f, 0.0036f, L->lip);   /* cupid's bow */
    }
    oval(0, 1.6815f, lw * 0.74f, 0.0066f * lf, 0.0036f, blend2(L->lip, RGB(255,190,190), 0.2f), 0);
    if (!L->man) oval(-0.005f, 1.6808f, 0.0045f, 0.0017f, 0.0052f, RGB(255,214,214), 0);
    ribbon(1, 1.6868f, -lw, lw, 1.6884f, -lw, lw, 0.0052f, shade(L->lip, 0.52f));
    for (int e = -1; e <= 1; e += 2) {
        float ex = e * 0.036f, ey = 1.757f;
        ribbon(1, ey + 0.0205f, e * 0.013f, e * 0.015f, ey + (L->man ? 0.026f : 0.030f), e * 0.040f, e * 0.043f, 0.003f, shade(L->hc, 0.62f));
        ribbon(1, ey + (L->man ? 0.0195f : 0.026f), e * 0.013f, e * 0.040f, ey + (L->man ? 0.028f : 0.031f), e * 0.015f, e * 0.043f, 0.003f, shade(L->hc, 0.66f));
        ribbon(1, ey + 0.0300f, e * 0.040f, e * 0.043f, ey + 0.0225f, e * 0.058f, e * 0.059f, 0.003f, shade(L->hc, 0.62f));
        if (!L->shades) {
            oval(ex, ey, 0.0188f, 0.0108f, 0.0030f, RGB(243,240,240), 0);
            oval(ex - e * 0.0008f, ey - 0.0004f, 0.0098f, 0.0103f, 0.0040f, L->iris, 0);
            oval(ex - e * 0.0008f, ey - 0.0004f, 0.0050f, 0.0054f, 0.0049f, RGB(12,8,12), 0);
            oval(ex + 0.0030f, ey + 0.0032f, 0.0024f, 0.0024f, 0.0058f, RGB(255,255,255), 0);
            ribbon(1, ey + 0.0066f, e * 0.0170f, e * 0.0171f, ey + 0.0122f, e * 0.031f, e * 0.033f, 0.0052f, RGB(30,18,20));
            ribbon(1, ey + 0.0100f, e * 0.031f, e * 0.043f, ey + 0.0138f, e * 0.031f, e * 0.043f, 0.0052f, RGB(30,18,20));
            ribbon(1, ey + 0.0138f, e * 0.041f, e * 0.043f, ey + 0.0062f, e * 0.055f, e * 0.056f, 0.0052f, RGB(30,18,20));
            if (!L->man) ribbon(1, ey + 0.0070f, e * 0.052f, e * 0.055f, ey + 0.0122f, e * 0.062f, e * 0.063f, 0.004f, RGB(30,18,20));  /* lash flick */
        } else {
            oval(e * 0.038f, ey - 0.001f, 0.029f, 0.0165f, 0.013f, RGB(14,14,20), 0);
            ribbon(1, ey - 0.004f, e * 0.052f, e * 0.066f, ey + 0.0185f, e * 0.069f, e * 0.075f, 0.0135f, RGB(14,14,20));   /* upswept corner */
            ribbon(1, ey + 0.012f, e * 0.016f, e * 0.060f, ey + 0.0175f, e * 0.014f, e * 0.070f, 0.014f, RGB(14,14,20));
            oval(e * 0.039f - 0.010f, ey + 0.006f, 0.0095f, 0.0038f, 0.0148f, RGB(150,175,230), 0);
            oval(e * 0.039f - 0.002f, ey + 0.0005f, 0.0032f, 0.0026f, 0.0148f, RGB(105,115,160), 0);
            seg(e * 0.066f, ey + 0.008f, faceFront(ey, e * 0.066f) + 0.012f, 0.0028f, e * 0.099f, ey + 0.008f, 0.0f, 0.0028f, RGB(18,16,22), 4);
        }
    }
    if (L->shades) ribbon(1, 1.763f, -0.012f, 0.012f, 1.768f, -0.012f, 0.012f, 0.016f, RGB(18,16,22));
    if (!L->man && lod == 0) {                                              /* earrings */
        for (int e = -1; e <= 1; e += 2) orb(e * 0.097f, 1.716f, 0.008f, 0.0075f, 0.011f, 0.0075f, RGB(245,205,96));
    }
    if (L->top == TOP_BLAZER && !L->man && lod == 0) seg(-0.03f, 1.575f, 0.04f, 0.0028f, 0, 1.535f, bodyFront(1.535f, 0) + 0.008f, 0.0028f, RGB(235,192,90), 5),
        seg(0.03f, 1.575f, 0.04f, 0.0028f, 0, 1.535f, bodyFront(1.535f, 0) + 0.008f, 0.0028f, RGB(235,192,90), 5);
}
static void undeadLooks(void) {
    static const int from[LOOKS - HUMANS] = {0, 3, 1, 7, 4, 6, 8, 10};                       /* party guests who did not make it */
    static const unsigned flesh[4] = {RGB(142,156,124), RGB(158,150,132), RGB(122,142,128), RGB(150,164,140)};
    for (int i = 0; i < LOOKS - HUMANS; i++) { Look *L = &looks[HUMANS + i]; *L = looks[from[i]]; L->shades = 0; L->skin = flesh[i & 3]; L->hc = blend2(shade(L->hc, 0.62f), RGB(70,64,52), 0.35f); L->tc = blend2(L->tc, RGB(92,78,62), L->man ? 0.25f : 0.38f); L->bc = blend2(L->bc, RGB(70,60,50), 0.3f); L->lip = RGB(70,20,24); }
}
#define PV_MAX 340000
#define PI_MAX 1400000
/* shape every person into shared corners plus an index list; returns corners, indices in *ni */
static int shapePeople(Vert *pv, unsigned short *pi, int *ni) {
    static unsigned short tab[65536]; int nvv = 0, n = 0;
    buf = sbuf; cap = 400000; model(0, 0, 0); tall = 1;
    for (int v = 0; v < LOOKS; v++)
        for (lod = 0; lod < 3; lod++)
            for (int p = 0; p < PARTS; p++) {
                lk = &looks[v]; undead = v >= HUMANS; nv = 0;
                if (p == P_BODY) { torso(); head(); hair(); }
                else if (p == P_LEGL || p == P_LEGR) legMesh(p == P_LEGL ? -1 : 1, 0);
                else if (p == P_SHINL || p == P_SHINR) legMesh(p == P_SHINL ? -1 : 1, 1);
                else armMesh(p == P_ARML || p == P_FOREL ? -1 : 1, p == P_FOREL || p == P_FORER);
                Part *q = &mesh[v][lod][p]; q->v0 = nvv; q->first = n; q->count = 0; memset(tab, 255, sizeof(tab));
                for (int i = 0; i + 2 < nv; i += 3) {
                    int id[3];
                    for (int k = 0; k < 3; k++) {
                        const unsigned *w = (const unsigned *)&sbuf[i + k]; unsigned h = (w[0] * 73856093u ^ w[1] * 19349663u ^ w[2] * 83492791u ^ w[3] * 2654435761u); h = (h ^ h >> 15) & 65535;
                        while (tab[h] != 65535 && memcmp(&pv[q->v0 + tab[h]], w, sizeof(Vert))) h = (h + 1) & 65535;
                        if (tab[h] == 65535) { if (nvv >= PV_MAX) return 0; tab[h] = nvv - q->v0; pv[nvv++] = sbuf[i + k]; }
                        id[k] = tab[h];
                    }
                    if (id[0] == id[1] || id[1] == id[2] || id[0] == id[2] || n + 3 > PI_MAX) continue;
                    for (int k = 0; k < 3; k++) pi[n++] = id[k];
                }
                q->verts = nvv - q->v0; q->count = n - q->first;
            }
    lod = undead = 0; *ni = n;
    return nvv;
}
static int peopleLoad(Vert **pv, unsigned short **pi, int *nvv, int *ni);
static void buildPeople(void) {
    Vert *pv = NULL; unsigned short *pi = NULL; int n = 0, k = 0; void *own = NULL;
    undeadLooks();
    if (!peopleLoad(&pv, &pi, &n, &k)) {                    /* no file: make them here, which takes a moment */
        own = malloc(PV_MAX * sizeof(Vert) + PI_MAX * 2); if (!own) return;
        pv = own; pi = (unsigned short *)(pv + PV_MAX); n = shapePeople(pv, pi, &k);
    }
    glGenBuffers(1, &cvbo); glGenBuffers(1, &cidx);
    glBindBuffer(GL_ARRAY_BUFFER, cvbo); glBufferData(GL_ARRAY_BUFFER, n * sizeof(Vert), pv, GL_STATIC_DRAW); glBindBuffer(GL_ARRAY_BUFFER, 0);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, cidx); glBufferData(GL_ELEMENT_ARRAY_BUFFER, k * 2, pi, GL_STATIC_DRAW); glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
    sceGxmTransferFinish(); free(own);
}
static void drawPart(int look, int lod_, int part) {
    const Part *q = &mesh[look][lod_][part]; if (!q->count) return;
    const char *p = (const char *)(q->v0 * sizeof(Vert));
    glVertexPointer(3, GL_FLOAT, sizeof(Vert), p); glColorPointer(4, GL_UNSIGNED_BYTE, sizeof(Vert), p + offsetof(Vert, c));
    if (tinted) glTexCoordPointer(2, GL_FLOAT, sizeof(Vert), p);
    glDrawElements(GL_TRIANGLES, q->count, GL_UNSIGNED_SHORT, (const char *)0 + q->first * 2);
}

/* people to draw this frame */
typedef struct { float x, y, z, yaw, legs, armL, armR, spread, scale, fall, lean, roll; int look, lod, flash; } Actor;
static Actor actor[260]; static int actorCull; static float camX, camZ_;
static int actorN, closeN, midN;
static float quality = 1;              /* drops if the frame rate does, so big crowds stay playable */
static void actorClear(void) { actorN = closeN = midN = 0; }
static int inView(float x, float y, float z, float r_);       /* baked.h: does this ball touch the screen? */
static Actor *addActor(int look, float x, float y, float z, float yaw, float d2) {
    static Actor spare; if (opt && actorCull && !inView(x, y + 0.9f, z, 2.2f) && !inView(x, -(y + 0.9f), z, 2.2f)) return &spare;
    Actor *a = actorN < 260 ? &actor[actorN++] : &spare;
    memset(a, 0, sizeof(*a));
    a->look = look; a->x = x; a->y = y; a->z = z; a->yaw = yaw; a->scale = 1;
    a->lod = d2 < 110 * quality && closeN < 2 + (int)(5 * quality) ? 0 : (d2 < 520 * quality && midN < 6 + (int)(14 * quality) ? 1 : 2);
    if (a->lod == 0) closeN++;
    if (a->lod == 1) midN++;
    return a;
}
static void limbDraw(const Actor *a, int lod, int part, int lower, float pivotX, float pivotY, float swing, float roll, float jointY, float jointZ, float bend) {
    glPushMatrix();
    glTranslatef(pivotX, pivotY, 0);
    if (roll != 0) glRotatef(roll, 0, 0, 1);
    glRotatef(-swing, 1, 0, 0);
    glTranslatef(-pivotX, -pivotY, 0);
    drawPart(a->look, lod, part);
    glTranslatef(0, jointY, jointZ);
    glRotatef(-bend, 1, 0, 0);                              /* knee folds back, elbow folds forward */
    glTranslatef(0, -jointY, -jointZ);
    drawPart(a->look, lod, lower);
    glPopMatrix();
}
static void footShadow(Vert *dst, int *n, int max, float x, float y, float z, float r);
static void actorShadows(Vert *dst, int *n, int max) {
    for (int i = 0; i < actorN; i++) {
        const Actor *a = &actor[i];
        if (a->lod == 2 && i > 60) continue;
        footShadow(dst, n, max, a->x, a->y, a->z, 0.46f * a->scale);
        footShadow(dst, n, max, a->x + 0.34f, a->y - 0.003f, a->z + 0.16f, 0.34f * a->scale);     /* thrown away from the sun */
    }
}
static void drawActors(int mirror) {
    if (!actorN) return;
    glBindBuffer(GL_ARRAY_BUFFER, cvbo); glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, cidx);
    actorLightOn(1);
    for (int i = 0; i < actorN; i++) {
        const Actor *a = &actor[i]; int lod = a->lod;
        if (opt) {                                       /* off the screen, or a reflection too far off to make out */
            float dx = a->x - camX, dz = a->z - camZ_;
            if (!inView(a->x, mirror ? -(a->y + 0.9f) : a->y + 0.9f, a->z, 1.5f * a->scale)) continue;
            if (mirror) { if (dx * dx + dz * dz > 900) continue; lod = lod < 1 ? 1 : 2; }
        }
        const Look *L = &looks[a->look];
        float sx = L->man ? 0.235f : 0.178f, hx = L->man ? 0.09f : 0.082f;
        if (a->flash) { actorLightOn(0); glDisableClientState(GL_COLOR_ARRAY); glColor4f(1, 1, 1, 1); } else actorLight(a->x, a->y, a->z);
        glPushMatrix();
        glTranslatef(a->x, a->y, a->z);
        glRotatef(a->yaw * 180 / PI, 0, 1, 0);
        if (a->fall != 0) glRotatef(-a->fall, 1, 0, 0);
        else if (a->lean != 0) { glRotatef(a->lean, 1, 0, 0); glRotatef(a->roll, 0, 0, 1); }
        glScalef(a->scale, a->scale, a->scale);
        drawPart(a->look, lod, P_BODY);
        float legs = L->bot == BOT_PENCIL ? a->legs * 0.55f : a->legs, stiff = L->bot == BOT_PENCIL ? 0.5f : 1;
        float kl = -(fabsf(legs) * 0.25f + fmaxf(0, -legs) * 0.9f) * stiff, kr = -(fabsf(legs) * 0.25f + fmaxf(0, legs) * 0.9f) * stiff;
        float el = 8 + fmaxf(0, 30 - fabsf(a->armL - 10)) * 0.6f, er = 8 + fmaxf(0, 30 - fabsf(a->armR - 10)) * 0.6f;
        limbDraw(a, lod, P_LEGL, P_SHINL, -hx, 0.95f, legs, 0, 0.52f, 0.008f, kl);
        limbDraw(a, lod, P_LEGR, P_SHINR, hx, 0.95f, -legs, 0, 0.52f, 0.008f, kr);
        limbDraw(a, lod, P_ARML, P_FOREL, -sx, 1.46f, a->armL, -a->spread, 1.185f, -0.012f, el);
        limbDraw(a, lod, P_ARMR, P_FORER, sx, 1.46f, a->armR, a->spread, 1.185f, -0.012f, er);
        glPopMatrix();
        if (a->flash) { glEnableClientState(GL_COLOR_ARRAY); actorLightOn(1); }
    }
    actorLightOn(0);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0); glBindBuffer(GL_ARRAY_BUFFER, 0);
}
/* soft round shadow under a standing person */
static void footShadow(Vert *dst, int *n, int max, float x, float y, float z, float r) {
    if (*n + 36 > max) return;
    for (int i = 0; i < 12; i++) {
        float a = i * PI / 6, b = a + PI / 6;
        Vert c = {x, y + 0.025f, z, RGBA(15,0,25,150)}, p = {x + cosf(a) * r, y + 0.025f, z + sinf(a) * r, RGBA(15,0,25,0)},
             q = {x + cosf(b) * r, y + 0.025f, z + sinf(b) * r, RGBA(15,0,25,0)};
        dst[(*n)++] = c; dst[(*n)++] = p; dst[(*n)++] = q;
    }
}
static void skaterPlace(float t) {
    for (int i = 0; i < 12; i++) {
        float dir = i & 1 ? 1 : -1, w = (0.16f + i % 4 * 0.025f) * dir, a = t * w + i * 0.83f;
        float rx_ = 8 + i % 5 * 4.4f, rz = 7 + i % 4 * 5.2f;
        float x = 72 + cosf(a) * rx_, z = 72 + sinf(a) * rz;
        float tw = fmodf(t + i * 3.7f, 11);                              /* now and then: a pirouette */
        skater[i].spin = tw < 1.6f ? sinf(tw / 1.6f * PI) : 0;
        skater[i].yaw = atan2f(-sinf(a) * rx_ * dir, cosf(a) * rz * dir) + (tw < 1.6f ? tw * 12 : 0);
        skater[i].x = x; skater[i].z = z;
    }
}
static void drawSkaters(float t, float px, float pz) {
    static const int fans[10] = {3, 9, 4, 1, 7, 10, 6, 8, 5, 0};
    for (int i = 0; i < 28; i++) {                                     /* people watching from behind the boards */
        int side = i % 4;
        float u = 47 + (i / 4) * 8.2f + side * 1.3f, x = side < 2 ? u : (side == 2 ? 41.6f : 102.4f), z = side < 2 ? (side ? 102.4f : 41.6f) : u;
        float dx = x - px, dz = z - pz, b = t * 2 + i;
        Actor *a = addActor(fans[i % 10], x, 0.25f, z, atan2f(72 - x, 72 - z), fmaxf(90, dx * dx + dz * dz));
        a->armL = i % 3 == 0 ? 150 + sinf(b * 3) * 15 : 25; a->armR = i % 5 == 0 ? 140 + sinf(b * 3) * 20 : 25; a->spread = 8;
    }
    for (int i = 0; i < 12; i++) {
        float dx = skater[i].x - px, dz = skater[i].z - pz, glide = sinf(t * 2.6f + i), sp = skater[i].spin;
        Actor *a = addActor(11 + i % 3, skater[i].x, 0.01f + sp * 0.03f, skater[i].z, skater[i].yaw, dx * dx + dz * dz);
        a->legs = glide * 17 * (1 - sp);
        a->armL = sp > 0.3f ? 40 + 120 * sp : 18 + glide * 16;
        a->armR = sp > 0.3f ? 40 + 120 * sp : 18 - glide * 16;
        a->spread = sp > 0.3f ? 16 : 52;
    }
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
#undef K
#undef S
#undef O
#undef T
/* ---------- Festival ---------- */
static const int festBpm[4] = {150, 136, 140, 124};
static volatile int fbeatSong;
static float viewX, viewZ = 1;           /* which way the camera looks */
static void festDraw(float t, int song, float px, float pz) {
    static const unsigned top[6] = {RGB(255,60,140), RGB(40,210,255), RGB(250,220,50), RGB(130,255,120), RGB(240,240,240), RGB(170,90,255)};
    float beat = t * festBpm[song] / 60.0f, ph = beat - floorf(beat), kick = expf(-ph * 5);
    int ib = (int)beat;
    model(0, 0, 0);
    for (int i = 0; i < 200; i++) {
        float x = 50 + (i % 20) * 2.3f + (i * 37 % 17) * 0.07f, z = 68 + (i / 20) * 2.8f + (i * 53 % 11) * 0.1f;
        float dx = x - px, dz = z - pz;
        if (fabsf(x - 72) < 2.5f || dx * dx + dz * dz < 1.6f || dx * dx + dz * dz > 2000) continue;
        float d2 = dx * dx + dz * dz;
        if (i % 2 || d2 > 1300) continue;                              /* every other spot, near enough to see */
        if (dx * viewX + dz * viewZ < -3) continue;                    /* behind the camera */
        static const int who[12] = {3, 4, 0, 6, 5, 1, 3, 9, 4, 2, 7, 10};
        float b = (beat + (i % 5) * 0.06f) * PI, y = fabsf(sinf(b)) * 0.2f;
        Actor *a = addActor(who[(i / 2 + i / 40) % 12], x, y, z, sinf(beat * 0.5f + i) * 0.3f, d2);     /* facing the stage */
        a->legs = sinf(b) * 8;
        if ((i + ib / 8) % 3 == 0) { a->armL = 155 + sinf(b * 2) * 12; a->armR = 155 - sinf(b * 2) * 12; a->spread = 20; }
        else if (i % 5 == 1) { a->armR = 140 + sinf(b * 2) * 25; a->armL = 20; a->spread = 10; }
        else { a->armL = 30 + sinf(b) * 30; a->armR = 30 - sinf(b) * 30; a->spread = 14; }
    }
    {   /* friends hanging out by the entrance and the stalls */
        static const float g[18][4] = {{66,53,3,0}, {67.4f,53.8f,0,0.5f}, {65.4f,54.4f,4,-0.7f}, {78,54,1,0.2f}, {79.3f,53.2f,6,-0.4f}, {77,52.4f,2,0.9f},
            {42,47,5,1.4f}, {43,48.6f,3,1.9f}, {101,47,0,-1.4f}, {100,48.8f,7,-1.9f}, {42,63,4,1.2f}, {101,63,1,-1.2f}, {68,62,6,0.1f}, {75,63,5,-0.2f},
            {70,59,9,0.4f}, {60,66,3,0}, {84,66,4,0}, {72,70,5,0}};
        for (int i = 0; i < 18; i++) {
            float dx = g[i][0] - px, dz = g[i][1] - pz, b = beat * PI + i;
            Actor *a = addActor((int)g[i][2], g[i][0], fabsf(sinf(beat * PI)) * 0.05f, g[i][1], PI + g[i][3] + sinf(beat + i) * 0.25f, dx * dx + dz * dz);
            a->legs = sinf(b) * 7; a->spread = 8 + (i % 3) * 5;
            a->armL = i % 4 == 0 ? 150 + sinf(b) * 15 : 16 + sinf(b) * 18; a->armR = i % 3 == 0 ? 120 + sinf(b) * 30 : 16 - sinf(b) * 18;
        }
    }
    for (int i = 0; i < 24; i++) {                                    /* LED wall: a bouncing spectrum */
        float h = 0.5f + 4.5f * fabsf(sinf(beat * 0.7f + i * 0.9f) * cosf(i * 0.37f + t * 2.1f)) * (0.4f + kick * 0.6f);
        box(56.6f + i * 1.34f, 2.6f + h / 2, 108.6f, 0.55f, h / 2, 0.08f, top[(i / 4 + ib / 4) % 6]);
    }
    for (int s = 0; s < 2; s++) for (int k = 0; k < 4; k++) {          /* speaker cones pump */
        float x = s ? 92 : 52, y = 0.9f + k * 1.4f, r = 0.45f + kick * 0.14f;
        box(x, y, 97.85f - kick * 0.1f, r, r * 0.8f, 0.06f, RGB(60,62,75));
        box(x, y, 97.75f - kick * 0.14f, r * 0.45f, r * 0.4f, 0.06f, RGB(20,20,26));
    }
    {   float d2 = (72 - px) * (72 - px) + (103.2f - pz) * (103.2f - pz);                     /* the DJ */
        Actor *a = addActor(5, 72 + sinf(beat * PI * 0.5f) * 0.3f, 1.4f + kick * 0.1f, 103.2f, PI, fminf(d2, 300));
        a->armL = 62 + kick * 14; a->armR = ib & 1 ? 165 : 70; a->spread = 8; }
    box(72, 2.2f, 102.4f, 2.0f, 0.55f, 0.35f, RGB(30,26,46)); box(72, 2.35f, 102.02f, 1.8f, 0.12f, 0.02f, top[ib % 6]);
    for (int k = 0; k < 10; k++) {                                     /* lasers */
        float x = 54 + k * 4, a = sinf(beat * 0.45f + k * 0.7f) * 18;
        tube(x, 10.6f, 100, 0.04f, x + a, 0.4f + ((k + ib / 2) & 1) * 9, 56, 0.12f, 1, top[(k + ib / 4) % 6]);
    }
    for (int i = 0; i < 12; i++) {                                     /* big wheel */
        float a = t * 0.18f + i * PI / 6, x = 110 + cosf(a) * 0.01f, y = 14 + sinf(a) * 11, z = 96 + cosf(a) * 11;
        box(x, y - 0.6f, z, 0.6f, 0.5f, 0.7f, top[i % 6]);
        float p[3] = {110, 14, 96}, q[3] = {110, 14 + 0.12f, 96}, r[3] = {110, y + 0.12f, z}, e[3] = {110, y, z};
        quad(p, q, r, e, RGB(225,230,240));
        float a2 = a + PI / 6, r2[3] = {110, 14 + sinf(a2) * 11, 96 + cosf(a2) * 11}, r3[3] = {110, r2[1] + 0.2f, r2[2]};
        quad(e, r, r3, r2, RGB(225,230,240));
    }
    if (ib % 32 >= 28 && ph < 0.12f) box(72, 10.5f, 99.5f, 18, 0.6f, 0.1f, RGB(255,255,255));     /* strobe on the build */
}
static void stall(float x, float z, unsigned c, const char *name) {
    wallB(x, z, x + 6, z + 1, 1.1f, RGB(120,84,56));
    deco(x, z + 3, x + 6, z + 3.2f, 0, 2.6f, c);
    for (int k = 0; k < 6; k++) deco(x + k, z - 0.6f, x + k + 1, z + 3.4f, 3.0f, 3.2f, k & 1 ? RGB(245,240,230) : c);
    deco(x, z - 0.5f, x + 0.15f, z - 0.35f, 0, 3, RGB(220,220,220)); deco(x + 5.85f, z - 0.5f, x + 6, z - 0.35f, 0, 3, RGB(220,220,220));
    sign3d(x + 3, 3.4f, z - 0.6f, 0, 0.22f, name, c);
}
static void musicFest(void) {
    light(72, 100, 34, RGB(255,60,170)); light(52, 80, 22, RGB(50,180,255)); light(92, 80, 22, RGB(170,80,255)); light(72, 56, 26, RGB(255,170,90));
    field(RGB(75,105,60), RGB(105,85,60), 0.42f, RGB(150,155,170), 1.2f);
    wallB(54, 100, 90, 110, 1.4f, RGB(40,38,50)); deco(53, 109, 91, 110, 1.4f, 11, RGB(16,14,26));
    deco(53, 99, 91, 110, 11, 11.4f, RGB(60,62,78));
    sign3d(72, 8.1f, 108.7f, 0, 0.5f, "NEON TIDE", RGB(255,80,190));
    for (int s = 0; s < 2; s++) { int x = s ? 90 : 50; wallB(x, 98, x + 4, 102, 6, RGB(22,22,28));
        model(0, 0, 0); tube(x + 2, 6, 100, 0.2f, x + 2, 11.2f, 100, 0.2f, 1, RGB(170,175,190)); }
    model(0, 0, 0); tube(52, 11.2f, 100, 0.25f, 92, 11.2f, 100, 0.25f, 1, RGB(170,175,190));
    for (int k = 0; k < 9; k++) { model(0, 0, 0); blob(56 + k * 4, 10.6f, 100, 0.45f, 0.45f, hue[k % 5]); }
    stall(34, 44, RGB(235,70,80), "BURGERS"); stall(34, 60, RGB(60,170,230), "DRINKS"); stall(104, 44, RGB(240,180,50), "NOODLES"); stall(104, 60, RGB(130,210,100), "MERCH");
    /* entrance arch */
    wallB(60, 40, 62, 42, 6, RGB(60,50,110)); wallB(82, 40, 84, 42, 6, RGB(60,50,110)); deco(60, 40, 84, 42, 6, 7.6f, RGB(60,50,110));
    sign3d(72, 6.3f, 39.9f, 0, 0.24f, "NEON TIDE FEST", RGB(90,240,255));
    for (int i = 0; i < 10; i++) { float x = i & 1 ? 100 : 44, z = 70 + i / 2 * 8; if (i < 2) continue;    /* camp tents */
        x = i & 1 ? 104 : 36; model(0, 0, 0); tube(x, 0, z, 2.4f, x, 2.6f, z, 0.1f, 1, hue[i % 5]); solid((int)x - 1, (int)z - 1, (int)x + 1, (int)z + 1, 2.6f); }
    for (int k = 0; k < 14; k++) { float x = 36 + k * 5.6f; model(0, 0, 0); tube(x, 0, 36, 0.06f, x, 5, 36, 0.06f, 1, RGB(220,220,220));
        float a[3] = {x, 5, 36}, b[3] = {x + 1.8f, 4.5f, 36}, c[3] = {x, 3.9f, 36}; quad(a, b, c, c, hue[k % 5]); }
    for (int k = 0; k < 9; k++) glowPool(56 + k * 4, 64 + (k % 3) * 12, 5, RGBA(120 + k % 3 * 60,60,220,50));
    model(0, 0, 0); tube(110, 0, 90, 0.5f, 110, 14, 96, 0.3f, 1, RGB(200,205,220)); tube(110, 0, 102, 0.5f, 110, 14, 96, 0.3f, 1, RGB(200,205,220));
    solid(110, 89, 111, 91, 3); solid(110, 101, 111, 103, 3);
    /* light strings over the field, barriers, food trucks and toilets */
    for (int k = 0; k < 6; k++) { float z = 46 + k * 9; for (int s_ = 0; s_ < 2; s_++) { float x = s_ ? 100 : 44; model(0, 0, 0); tube(x, 0, z, 0.09f, x, 5.2f, z, 0.07f, 1, RGB(220,224,232)); } bulbs(44, 5.2f, z, 72, 6.0f, z + 4.5f); bulbs(72, 6.0f, z + 4.5f, 100, 5.2f, z); }
    for (int k = 0; k < 24; k++) { float x = 54 + k * 1.5f; if (fabsf(x - 72) < 2) continue; fence(x, 97, x + 1.3f, 97, RGB(196,200,212)); }
    for (int k = 0; k < 2; k++) { int x = k ? 100 : 36, z = 80; wallB(x, z, x + 8, z + 3, 2.6f, k ? RGB(240,110,160) : RGB(70,190,200)); deco(x + 1, z - 0.04f, x + 5.5f, z, 1.2f, 2.2f, RGB(40,30,50)); deco(x + 1, z - 0.7f, x + 5.5f, z, 2.3f, 2.4f, RGB(250,245,235));
        for (int j = 0; j < 2; j++) { model(0, 0, 0); tube(x + 1.4f + j * 5, 0.45f, z - 0.06f, 0.45f, x + 1.4f + j * 5, 0.45f, z + 0.1f, 0.45f, 1, RGB(26,24,30)); }
        sign3d(x + 4, 3.0f, z - 0.1f, 0, 0.2f, k ? "ICES" : "TACOS", RGB(255,240,180)); }
    for (int k = 0; k < 5; k++) { int x = 34 + k * 2, z = 106; wallB(x, z, x + 1.6f, z + 1.6f, 2.4f, k & 1 ? RGB(60,130,220) : RGB(80,180,120)); deco(x + 0.3f, z - 0.03f, x + 1.3f, z, 0.1f, 2.0f, RGB(230,235,240)); }
    for (int k = 0; k < 8; k++) { float x = 36 + k * 9.6f; if (fabsf(x - 72) < 14) continue; model(0, 0, 0); tube(x, 0, 112, 2.2f, x, 2.4f, 112, 0.1f, 1, hue[k % 5]); }
    bench(55, 50, RGB(150,100,62)); bench(87, 50, RGB(150,100,62)); bench(55, 58, RGB(150,100,62)); bench(87, 58, RGB(150,100,62));
    tufts(700, 33, 33, 111, 96, RGB(96,140,70));
    steps(52, 104, 1, 0, 3, 2, RGB(70,66,86)); steps(91, 104, -1, 0, 3, 2, RGB(70,66,86));   /* up onto the stage */
    startAt(72, 46);
    addChest(72, 1.4f, 104); addChest(32, 0, 108); addChest(108, 0, 34);
}
/* ---------- Frostline: an alpine ski resort, village at the bottom, chalet on the summit ---------- */
static float frostH(float z) { return fminf(21, fmaxf(0, (z - 44) * 0.3f)); }
static void snowAt(float x, float z, float y) {
    float n = 0.5f + 0.5f * sinf(x * 0.23f + sinf(z * 0.17f) * 2) * cosf(z * 0.19f);
    unsigned c = z > 44 && z < 114 ? RGB(228,237,252) : RGB(244,247,255);
    if (z > 44 && z < 114 && (x < 56 || x >= 88 || (x > 58 && x < 86)) && ((int)x & 3) == 1) c = RGB(214,227,248);   /* groomed lines */
    add(x, y, z, shade(c, 0.95f + n * 0.07f));
}
static void wallH(float x0, float z0, float x1, float z1, float base, float h, unsigned c) {
    block3(x0, z0, x1, z1, base - 0.4f, base + h, c); solid(x0, z0, x1, z1, base + h);
}
static void snowPine(float x, float y, float z, float h) {
    int keep = sides; sides = x < 19 || x > 125 || z < 14 || z > 134 ? 4 : 6;
    model(0, 0, 0); oy = y - 0.3f;
    tube(x, 0, z, 0.22f, x, h * 0.3f, z, 0.18f, 1, RGB(96,66,48));
    for (int k = 0; k < 3; k++) {
        tube(x, h * (0.22f + k * 0.22f), z, h * (0.24f - k * 0.055f), x, h * (0.56f + k * 0.22f), z, 0.04f, 1, k & 1 ? RGB(44,98,82) : RGB(32,80,70));
        tube(x, h * (0.34f + k * 0.22f), z, h * (0.17f - k * 0.04f), x, h * (0.56f + k * 0.22f), z, 0.05f, 1, RGB(232,240,252));
    }
    oy = 0; sides = keep;
}
static void gable(float x0, float z0, float x1, float z1, float y, float rise, unsigned roofC, unsigned endC) {
    float mx = (x0 + x1) / 2;
    model(0, 0, 0);
    for (int s = -1; s <= 1; s += 2) {
        float ex = s < 0 ? x0 - 1 : x1 + 1;
        float a[3] = {ex, y, z0 - 1}, b[3] = {mx, y + rise, z0 - 1}, c[3] = {mx, y + rise, z1 + 1}, d[3] = {ex, y, z1 + 1};
        quad(a, b, c, d, shade(RGB(240,245,255), s < 0 ? 1 : 0.86f));
        float e[3] = {ex, y - 0.25f, z0 - 1}, f[3] = {mx, y + rise - 0.25f, z0 - 1}, g[3] = {mx, y + rise - 0.25f, z1 + 1}, h[3] = {ex, y - 0.25f, z1 + 1};
        quad(e, f, g, h, roofC);
        quad(a, b, f, e, roofC); quad(d, c, g, h, roofC);
    }
    for (int e = 0; e < 2; e++) { float z = e ? z1 : z0;
        float a[3] = {x0, y, z}, b[3] = {mx, y + rise - 0.3f, z}, c[3] = {x1, y, z};
        quad(a, b, c, c, endC); }
}
static void fireplace(float x, float z, float y) {
    wallH(x, z, x + 4, z + 1, y, 1.8f, RGB(120,116,122));
    deco(x + 1, z + 0.98f, x + 3, z + 1.04f, y + 0.2f, y + 1.2f, RGB(30,20,22));
    deco(x - 0.15f, z, x + 4.15f, z + 1.2f, y + 1.8f, y + 1.95f, RGB(90,58,40));
    deco(x + 1.4f, z, x + 2.6f, z + 0.6f, y + 1.95f, y + 3.0f, RGB(108,104,112));
    for (int k = 0; k < 5; k++) { model(0, 0, 0); oy = y; tube(x + 1.3f + k * 0.35f, 0.2f, z + 1.06f, 0.16f, x + 1.3f + k * 0.35f, 0.55f + (k % 2) * 0.3f, z + 1.06f, 0.01f, 1, k & 1 ? RGB(255,200,60) : RGB(255,120,30)); oy = 0; }
    addGlow(x + 2, y + 0.7f, z + 1.2f, 1.8f, RGBA(255,140,50,120), 0);
}
#include "station.h"
static void frostline(void) {
    const unsigned TIMBER = RGB(146,92,56), TIMBER2 = RGB(108,66,42), STONE = RGB(128,126,136), SNOW = RGB(238,244,255);
    model(0, 0, 0);
    for (int x = -30; x < 174; x += 2)
        for (int z = -30; z < 176; z += 2) {
            static const int o[6][2] = {{0,0},{2,0},{2,2},{0,0},{2,2},{0,2}};
            for (int v = 0; v < 6; v++) { float a = x + o[v][0], b = z + o[v][1]; snowAt(a, b, frostH(b)); }
        }
    /* collision: everything is the slope, boxed in at the edges */
    for (int i = 0; i < G; i++)
        for (int j = 0; j < G; j++) height[i][j] = i < 20 || i >= 124 || j < 14 || j >= 134 ? 40 : frostH(j + 0.5f);
    /* forest round the edges and distant peaks */
    for (int k = 0; k < 74; k++) {
        float z = 12 + k * 1.7f;
        snowPine(18.5f - (k * 7 % 5) * 0.6f, frostH(z), z, 4.5f + (k % 4)); snowPine(125.5f + (k * 3 % 5) * 0.6f, frostH(z), z, 4.5f + (k % 3));
        snowPine(8 - (k * 11 % 9), frostH(z), z + 0.8f, 6 + (k % 4)); snowPine(136 + (k * 13 % 9), frostH(z), z + 0.6f, 6 + (k % 5));
    }
    for (int k = 0; k < 40; k++) { float x = 20 + k * 2.7f; snowPine(x, 0, 10 + (k * 7 % 4), 4 + k % 4); snowPine(x + 1.2f, 21, 137 + (k * 5 % 5), 4 + k % 3); }
    for (int k = 0; k < 9; k++) {
        float x = -40 + k * 28, z = 182 + (k * 37 % 24), h = 62 + k * 23 % 34;
        model(0, 0, 0); tube(x, 0, z, h * 0.55f, x + 3, h, z, 0.5f, 1, RGB(112,134,176)); tube(x + 1.9f, h * 0.62f, z - 1, h * 0.22f, x + 3, h + 0.6f, z - 1, 0.3f, 1, SNOW);
    }
    /* --- the lodge: timber hall downstairs, open terrace upstairs under a snowy gable --- */
    for (int x = 30; x < 58; x++) flat(x, 17, x + 1, 33, 0.02f, shade(TIMBER, 0.85f + (x * 5 % 4) * 0.07f));
    wallH(30, 17, 58, 18, 0, 3.0f, TIMBER2);
    wallH(30, 18, 31, 33, 0, 3.0f, TIMBER); wallH(57, 18, 58, 23, 0, 3.0f, TIMBER); wallH(57, 28, 58, 33, 0, 3.0f, TIMBER);
    wallH(31, 32, 40, 33, 0, 3.0f, TIMBER); wallH(48, 32, 57, 33, 0, 3.0f, TIMBER);
    for (int k = 0; k < 2; k++) { float x = k ? 49 : 32; deco(x, 33, x + 7, 33.06f, 0.9f, 2.3f, RGB(255,214,140)); for (int q = 1; q < 4; q++) deco(x + q * 1.75f, 33.04f, x + q * 1.75f + 0.1f, 33.1f, 0.9f, 2.3f, TIMBER2); }
    for (int y = 0; y < 6; y++) { deco(29.96f, 18, 30, 33, 0.45f + y * 0.45f, 0.5f + y * 0.45f, TIMBER2); deco(58, 28, 58.04f, 33, 0.45f + y * 0.45f, 0.5f + y * 0.45f, TIMBER2); }
    deco(29.7f, 16.7f, 58.3f, 33.3f, 3.0f, 3.2f, TIMBER2); roof(30, 17, 58, 33, 3.2f);
    for (int x = 30; x < 58; x++) flat(x, 17, x + 1, 33, 3.22f, shade(TIMBER, 0.95f + (x * 3 % 4) * 0.05f));
    steps(63, 29, -1, 0, 3, 6, TIMBER);                                  /* outside stairs up to the terrace */
    railRun(30, 33, 58, 33, 3.2f); railRun(30, 17, 30, 33, 3.2f); railRun(30, 17, 58, 17, 3.2f);
    for (int k = 0; k < 5; k++) { float x = 30.2f + k * 6.9f; deco(x, 17.2f, x + 0.3f, 17.5f, 3.2f, 6.2f, TIMBER2); deco(x, 32.5f, x + 0.3f, 32.8f, 3.2f, 6.2f, TIMBER2); }
    gable(30, 17, 58, 33, 6.2f, 4.2f, TIMBER2, TIMBER);
    sign3d(44, 7.4f, 33.2f, PI, 0.3f, "FROSTLINE LODGE", RGB(255,214,110));
    fireplace(34, 18, 0); fireplace(50, 18, 3.22f);
    couch(33, 22, 35, 30, -1, RGB(200,60,60)); couch(53, 22, 55, 30, 1, RGB(70,110,170)); table(38, 25, 0, 1); table(48, 25, 0, 1);
    wallH(41, 20, 47, 21, 0, 1.1f, TIMBER2); deco(40.8f, 19.8f, 47.2f, 21.2f, 1.1f, 1.2f, RGB(240,236,228));
    for (int k = 0; k < 4; k++) glowPool(34 + k * 7, 26, 4, RGBA(255,170,90,70));
    bulbs(30, 3.0f, 33.3f, 44, 2.7f, 33.3f); bulbs(44, 2.7f, 33.3f, 58, 3.0f, 33.3f);

    /* --- heated outdoor pools --- */
    for (int k = 0; k < 2; k++) {
        float x = 93 + k * 14, z = 26;
        for (int i = 0; i < 20; i++) { float a = i * PI / 10, b = a + PI / 10;
            model(0, 0, 0); tube(x + cosf(a) * 5, 0.15f, z + sinf(a) * 5, 0.42f, x + cosf(b) * 5, 0.15f, z + sinf(b) * 5, 0.42f, 1, STONE);
            float p[3] = {x, 0.12f, z}, q[3] = {x + cosf(a) * 4.8f, 0.12f, z + sinf(a) * 4.8f}, r[3] = {x + cosf(b) * 4.8f, 0.12f, z + sinf(b) * 4.8f};
            quad(p, q, r, r, i & 1 ? RGB(52,190,214) : RGB(84,210,228)); }
        glowPool(x, z, 7, RGBA(80,220,255,60));
        lounger(x - 3, 16.5f, 0, 1, hue[k % 5]); lounger(x + 2, 16.5f, 0, 1, hue[(k + 2) % 5]); parasol(x, 17.5f, 0, hue[(k + 1) % 5]);
    }
    /* snowcat */
    deco(112, 36, 113.2f, 43, 0, 1.0f, RGB(30,32,40)); deco(116.8f, 36, 118, 43, 0, 1.0f, RGB(30,32,40));
    wallH(113, 37, 117, 42, 0, 1.5f, RGB(214,44,48)); deco(113.3f, 37.2f, 116.7f, 40, 1.5f, 3.0f, RGB(214,44,48));
    deco(113.25f, 37.15f, 116.75f, 40.05f, 2.0f, 2.7f, RGB(120,190,230)); deco(113.2f, 37.1f, 116.8f, 40.1f, 3.0f, 3.15f, SNOW);
    deco(112, 43.2f, 118, 43.8f, 0, 0.9f, RGB(200,205,215));

    /* --- tree lines split the slope into three runs, with gaps to cross --- */
    for (int z = 50; z < 110; z += 2) {
        if ((z >= 66 && z < 74) || (z >= 90 && z < 98)) continue;
        for (int s = 0; s < 2; s++) { int x = s ? 88 : 54; snowPine(x + 0.5f + (z % 4) * 0.2f, frostH(z + 0.5f), z + 0.5f, 3.6f + (z % 5) * 0.5f); solid(x, z, x + 1, z + 1, frostH(z + 0.5f) + 3); }
    }
    /* kickers on the left run */
    for (int k = 0; k < 2; k++) {
        int z0 = k ? 92 : 64, x0 = k ? 30 : 36;
        for (int j = 0; j < 5; j++) for (int i = 0; i < 8; i++) height[x0 + i][z0 + j] = frostH(z0 + j + 0.5f) + (j + 1) * 0.22f;
        float a[3] = {x0, frostH(z0) + 0.02f, z0}, b[3] = {x0 + 8, frostH(z0) + 0.02f, z0}, c[3] = {x0 + 8, frostH(z0 + 5) + 1.15f, z0 + 5}, d[3] = {x0, frostH(z0 + 5) + 1.15f, z0 + 5};
        model(0, 0, 0); quad(a, b, c, d, RGB(206,222,250));
        for (int e = 0; e < 2; e++) { float x = x0 + e * 8, p[3] = {x, frostH(z0), z0}, q[3] = {x, frostH(z0 + 5) + 1.15f, z0 + 5}, r[3] = {x, frostH(z0 + 5), z0 + 5}; quad(p, q, r, r, RGB(178,196,234)); }
        float e0[3] = {x0, frostH(z0 + 5), z0 + 5}, e1[3] = {x0 + 8, frostH(z0 + 5), z0 + 5}; quad(d, c, e1, e0, RGB(170,188,228));
        deco(x0, z0 + 4.8f, x0 + 8, z0 + 5.02f, frostH(z0 + 5) + 1.02f, frostH(z0 + 5) + 1.17f, RGB(255,90,150));
    }
    /* half pipe on the right run */
    for (int z = 56; z < 104; z += 2)
        for (int s = -1; s <= 1; s += 2)
            for (int k = 0; k < 6; k++) {
                float cx = 107 + s * 9.0f, a0 = k * PI / 12, a1 = (k + 1) * PI / 12;
                float x0 = cx + s * sinf(a0) * 3.2f, x1 = cx + s * sinf(a1) * 3.2f, h0 = (1 - cosf(a0)) * 3.0f, h1 = (1 - cosf(a1)) * 3.0f;
                float p[3] = {x0, frostH(z) + h0 + 0.03f, z}, q[3] = {x1, frostH(z) + h1 + 0.03f, z}, r[3] = {x1, frostH(z + 2) + h1 + 0.03f, z + 2}, t[3] = {x0, frostH(z + 2) + h0 + 0.03f, z + 2};
                model(0, 0, 0); quad(p, q, r, t, shade(RGB(214,230,255), 1.04f - k * 0.055f));
                if (k == 5) { float u[3] = {x1, frostH(z) - 0.2f, z}, w[3] = {x1, frostH(z + 2) - 0.2f, z + 2}; quad(q, u, w, r, RGB(188,206,240));
                    int wx = s < 0 ? 95 : 118; for (int j = z; j < z + 2; j++) { solid(wx - 1, j, wx + 1, j + 1, frostH(j + 0.5f) + 3); }
                    deco(x1 - 0.1f, z, x1 + 0.1f, z + 2, frostH(z + 1) + 3.0f, frostH(z + 1) + 3.15f, RGB(70,180,255)); }
            }
    /* grind rails */
    for (int k = 0; k < 4; k++) {
        float x = k < 2 ? 46 + k * 4 : 62 + (k - 2) * 20, z0 = k & 1 ? 76 : 56, z1 = z0 + 10;
        model(0, 0, 0); tube(x, frostH(z0) + 0.55f, z0, 0.09f, x, frostH(z1) + 0.55f, z1, 0.09f, 1, k & 1 ? RGB(255,90,150) : RGB(70,200,255));
        for (int q = 0; q <= 2; q++) { float z = z0 + q * 5; tube(x, frostH(z), z, 0.07f, x, frostH(z) + 0.55f, z, 0.07f, 1, RGB(90,96,110)); }
    }
    /* slalom flags down the middle run */
    for (int k = 0; k < 9; k++) { float x = 72 + (k & 1 ? 6 : -6), z = 52 + k * 6.5f, y = frostH(z);
        deco(x, z, x + 0.08f, z + 0.08f, y - 0.2f, y + 1.3f, RGB(60,64,80)); deco(x + 0.08f, z, x + 0.75f, z + 0.06f, y + 0.85f, y + 1.3f, k & 1 ? RGB(235,50,60) : RGB(50,110,230)); }
    /* arched footbridge over the middle run */
    for (int i = 0; i < 16; i++) {
        float x0 = 55 + i * 2.1f, x1 = x0 + 2.1f, y0 = frostH(82) + 3.4f + sinf(i * PI / 16) * 1.6f, y1 = frostH(82) + 3.4f + sinf((i + 1) * PI / 16) * 1.6f;
        float a[3] = {x0, y0, 80.6f}, b[3] = {x1, y1, 80.6f}, c[3] = {x1, y1, 83.4f}, d[3] = {x0, y0, 83.4f};
        model(0, 0, 0); quad(a, b, c, d, i & 1 ? TIMBER : TIMBER2);
        for (int s = 0; s < 2; s++) { float z = s ? 83.4f : 80.6f; tube(x0, y0 + 1, z, 0.07f, x1, y1 + 1, z, 0.07f, 1, TIMBER2); tube(x0, y0, z, 0.05f, x0, y0 + 1, z, 0.05f, 1, TIMBER2); tube(x0, y0 - 0.25f, z, 0.14f, x1, y1 - 0.25f, z, 0.14f, 1, TIMBER2); }
    }
    /* --- lift towers, cables and stations --- */
    for (int s = 0; s < 2; s++) {
        float x = s ? 87.5f : 55.0f;
        float zs[5] = {36, 58, 78, 100, 120};
        for (int k = 0; k < 5; k++) { float z = zs[k], y = frostH(z);
            model(0, 0, 0); tube(x, y - 0.3f, z, 0.32f, x, y + 6.4f, z, 0.2f, 1, RGB(96,108,132));
            deco(x - 1.4f, z - 0.15f, x + 1.4f, z + 0.15f, y + 6.3f, y + 6.55f, RGB(96,108,132)); }
        for (int e = -1; e <= 1; e += 2) for (int k = 0; k < 4; k++) { model(0, 0, 0); tube(x + e * 1.2f, frostH(zs[k]) + 6.5f, zs[k], 0.04f, x + e * 1.2f, frostH(zs[k + 1]) + 6.5f, zs[k + 1], 0.04f, 1, RGB(40,44,56)); }
    }
    for (int k = 0; k < 2; k++) { float z = k ? 120 : 40, y = frostH(z);
        deco(85, z - 3, 90, z - 2.7f, y + 6.6f, y + 8.2f, RGB(214,60,64)); deco(85, z - 3, 90, z + 1, y + 8.2f, y + 8.45f, SNOW);
        sign3d(87.5f, y + 7.4f, z - 3.1f, 0, 0.2f, "GONDOLA", RGB(255,240,200)); }
    paint(85, 37, 90, 43, 0.02f, RGB(90,100,124), 1); glowPool(87.5f, 40, 4, RGBA(255,90,90,80));

    /* --- summit: glass chalet --- */
    { const float y = 21;
      for (int x = 60; x < 80; x++) flat(x, 118, x + 1, 130, y + 0.03f, shade(TIMBER, 0.9f + (x * 5 % 4) * 0.06f));
      wallH(60, 129, 80, 130, y, 3.2f, STONE); wallH(60, 118, 61, 129, y, 3.2f, TIMBER); wallH(79, 118, 80, 129, y, 3.2f, TIMBER);
      wallH(61, 118, 67, 119, y, 1.0f, STONE); wallH(73, 118, 79, 119, y, 1.0f, STONE);
      for (int x = 61; x <= 79; x += 3) if (x < 67 || x > 72) deco(x - 0.1f, 118.3f, x + 0.1f, 118.6f, y + 1, y + 3.2f, RGB(200,208,224));
      deco(61, 118.4f, 67, 118.5f, y + 2.0f, y + 2.1f, RGB(150,210,245)); deco(73, 118.4f, 79, 118.5f, y + 2.0f, y + 2.1f, RGB(150,210,245));
      deco(59.8f, 117.8f, 80.2f, 130.2f, y + 3.2f, y + 3.4f, TIMBER2);
      gable(60, 118, 80, 130, y + 3.4f, 3.6f, TIMBER2, RGB(150,206,240));
      fireplace(68, 127, y); couch(62, 121, 64, 127, -1, RGB(90,70,150)); table(70, 123, 0, 1);
      sign3d(70, y + 4.6f, 116.8f, 0, 0.26f, "SUMMIT", RGB(255,214,110)); }
    for (int k = 0; k < 7; k++) { float x = 21 + k * 15; lampPost(x, 38, 1); }
    addChest(44, 0, 29); addChest(36, 3.22f, 25); addChest(108, 0, 40); addChest(75, 21, 124); addChest(33, frostH(104.5f), 104); addChest(107, frostH(80.5f), 80); addChest(72, frostH(60.5f), 60);
    startAt(72, 30);
}
static void drawFrost(float t, float px, float pz) {
    model(0, 0, 0);
    for (int e = -1; e <= 1; e += 2) for (int s = 0; s < 2; s++)
        for (int k = 0; k < 7; k++) {
            float z = 40 + fmodf(k * 80.0f / 7 + t * (s ? 3.0f : 2.4f), 80), zz = e < 0 ? z : 160 - z;
            float x = (s ? 87.5f : 55.0f) + e * 1.2f, y = frostH(zz) + 6.5f;
            box(x, y - 0.75f, zz, 0.04f, 0.75f, 0.04f, RGB(50,54,68));
            if (s) {                                                   /* gondola cabins */
                unsigned c = k & 1 ? RGB(222,52,58) : RGB(250,188,40);
                box(x, y - 2.25f, zz, 0.75f, 0.75f, 0.95f, c); box(x, y - 2.0f, zz, 0.78f, 0.38f, 0.98f, RGB(130,200,240));
                box(x, y - 1.45f, zz, 0.82f, 0.09f, 1.02f, RGB(244,247,255));
            } else {                                                   /* open chairs */
                box(x, y - 1.55f, zz, 0.9f, 0.07f, 0.3f, RGB(230,80,70)); box(x, y - 1.15f, zz - 0.3f, 0.9f, 0.35f, 0.05f, RGB(230,80,70));
                for (int q = -1; q <= 1; q += 2) box(x + q * 0.85f, y - 1.2f, zz, 0.04f, 0.4f, 0.04f, RGB(50,54,68));
            }
        }
    for (int i = 0; i < 260; i++) {                                    /* snowfall */
        float x = px + (i * 73 % 241) * 0.12f - 14 + sinf(t + i) * 0.4f, z = pz + (i * 151 % 239) * 0.12f - 14;
        float y = frostH(z) + 9 - fmodf(t * 1.3f + i * 0.37f, 9);
        add(x - 0.03f, y, z, RGB(255,255,255)); add(x + 0.03f, y, z, RGB(255,255,255)); add(x, y + 0.05f, z, RGB(255,255,255));
    }
    for (int k = 0; k < 2; k++) for (int i = 0; i < 14; i++) {         /* steam off the pools */
        float u = fmodf(t * 0.25f + i / 14.0f, 1), x = 93 + k * 14 + sinf(i * 2.3f) * 3.5f, z = 26 + cosf(i * 3.1f) * 3.5f, y = 0.2f + u * 2.6f, r = 0.3f + u * 0.7f;
        unsigned c = RGBA(255,255,255, 70 * (1 - u));
        add(x - r, y, z, c); add(x, y - r * 0.6f, z, c); add(x + r, y, z, c);
        add(x - r, y, z, c); add(x + r, y, z, c); add(x, y + r * 0.6f, z, c);
    }
}
/* rolling sea round the yacht, redrawn every frame */
static float seaY(float x, float z, float t) { return -4.5f + 0.28f * sinf(x * 0.21f + t * 1.3f) + 0.22f * sinf(z * 0.17f - t * 1.1f) + 0.12f * sinf((x + z) * 0.41f + t * 2.1f); }
static void drawSea(float t) {
    enum { SN = 44 };
    static float y[SN + 1][SN + 1]; static unsigned c[SN + 1][SN + 1];
    model(0, 0, 0);
    for (int i = 0; i <= SN; i++) for (int j = 0; j <= SN; j++) {
        float x = -60 + i * 6.0f, z = -60 + j * 6.0f, h = seaY(x, z, t);
        y[i][j] = h;
        float k = fminf(1, fmaxf(0, (h + 4.5f) * 1.5f + 0.5f)), sp = sinf(x * 1.7f + t * 2.6f) * sinf(z * 2.3f - t * 1.9f);
        c[i][j] = sp > 0.82f ? RGB(150,232,240) : RGB(8 + k * 26, 82 + k * 100, 130 + k * 80);
    }
    for (int i = 0; i < SN; i++) for (int j = 0; j < SN; j++) {
        float x = -60 + i * 6.0f, z = -60 + j * 6.0f;
        if (x >= 60 && x + 6 <= 84 && z > 12 && z + 6 < 102) continue;         /* under the hull */
        add(x, y[i][j], z, c[i][j]); add(x + 6, y[i + 1][j], z, c[i + 1][j]); add(x + 6, y[i + 1][j + 1], z + 6, c[i + 1][j + 1]);
        add(x, y[i][j], z, c[i][j]); add(x + 6, y[i + 1][j + 1], z + 6, c[i + 1][j + 1]); add(x, y[i][j + 1], z + 6, c[i][j + 1]);
    }
    for (int h = 0; h < 3; h++) for (int s = -1; s <= 1; s += 2)               /* foam along the three hulls and a wake astern */
        for (int z = 8; z < 134; z += 3) {
            float h0 = hullAt(h, z), h1 = hullAt(h, z + 3); if (h0 <= 0 || h1 <= 0) continue;
            float c = hullX(h), x0 = c + s * fmaxf(0.2f, h0 - 0.8f), x1 = c + s * fmaxf(0.2f, h1 - 0.8f), w = (h ? 1.1f : 1.6f) + 0.5f * sinf(z * 0.7f - t * 3);
            float ya = seaY(x0, z, t) + 0.12f, yb = seaY(x1, z + 3, t) + 0.12f;
            add(x0, ya, z, RGBA(235,252,255,200)); add(x0 + s * w, ya, z, RGBA(235,252,255,0)); add(x1, yb, z + 3, RGBA(235,252,255,200));
            add(x1, yb, z + 3, RGBA(235,252,255,200)); add(x0 + s * w, ya, z, RGBA(235,252,255,0)); add(x1 + s * w, yb, z + 3, RGBA(235,252,255,0));
        }
    for (int k = 0; k < 16; k++) {
        float z = 6 - k * 4 - fmodf(t * 4, 4), w = 8 + k * 1.1f, a = 130 - k * 8;
        for (int s = -1; s <= 1; s += 2) { float x = 72 + s * w, yy = seaY(x, z, t) + 0.14f;
            add(x, yy, z, RGBA(235,252,255,a)); add(x + s * 1.6f, yy, z - 0.6f, RGBA(235,252,255,0)); add(x, yy, z - 2.6f, RGBA(235,252,255,a)); }
    }
}
/* curved white deck seating */
static void sofaArc(float cx, float cz, float r, float a0, float a1, float y, unsigned cush) {
    int n = (int)(fabsf(a1 - a0) * r / 0.8f) + 1;
    model(0, 0, 0); oy = y;
    for (int i = 0; i < n; i++) {
        float a = a0 + (a1 - a0) * i / n, b = a0 + (a1 - a0) * (i + 1) / n;
        tube(cx + cosf(a) * r, 0.28f, cz + sinf(a) * r, 0.34f, cx + cosf(b) * r, 0.28f, cz + sinf(b) * r, 0.34f, 1, HULL);
        tube(cx + cosf(a) * r, 0.55f, cz + sinf(a) * r, 0.17f, cx + cosf(b) * r, 0.55f, cz + sinf(b) * r, 0.17f, 1, i % 4 == 1 ? cush : RGB(250,250,252));
        tube(cx + cosf(a) * (r + 0.36f), 0.78f, cz + sinf(a) * (r + 0.36f), 0.18f, cx + cosf(b) * (r + 0.36f), 0.78f, cz + sinf(b) * (r + 0.36f), 0.18f, 1, HULL);
    }
    oy = 0;
}
/* ====================== Look upgrade: reflections, corner shade, floor detail ====================== */
static int floorN, aboveN, mirrorOn = 1;     /* SELECT turns the reflections off for more frame rate */
static float glossFor(int m) {                 /* how mirror-like each map's ground is */
    static const float g[20] = {0.16f, 0, 0, 0.16f, 0.36f, 0, 0.2f, 0.24f, 0.13f, 0, 0, 0.26f, 0, 0, 0, 0.10f, 0, 0.34f, 0.40f, 0};
    return g[m];
}
/* sort the static world into floor, things above it, and things below it, keeping their order */
static void splitWorld(void) {
#ifdef BAKE
    return;
#endif
    floorN = aboveN = 0;
    if (glossFor(map) <= 0) return;
    Vert *tmp = malloc((worldN + 1) * sizeof(Vert));
    if (!tmp) return;
    int n = 0;
    for (int pass = 0; pass < 3; pass++) {
        for (int i = 0; i + 2 < worldN; i += 3) {
            float lo = fminf(sbuf[i].y, fminf(sbuf[i + 1].y, sbuf[i + 2].y)), hi = fmaxf(sbuf[i].y, fmaxf(sbuf[i + 1].y, sbuf[i + 2].y));
            int k = lo >= -0.06f && hi <= 0.09f ? 0 : (lo >= -0.06f ? 1 : 2);
            if (k == pass) { tmp[n] = sbuf[i]; tmp[n + 1] = sbuf[i + 1]; tmp[n + 2] = sbuf[i + 2]; n += 3; }
        }
        if (pass == 0) floorN = n;
        if (pass == 1) aboveN = n - floorN;
    }
    memcpy(sbuf, tmp, n * sizeof(Vert)); free(tmp);
    if (floorN > 120000) floorN = aboveN = 0;
}
static void shadQuad(float ax, float az, unsigned ac, float bx, float bz, unsigned bc, float cx, float cz, unsigned cc, float dx, float dz, unsigned dc, float y) {
    if (shadN + 6 > 180000) return;
    Vert a = {ax, y, az, ac}, b = {bx, y, bz, bc}, c = {cx, y, cz, cc}, d = {dx, y, dz, dc};
    Vert q[6] = {a, b, c, a, c, d};
    for (int i = 0; i < 6; i++) shad[shadN++] = q[i];
}
/* soft darkening where the floor meets anything tall, and under anything overhead */
static void cornerShade(void) {
    const unsigned in = RGBA(18,6,34,105), out = RGBA(18,6,34,0);
    for (int i = 2; i < G - 2; i++)
        for (int j = 2; j < G - 2; j++) {
            float h = height[i][j];
            if (h > 0.05f) continue;
            if (roofH[i][j] > 1.5f) shadQuad(i, j, RGBA(18,6,34,60), i + 1, j, RGBA(18,6,34,60), i + 1, j + 1, RGBA(18,6,34,60), i, j + 1, RGBA(18,6,34,60), 0.034f);
            if (height[i - 1][j] > 0.45f) shadQuad(i, j, in, i, j + 1, in, i + 0.7f, j + 1, out, i + 0.7f, j, out, 0.040f);
            if (height[i + 1][j] > 0.45f) shadQuad(i + 1, j, in, i + 1, j + 1, in, i + 0.3f, j + 1, out, i + 0.3f, j, out, 0.040f);
            if (height[i][j - 1] > 0.45f) shadQuad(i, j, in, i + 1, j, in, i + 1, j + 0.7f, out, i, j + 0.7f, out, 0.043f);
            if (height[i][j + 1] > 0.45f) shadQuad(i, j + 1, in, i + 1, j + 1, in, i + 1, j + 0.3f, out, i, j + 0.3f, out, 0.043f);
        }
}
/* floor materials, drawn as see-through marks over whatever colour is already there */
static void floorMarks(int x0, int z0, int x1, int z1, int kind) {
    unsigned seed = 9127;
#define RND (seed = seed * 1103515245u + 12345u, (seed >> 8 & 1023) / 1023.0f)
#define OPEN(a, b) ((a) > 1 && (b) > 1 && (a) < G - 2 && (b) < G - 2 && height[(int)(a)][(int)(b)] < 0.05f)
    const float y = 0.028f;
    if (kind == 1 || kind == 2) {                    /* tile grout; kind 2 is wide marble slabs with veins */
        int s = kind == 1 ? 2 : 4;
        unsigned g = RGBA(10,8,30, kind == 1 ? 55 : 45), lite_ = RGBA(255,255,255,34);
        for (int x = x0; x < x1; x += s)
            for (int z = z0; z < z1; z += s) {
                if (!OPEN(x + 0.5f, z + 0.5f) || !OPEN(x + s - 0.5f, z + s - 0.5f)) continue;
                shadQuad(x, z, g, x + s, z, g, x + s, z + 0.04f, g, x, z + 0.04f, g, y);
                shadQuad(x, z, g, x + 0.04f, z, g, x + 0.04f, z + s, g, x, z + s, g, y);
                if (kind == 2 && RND < 0.7f) { float a = x + RND * 3, b = z + RND * 3, dx = 0.4f + RND * 0.8f, dz = 0.2f + RND * 0.9f;
                    shadQuad(a, b, lite_, a + dx, b + dz, lite_, a + dx, b + dz + 0.05f, lite_, a, b + 0.05f, lite_, y); }
            }
    } else if (kind == 3) {                          /* floorboards */
        unsigned g = RGBA(40,14,6,70);
        for (int x = x0; x < x1; x++)
            for (int z = z0; z < z1; z += 3) {
                if (!OPEN(x + 0.5f, z + 0.5f) || !OPEN(x + 0.5f, z + 2.5f)) continue;
                shadQuad(x, z, g, x + 0.035f, z, g, x + 0.035f, z + 3, g, x, z + 3, g, y);
                float e = z + RND * 2.6f;
                shadQuad(x, e, g, x + 1, e, g, x + 1, e + 0.035f, g, x, e + 0.035f, g, y);
            }
    } else {                                         /* 4 speckled tarmac or snow grain, 5 rain puddles */
        int count = (x1 - x0) * (z1 - z0) / (kind == 5 ? 28 : 3);
        for (int k = 0; k < count && shadN < 172000; k++) {
            float x = x0 + RND * (x1 - x0), z = z0 + RND * (z1 - z0);
            if (!OPEN(x, z)) continue;
            if (kind == 4) {
                float r = 0.04f + RND * 0.08f; unsigned c = RND < 0.5f ? RGBA(0,0,10,50) : RGBA(255,250,240,42);
                shadQuad(x - r, z, c, x, z - r, c, x + r, z, c, x, z + r, c, y);
            } else {
                float r = 0.5f + RND * 1.2f; unsigned c = RGBA(4,6,22,95), o = RGBA(4,6,22,0);
                if (!OPEN(x - r, z) || !OPEN(x + r, z)) continue;
                for (int a = 0; a < 8; a++) { float p = a * PI / 4, q = p + PI / 4;
                    shadQuad(x, z, c, x + cosf(p) * r, z + sinf(p) * r * 0.6f, o, x + cosf(q) * r, z + sinf(q) * r * 0.6f, o, x, z, c, y); }
            }
        }
    }
#undef RND
#undef OPEN
}
static void dressFloors(int m) {
    if (m == 11) floorMarks(30, 30, 114, 114, 2);
    else if (m == 18) { floorMarks(16, 16, 128, 128, 5); floorMarks(40, 40, 104, 104, 1); }
    else if (m == 3 || m == 8) floorMarks(40, 40, 104, 104, 3);
    else if (m == 6 || m == 7 || m == 15) floorMarks(40, 40, 104, 104, 1);
    else if (m == 0) floorMarks(20, 30, 100, 100, 4);
    else if (m == 2 || m == 12 || m == 13 || m == 9) floorMarks(34, 34, 110, 110, 4);
    else if (m == 17) floorMarks(40, 55, 105, 90, 4);
}
/* ---------- halos and light cones, drawn additively every frame ---------- */
static void drawGlows(float px, float pz, float yaw, float t) {
    float rx = cosf(yaw), rz = -sinf(yaw);
    model(0, 0, 0);
    for (int i = 0; i < glowN; i++) {
        float dx = glow_[i].x - px, dz = glow_[i].z - pz, d2 = dx * dx + dz * dz;
        if (d2 > 55 * 55 || nv > cap - 100) continue;
        float fade = 1 - d2 / (55.0f * 55), r = glow_[i].r, x = glow_[i].x, y = glow_[i].y, z = glow_[i].z;
        unsigned o = glow_[i].c & 0xFFFFFF;
        unsigned in = o | ((unsigned)((glow_[i].c >> 24) * fade * (0.93f + 0.07f * sinf(t * 7 + i * 2.3f))) << 24);
        for (int a = 0; a < 8; a++) {
            float p = a * PI / 4, q = p + PI / 4;
            add(x, y, z, in);
            add(x + rx * cosf(p) * r, y + sinf(p) * r, z + rz * cosf(p) * r, o);
            add(x + rx * cosf(q) * r, y + sinf(q) * r, z + rz * cosf(q) * r, o);
        }
        if (glow_[i].cone && d2 < 32 * 32)                       /* shaft of light down to the ground */
            for (int a = 0; a < 8; a++) {
                float p = a * PI / 4, q = p + PI / 4, R = r * 1.9f;
                add(x, y - 0.1f, z, o | (unsigned)(34 * fade) << 24);
                add(x + cosf(p) * R, y - glow_[i].cone, z + sinf(p) * R, o);
                add(x + cosf(q) * R, y - glow_[i].cone, z + sinf(q) * R, o);
            }
    }
    if (map == 14 || map == 4)                                    /* sparkle on snow and ice */
        for (int i = 0; i < 160 && nv < cap - 6; i++) {
            float x = floorf(px) + (i * 47 % 29) - 14 + (i % 7) * 0.13f, z = floorf(pz) + (i * 71 % 31) - 15 + (i % 5) * 0.19f;
            float a = sinf(t * 3 + i * 1.7f + x * 2.1f + z);
            if (a < 0.6f) continue;
            float y = (map == 14 ? frostH(z) : 0) + 0.06f, q = 0.035f * a;
            unsigned c = RGBA(255,255,255, 500 * (a - 0.6f));
            add(x - q * 2, y, z, c); add(x, y, z - q, c); add(x + q * 2, y, z, c);
            add(x - q * 2, y, z, c); add(x + q * 2, y, z, c); add(x, y + q * 2, z, c);
        }
}
/* a window that mirrors the sky: bright at the top, deep at the bottom, with a glint */
static void skyPane(float x0, float z0, float x1, float z1, float y0, float y1) {
    model(0, 0, 0);
    int alongX = x1 - x0 > z1 - z0;
    for (int s = 0; s < 2; s++) {
        float fx = s ? x1 : x0, fz = s ? z1 : z0;
        float a[3] = {alongX ? x0 : fx, y0, alongX ? fz : z0}, b[3] = {alongX ? x1 : fx, y0, alongX ? fz : z1};
        float c[3] = {b[0], y1, b[2]}, d[3] = {a[0], y1, a[2]};
        const float *v[6] = {a, b, c, a, c, d};
        for (int i = 0; i < 6; i++) local(v[i][0], v[i][1], v[i][2], v[i][1] > (y0 + y1) / 2 ? RGB(168,214,250) : RGB(34,58,104));
        float w = alongX ? x1 - x0 : z1 - z0, off = s ? 0.02f : -0.02f;
        for (int k = 0; k < 2; k++) {
            float u = w * (0.2f + k * 0.16f), p[4][3];
            float uu[4] = {u, u + 0.1f - k * 0.04f, u + 0.42f, u + 0.32f}, vv[4] = {y0, y0, y1, y1};
            for (int q = 0; q < 4; q++) { float t = fminf(uu[q], w); p[q][0] = alongX ? x0 + t : fx + off; p[q][1] = vv[q]; p[q][2] = alongX ? fz + off : z0 + t; }
            quad(p[0], p[1], p[2], p[3], RGB(214,238,255));
        }
    }
}
/* ---------- Splash Street: a paintball street, two houses on opposite corners ---------- */
static void paintSplat(float x, float y, float z, int face, float r, unsigned c) {   /* face 0 floor, 1 wall along x, 2 wall along z */
    model(0, 0, 0);
    for (int i = 0; i < 9; i++) {
        float p = i * 2 * PI / 9, q = (i + 1) * 2 * PI / 9, a = r * (i & 1 ? 1.0f : 0.55f), b = r * (i & 1 ? 0.55f : 1.0f);
        float u0 = cosf(p) * a, v0 = sinf(p) * a, u1 = cosf(q) * b, v1 = sinf(q) * b;
        if (face == 0) { local(x, y, z, c); local(x + u0, y, z + v0, c); local(x + u1, y, z + v1, c); }
        else if (face == 1) { local(x, y, z, c); local(x + u0, y + v0, z, c); local(x + u1, y + v1, z, c); }
        else { local(x, y, z, c); local(x, y + v0, z + u0, c); local(x, y + v1, z + u1, c); }
    }
}
/* front is the side facing the middle: +1 means the house looks east, -1 west */
static void splatHouse(int x0, int z0, int front, unsigned wall, unsigned trim, unsigned roofC, int brick) {
    const int x1 = x0 + 12, z1 = z0 + 13;
    const int fx = front > 0 ? x1 - 1 : x0, bx = front > 0 ? x0 : x1 - 1;       /* front and back wall columns */
    const float fo = front > 0 ? fx + 1.02f : fx - 0.02f, bo = front > 0 ? bx - 0.02f : bx + 1.02f;
    model(0, 0, 0);
    for (int x = x0; x < x1; x++) flat(x, z0, x + 1, z1, 0.022f, shade(RGB(176,118,72), 0.88f + (x * 7 % 5) * 0.05f));
    /* shell: two storeys tall, doorways in the front and back */
    wallH(x0, z0, x1, z0 + 1, 0.4f, 5.8f, wall); wallH(x0, z1 - 1, x1, z1, 0.4f, 5.8f, wall);
    for (int s = 0; s < 2; s++) { int x = s ? bx : fx, d = s ? 3 : 5;
        wallH(x, z0 + 1, x + 1, z0 + d, 0.4f, 5.8f, wall); wallH(x, z0 + d + 3, x + 1, z1 - 1, 0.4f, 5.8f, wall);
        deco(x, z0 + d, x + 1, z0 + d + 3, 2.6f, 3.2f, wall); deco(x, z0 + d, x + 1, z0 + d + 3, 5.6f, 6.2f, wall);
    }
    if (brick) for (float y = 0.3f; y < 6.0f; y += 0.3f) {                     /* mortar courses */
        deco(x0 - 0.02f, z0 - 0.02f, x1 + 0.02f, z0, y, y + 0.025f, RGB(214,186,168));
        deco(x0 - 0.02f, z1, x1 + 0.02f, z1 + 0.02f, y, y + 0.025f, RGB(214,186,168));
    } else for (float y = 0.45f; y < 6.0f; y += 0.45f) {                       /* clapboards */
        deco(x0 - 0.03f, z0 - 0.03f, x1 + 0.03f, z0, y, y + 0.03f, RGB(200,206,218));
        deco(x0 - 0.03f, z1, x1 + 0.03f, z1 + 0.03f, y, y + 0.03f, RGB(200,206,218));
    }
    /* recessed windows that catch the sky */
    for (int f = 0; f < 2; f++) for (int k = 0; k < 2; k++) {
        float y = 1.0f + f * 3.2f, x = x0 + 2 + k * 5;
        for (int s = 0; s < 2; s++) { float z = s ? z1 + 0.03f : z0 - 0.03f;
            skyPane(x, z, x + 2.6f, z, y, y + 1.4f);
            deco(x - 0.15f, z - 0.06f, x + 2.75f, z + 0.06f, y - 0.16f, y - 0.02f, trim); deco(x - 0.15f, z - 0.06f, x + 2.75f, z + 0.06f, y + 1.42f, y + 1.58f, trim);
            deco(x - 0.15f, z - 0.05f, x - 0.02f, z + 0.05f, y, y + 1.4f, trim); deco(x + 2.62f, z - 0.05f, x + 2.75f, z + 0.05f, y, y + 1.4f, trim);
            deco(x + 1.27f, z - 0.05f, x + 1.33f, z + 0.05f, y, y + 1.4f, trim);
        }
        float wz = z0 + 1.3f + k * 8.4f;
        skyPane(fo, wz, fo, wz + 2.2f, y, y + 1.4f);
        deco(fo - 0.06f, wz - 0.12f, fo + 0.06f, wz + 2.32f, y - 0.14f, y - 0.02f, trim); deco(fo - 0.06f, wz - 0.12f, fo + 0.06f, wz + 2.32f, y + 1.42f, y + 1.56f, trim);
    }
    /* stairs up the back wall, and an upstairs floor with a well for them */
    const int sx = front > 0 ? x0 + 1 : x1 - 3, ix = front > 0 ? x0 + 3 : x0 + 1;
    steps(sx, z0 + 6, 0, 1, 2, 6, RGB(150,100,62));
    roof(ix, z0 + 1, ix + 8, z1 - 1, 3.2f);
    roof(sx, z0 + 1, sx + 2, z0 + 6, 3.2f);
    deco(ix, z0 + 1, ix + 8, z1 - 1, 2.98f, 3.18f, RGB(232,228,222)); deco(sx, z0 + 1, sx + 2, z0 + 6, 2.98f, 3.18f, RGB(232,228,222));
    for (int x = ix; x < ix + 8; x++) flat(x, z0 + 1, x + 1, z1 - 1, 3.2f, shade(RGB(176,118,72), 0.9f + (x * 5 % 4) * 0.06f));
    for (int x = sx; x < sx + 2; x++) flat(x, z0 + 1, x + 1, z0 + 6, 3.2f, RGB(166,110,68));
    /* balcony over the street */
    int ax = front > 0 ? x1 : x0 - 2;
    roof(ax, z0 + 2, ax + 2, z1 - 2, 3.2f); roof(fx, z0 + 5, fx + 1, z0 + 8, 3.2f);
    deco(ax, z0 + 2, ax + 2, z1 - 2, 3.0f, 3.2f, trim);
    for (int x = ax; x < ax + 2; x++) flat(x, z0 + 2, x + 1, z1 - 2, 3.215f, RGB(150,102,66));
    float ex = front > 0 ? ax + 1.95f : ax + 0.05f;
    railRun(ex, z0 + 2, ex, z1 - 2, 3.2f); railRun(ax, z0 + 2, ax + 2, z0 + 2, 3.2f); railRun(ax, z1 - 2, ax + 2, z1 - 2, 3.2f);
    for (int k = 0; k < 2; k++) { float z = k ? z1 - 2.25f : z0 + 2.05f; deco(ex - 0.1f, z, ex + 0.1f, z + 0.2f, 0, 3.0f, trim); }
    /* roof: two slopes and gable ends */
    { float mx = x0 + 6, y = 6.2f, top = 9.0f;
      for (int s = -1; s <= 1; s += 2) {
          float e = s < 0 ? x0 - 0.8f : x1 + 0.8f;
          for (int r = 0; r < 8; r++) {                                        /* tile courses */
              float a = r / 8.0f, b = (r + 1) / 8.0f;
              float p[3] = {e + (mx - e) * a, y + (top - y) * a, z0 - 0.6f}, q[3] = {e + (mx - e) * b, y + (top - y) * b + 0.04f, z0 - 0.6f};
              float u[3] = {q[0], q[1], z1 + 0.6f}, v[3] = {p[0], p[1], z1 + 0.6f};
              model(0, 0, 0); quad(p, q, u, v, shade(roofC, (s < 0 ? 1.08f : 0.84f) * (r & 1 ? 1 : 0.88f)));
          }
      }
      for (int k = 0; k < 2; k++) { float z = k ? z1 : z0, a[3] = {x0, y, z}, b[3] = {mx, top - 0.15f, z}, c[3] = {x1, y, z}; model(0, 0, 0); quad(a, b, c, c, wall); }
      deco(x0 - 0.1f, z0 - 0.1f, x1 + 0.1f, z0 + 0.06f, 6.1f, 6.26f, trim); deco(x0 - 0.1f, z1 - 0.06f, x1 + 0.1f, z1 + 0.1f, 6.1f, 6.26f, trim); }
    /* furniture: sofa and table downstairs, beds upstairs */
    deco(x0 + 4, z0 + 1.1f, x0 + 8, z0 + 2.0f, 0, 0.5f, RGB(60,120,180)); deco(x0 + 4, z0 + 1.02f, x0 + 8, z0 + 1.35f, 0.5f, 1.0f, RGB(60,120,180));
    table(x0 + 6, z0 + 10, 0, 1);
    for (int k = 0; k < 2; k++) { float x = x0 + 3.5f + k * 3.5f;
        deco(x, z1 - 3.4f, x + 1.6f, z1 - 1.1f, 3.22f, 3.65f, RGB(150,100,62)); deco(x + 0.05f, z1 - 3.3f, x + 1.55f, z1 - 1.2f, 3.65f, 3.82f, k ? RGB(230,90,130) : RGB(80,150,220));
        deco(x + 0.3f, z1 - 1.75f, x + 1.3f, z1 - 1.3f, 3.82f, 3.98f, RGB(250,250,252)); }
    /* porch lamps */
    for (int s = 0; s < 2; s++) { float z = z0 + (s ? 8.4f : 4.5f); deco(fo - 0.12f, z - 0.1f, fo + 0.12f, z + 0.1f, 2.1f, 2.4f, RGB(255,226,160));
        addGlow(fo + front * 0.15f, 2.25f, z, 0.9f, RGBA(255,200,120,110), 0); }
    glowPool(x0 + 6, z0 + 6, 4, RGBA(255,200,130,50));
}
static void carWreck(float x, float z, float yaw, unsigned c, int police);
static void parkedCar(float x, float z, float yaw, unsigned paint) {
#ifdef BAKE
    carWreck(x, z, yaw, paint, (paint & 255) < 60); return;
#endif
    int from = nv;
    model(x, z, yaw);
    box(0, 0.62f, 0, 0.95f, 0.34f, 2.0f, paint); box(0, 1.2f, -0.2f, 0.86f, 0.28f, 1.05f, paint);
    box(0, 1.22f, -0.2f, 0.88f, 0.2f, 0.95f, RGB(120,180,235)); box(0, 1.51f, -0.2f, 0.82f, 0.05f, 0.98f, shade(paint, 1.15f));
    for (int k = 0; k < 4; k++) box(k & 1 ? 0.92f : -0.92f, 0.34f, k & 2 ? 1.25f : -1.25f, 0.14f, 0.34f, 0.34f, RGB(24,24,30));
    for (int k = 0; k < 2; k++) { box(k ? 0.6f : -0.6f, 0.66f, 2.02f, 0.2f, 0.1f, 0.03f, RGB(255,246,205)); box(k ? 0.6f : -0.6f, 0.66f, -2.02f, 0.2f, 0.1f, 0.03f, RGB(220,40,40)); }
    cast(buf, from, nv, shad, &shadN, 90000, 0);
}
static void bunker(float x, float z, float r, float h, unsigned c) {   /* inflatable paintball cover */
    int from = nv;
    model(0, 0, 0);
    tube(x, 0, z, r, x, h * 0.75f, z, r * 0.86f, 1, c); blob(x, h * 0.75f, z, r * 0.86f, h * 0.28f, shade(c, 1.12f));
    tube(x, h * 0.34f, z, r * 1.04f, x, h * 0.44f, z, r * 1.02f, 1, RGB(248,248,250));
    solid((int)(x - r + 0.3f), (int)(z - r + 0.3f), (int)(x + r + 0.7f), (int)(z + r + 0.7f), h);
    cast(buf, from, nv, shad, &shadN, 90000, 0);
}
static void splatStreet(void) {
    static const unsigned P[5] = {RGB(168,74,52), RGB(92,118,128), RGB(178,146,84), RGB(104,116,84), RGB(116,112,120)};
    model(0, 0, 0);
    for (int x = 20; x < 126; x += 2) for (int z = 38; z < 108; z += 2) {          /* lawns, pavements, wet street */
        unsigned c = x >= 66 && x < 78 ? RGB(62,64,76) : (x >= 63 && x < 81 ? RGB(168,164,164) : RGB(84,150,70));
        flat(x, z, x + 2, z + 2, 0, shade(c, 0.93f + ((x * 7 + z * 3) % 9) * 0.017f));
    }
    for (int z = 56; z < 89; z += 4) flat(71.85f, z, 72.15f, z + 2, 0.022f, RGB(250,208,60));
    for (int i = 0; i < G; i++) for (int j = 0; j < G; j++) height[i][j] = i < 40 || i >= 105 || j < 55 || j >= 90 ? 9 : 0;
    /* boundary: tall hedges, with rooftops peeking over */
    for (int k = 0; k < 33; k++) { float x = 40 + k * 2; if (x > 104) break;
        deco(x, 54.2f, fminf(x + 1.95f, 105), 55, 0, 2.6f + (k & 1) * 0.15f, RGB(58,84,50)); deco(x, 90, fminf(x + 1.95f, 105), 90.8f, 0, 2.6f + (k & 1) * 0.15f, RGB(58,84,50)); }
    for (int k = 0; k < 18; k++) { float z = 55 + k * 1.95f;
        deco(39.2f, z, 40, fminf(z + 1.9f, 90), 0, 2.6f + (k & 1) * 0.15f, RGB(58,84,50)); deco(105, z, 105.8f, fminf(z + 1.9f, 90), 0, 2.6f + (k & 1) * 0.15f, RGB(58,84,50)); }
    for (int k = 0; k < 7; k++) { float x = 30 + k * 14; for (int s = 0; s < 2; s++) { float z = s ? 98 : 47;
        unsigned c = P[(k + s * 2) % 5];
        deco(x, z - 3, x + 9, z + 3, 0, 4.2f, shade(c, 0.55f)); deco(x - 0.4f, z - 3.4f, x + 9.4f, z + 3.4f, 4.2f, 4.7f, RGB(70,66,86)); deco(x + 1.5f, z - 1.6f, x + 7.5f, z + 1.6f, 4.7f, 6.0f, RGB(84,78,100)); } }
    splatHouse(50, 56, 1, RGB(238,240,246), RGB(78,88,110), RGB(70,82,108), 0);        /* white and slate, north-west */
    splatHouse(83, 76, -1, RGB(176,84,62), RGB(112,72,48), RGB(150,66,48), 1);         /* brick and timber, south-east */
    /* backyards behind each house */
    for (int s = 0; s < 2; s++) {
        int x = s ? 97 : 40, z = s ? 59 : 72; int gate = s ? 96 : 49;
        for (int k = 0; k < 15; k += 1) { float zz = z + k; if (k >= 6 && k < 9) continue;
            deco(gate, zz + 0.05f, gate + 0.12f, zz + 0.95f, 0, 1.7f + (k & 1) * 0.08f, RGB(170,120,76)); solid(gate, (int)zz, gate + 1, (int)zz + 1, 1.8f); }
        wallH(x + 1, z + 1, x + 6, z + 4, 0, 2.3f, RGB(120,90,70)); deco(x + 0.8f, z + 0.8f, x + 6.2f, z + 4.2f, 2.3f, 2.5f, RGB(70,66,86));
        deco(x + 2.6f, z + 4, x + 4.4f, z + 4.05f, 0, 1.9f, RGB(90,58,40));
        table(x + 4, z + 10, 0, 1); parasol(x + 4, z + 10, 0, P[s ? 2 : 1]); lounger(x + 2, z + 13, 0, 1, P[s ? 3 : 0]); lounger(x + 6, z + 13, 0, 1, P[s ? 4 : 2]);
    }
    /* the middle: ice cream van, a skip, inflatable bunkers and two small cars */
    { int from = nv; model(70, 73, 0.42f);
      box(0, 1.35f, 0, 1.2f, 0.95f, 2.6f, RGB(248,236,226)); box(0, 0.85f, 0, 1.22f, 0.22f, 2.62f, RGB(150,108,114)); box(0, 1.1f, 3.1f, 1.15f, 0.7f, 0.55f, RGB(248,236,226));
      box(0, 1.55f, 3.67f, 0.95f, 0.3f, 0.03f, RGB(120,190,235)); box(1.22f, 1.65f, -0.4f, 0.02f, 0.4f, 1.2f, RGB(60,90,140)); box(1.4f, 2.18f, -0.4f, 0.28f, 0.05f, 1.35f, RGB(150,108,114));
      for (int k = 0; k < 4; k++) box(k & 1 ? 1.15f : -1.15f, 0.45f, k & 2 ? 2.4f : -1.7f, 0.18f, 0.45f, 0.45f, RGB(24,24,30));
      cast(buf, from, nv, shad, &shadN, 90000, 0);
      tube(0, 2.3f, -1.2f, 0.1f, 0, 3.4f, -1.2f, 0.55f, 1, RGB(214,160,90)); blob(0, 3.75f, -1.2f, 0.58f, 0.5f, RGB(255,170,200)); blob(0, 4.3f, -1.2f, 0.4f, 0.36f, RGB(250,240,220));
      for (float t = -2.6f; t <= 3.2f; t += 0.5f) solid((int)(70 + sinf(0.42f) * t - 0.6f), (int)(73 + cosf(0.42f) * t), (int)(70 + sinf(0.42f) * t + 1.4f), (int)(73 + cosf(0.42f) * t) + 1, 2.4f); }
    wallH(73, 63, 79, 66, 0, 1.3f, RGB(176,138,58)); deco(73.2f, 63.2f, 78.8f, 65.8f, 1.3f, 1.34f, RGB(50,46,52));
    for (int k = 0; k < 4; k++) deco(73.4f + k * 1.4f, 62.95f, 73.7f + k * 1.4f, 63, 0.1f, 1.2f, RGB(70,50,20));
    bunker(75, 82, 1.2f, 2.0f, P[1]); bunker(68, 61, 1.2f, 2.0f, P[3]); bunker(65, 80, 0.9f, 1.3f, P[4]); bunker(79, 72, 0.9f, 1.3f, P[0]); bunker(64, 70, 0.8f, 2.4f, P[2]); bunker(80, 59, 0.8f, 2.4f, P[1]);
    parkedCar(68, 86, 1.9f, RGB(44,50,62)); solid(66, 85, 70, 87, 1.5f);
    parkedCar(77, 57.5f, 1.3f, RGB(112,58,50)); solid(75, 57, 79, 59, 1.5f);
    for (int k = 0; k < 4; k++) lampPost(k & 1 ? 80.5f : 63.5f, k < 2 ? 63 : 82, RGB(255,220,150));
    bulbs(62, 4.4f, 69, 72, 3.9f, 72); bulbs(72, 3.9f, 72, 83, 4.4f, 76);
    addChest(44, 0, 86); addChest(101, 0, 57); addChest(56, 3.22f, 66); addChest(88, 3.22f, 86); addChest(76, 0, 86);
    startAt(72, 68);
}
static const unsigned SKY[20][4] = {{RGB(255,186,128),RGB(236,150,122),RGB(146,120,142),RGB(74,84,122)},
        {RGB(45,40,70),RGB(35,31,56),RGB(21,19,37),RGB(12,10,24)},
        {RGB(222,178,124),RGB(186,140,100),RGB(126,98,82),RGB(66,58,60)},
        {RGB(255,200,150),RGB(205,179,165),RGB(139,151,185),RGB(90,130,200)},
        {RGB(20,24,34),RGB(14,18,28),RGB(8,10,18),RGB(4,6,12)},
        {RGB(200,236,255),RGB(140,210,250),RGB(80,165,235),RGB(40,110,210)},
        {RGB(80,30,110),RGB(59,22,86),RGB(31,11,54),RGB(10,4,30)},
        {RGB(110,40,110),RGB(81,30,89),RGB(43,17,61),RGB(15,8,40)},
        {RGB(255,225,190),RGB(217,211,205),RGB(167,193,225),RGB(130,180,240)},
        {RGB(250,130,110),RGB(187,98,104),RGB(103,56,96),RGB(40,25,90)},
        {RGB(255,200,225),RGB(223,197,232),RGB(181,193,242),RGB(150,190,250)},
        {RGB(196,200,202),RGB(164,170,176),RGB(120,130,140),RGB(82,92,106)},
        {RGB(236,210,170),RGB(206,190,170),RGB(140,164,188),RGB(84,126,176)},
        {RGB(246,162,92),RGB(206,116,68),RGB(132,80,62),RGB(70,54,58)},
        {RGB(206,218,230),RGB(178,196,214),RGB(132,158,188),RGB(86,116,156)},
        {RGB(238,184,148),RGB(206,158,142),RGB(140,132,150),RGB(84,94,122)},
        {RGB(96,122,108),RGB(70,92,84),RGB(40,56,56),RGB(18,28,34)},
        {RGB(150,158,164),RGB(122,132,142),RGB(84,94,106),RGB(52,60,72)},
        {RGB(70,30,90),RGB(49,21,66),RGB(23,11,35),RGB(3,3,12)},
        {RGB(188,206,226),RGB(154,178,206),RGB(108,136,172),RGB(66,92,130)}};
#include "bakefmt.h"
#ifndef BK_DIR
#define BK_DIR "app0:maps"
#endif
#include "disk.h"
#ifndef BAKE
#include "baked.h"
#undef quad                       /* the Vita headers rename it */
#endif
static int loadN, loadedMap = -1;              /* counts map loads */
#ifdef BAKE
static void dressMap(int m);
#endif
static void load(int m, GLuint vbo) {
    loadN++; loadedMap = m; unsigned t0 = msNow();
    map = mapId = m; memset(height, 0, sizeof(height)); memset(wallC, 0, sizeof(wallC)); memset(roofH, 0, sizeof(roofH)); memset(upB, 0, sizeof(upB)); memset(hole, 0, sizeof(hole)); memset(pane, 0, sizeof(pane)); memset(tramp, 0, sizeof(tramp)); hopN = 0; roomN = 0; probe = 0;
    buf = sbuf; cap = PRE_ROOM; nv = shadN = spillN = chestN = liftN = carN = planeN = 0; memset(isBike, 0, sizeof(isBike));
    forgeX = -100; glowN = 0; lavaN = 0; ownStart = 0; trainX = -999; minX = 0.5f; lampN = 0; clubX = clubZ = -1000; srand(7);
    startX = 52; startZ = 52;   /* Miami only */
    if (m == 0) { minX = -13.5f; city(); }
    else if (m == 1) trampolinePark();
    else if (m == 2) emberton();
    else if (m == 5) highTide();
    else if (m == 14) frostline();
    else if (m == 11) terminus();
    else if (m == 12) dustwater();
    else if (m == 13) derrick();
    else if (m == 15) skyline();
    else if (m == 3) catMap();
    else if (m == 4) iceRink();
    else if (m == 6) pinball();
    else if (m == 7) rollerRink();
    else if (m == 8) toyStore();
    else if (m == 9) musicFest();
    else if (m == 10) candyLand();
    else if (m == 16) playAsZombie();
    else if (m == 17) splatStreet();
    else if (m == 19) lastSignal();
    else neonalley();
    if (m == 8) car(70, 54, RGB(235,45,60));
    if (m && !ownStart) { startX = 72; startZ = 52; while (startZ < 120 && height[(int)startX][(int)startZ] > 0.5f) startZ++; }
    static const float bikes[8][2] = {{47,55},{64,46},{40,100},{44,76},{77,10},{60,44},{0,0},{0,0}};
    if (m == 14) { addBike(64, 40); addBike(67, 40); }
    if (m == 0 || m == 1 || m == 3) { addBike(bikes[m][0], bikes[m][1]); addBike(bikes[m][0] + (m == 4 ? -12 : 2), bikes[m][1]); }
    for (int i = 0; i < carN; i++) if (isBike[i]) { probe = 0; bikeY[i] = height[(int)cars[i].x][(int)cars[i].z]; if (bikeY[i] > 0.6f && map != 14) bikeY[i] = 0; bikeRescue(i); }
    probe = 0;
#ifdef BAKE
    dressMap(m); worldN = nv;                    /* scenery that only ever lives in the baked files */
    return;
#else
    worldN = nv; floorN = aboveN = 0; cap = 900000;
    glFinish(); tm.make = msNow() - t0;
    if (bakedLoad(m, (unsigned char *)sbuf, sizeof(sbuf))) { worldN = nv = shadN = 0; dressFloors(m); }   /* its shadows are in the light already */
    else { cornerShade(); dressFloors(m); splitWorld(); }
    matSheet(m == 19);
#endif
    memcpy(sbuf + nv, spill, spillN * sizeof(Vert)); nv += spillN;
    memcpy(sbuf + nv, shad, shadN * sizeof(Vert)); nv += shadN;
    glFinish();
    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    glBufferData(GL_ARRAY_BUFFER, nv * sizeof(Vert), sbuf, GL_STATIC_DRAW);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    buf = dbuf; cap = 220000; tm.load = msNow() - t0;
}
static int blood;                       /* blood moon round */
#ifndef BAKE
static void actorLightOn(int on) {
    if (!bkOn || on == tinted) return;
    tinted = bkTinted = on;
    bakedTex(on ? 3 : -1);
}
#else
static void actorLight(float x, float y, float z) {}
static void actorLightOn(int on) {}
#endif
static void sky(float px, float pz) {
    static const float Y[4] = {-10, 12, 55, 160};
    static const unsigned red[4] = {RGB(255,70,50), RGB(170,20,45), RGB(70,5,40), RGB(20,0,20)};
    const unsigned *C = blood ? red : SKY[map]; int bkOnSky = 0;
    model(px, pz, 0); oy = 0;
    int painted = 0;
#ifndef BAKE
    painted = bkOnSky = bkOn && bkSky && !blood;     /* bakedSky draws it instead */
#endif
    for (int i = 0; i < (painted ? 0 : 16); i++)
        for (int k = 0; k < 3; k++) {
            float a = i * PI / 8, b = a + PI / 8;
            float p[4][3] = {{cosf(a)*200, Y[k], sinf(a)*200}, {cosf(b)*200, Y[k], sinf(b)*200},
                             {cosf(b)*200, Y[k+1], sinf(b)*200}, {cosf(a)*200, Y[k+1], sinf(a)*200}};
            const int o[6] = {0,1,2,0,2,3};
            for (int v = 0; v < 6; v++)
                local(p[o[v]][0], p[o[v]][1], p[o[v]][2], C[o[v] < 2 ? k : k + 1]);
        }
    for (int i = 0; i < (map == 0 || map == 2 || map == 4 || map == 9 ? 70 : 0); i++)        /* stars */
        { float a = i * 2.4f, y = 90 + i * 37 % 60, q = 0.35f + (i % 3) * 0.15f, x = cosf(a) * 190, z = sinf(a) * 190;
          local(x - q, y, z, RGB(235,225,255)); local(x + q, y, z, RGB(235,225,255)); local(x, y + q * 2, z, RGB(235,225,255)); }
    for (int i = 0; i < (painted || map == 1 || map == 4 || map == 18 ? 0 : 14); i++) {                  /* soft streaked clouds */
        float a = i * 1.7f, y = 30 + i * 13 % 35, w = 0.13f + (i % 4) * 0.04f;
        float l[3] = {cosf(a - w) * 195, y, sinf(a - w) * 195}, t[3] = {cosf(a) * 195, y + 3.5f, sinf(a) * 195};
        float r[3] = {cosf(a + w) * 195, y, sinf(a + w) * 195}, d[3] = {cosf(a) * 195, y - 1.5f, sinf(a) * 195};
        quad(l, d, r, t, map ? (i & 1 ? RGB(245,245,250) : RGB(215,225,240)) : (i & 1 ? RGB(255,140,160) : RGB(190,85,170)));
    }
    for (int i = 0; i < (map ? 0 : 24); i++) {      /* glow round the sun */
        float a = i * PI / 12, c = a + PI / 12;
        if (bkOnSky) break;
        local(-192, 26, 0, RGB(255,190,110));
        local(-192, 26 + sinf(a) * 36, cosf(a) * 36, RGB(235,95,150));
        local(-192, 26 + sinf(c) * 36, cosf(c) * 36, RGB(235,95,150));
    }
    for (int i = 0; i < (map ? 0 : 24); i++) {      /* setting sun over the ocean */
        float a = i * PI / 12, b = a + PI / 12;
        float q = bkOnSky ? 10 : 24, y = bkOnSky ? 18 : 26; unsigned rim = bkOnSky ? RGB(255,196,120) : RGB(255,90,130);
        local(-190, y, 0, bkOnSky ? RGB(255,246,214) : RGB(255,235,140));
        local(-190, y + sinf(a) * q, cosf(a) * q, rim);
        local(-190, y + sinf(b) * q, cosf(b) * q, rim);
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
    return r > 0 && probe >= r - 1 ? fmaxf(h, fmaxf(r, upB[(int)x][(int)z])) : h;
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
/* two walkable layers per cell: the floor, and an upper deck if there is one */
static int layerAt(float x, float z, float y) { if (x < 0 || z < 0 || x >= G || z >= G) return 0; float r = roofH[(int)x][(int)z]; return r > 0 && y >= r - 1; }
static float floorL(int x, int z, int l) { return l ? fmaxf(roofH[x][z], upB[x][z]) : height[x][z]; }
static int openL(int x, int z, int l) { return l ? roofH[x][z] > 0 : (roofH[x][z] <= 0 || roofH[x][z] - height[x][z] >= 2); }
/* from cell (x,z) on layer l, which layer of (u,v) can be stepped onto with the shortest path? -1 if none */
static int reach(int x, int z, int l, int u, int v) {
    int best = -1;
    if (u < 0 || v < 0 || u >= G || v >= G) return -1;
    for (int k = 0; k < 2; k++)
        if (openL(u, v, k) && flow[k][u][v] && fabsf(floorL(u, v, k) - floorL(x, z, l)) <= 0.55f && (best < 0 || flow[k][u][v] < flow[best][u][v])) best = k;
    return best;
}
/* The whole map is flooded outwards from the player. A full flood in one go cost a visible hitch, so while
 * playing it is spread over several frames into a second buffer, and skipped while the player stays in one cell. */
static int pathQ[G * G * 2], pathHead, pathTail, pathCell = -1, (*pathTo)[G][G];
/* the station: cells the dead can walk to. Standing on a crate, a desk or a railing is no escape: they gather round it, climb and grab */
static unsigned char walkOk[2][G][G]; static int perch;
static void pathStart(float px, float py, float pz) {
    int sx = fminf(G - 1, fmaxf(0, px)), sz = fminf(G - 1, fmaxf(0, pz)), sl = layerAt(sx, sz, py), cell = (sx * G + sz) * 2 + sl;
    if (pathTo || cell == pathCell) return;
    pathTo = flow == flowBuf[0] ? flowBuf[1] : flowBuf[0]; pathCell = cell; pathHead = 0; pathTail = 1;
    memset(pathTo, 0, sizeof(flowBuf[0])); pathTo[sl][sx][sz] = 1; pathQ[0] = cell;
    perch = map == 19 && !walkOk[sl][sx][sz];
    if (perch) for (int a = -3; a <= 3; a++) for (int b = -3; b <= 3; b++) for (int k = 0; k < 2; k++) {
        int u = sx + a, v = sz + b; if (u < 1 || v < 1 || u >= G - 1 || v >= G - 1 || !walkOk[k][u][v] || pathTo[k][u][v] || fabsf(floorL(u, v, k) - py) > 2.4f) continue;
        pathTo[k][u][v] = 2; pathQ[pathTail++] = (u * G + v) * 2 + k; }
}
static void pathStep(int budget) {
    static const int d[4][2] = {{1,0},{-1,0},{0,1},{0,-1}};
    if (!pathTo) return;
    while (pathHead < pathTail && budget-- > 0) {
        int l = pathQ[pathHead] & 1, c = pathQ[pathHead++] / 2, x = c / G, z = c % G, n = pathTo[l][x][z] + 1; float h = floorL(x, z, l);
        for (int k = 0; k < hopN; k++) if (hop_[k].bx == x && hop_[k].bz == z && hop_[k].bl == l && !pathTo[hop_[k].al][hop_[k].ax][hop_[k].az]) {
            pathTo[hop_[k].al][hop_[k].ax][hop_[k].az] = n; pathQ[pathTail++] = (hop_[k].ax * G + hop_[k].az) * 2 + hop_[k].al; }
        for (int i = 0; i < 4; i++) {
            int a = x + d[i][0], b = z + d[i][1];
            if (a < 0 || b < 0 || a >= G || b >= G) continue;
            for (int k = 0; k < 2; k++) {
                if (pathTo[k][a][b] || !openL(a, b, k) || fabsf(floorL(a, b, k) - h) > 0.55f) continue;
                pathTo[k][a][b] = n; pathQ[pathTail++] = (a * G + b) * 2 + k;
            }
        }
    }
    if (pathHead >= pathTail) { flow = pathTo; pathTo = NULL; }
}
static void pathfind(float px, float py, float pz) { pathTo = NULL; pathCell = -1; pathStart(px, py, pz); pathStep(1 << 30); }      /* all at once */
static int clearLine(float x, float z, float tx, float tz) {   /* can walk straight there? */
    float dx = tx - x, dz = tz - z, d = sqrtf(dx * dx + dz * dz);
    if (d > 45 || d < 0.01f) return d < 0.01f;
    float nx = -dz / d * 0.35f, nz = dx / d * 0.35f;
    for (int side = -1; side <= 1; side += 2) {
        float last = -99, keep = probe;
        for (float t = 0; t <= d; t += 0.5f) {
            if (last > -99) probe = last;
            float h = floorAt(x + dx * t / d + nx * side, z + dz * t / d + nz * side);
            if (last > -99 && h - last > 0.55f) { probe = keep; return 0; }
            if (last > -99 && last - h > 1.2f) { probe = keep; return 0; }
            last = h;
        }
        probe = keep;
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
    for (; *t; t++, x += 4 * s) {
        const char *k = strchr(fontKeys, *t);
        if (!k) continue;
        for (int i = 0; i < 15; i++)
            if (fontBits[k - fontKeys] >> (14 - i) & 1) rect(x + (i % 3) * s, y + (i / 3) * s, s, s, c);
    }
}
static void number(float x, float y, float s, int v, unsigned c) {
    char t[12]; int i = 11; t[11] = 0;
    do { t[--i] = '0' + v % 10; v /= 10; } while (v);
    text(x, y, s, t + i, c);
}

typedef struct { float x, z, yaw, t, hit, atk, die, y; int hp; float tx, tz; int kind, counted; float lx, lz, check, strict; int stuck; float rise, leap, lvx, lvz; int bit; float air, vy; /* kind: 0 walker 1 runner 2 brute */ } Zombie;
static Zombie zed[MAXZ];

static int mannequin;
static int blocky;                      /* character style: 0 realistic, 1 blocky */
static int bikini;                      /* club swimwear (adult dancers) */
static float dance;                     /* raises arms for clubbers */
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
#ifndef BAKE
#include "cats.h"
#endif
/* who wears what: odd numbers are men; some of the women wear business suits */
static int suited(int i) { return !(i & 1) && !bikini && !mannequin && (dance != 0 || (i / 2) % 4 == 1 || (i / 2) % 4 == 2); }
static unsigned womanHair(int i) {
    static const unsigned h[6] = {RGB(250,215,120), RGB(95,58,38), RGB(255,232,165), RGB(62,38,30), RGB(215,170,90), RGB(130,78,45)};
    return h[(i / 2) % 6];
}
/* chunky block-figure style */
static void blockyZombie(const Zombie *e, int i) {
    static const unsigned tops[4] = {RGB(255,90,160), RGB(245,245,248), RGB(150,100,230), RGB(70,180,225)};
    int man = i & 1, k = i / 2, suit = suited(i) || man;
    unsigned skin = RGB(248,208,180), hair = man ? RGB(52,36,32) : womanHair(i), black = RGB(30,30,40), white = RGB(245,245,250);
    unsigned wear = suit ? (man && k % 2 ? RGB(40,55,100) : black) : tops[k % 4];
    unsigned legs = suit ? shade(wear, 0.85f) : (bikini ? skin : (k & 1 ? RGB(70,100,165) : black));
    if (bikini) wear = tops[k % 4];
    if (e->hit > 0) skin = wear = legs = hair = white;
    float w = sinf(e->t * 7), b = e->kind == 2 ? 1.3f : 1;
    model(e->x, e->z, e->yaw); oy = e->y;
    tall = (e->kind == 2 ? 1.22f : 1) * (e->hp > 0 ? 1 : fmaxf(0.08f, (e->die - DIE + 0.6f) / 0.6f));
    for (int s = -1; s <= 1; s += 2) {
        box(s * 0.11f * b, 0.5f, w * s * 0.09f, 0.095f * b, 0.45f, 0.1f, legs);
        box(s * 0.11f * b, 0.05f, w * s * 0.14f + 0.03f, 0.1f * b, 0.055f, 0.14f, man ? RGB(70,42,30) : black);
        float ay = 1.4f + (dance ? dance * 0.3f : w * s * 0.04f);
        box(s * 0.33f * b, ay, 0.22f, 0.075f, 0.075f, 0.27f, suit ? wear : skin);
        box(s * 0.33f * b, ay, 0.55f, 0.07f, 0.07f, 0.065f, skin);
    }
    box(0, 1.0f, 0, (man ? 0.22f : 0.19f) * b, 0.07f, 0.12f, legs);
    if (bikini) { box(0, 1.16f, 0, 0.17f, 0.1f, 0.11f, skin); box(0, 1.38f, 0, 0.23f, 0.12f, 0.13f, wear); box(0, 1.52f, 0, 0.23f, 0.025f, 0.12f, skin); }
    else box(0, 1.29f, 0, (man ? 0.25f : 0.22f) * b, 0.24f, 0.13f * b, wear);
    if (suit) {
        box(0, 1.4f, 0.135f * b, 0.055f, 0.125f, 0.006f, white);
        if (man) box(0, 1.37f, 0.143f * b, 0.02f, 0.1f, 0.004f, RGB(180,30,55));
        for (int s = -1; s <= 1; s += 2) box(s * 0.08f, 1.43f, 0.142f * b, 0.025f, 0.095f, 0.004f, shade(wear, 1.5f));
    }
    box(0, 1.775f, 0.03f, 0.22f, 0.22f, 0.2f, skin);                                      /* head */
    {   float p[3] = {-0.22f, 1.555f, 0.231f}, q[3] = {0.22f, 1.555f, 0.231f}, r[3] = {0.22f, 1.995f, 0.231f}, t[3] = {-0.22f, 1.995f, 0.231f};
        quad(p, q, r, t, e->hit > 0 ? white : RGB(245,200,172));    /* evenly lit face */
    }
    box(0, 2.01f, 0.01f, 0.245f, 0.06f, 0.23f, hair);
    box(0, man ? 1.87f : 1.66f, -0.2f, 0.245f, man ? 0.14f : 0.36f, 0.06f, hair);
    if (!man) for (int s = -1; s <= 1; s += 2) box(s * 0.235f, 1.72f, 0.02f, 0.03f, 0.3f, 0.19f, hair);
    box(man ? 0 : -0.08f, 1.955f, 0.235f, man ? 0.23f : 0.15f, 0.035f, 0.012f, hair);     /* fringe */
    if (suit) {                                                                          /* black shades */
        box(0, 1.815f, 0.236f, 0.185f, 0.012f, 0.008f, black);
        for (int s = -1; s <= 1; s += 2) { box(s * 0.095f, 1.795f, 0.24f, 0.075f, 0.042f, 0.008f, black); box(s * 0.095f - 0.03f, 1.812f, 0.25f, 0.018f, 0.009f, 0.002f, RGB(160,190,230)); }
    } else for (int s = -1; s <= 1; s += 2) {
        box(s * 0.09f, 1.8f, 0.236f, 0.038f, 0.05f, 0.006f, black);
        box(s * 0.09f - 0.014f, 1.825f, 0.244f, 0.012f, 0.012f, 0.002f, white);
        if (!man) box(s * 0.11f, 1.862f, 0.237f, 0.055f, 0.009f, 0.005f, black);          /* lashes */
    }
    if (!man) for (int s = -1; s <= 1; s += 2) box(s * 0.15f, 1.72f, 0.234f, 0.032f, 0.016f, 0.003f, RGB(245,150,150));
    box(0, 1.665f, 0.236f, 0.06f, 0.018f, 0.006f, man ? RGB(120,60,55) : RGB(210,55,90));
    box(0.04f, 1.635f, 0.238f, 0.012f, 0.026f, 0.004f, RGB(150,15,25));
    tall = 1;
}
static void sway(const Zombie *e, int i, float *lean, float *roll);
static void zombie(const Zombie *e, int i) {
    if (blocky) { blockyZombie(e, i); return; }
    int look = mannequin ? i % HUMANS : HUMANS + (i * 5 + i / 8) % (LOOKS - HUMANS);
    float dx = e->x - camX, dz = e->z - camZ_;
    Actor *a = addActor(look, e->x, e->y, e->z, e->yaw, dx * dx + dz * dz);
    float w = sinf(e->t * 7);
    a->legs = w * 27;
    a->armL = dance ? 120 + dance * 40 : 78 + w * 7;
    a->armR = dance ? 150 - dance * 45 : (i % 3 ? 66 - w * 7 : 22 - w * 25);
    a->spread = dance ? 18 + dance * 8 : 3;
    a->y += fabsf(sinf(e->t * 7)) * 0.025f;
    a->scale = e->kind == 2 ? 1.22f : (looks[look].man ? 1.03f : 1.0f);
    sway(e, i, &a->lean, &a->roll);
    a->flash = e->hit > 0;
    if (e->hp <= 0) { a->fall = 88 * fminf(1, (DIE - e->die) / 0.45f); a->y = e->y - fmaxf(0, 0.8f - e->die) * 0.7f; a->armL = a->armR = 40; a->legs = 6; }
    else if (e->rise > 0) { float k = e->rise / RISE; a->y = e->y - 1.9f * k; a->armL = 150; a->armR = 130 + 25 * sinf(e->t * 9); a->legs = 0; }
}

/* ---------- Rounds and zombie behaviour ---------- */
static int wave = 1, left, lastOne;
static float spawnT;
static int roundSize(int w) { int n = 6 + (w - 1) * 3 + (w - 1) * (w - 1) / 2; return n > 90 ? 90 : n; }      /* 6, 9, 14, 19, 26, 33 ... */
static int roundCap(int w) { int c = 5 + w * 2; return c > 26 ? 26 : c; }
static float roundGap(int w) { return w == 1 ? 2.0f : fmaxf(0.25f, 1.5f - w * 0.14f); }
static float roundSpeed(int w) { return fminf(5.6f, 1.75f + (w - 1) * 0.45f); }

/* pick a clear, reachable spot away from the player; returns 0 if none found this frame */
static float spawnY;
static float seeX, seeY, seeZ, seeYaw;          /* where the player stands and looks */
static int inSight(float x, float z, float y) {
    float dx = x - seeX, dz = z - seeZ, d = sqrtf(dx * dx + dz * dz), eye = seeY + 1.7f; if (d < 1) return 1;
    if ((dx * sinf(seeYaw) + dz * cosf(seeYaw)) / d < 0.42f) return 0;                                       /* well outside the screen */
    for (float t = 1; t < d; t += 0.7f) { int i = seeX + dx * t / d, j = seeZ + dz * t / d; float h = eye + (y + 1.6f - eye) * t / d, r = roofH[i][j];
        if (height[i][j] > h && !(pane[i][j] & 1)) return 0; if (r > 0 && ((eye > r) != (y + 1.6f > r)) && fabsf(h - r) < 0.35f) return 0; if (r > 0 && h > r && upB[i][j] > h && !(pane[i][j] & 2)) return 0; }
    return 1;
}
static int spawnSpot(float px, float pz, float *x, float *z) {
    float nearest = map ? 12 : 18;
    if (map == 19) for (int k = 0; k < 40; k++) {         /* out of the snow at the edges, the vents and the back rooms, and never where you are looking */
        const float *p = arrive[rand() % 13]; float a = p[0] + frand(1.6f), b = p[1] + frand(1.6f), d = (a - px) * (a - px) + (b - pz) * (b - pz);
        if (d < 15 * 15 || (k < 26 && d > 52 * 52) || !flow[0][(int)a][(int)b]) continue; probe = 0; if (fabsf(under(a, b)) > 0.05f || inSight(a, b, 0)) continue;
        *x = a; *z = b; spawnY = 0; return 1;
    }
    for (int k = 0; k < 60; k++) {
        float a = 2 + rand() % 140 + 0.5f, b = 2 + rand() % 140 + 0.5f;
        float d = (a - px) * (a - px) + (b - pz) * (b - pz);
        if (d < nearest * nearest || d > (k < 40 ? 38 * 38 : 70 * 70)) continue;
        int l = map == 5 ? rand() & 1 : 0;                                     /* the yacht has rooms on three levels */
        float y = l ? roofH[(int)a][(int)b] : (map == 5 ? height[(int)a][(int)b] : 0);
        if (l && y <= 0) continue;
        if (map == 5 && y > -2.9f && fabsf(y) > 0.05f && fabsf(y - 3.2f) > 0.05f) continue;
        probe = y;
        if (!flow[l][(int)a][(int)b] || (map != 14 && fabsf(under(a, b) - y) > 0.05f) || onLava(a, b)) continue;
        if ((map == 19 || map == 1) && k < 50 && inSight(a, b, y)) continue;
        *x = a; *z = b; spawnY = map == 14 ? under(a, b) : y;
        return 1;
    }
    return 0;
}
/* next cell along the path, never cutting a corner; 0 if this cell has no path */
static int flowNext(float x, float z, float y, float *tx, float *tz) {
    int cx = x, cz = z;
    if (cx < 1 || cz < 1 || cx >= G - 1 || cz >= G - 1) return 0;
    int cl = layerAt(x, z, y), bx = cx, bz = cz, best = flow[cl][cx][cz] ? flow[cl][cx][cz] : 1 << 30;
    const int d[4][2] = {{1,0},{-1,0},{0,1},{0,-1}};
    for (int i = 0; i < 4; i++) {
        int u = cx + d[i][0], v = cz + d[i][1], k = reach(cx, cz, cl, u, v);
        if (k >= 0 && flow[k][u][v] < best) { best = flow[k][u][v]; bx = u; bz = v; }
    }
    if (bx == cx && bz == cz) return 0;
    *tx = bx + 0.5f; *tz = bz + 0.5f;
    if ((bx != cx && fabsf(z - (cz + 0.5f)) > 0.19f) || (bz != cz && fabsf(x - (cx + 0.5f)) > 0.19f)) {
        *tx = cx + 0.5f; *tz = cz + 0.5f;                       /* line up in the middle of this cell first */
    }
    return 1;
}
static float biteX, biteZ;
#ifdef BAKE
#define LEAP 1
#define LEAP_UP 1
#endif
enum { L_GROAN1, L_GROAN2, L_GROAN3, L_GROAN4, L_BITE, L_START, L_END, L_GRAB, L_CRATE, L_HEART, L_SPLAT, L_KNIFE, L_BUY, L_DOWN, L_HISS, L_YOWL, L_BOING, L_FOAM, L_COUNT };
static void playl(int id, float vol);
/* moves, spawns and attacks; returns damage done to the player this frame */
static void emit(float x, float y, float z, int n, float spd, unsigned c, float grav, float life, float size);
static float zombiesUpdate(float px, float py, float pz, float dt, int frame, int canBite, int *aliveOut) {
    int alive = 0, standing = 0; seeX = px; seeY = py; seeZ = pz;
    float bitten = 0;
    for (int i = 0; i < MAXZ; i++) standing += zed[i].hp > 0;
    lastOne = left == 0 && standing == 1;
    spawnT -= dt;
    for (int i = 0; i < MAXZ; i++) {
        Zombie *e = &zed[i];
        if (e->hp <= 0) {
            e->die -= dt;
            if (e->die > 0) continue;
            if (left > 0 && spawnT <= 0 && standing < roundCap(wave)) {
                float x, z;
                if (!spawnSpot(px, pz, &x, &z)) continue;
                memset(e, 0, sizeof(*e));
                e->x = x; e->z = z; e->y = spawnY; e->kind = wave > 3 && rand() % 9 == 0 ? 2 : (wave > 1 && rand() % 4 == 0 ? 1 : 0);
                e->hp = e->kind == 2 ? 3 * (4 + wave) : (e->kind == 1 ? 2 + wave / 2 : 3 + wave);
                e->tx = px; e->tz = pz; e->atk = 0.5f; e->lx = x; e->lz = z;
                e->t = rand() % 100; e->rise = RISE; left--; standing++; spawnT = roundGap(wave);
            }
            continue;
        }
        alive++;
        if (e->rise > 0) {                                                   /* clawing its way out */
            e->rise -= dt; e->t += dt; e->lx = e->x; e->lz = e->z; e->yaw = atan2f(px - e->x, pz - e->z);
            if ((frame + i) % 5 == 0) emit(e->x, e->y + 0.1f, e->z, 3, 1.6f, RGB(70,54,46), 5, 0.6f, 0.07f);
            continue;
        }
        if (e->air > 0) {                                                    /* between one trampoline and the next */
            e->air -= dt; e->t += dt; e->hit -= dt; e->atk -= dt; e->x += e->lvx * dt; e->z += e->lvz * dt; e->y += e->vy * dt; e->vy -= 13 * dt; e->yaw = atan2f(e->lvx, e->lvz); e->lx = e->x; e->lz = e->z; e->check = 0;
            if (e->air <= 0) { probe = e->y + 0.6f; float f = under(e->x, e->z); if (f < 50) e->y = f; if (tramp[(int)e->x][(int)e->z]) playl(tramp[(int)e->x][(int)e->z] & T_FOAM ? L_FOAM : L_BOING, 0.25f); }
            continue;
        }
        if (hopN && e->x > 0) {
            int cx = e->x, cz = e->z, cl = layerAt(e->x, e->z, e->y);
            for (int k = 0; k < hopN; k++) if (cl == hop_[k].al && fabsf(hop_[k].ax + 0.5f - e->x) < 0.8f && fabsf(hop_[k].az + 0.5f - e->z) < 0.8f && flow[hop_[k].bl][hop_[k].bx][hop_[k].bz] && flow[hop_[k].al][hop_[k].ax][hop_[k].az] == flow[hop_[k].bl][hop_[k].bx][hop_[k].bz] + 1 && flow[cl][cx][cz] >= flow[hop_[k].al][hop_[k].ax][hop_[k].az]) {
                float to = floorL(hop_[k].bx, hop_[k].bz, hop_[k].bl), top = fmaxf(to, e->y) + 1.2f, up = sqrtf(26 * (top - e->y)), T_ = up / 13 + sqrtf((top - to) / 6.5f);
                e->air = T_; e->vy = up; e->lvx = (hop_[k].bx + 0.5f - e->x) / T_; e->lvz = (hop_[k].bz + 0.5f - e->z) / T_; e->strict = 0; e->stuck = 0; playl(L_BOING, 0.3f); break;
            }
            if (e->air > 0) continue;
        }
        probe = e->y;
        e->y += (under(e->x, e->z) - e->y) * fminf(1, dt * (tramp[(int)fmaxf(0, e->x)][(int)e->z] & T_FOAM ? 4 : 12));
        e->t += dt; e->hit -= dt; e->atk -= dt; e->strict -= dt;
        float tx = e->tx, tz = e->tz, dx = px - e->x, dz = pz - e->z;
        float dist = sqrtf(dx * dx + dz * dz) + 0.001f;
        probe = e->y;

        /* stuck? follow the path cell by cell; still stuck, come back somewhere better */
        if ((e->check += dt) >= 0.8f) {
            float moved = (e->x - e->lx) * (e->x - e->lx) + (e->z - e->lz) * (e->z - e->lz);
            int pathless = e->x < 0 || !flow[layerAt(e->x, e->z, e->y)][(int)e->x][(int)e->z];        /* the beach lies outside the grid */
            if ((dist > 3 || fabsf(py - e->y) > 1.5f) && (moved < 0.5f || pathless)) { e->stuck++; e->strict = 4; }
            else if (e->strict <= 0) e->stuck = 0;
            e->check = 0; e->lx = e->x; e->lz = e->z;
            float x, z;
            if ((e->stuck >= 4 || dist > 75) && spawnSpot(px, pz, &x, &z)) {
                e->x = e->lx = x; e->z = e->lz = z; e->y = probe = spawnY; e->stuck = 0; e->strict = 0; e->tx = px; e->tz = pz;
                continue;
            }
        }
        if (e->strict > 0 && flowNext(e->x, e->z, e->y, &tx, &tz)) {
            e->tx = tx; e->tz = tz;
        } else if ((frame + i) % 6 == 0) {          /* re-plan a few times a second */
            tx = px; tz = pz;
            float side = (i % 5 - 2) * fminf(4, dist * 0.25f);             /* fan out to surround */
            float ox2 = px - dz / dist * side, oz2 = pz + dx / dist * side;
            int level = fabsf(py - e->y) < 1.2f;
            if (level && dist > 5 && clearLine(e->x, e->z, ox2, oz2)) { tx = ox2; tz = oz2; }
            else if ((!level || !clearLine(e->x, e->z, px, pz)) && e->x >= 0 && flow[layerAt(e->x, e->z, e->y)][(int)e->x][(int)e->z]) {
                int cx = e->x, cz = e->z, cl = layerAt(e->x, e->z, e->y);      /* walk the path ahead, aim at the furthest visible cell */
                for (int n = 0; n < 12; n++) {
                    int bx = cx, bz = cz, bl = cl;
                    for (int a = -1; a <= 1; a++)
                        for (int c = -1; c <= 1; c++) {
                            int u = cx + a, v = cz + c, k = reach(cx, cz, cl, u, v);
                            if (k < 0 || flow[k][u][v] >= flow[bl][bx][bz]) continue;
                            if (a && c && (reach(cx, cz, cl, u, cz) < 0 || reach(cx, cz, cl, cx, v) < 0)) continue;
                            bx = u; bz = v; bl = k;
                        }
                    if (bx == cx && bz == cz && bl == cl) break;
                    cx = bx; cz = bz; cl = bl;
                    if (n < 2 || clearLine(e->x, e->z, cx + 0.5f, cz + 0.5f)) { tx = cx + 0.5f; tz = cz + 0.5f; }
                }
            }
            e->tx = tx; e->tz = tz;
        }
        if (dist < 2.5f && fabsf(py - e->y) < 1) { tx = px; tz = pz; }
        float mx = tx - e->x, mz = tz - e->z, ml = sqrtf(mx * mx + mz * mz) + 0.001f;
        float reachT = ml; mx /= ml; mz /= ml;
        if (e->strict <= 0)
            for (int j = 0; j < MAXZ; j++) {                              /* don't stack up */
                float ax = e->x - zed[j].x, az = e->z - zed[j].z, q = ax * ax + az * az;
                if (j != i && zed[j].hp > 0 && q < 2.2f && q > 0.001f) { mx += ax / q * 0.45f; mz += az / q * 0.45f; }
            }
        float turn = atan2f(mx, mz) - e->yaw;
        while (turn > PI) turn -= 2 * PI;
        while (turn < -PI) turn += 2 * PI;
        e->yaw += turn * fminf(1, dt * (e->strict > 0 ? 20 : 9));
        float v = roundSpeed(wave) * (0.82f + (i * 5 % 7) * 0.06f) * (e->kind == 1 ? 1.3f : (e->kind == 2 ? 0.85f : 1));
        v = fminf(v, 6.2f);
        if (lastOne) v = fmaxf(v, 3.4f);                     /* the straggler sprints */
        if (map == 1 && e->x > 0 && (tramp[(int)e->x][(int)e->z] & T_FOAM) && e->y < -0.2f) v *= 0.55f;      /* wading through foam */
        float s = v * dt;
        if (e->strict > 0) s = fminf(s, reachT);
        if (map == 3 && e->leap > 0) {                       /* a cat in mid-pounce goes where it was aimed, so you can step aside */
            e->leap -= dt; e->yaw = atan2f(e->lvx, e->lvz);
            if (e->leap < LEAP - LEAP_UP && dist * dist > 1.0f) walk(&e->x, &e->z, e->y, e->lvx * dt, e->lvz * dt);
            if (e->leap < LEAP - LEAP_UP && canBite && e->atk <= 0 && dist * dist < 1.5f && fabsf(py - e->y) < 1) { bitten += e->kind == 2 ? 42 : (wave < 4 ? 22 : 30); e->atk = 0.9f; e->bit = 0; biteX = e->x; biteZ = e->z; }
            if (e->leap <= 0) { e->atk = fmaxf(e->atk, 0.35f); e->bit = 0; e->leap = -2.5f - rand() % 30 * 0.1f; }
            continue;
        }
        if (map == 3 && e->leap < 0) e->leap = fminf(0, e->leap + dt);
        if (map == 3 && e->leap == 0 && e->strict <= 0 && dist > 2.6f && dist < 5.2f && fabsf(py - e->y) < 1.3f && (frame + i) % 9 == 0 && rand() % 3 == 0 && clearLine(e->x, e->z, px, pz)) {
            float q = fminf(8.5f, (dist - 0.5f) / (LEAP - LEAP_UP)); e->leap = LEAP; e->lvx = dx / dist * q; e->lvz = dz / dist * q; if (rand() % 2) playl(L_HISS, fminf(0.8f, 2.4f / dist)); }
        int climb = perch && dist < 4.6f && fabsf(py - e->y) < 2.5f;
        if (climb && dist * dist > 0.8f) { tx = px; tz = pz; e->yaw = atan2f(dx, dz); walk(&e->x, &e->z, e->y + 1.1f, dx / dist * s, dz / dist * s); }
        if (climb && dist * dist > 1.4f) { }
        else if (dist * dist > 1.4f || fabsf(py - e->y) >= (map == 19 ? 2.3f : 1)) {
            float yaw_ = e->strict > 0 ? atan2f(mx, mz) : e->yaw;
            walk(&e->x, &e->z, e->y, sinf(yaw_) * s, cosf(yaw_) * s);
        } else if (canBite && e->atk <= 0) {
            bitten += e->kind == 2 ? 42 : (wave < 4 ? 22 : 30);
            e->atk = 0.9f; e->bit = 1; biteX = e->x; biteZ = e->z;
        }
    }
    *aliveOut = alive;
    return bitten;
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
    static const int crowd_[7] = {9, 5, 3, 8, 0, 1, 2};
    for (int i = 0; i < 7; i++) {
        float x = clubX + c[i].x, z = clubZ + c[i].z, d = 0.5f + 0.5f * sinf(t * 2 * PI * 2.217f + i);
        if (blocky) {
            Zombie e = {x, z, c[i].yaw, t * 0.6f + i, 0, 0, 0, 0, 1};
            dance = d; e.y = d * 0.06f; zombie(&e, c[i].who); dance = 0;
            continue;
        }
        Actor *a = addActor(crowd_[i], x, d * 0.05f, z, c[i].yaw + sinf(t * 2 + i) * 0.35f, d2);
        a->armL = 55 + 95 * d; a->armR = 150 - 90 * d; a->spread = 14 + 12 * d; a->legs = sinf(t * 2 * PI * 1.108f + i) * 9;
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
            if (e->hp <= 0) { e->die = DIE; points += 60; }
        }
    }
    return points;
}

/* ---------- Gun skins: each face is split into small shimmering facets ---------- */
static int skin;                        /* 0 steel, 1 gold, 2 diamond */
#define GUNS 6                          /* 5 is the pistol */
static int upg[GUNS];
static int near_forge(float x, float z) { return (x - forgeX) * (x - forgeX) + (z - forgeZ) * (z - forgeZ) < 9; }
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

/* ---------- Map picker with a picture for every map ---------- */
#define MAPS 20
static const int ids[MAPS] = {0,5,17,14,19,15,4,18,16,2,11,12,13,9,1,3,7,8,10,6};      /* the picker's order; tools/art/cards.py has the same */
static const char *mapName[MAPS] = {"MIAMI","YACHT","SPLASH STREET","FROSTLINE","LAST SIGNAL","SKYLINE","ICE RINK","NEON ALLEY","ZOMBIE","EMBERTON","TERMINUS",
    "DUSTWATER","DERRICK","FESTIVAL","TRAMPOLINE","CATS","ROLLER","TOYS","CANDY","PINBALL"};
static void tri2(float ax, float ay, float bx, float by, float cx, float cy, unsigned c) { add(ax, ay, 0, c); add(bx, by, 0, c); add(cx, cy, 0, c); }
static void dot(float x, float y, float r, unsigned c) {
    for (int i = 0; i < 10; i++) { float a = i * PI / 5, b = a + PI / 5; tri2(x, y, x + cosf(a) * r, y + sinf(a) * r, x + cosf(b) * r, y + sinf(b) * r, c); }
}
static void disk(float x, float y, float r, unsigned c) {        /* smooth: one fan, nothing overlaps */
    for (int i = 0; i < 40; i++) { float a = i * PI / 20, b = a + PI / 20; tri2(x, y, x + cosf(a) * r, y + sinf(a) * r, x + cosf(b) * r, y + sinf(b) * r, c); }
}
static int rowStep(int pick) { return pick < 10 ? (pick + 10 < MAPS ? 10 : MAPS - 1 - pick) : MAPS - 10; }      /* to the card above or below */
static void drawMenu(int pick) {                       /* only seen if the picture sheet is missing */
    text(174, 24, 12, "MIAMI BY DEAD", RGB(240,142,62));
    rect(0, 352, 960, 192, RGBA(17,22,27,225));
    text(480 - (strlen(mapName[pick]) * 24 - 6) / 2.0f, 380, 6, mapName[pick], RGB(236,236,230));
    text(300, 450, 4, "PRESS START OR X TO PLAY", RGB(236,236,230));
}
/* ---------- Game ---------- */
#ifdef BAKE
#define bakedTint(...) ((void)0)
#endif
#include "undead.h"
#ifndef BAKE
#include "vita.h"
#include "extras.h"
#include "parkplay.h"
#endif
#ifndef BAKE
int main(void) {
    vglInitExtended(0x100000, 960, 544, 0x1000000, SCE_GXM_MULTISAMPLE_4X);
    sceCtrlSetSamplingMode(SCE_CTRL_MODE_ANALOG);

    fullSpeed(); unsigned boot = msNow();
    saveRead(); skin = sav.skin; blocky = sav.blocky; mirrorOn = sav.mirror & 1; bkDetail = !(sav.mirror & 2); hiscore = sav.pinball; vitaStart(); frameLock(sav.steady);
    makeAllSound(); ambP = ambS; voicesLoad();
    SceUID th = sceKernelCreateThread("audio", audioThread, 0x10000100, 0x10000, 0, 0, NULL);
    sceKernelStartThread(th, 0, NULL);
    int gun = 0, paused = 0, choice = 0, mags[GUNS], res[GUNS];
    float hitX = 0, hitZ = 0, hitT = 0;     /* where the last damage came from */
    int sprinting = 0;
    float shield = 0, gx3 = 0, gy3 = 0, gz3 = 0, vx3 = 0, vy3 = 0, vz3 = 0, fuse = 0;
    float ride = 0; int up = 0, at = -1;
    int fly = 0; float hx = -7, hy = 0, hz = 60, hyaw = 0, rotor = 0, bombT = 0;
    int carFP = 0, fov = sav.fov; float lookA = 0, lookP = 0, moveA = 0;
    int pn = 0, gear = 1, riding = 0, chair = 0; int streak = 0, strikes = 0; float strikeT = 0, banner = 0, showT = 0; float svx = 0, svz = 0, svy = 0, spin = 0;
    int meds = 1, nades = 2, near = -1, lastWave = 1, nearBar = -1, kills = 0;
    float calm = 0, showWave = 4.5f, knifeT = 0, groanT = 2, beatT = 0;
    GLuint vbo;
    glGenBuffers(1, &vbo);
    buildPeople();
    bakedInit(); menuInit();
    if (!menuOn) load(0, vbo);              /* no menu pictures: show the real map instead */
    tm.boot = msNow() - boot;
    
    int menu = 1, pick = 0, drive = -1;
    const GLfloat fog[4] = {0.75f, 0.32f, 0.55f, 1};
    glFogi(GL_FOG_MODE, GL_EXP2);
    glFogf(GL_FOG_DENSITY, 0.011f);
    glFogfv(GL_FOG_COLOR, fog);
    static const GLfloat fogs[20][4] = {{0.97f,0.67f,0.49f,1},
        {0.18f,0.16f,0.27f,1},
        {0.81f,0.63f,0.44f,1},
        {1.00f,0.78f,0.59f,1},
        {0.07f,0.08f,0.12f,1},
        {0.78f,0.93f,1.00f,1},
        {0.31f,0.12f,0.43f,1},
        {0.43f,0.16f,0.43f,1},
        {1.00f,0.88f,0.75f,1},
        {0.98f,0.51f,0.43f,1},
        {1.00f,0.78f,0.88f,1},
        {0.71f,0.73f,0.75f,1},
        {0.87f,0.79f,0.67f,1},
        {0.89f,0.55f,0.32f,1},
        {0.76f,0.82f,0.87f,1},
        {0.88f,0.68f,0.57f,1},
        {0.33f,0.43f,0.38f,1},
        {0.54f,0.57f,0.60f,1},
        {0.27f,0.12f,0.35f,1},
        {0.66f,0.74f,0.84f,1}};

    float px = 52, pz = 52, py = 0, vy = 0, yaw = 0, pitch = 0, health, hurt, cool, reload;
    float recoil = 0, marker = 0, bob = 0;
    int score, frame = 0, dead = 0, restart = 1, restarted = 0;
    unsigned prev = 0;
    float fps = 60;
    SceUInt64 last = sceKernelGetProcessTimeWide();

    for (;;) {
        if (menu && menuOn) {                   /* the map picker shows pictures, so flicking through it costs nothing */
            SceCtrlData p; sceCtrlPeekBufferPositive(0, &p, 1); unsigned h = p.buttons & ~prev; prev = p.buttons;
            SceUInt64 t = sceKernelGetProcessTimeWide(); float d = fminf((t - last) / 1000000.0f, 0.05f); last = t; clockT += d;
            int step = h & SCE_CTRL_RIGHT ? 1 : (h & SCE_CTRL_LEFT ? MAPS - 1 : (h & (SCE_CTRL_DOWN | SCE_CTRL_UP) ? rowStep(pick) : 0));
            int go = 0; vitaTouch(clockT);
            if (report) { if (h & (SCE_CTRL_CROSS | SCE_CTRL_CIRCLE | SCE_CTRL_START) || tapped) report = 0; step = 0; h = 0; tapped = 0; }
            if (tapped) { int t = cardAt(tapX, tapY); if (t == pick || (tapY < PICB && tapY >= 0)) go = 1; else if (t >= 0) { pick = t; play(S_CLICK); } }      /* tap a card to choose it; again, or the picture, to play */
            if (step) { pick = (pick + step) % MAPS; play(S_CLICK); }
            if (h & (SCE_CTRL_CROSS | SCE_CTRL_START)) go = 1;
            music = engVol = 0; fsong = -1; ambVol = 0.35f;
            menuDraw(pick, d, go && ids[pick] != loadedMap);
#ifdef PREVIEW
            PREVIEW(&px, &pz, &py, &yaw, &pitch, &menu, vbo);
#endif
            if (!go) continue;
            if (ids[pick] != loadedMap) load(ids[pick], vbo);
            menu = 0; restart = restarted = 1; last = sceKernelGetProcessTimeWide(); if (!speedT) repReset();
        }
        if (restart) {
            memset(zed, 0, sizeof(zed));
            px = startX; pz = startZ; drive = -1; health = 100; hurt = cool = reload = 0; spawnT = 3;
            for (int i = 0; i < chestN; i++) chest[i].open = chest[i].pot = 0;
            for (int i = 0; i < planeN; i++) {
                /* stampPlane removed */
                plane[i].x = plane[i].hx; plane[i].z = plane[i].hz; plane[i].h = PI / 2; plane[i].y = plane[i].v = 0;
                /* stampPlane removed */
            }
            streak = strikes = blood = 0; banner = 0; memset(upg, 0, sizeof(upg)); sprinting = 0; memset(part, 0, sizeof(part));
            riding = chair = 0; svx = svz = svy = 0;
            static int barsFor = -1; if (barsFor != loadN) { barsFor = loadN; unsigned t = msNow(); placeBars(); if (map == 19) { perch = 0; memset(walkOk, 1, sizeof(walkOk)); pathfind(startX, 0, startZ); for (int l = 0; l < 2; l++) for (int i = 0; i < G; i++) for (int j = 0; j < G; j++) walkOk[l][i][j] = flow[l][i][j] > 0; } tm.bars = msNow() - t; }
            memset(perk, 0, sizeof(perk)); memset(own, 0, sizeof(own)); if (sav.loaded || !fighting()) for (int i = 0; i < 5; i++) own[i] = 1; else own[5] = 1;
            memset(drop, 0, sizeof(drop)); heat = vice = 0; dropsLeft = 3; deadeye = cash = sayLeft = crateT = 0; calm = 0; crateMove(); knifeT = 0; kills = 0; showWave = 4.5f; if (fighting() && !menu) playl(L_START, 1);
            if (map == 99) { yaw = PI; pitch = 0; }
            fly = 0; hy = 0; hyaw = 0; ride = 0; shield = 0;
            hx = map == 0 ? -7 : -999; hz = map == 0 ? 60 : (map == 1 ? 94 : 103); meds = 1; nades = 2; fuse = boom = 0; py = 0; lastWave = 1; parkReset();
            mags[0] = 30; res[0] = 150; mags[5] = 12; res[5] = 84; mags[1] = 40; res[1] = 240; mags[2] = 100; res[2] = 300; mags[3] = 20; res[3] = 80; mags[4] = 1; res[4] = 6;
            gun = own[0] ? 0 : 5; paused = 0; hitT = 0; wave = 1; left = map == 6 || map == 9 ? 0 : roundSize(1); score = fighting() ? 500 : 0; dead = restart = 0;
            pathfind(px, py, pz); pinReset();
        }
        SceUInt64 now = sceKernelGetProcessTimeWide();
        float raw = (now - last) / 1000.0f, dt = evenStep(raw);
        if (!menu && !paused && !dead) repFrame(raw);
        mark(-1);
        last = now;
        clockT += dt;
        fps += (1000.0f / fmaxf(raw, 1) - fps) * 0.05f;
        quality = fminf(1, fmaxf(0.2f, quality + (fps < 27 ? -0.5f : (fps > 29 ? 0.15f : 0)) * dt));

        SceCtrlData pad;
        sceCtrlPeekBufferPositive(0, &pad, 1);
        unsigned hit = pad.buttons & ~prev;
        static int jumpLock; if (menu || paused || dead || restarted) { jumpLock = 1; restarted = 0; }      /* the X that starts or resumes the game is not a jump */
        vitaTouch(clockT); if (!paused && !dead && !menu && !speedT) hit |= tapButtons();
        if (paused || dead) music = 0;
        if (menu || paused || dead) ambVol = menu ? 0.35f : 0.2f;
        static int fsel;
        if (!menu && !paused && map != 9 && (hit & SCE_CTRL_SELECT)) { mirrorOn = !mirrorOn; play(S_CLICK); }
        if (!menu && !paused && map == 9 && (hit & (SCE_CTRL_SELECT | SCE_CTRL_RIGHT | SCE_CTRL_LEFT))) {
            fsel = (fsel + (hit & SCE_CTRL_LEFT ? 3 : 1)) % 4; hit &= ~(SCE_CTRL_LEFT | SCE_CTRL_RIGHT);
        }
        fsong = paused ? -1 : map == 9 ? fsel : map == 1 && !menu && !dead ? 1 : -1;      /* the park plays the bounciest record */
        if (map == 1 && fsong >= 0) music = 0;
        prev = pad.buttons;
        float lx = (pad.lx - 128) / 127.0f, ly = (pad.ly - 128) / 127.0f;
        float rx = (pad.rx - 128) / 127.0f, ry = (pad.ry - 128) / 127.0f;
        if (lx * lx + ly * ly < 0.05f) lx = ly = 0;
        if (fabsf(rx) < 0.18f) rx = 0;
        if (fabsf(ry) < 0.18f) ry = 0;
        int aim = drive < 0 && !fly && (pad.buttons & SCE_CTRL_LTRIGGER) != 0;
        int alive = 0;

        if (menu) {
            int step = hit & SCE_CTRL_RIGHT ? 1 : (hit & SCE_CTRL_LEFT ? MAPS - 1 : (hit & (SCE_CTRL_DOWN | SCE_CTRL_UP) ? rowStep(pick) : 0));
            static float settle;                          /* flick through the list freely; the map loads once you stop */
            if (step) { pick = (pick + step) % MAPS; settle = 0.2f; play(S_CLICK); }
            if (settle > 0 && ((settle -= dt) <= 0 || (hit & (SCE_CTRL_CROSS | SCE_CTRL_START)))) { settle = 0; if (ids[pick] != map) load(ids[pick], vbo); restart = 1; }
            if (hit & (SCE_CTRL_CROSS | SCE_CTRL_START)) { menu = 0; restart = 1; }
            music = engVol = 0;
        } else if (dead) {
            engVol = 0;
            if (hit & SCE_CTRL_START) restart = 1;
            if (hit & SCE_CTRL_CIRCLE) { menu = restart = 1; prev = pad.buttons; }
        } else if (speedT > 0) {                     /* speed test: the same turn on the spot among 24 of them, old drawing and new by turns */
            float t = BENCH_T - speedT; int leg = (int)(t / BENCH_LEG), step_ = frame++; float u = t - leg * BENCH_LEG;
            speedT -= dt; opt = leg & 1; repOn = u > 0.6f ? opt : -1; engVol = music = 0;
            px = startX; pz = startZ; probe = 0; py = under(px, pz); yaw = u * 2 * PI / BENCH_LEG; pitch = -0.04f; gun = 0; showWave = calm = 0; health = 100;
            for (int i = 0; i < 24; i++) { Zombie *e = &zed[i]; float d = 4 + i * 1.1f, o = i * 2.399f; e->x = fmaxf(1, fminf(142, px + sinf(o) * d)); e->z = fmaxf(1, fminf(142, pz + cosf(o) * d)); e->y = py; e->yaw = o + PI; e->hp = 5; e->t = u + i; e->rise = 0; }
            if (!opt) { if (step_ % 10 == 0) pathfind(px, py, pz); } else { pathStart(px + sinf(yaw) * 2, py, pz + cosf(yaw) * 2); pathStep(2600); }
            if (speedT <= 0 || (hit & SCE_CTRL_START)) { int done = speedT <= 0; speedT = 0; opt = 1; repOn = 2; memset(zed, 0, sizeof(zed)); menu = restart = 1; if (done) { benchMake(map); report = 1; } prev = pad.buttons; continue; }
        } else if (paused) {
            engVol = 0;
            if (report && (hit & (SCE_CTRL_CIRCLE | SCE_CTRL_START | SCE_CTRL_CROSS))) { report = 0; hit = 0; }
            if (tapped && !report && tapY >= PAUSEY && tapY < PAUSEY + ITEMS * PAUSEH) { choice = (tapY - PAUSEY) / PAUSEH; hit |= SCE_CTRL_CROSS; }
            if (hit & SCE_CTRL_UP) choice = (choice + ITEMS - 1) % ITEMS;
            if (hit & SCE_CTRL_DOWN) choice = (choice + 1) % ITEMS;
            int turn = hit & SCE_CTRL_LEFT ? -1 : (hit & (SCE_CTRL_RIGHT | SCE_CTRL_CROSS) ? 1 : 0);
            if (turn && choice == I_SKIN) skin = (skin + 3 + turn) % 3;
            if (turn && choice == I_BODY) blocky = !blocky;
            if (turn && choice == I_START) sav.loaded = !sav.loaded;
            if (turn && choice == I_RADAR) sav.round = !sav.round;
            if (turn && choice == I_FOV) fov = fov + turn * 4 > 96 ? 56 : (fov + turn * 4 < 56 ? 96 : fov + turn * 4);
            if (turn && choice == I_TILT) sav.tilt = (sav.tilt + 3 + turn) % 3;
            if (turn && choice == I_GRAPHICS) { int g = (2 - mirrorOn - bkDetail + 3 + turn) % 3; bkDetail = g < 2; mirrorOn = g < 1; }      /* best, faster, fastest */
            if (turn && choice == I_STEADY) { sav.steady = !sav.steady; frameLock(sav.steady); }
            if (hit & SCE_CTRL_START) paused = 0;
            if (hit & SCE_CTRL_CROSS) {
                if (choice == I_RESUME) paused = 0;
                else if (choice == I_AGAIN) { keepBest(map, wave, score); restart = 1; }
                else if (choice == I_MAPS) { keepBest(map, wave, score); menu = 1; paused = 0; restart = 1; }
                else if (choice == I_SPEED && map != 6 && map != 9) { keepBest(map, wave, score); paused = 0; restart = 1; speedT = BENCH_T; memset(rep, 0, sizeof(rep)); }
                else if (choice == I_REPORT) { report = 1; repMake(loadedMap, wave, quality); }
                else if (choice == I_QUIT) { keepBest(map, wave, score); break; }
            }
            sav.skin = skin; sav.blocky = blocky; sav.fov = fov; sav.mirror = mirrorOn | !bkDetail << 1; sav.pinball = hiscore;
            if (!paused && !menu) saveWrite();
        } else if (hit & SCE_CTRL_START) { paused = 1; choice = 0; }
        else if (map == 6) { pinUpdate(pad.buttons, hit, dt); music = engVol = 0; }
        else {
            /* look: squared response for fine aiming */
            if (drive >= 0 || (riding && gear == 3)) {        /* right stick looks around the cockpit */
                lookA += (-rx * 2.2f - lookA) * fminf(1, dt * 9); lookP += (-ry * 0.8f - lookP) * fminf(1, dt * 9);
                rx = ry = 0;
            } else lookA = lookP = 0;
            if (aim) tiltAim(&yaw, &pitch, dt);
            yaw -= rx * fabsf(rx) * (aim ? 1.4f : 3.2f) * dt;
            pitch = fminf(1.2f, fmaxf(-1.2f, pitch - ry * fabsf(ry) * (aim ? 1.0f : 2.2f) * dt));
            /* double flick the left stick forward to run; it holds until you let go of the stick */
            {
                static int rest = 1;
                static float lastFlick = -9, idle;
                if (ly > -0.35f) rest = 1;
                else if (rest && ly < -0.7f) {
                    rest = 0;
                    if (clockT - lastFlick < 0.4f) sprinting = 1;
                    lastFlick = clockT;
                }
                idle = lx == 0 && ly == 0 ? idle + dt : 0;
                if (idle > 0.2f || aim || drive >= 0 || fly) sprinting = 0;
            }
            float sp = (map == 1 && py < -0.3f ? 0.5f : 1) * (((pad.buttons & SCE_CTRL_CIRCLE) || sprinting) && !aim ? 8.0f : (aim ? 2.5f : 4.6f)) * (perk[P_COFFEE] ? 1.18f : 1) * (vice > 0 ? 1.15f : 1);
            float fx = sinf(yaw), fz = cosf(yaw);
            if (ride <= 0 && drive < 0 && !fly && !riding && !chair) {
                float mx = (-fx * ly - fz * lx) * sp, mz = (-fz * ly + fx * lx) * sp;
                static float gvx, gvz;
                if (map == 7 || map == 4) {                      /* roller skates: build speed, then glide */
                    float k = fminf(1, (fabsf(lx) + fabsf(ly) > 0 ? 1.8f : 0.5f) * (map == 4 ? 0.5f : 1) * dt), ox0 = px, oz0 = pz;
                    gvx += (mx * 1.35f - gvx) * k; gvz += (mz * 1.35f - gvz) * k;
                    walk(&px, &pz, py, gvx * dt, gvz * dt);
                    if (px == ox0) gvx *= -0.3f;                 /* bump off walls */
                    if (pz == oz0) gvz *= -0.3f;
                } else { gvx = gvz = 0; walk(&px, &pz, py, mx * dt, mz * dt); }
            }
            bob += (fabsf(lx) + fabsf(ly)) * sp * dt * 1.6f;
            if (map == 4) {
                skaterPlace(clockT);
                for (int i = 0; i < 12; i++) {
                    float dx = px - skater[i].x, dz = pz - skater[i].z, d = sqrtf(dx * dx + dz * dz);
                    if (d < 0.8f && d > 0.01f) walk(&px, &pz, py, dx / d * (0.8f - d), dz / d * (0.8f - d));
                }
            }
            probe = py;
            if (!(pad.buttons & SCE_CTRL_CROSS)) jumpLock = 0;         /* hold X to keep jumping */
            if (ride <= 0 && !fly && !riding && !chair && (pad.buttons & SCE_CTRL_CROSS) && !jumpLock && py <= under(px, pz) + 0.01f && !(map == 1 && onMat(px, pz, py))) vy = map == 2 ? 5.0f : 4.5f;
            if (map == 14 && vy <= 0 && py > under(px, pz) && py - under(px, pz) < 0.45f) { py = under(px, pz); vy = 0; }
            float fell = vy;
            vy -= (map == 2 ? 3.2f : 13) * dt; py += vy * dt;
            if (map == 1 && drive < 0) parkMove(&px, &pz, &py, &vy, fell, dt, pad.buttons & SCE_CTRL_CROSS && !jumpLock, hit & SCE_CTRL_CROSS, -fx * ly - fz * lx, -fz * ly + fx * lx);
            score += parkPay; parkPay = 0;
            if (py <= under(px, pz)) {
                py = under(px, pz); vy = 0;
            }
            banner -= dt;
            if (strikes > 0 && (strikeT -= dt) <= 0) {          /* airstrike walks forward */
                float d = 8 + (7 - strikes) * 3.5f, x = px + fx * d + frand(3), z = pz + fz * d + frand(3);
                score += pay(explode(x, floorAt(x, z) < 50 ? floorAt(x, z) + 0.3f : 0.3f, z, 6, 40));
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

            if (map == 14) {                                /* ride the gondola to the summit */
                if (chair) {
                    pz += 11 * dt; px = 87.5f; py = frostH(pz) + 3.6f; vy = 0;
                    if (pz >= 120) { chair = 0; px = 83; pz = 120; py = 21; }
                    hit &= ~(SCE_CTRL_SQUARE | SCE_CTRL_CROSS);
                } else if ((hit & SCE_CTRL_SQUARE) && drive < 0 && fabsf(px - 87.5f) < 3 && fabsf(pz - 40) < 3.5f) { chair = 1; hit &= ~SCE_CTRL_SQUARE; play(S_DING); }
            }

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
                static int bikeEngine = 0;
                if (bike && (hit & (SCE_CTRL_LEFT | SCE_CTRL_RIGHT))) { bikeEngine = (bikeEngine + (hit & SCE_CTRL_LEFT ? 2 : 1)) % 3; play(S_CLICK); }
                engType = bike ? bikeEngine + 1 : 0;
                if (hit & SCE_CTRL_TRIANGLE) carFP = !carFP;
                *v += gas * (gas * *v < 0 ? 28 : (bike ? 15 : 11)) * dt; *v *= 1 - (gas ? 0.25f : 1.2f) * dt - (drift ? 0.2f * dt : 0);
                *v = fminf(bike ? 27 : 22, fmaxf(-7, *v));
                *a -= lx * fminf(1, fabsf(*v) / 6) * (*v < 0 ? -1.8f : 1.8f) * (drift ? 1.6f : (bike ? 1.25f : 1)) * dt;
                moveA += remainderf(*a - moveA, 2 * PI) * fminf(1, dt * (drift ? 1.6f : 9));     /* grip */
                float nx = cars[drive].x + sinf(moveA) * *v * dt, nz = cars[drive].z + cosf(moveA) * *v * dt;
                if (bike) {
                    int bump = bikeMove(drive, sinf(moveA) * *v * dt, cosf(moveA) * *v * dt);
                    if (bump == 2) { *v *= -0.2f; moveA = *a; } else if (bump == 1) *v *= 1 - 1.5f * dt;
                } else if (carFree(nx, nz, *a) || !carFree(cars[drive].x, cars[drive].z, *a)) { cars[drive].x = nx; cars[drive].z = nz; } else { *v *= -0.25f; moveA = *a; }
                if (drift) emit(cars[drive].x - sinf(*a) * 1.6f, 0.2f, cars[drive].z - cosf(*a) * 1.6f, 3, 1.5f, RGB(200,190,220), -1, 0.6f, 0.14f);
                px = cars[drive].x; pz = cars[drive].z; py = bike ? bikeY[drive] : 0; vy = 0; yaw = *a; pitch = 0;
                engHz = 42 + fabsf(*v) * 2.4f + fmodf(fabsf(*v), 7.5f) * 8 + fabsf(gas) * 10; engVol = 0.55f + 0.3f * fabsf(gas);
                if (bike) {                                   /* five gears: revs climb, snap down, climb again */
                    static const float top[6] = {0, 6, 10.5f, 15.5f, 21, 28};
                    static int gr = 1; static float cutT, rpm = 1800;
                    float sp = fabsf(*v);
                    if (gr < 5 && sp > top[gr]) { gr++; cutT = 0.11f; }
                    if (gr > 1 && sp < top[gr - 1] - 1.2f) gr--;
                    float t = (sp - top[gr - 1]) / (top[gr] - top[gr - 1]);
                    float want = gr == 1 ? 1800 + t * 7600 : 5200 + t * 4400;
                    if (gas > 0 && sp < 3) want = fmaxf(want, 6200);             /* slipping the clutch */
                    if (gas <= 0) want = fmaxf(1700, want * 0.82f);
                    cutT -= dt;
                    rpm += (want - rpm) * fminf(1, dt * (want > rpm ? 9 : 7));
                    engRpm = fminf(9800, rpm); engLoad = gas > 0 && cutT <= 0 ? 1 : 0;
                    engVol = gas > 0 ? 0.95f : 0.7f;
                }
                for (int i = 0; i < MAXZ && fabsf(*v) > 4; i++) {
                    float dx = zed[i].x - px, dz = zed[i].z - pz;
                    if (zed[i].hp > 0 && dx * dx + dz * dz < 4) { zed[i].hp = 0; zed[i].die = DIE; score += 60; }
                }
                if (hit & SCE_CTRL_SQUARE) {
                    for (int s = -1; s <= 1; s += 2) {
                        float x = px + s * cosf(yaw) * 1.8f, z = pz - s * sinf(yaw) * 1.8f;
                        probe = py;
                        if (under(x, z) <= py + 0.55f || s > 0) { if (under(x, z) <= py + 0.55f) { px = x; pz = z; } drive = -1; *v = 0; engVol = 0; engType = 0; break; }
                    }
                }
                hit = 0;
            } else {
                engVol = 0; engType = 0;
                int chestHere = 0;
                for (int i = 0; i < chestN; i++)
                    if (!chest[i].open && (chest[i].x-px)*(chest[i].x-px) + (chest[i].z-pz)*(chest[i].z-pz) < 4) chestHere = 1;
                for (int i = 0; i < carN; i++) {
                    float dx = px - cars[i].x, dz = pz - cars[i].z, d = sqrtf(dx * dx + dz * dz);
                    if (fabsf(py - (isBike[i] ? bikeY[i] : 0)) < 1 && !chestHere && d < 2.8f && (hit & SCE_CTRL_SQUARE)) { drive = i; moveA = cars[i].yaw; hit = 0; break; }
                    if (fabsf(py - (isBike[i] ? bikeY[i] : 0)) < 1 && d < 1.5f && d > 0.01f) walk(&px, &pz, py, dx / d * (1.5f - d), dz / d * (1.5f - d));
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
            if (near >= 0 && near == crateAt && (hit & SCE_CTRL_SQUARE)) {          /* mystery crate */
                hit &= ~SCE_CTRL_SQUARE;
                if (crateT < 0 && crateGun >= 0) {                          /* take it */
                    static const int mg[GUNS] = {30, 40, 100, 20, 1, 12}, ms[GUNS] = {45, 60, 150, 30, 2, 24}, rs_[GUNS] = {180, 240, 300, 80, 6, 96};
                    own[crateGun] = 1; gun = crateGun; mags[gun] = upg[gun] ? ms[gun] : mg[gun]; if (res[gun] < rs_[gun]) res[gun] = rs_[gun]; reload = 0; crateT = 0; crateGun = -1; play(S_RELOAD);
                } else if (crateT == 0 && score >= 950) {
                    score -= 950; playl(L_CRATE, 1); crateUses++;
                    if (crateUses > 3 && rand() % 4 == 0) { score += 950; shout("THE CRATE HAS MOVED ON", RGB(200,110,255)); emit(chest[near].x, chest[near].y + 1, chest[near].z, 60, 6, RGB(190,90,255), -2, 1.4f, 0.1f); crateMove(); }
                    else { static const int luck[20] = {1,1,1,1,1,1,2,2,2,2,2,2,2,3,3,3,4,4,0,0}; crateT = 2.4f; int t = 0; do crateGun = luck[rand() % 20]; while (own[crateGun] && t++ < 6); }
                } else play(S_CLICK);
            } else if (near >= 0 && near != crateAt && (hit & SCE_CTRL_SQUARE)) {
                hit &= ~SCE_CTRL_SQUARE;
                if (score >= 250) {
                    score -= 250; chest[near].open = 1; chest[near].pot = 1; static const int more[GUNS] = {60, 80, 100, 20, 2, 48};
                    for (int g = 0; g < GUNS; g++) if (own[g]) res[g] += more[g];
                    if (rand() & 1) meds++; else nades++;
                    playl(L_BUY, 0.8f); play(S_DING);
                } else play(S_CLICK);
            }
            if (heat >= 1 && ((hit & SCE_CTRL_LEFT) || backTwice)) { heat = 0; vice = 12; shout("VICE", RGB(255,60,170)); playl(L_GRAB, 1); beatAt = 0; emit(px + fx, 1.3f + py, pz + fz, 60, 6, RGB(255,60,170), 1, 1.0f, 0.07f); }
            viceTick(dt, calm > 0);
            if ((hit & SCE_CTRL_UP) && meds > 0 && health < (perk[P_RUM] ? 200 : 100)) { meds--; health = fminf(perk[P_RUM] ? 200 : 100, health + 60); play(S_CLICK); }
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
                    play(S_BOOM); score += pay(explode(gx3, gy3, gz3, 5, 20 + wave * 2));
                }
            }

            /* bars: buy with SQUARE */
            float maxHp = perk[P_RUM] ? 200 : 100; nearBar = -1;
            for (int i = 0; i < barN && drive < 0 && !fly; i++) {
                float dx = bar_[i].x - px, dz = bar_[i].z - pz; int k = bar_[i].kind;
                if (dx * dx + dz * dz > 3.6f || fabsf(bar_[i].y - py) > 1) continue;
                nearBar = i;
                if (!(hit & SCE_CTRL_SQUARE)) continue;
                hit &= ~SCE_CTRL_SQUARE;
                if (k >= W_MP7) {                            /* a gun off the wall, or half price for its ammunition */
                    int g = wallGun[k - W_MP7], cost = own[g] ? barCost[k] / 2 : barCost[k];
                    if (score < cost) { play(S_CLICK); continue; }
                    static const int mg[3] = {40, 30, 100}, bg[3] = {60, 45, 150}, rg[3] = {240, 180, 300};
                    score -= cost; playl(L_BUY, 1); play(S_RELOAD); own[g] = 1; gun = g; reload = 0; mags[g] = upg[g] ? bg[k - W_MP7] : mg[k - W_MP7]; if (res[g] < rg[k - W_MP7]) res[g] = rg[k - W_MP7];
                    continue;
                }
                if (k == P_FORGE ? upg[gun] : perk[k]) { play(S_CLICK); continue; }
                if (score < barCost[k]) { play(S_CLICK); continue; }
                score -= barCost[k]; playl(L_BUY, 1);
                if (k == P_FORGE) { upg[gun] = 1; reload = 0; static const int full[GUNS] = {45, 60, 150, 30, 2, 24}, extra[GUNS] = {270, 360, 450, 120, 12, 192}; mags[gun] = full[gun]; res[gun] = extra[gun]; play(S_BOOM); }
                else { perk[k] = 1; play(S_GULP); if (k == P_RUM) health = 200; }
                shout(barNote[k], barCol[k]); emit(px + fx, 1.4f + py, pz + fz, 40, 4, barCol[k], 2, 1.0f, 0.07f);
            }
            /* drops: walk over them */
            deadeye -= dt; cash -= dt; sayLeft -= dt;
            for (int i = 0; i < 5; i++) {
                if (drop[i].t <= 0) continue;
                drop[i].t -= dt; float dx = drop[i].x - px, dz = drop[i].z - pz;
                if (dx * dx + dz * dz > 1.9f || fabsf(drop[i].y - py) > 1.3f) continue;
                int k = drop[i].kind; drop[i].t = 0; shout(dropName[k], dropCol[k]); playl(L_GRAB, 1); emit(px + fx, 1.3f + py, pz + fz, 40, 4, dropCol[k], 1, 0.9f, 0.06f);
                if (k == D_AMMO) { static const int most[GUNS] = {270, 360, 450, 120, 12, 144}; for (int g = 0; g < GUNS; g++) if (own[g] && res[g] < most[g]) res[g] = most[g]; nades = nades < 4 ? 4 : nades; }
                else if (k == D_DEADEYE) deadeye = 30;
                else if (k == D_CASH) cash = 30;
                else { boom = 0.45f; boomX = px; boomY = py + 6; boomZ = pz; boomR = 6; play(S_BOOM); playl(L_START, 0.6f); score += pay(400); for (int j = 0; j < MAXZ; j++) if (zed[j].hp > 0) { zed[j].hp = 0; zed[j].die = DIE; zed[j].counted = 2; emit(zed[j].x, zed[j].y + 1, zed[j].z, 10, 4, RGB(255,140,40), 3, 0.8f, 0.1f); } }
            }

            /* weapon */
            cool -= dt; hitT -= dt; knifeT -= dt;
            if ((hit & SCE_CTRL_RIGHT) && knifeT <= 0 && drive < 0 && !fly && fighting()) {          /* knife: whoever is right in front */
                knifeT = 0.55f; playl(L_KNIFE, 0.9f); Zombie *b = 0; float bd = 2.3f;
                for (int i = 0; i < MAXZ; i++) { Zombie *e = &zed[i]; float dx = e->x - px, dz = e->z - pz, d = sqrtf(dx * dx + dz * dz) + 0.01f; if (e->hp > 0 && d < bd && fabsf(e->y - py) < 1.3f && (dx * fx + dz * fz) / d > 0.6f) { bd = d; b = e; } }
                if (b) { b->hp -= deadeye > 0 ? 9999 : 8; b->hit = 0.1f; marker = 0.14f; splat(); emit(b->x, b->y + 1.3f, b->z, 14, 3, RGB(130,8,14), 9, 0.5f, 0.05f); score += pay(b->hp <= 0 ? 130 : 10); if (b->hp <= 0) { b->die = DIE; heatUp(0.12f); } }
            }
            static const int magSize[GUNS] = {30, 40, 100, 20, 1, 12};
            static const float reloadTime[GUNS] = {1.5f, 1.2f, 2.8f, 1.4f, 2.5f, 1.1f};
            static const float fireRate[GUNS] = {0.11f, 0.065f, 0.08f, 0.35f, 1.2f, 0.17f};
            static const int dmg[GUNS] = {2, 1, 2, 4, 12, 2};
            static const int shot[GUNS] = {S_RIFLE, S_MP7, S_RIFLE, S_MP7, S_RIFLE, S_MP7};
            static const int bigMag[GUNS] = {45, 60, 150, 30, 2, 24};
            int size = upg[gun] ? bigMag[gun] : magSize[gun];
            if (hit & SCE_CTRL_TRIANGLE) { do gun = (gun + 1) % GUNS; while (!own[gun]); reload = 0; cool = 0.25f; play(S_CLICK); }
            else if (reload > 0) {
                reload -= dt;
                if (reload <= 0) {
                    int take = size - mags[gun] < res[gun] ? size - mags[gun] : res[gun];
                    mags[gun] += take; res[gun] -= take;
                }
            } else if (((hit & SCE_CTRL_SQUARE) || mags[gun] == 0) && mags[gun] < size && res[gun] > 0) {
                reload = reloadTime[gun] * (perk[P_QUICK] ? 0.5f : 1) * (vice > 0 ? 0.6f : 1); play(S_RELOAD);
            } else if (map != 9 && drive < 0 && !fly && (pad.buttons & SCE_CTRL_RTRIGGER) && cool <= 0 && knifeT < 0.25f && mags[gun] > 0) {
                mags[gun]--; cool = fireRate[gun] * (vice > 0 ? 0.8f : 1); recoil = 1;
                play(shot[gun]);
                float dx = fx * cosf(pitch), dy = sinf(pitch), dz = fz * cosf(pitch);
                float reach = 0;               /* how far before a wall or floor */
                for (; reach < 60; reach += 0.25f) {
                    float x = px + dx * reach, y = 1.7f + py + dy * reach, z = pz + dz * reach;
                    if (y < (map == 5 ? -3.05f : 0)) break;
                    if (x >= 0 && z >= 0 && x < 144 && z < 144) {
                        int i = x, j = z; float r = roofH[i][j], u = upB[i][j];
                        int w = pane[i][j] & (py > 2.5f ? 2 : 1), sill = w && y > (w == 2 ? 4.1f : 0.9f) && y < (w == 2 ? 5.5f : 2.3f);
                        if (!sill && (y < height[i][j] || (r > 0 && y < fmaxf(r, u) && y > r - 0.3f))) break;
                    }
                }
                Zombie *best = 0; int head = 0;
                for (int i = 0; i < MAXZ; i++) {
                    Zombie *e = &zed[i];
                    if (e->hp <= 0) continue;
                    if (map == 3) { int hd = 0; float t = catShot(i, px, 1.7f + py, pz, dx, dy, dz, &hd); if (t > 0 && t < reach) { reach = t; best = e; head = hd; } continue; }      /* cats: where the body is now */
                    float t = ((e->x - px) * dx + (e->z - pz) * dz) / (dx * dx + dz * dz);
                    float ex = px + dx * t - e->x, ez = pz + dz * t - e->z, y = 1.7f + py + dy * t - e->y;
                    if (t > 0 && t < reach && ex * ex + ez * ez < 0.22f && y > 0 && y < (e->kind == 2 ? 2.5f : 2.05f)) {
                        reach = t; best = e; head = y > (e->kind == 2 ? 1.95f : 1.6f);
                    }
                }
                {   unsigned tc = upg[gun] ? RGB(200,100,255) : gun == 3 ? RGB(80,255,120) : RGB(255,210,110);       /* tracer and sparks */
                    for (float d = 2.5f; d < reach; d += 2.5f) emit(px + dx*d, 1.62f + py + dy*d, pz + dz*d, 1, 0, tc, 0, 0.07f, 0.035f);
                    if (reach < 59) emit(px + dx*reach, 1.7f + py + dy*reach, pz + dz*reach, 8, 3, tc, 8, 0.3f, 0.045f);
                }
                if (gun == 3 || gun == 4) {  /* RPG: big blast, ray gun: small splash */
                    float d = fmaxf(0, reach - 0.3f);
                    score += pay(explode(px + dx * d, 1.7f + py + dy * d, pz + dz * d, gun == 4 ? 6 : 2, (gun == 4 ? 30 : 3) * (upg[gun] ? 3 : 1)));
                    if (gun == 4) play(S_BOOM);
                }
                if (best && best->hp > 0) {
                    best->hp -= deadeye > 0 ? 9999 : (head ? 3 : 1) * dmg[gun] * (upg[gun] ? 3 : 1); best->hit = 0.08f; marker = 0.12f; play(S_THWIP);
                    emit(px + dx * reach, 1.7f + py + dy * reach, pz + dz * reach, 7, 2.4f, RGB(130,8,14), 9, 0.5f, 0.045f);
                    score += pay(best->hp > 0 ? 10 : (head ? 100 : 60));
                    if (best->hp > 0 && map != 3 && rand() % 6 == 0) voiceAt(V_PAIN, best->x, best->y, best->z, px, py, pz, yaw, throatOf(best, best - zed), 0.9f);
                    if (best->hp <= 0) { best->die = DIE; if (gun < 3 || gun == 5) res[gun] += 2; if (head) { heatUp(0.07f); splat(); emit(best->x, best->y + (map == 3 ? 1.0f : 1.75f), best->z, 30, 4.5f, RGB(150,10,16), 9, 0.8f, 0.07f); } }
                }
                pitch += (gun == 2 ? 0.4f : (gun == 4 ? 1.8f : (gun ? 0.6f : 1.0f))) * (aim ? 0.004f : 0.01f);
            }

            /* zombies: kill effects, then spawn, path to player, attack */
            ++frame; pathStart(px, py, pz); pathStep(2600);
            for (int i = 0; i < MAXZ; i++) {
                Zombie *e = &zed[i];
                if (e->hp <= 0 && e->counted != 1 && e->die > 0) {           /* neon burst on a kill */
                    int quiet = e->counted == 2; e->counted = 1; streak++; kills++; sav.kills++; if (!quiet) heatUp(0.10f);
                    if (vice > 0) emit(e->x, e->y + 1.2f, e->z, 26, 5, kills & 1 ? RGB(255,60,170) : RGB(60,230,255), 2, 0.9f, 0.08f);
                    if (!quiet) { emit(e->x, e->y + 1.1f, e->z, 20, 3.4f, RGB(120,8,14), 9, 0.9f, 0.075f); emit(e->x, e->y + 1.2f, e->z, 8, 1.2f, RGB(255,150,40), -1.2f, 1.1f, 0.04f); maybeDrop(e->x, e->y, e->z); if (map == 3) playl(L_YOWL, 0.6f); else if (rand() % 4) voiceAt(V_DEATH, e->x, e->y, e->z, px, py, pz, yaw, throatOf(e, i), 1); }
                    if (streak == 10) { streak = 0; strikes = 7; strikeT = 0.8f; banner = 2.5f; play(S_DING); }
                }
            }
            if (map != 6 && map != 9) {
                float bite = (seeYaw = yaw, zombiesUpdate(px, py, pz, dt, frame, (drive < 0 || fabsf(cars[drive].v) < 3) && !fly, &alive))   /* a parked car is no hiding place */;
                if (bite > 0) {
                    float soak = fminf(shield, bite); shield -= soak; health -= bite - soak; streak = 0; if (vice <= 0) heat *= 0.6f;
                    hurt = 4; hitX = biteX; hitZ = biteZ; hitT = 1.2f; play(S_HURT); voiceAt(V_BITE, biteX, py, biteZ, px, py, pz, yaw, 1, 1.2f); pitch += frand(0.03f); yaw += frand(0.04f);
                }
            }
            /* lava burns */
            if (lavaN && drive < 0 && !fly && py < 0.1f && onLava(px, pz)) {
                health -= 22 * dt; hurt = 3;
                if (frame % 12 == 0) { play(S_HURT); emit(px, 0.2f, pz, 8, 2, RGB(255,130,30), -1, 0.6f, 0.08f); }
            }
            /* the express */
            if (map == 11) {
                float before = trainT;
                trainT = fmodf(trainT + dt, 24);
                if (before < 14 && trainT >= 14) play(S_HORN);
                if (before < 15.2f && trainT >= 15.2f) play(S_HORN);
                trainX = trainT > 17 ? -20 + (trainT - 17) * 48 : -999;
                if (trainX > -900) {
                    float front = trainX, back = trainX - 69;
                    if (px < front && px > back && fabsf(pz - 72) < 1.9f && py < 2.5f && drive < 0 && !fly) { health -= 75; shield = 0; hurt = 4; pz = pz < 72 ? 69 : 75; play(S_HURT); }
                    for (int i = 0; i < MAXZ; i++)
                        if (zed[i].hp > 0 && zed[i].x < front && zed[i].x > back && fabsf(zed[i].z - 72) < 1.9f) { zed[i].hp = 0; zed[i].die = DIE; score += 60; }
                }
            }
            /* the forge: pay once to upgrade the gun in your hands */
            if (near_forge(px, pz) && (hit & SCE_CTRL_SQUARE)) {
                hit &= ~SCE_CTRL_SQUARE;
                if (!upg[gun] && score >= barCost[P_FORGE]) {
                    score -= barCost[P_FORGE]; upg[gun] = 1; reload = 0;
                    static const int full[GUNS] = {45, 60, 150, 30, 2, 24}, extra[GUNS] = {270, 360, 450, 120, 12, 192};
                    mags[gun] = full[gun]; res[gun] = extra[gun]; play(S_DING); play(S_BOOM);
                    emit(px, 1.5f, pz, 60, 5, RGB(190,90,255), 2, 1.2f, 0.1f);
                } else play(S_CLICK);
            }
            if (fighting() && left == 0 && alive == 0 && calm <= 0) { calm = 9; playl(L_END, 0.75f); nades = nades < 4 ? nades + 1 : nades; }
            if (calm > 0) {                                                 /* a breath between rounds: reload, buy, listen */
                float was = calm; calm -= dt;
                if (was > 4 && calm <= 4) { wave++; playl(L_START, 1); showWave = 4.5f; dropsLeft = 3 + (wave > 6); }
                if (calm <= 0) { left = roundSize(wave); spawnT = 0.3f; }
            }
            showWave -= dt;
            /* the dead are heard before they are seen */
            if (fighting() && (groanT -= dt) <= 0) {
                groanT = crowd(px, py, pz, yaw, alive);
            }
            if (health < 40 && (beatT -= dt) <= 0) { playl(L_HEART, 1); beatT = 0.5f + health * 0.012f; }
            ambVol = !fighting() ? 0 : (blood ? 0.9f : (calm > 0 ? 0.35f : 0.55f));
            if (map == 19) {                         /* wind over the snow, muffled indoors; the last generator still turning over in its hall */
                int ix = px, iz = pz, in = roomAt(px, py + 1, pz, 0) > 0 || (roofH[ix][iz] > 0 && py < roofH[ix][iz] - 1); static float hush = 1; hush += ((in ? 0.45f : 1.25f) - hush) * fminf(1, dt * 3); ambVol *= hush;
                if (drive < 0 && !fly) { float d = sqrtf((px - 39.5f) * (px - 39.5f) + (pz - 92.5f) * (pz - 92.5f)); engType = 0; engHz = 31 + sinf(clockT * 1.7f) * 0.7f; engVol = d > 30 ? 0 : 0.55f / (1 + d * d * 0.02f) * (roomAt(px, py + 1, pz, 0) == 4 ? 1 : 0.5f); }
            }
            hurt -= dt;
            if (hurt <= 0) health = fminf(maxHp, health + (fighting() ? 45 : 25) * dt);
            if (wave != lastWave) {                  /* chests refill each wave */
                lastWave = wave;
                for (int i = 0; i < chestN; i++) chest[i].open = chest[i].pot = 0;
            }
            if (crateT > 0 && (crateT -= dt) <= 0) crateT = -9; else if (crateT < 0 && (crateT += dt) >= 0) { crateT = 0; crateGun = -1; }
            boom -= dt;
            {
                float dx = px - clubX - 7, dz = pz - clubZ - 7, d = sqrtf(dx * dx + dz * dz);
                int inside = fabsf(dx) < 6 && fabsf(dz) < 6 && py < 4;
                float nearby = fmaxf(0, 1 - d / 15);            /* only at the door: further off the muffled beat sounded like gunfire */
                music = inside ? 1 : nearby * nearby * 0.5f;
                tone = inside ? 1 : 0.08f + 0.3f * nearby * nearby;
                if (vice > 0) { music = fmaxf(music, 0.62f * fminf(1, vice)); tone = 1; }      /* the club comes to you */
            }
            if (health <= 0 && perk[P_LAST]) {               /* last call: back on your feet, everyone near you blown away */
                perk[P_LAST] = 0; health = maxHp; shield = 0; hurt = 2; explode(px, py + 1, pz, 7, 60); play(S_BOOM); playl(L_GRAB, 1); shout("BACK FROM THE DEAD", barCol[P_LAST]);
            }
            if (health <= 0) { dead = 1; health = 0; playl(L_DOWN, 1); cardNew = keepBest(map, wave, score); cardT = 0; }
        }
        recoil = fmaxf(0, recoil - dt * 9); marker -= dt;

#ifdef PREVIEW
        PREVIEW(&px, &pz, &py, &yaw, &pitch, &menu, vbo);
#endif
        /* ---------- Render ---------- */
        mark(0);
        glDepthMask(GL_TRUE);
        glClearColor(fogs[map][0], fogs[map][1], fogs[map][2], 1);   /* no void below the horizon */
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        glEnableClientState(GL_VERTEX_ARRAY);
        glEnableClientState(GL_COLOR_ARRAY);
        glMatrixMode(GL_PROJECTION); glLoadIdentity();
        gluPerspective(aim ? fov * 0.66f : fov, 960.0f / 544.0f, 0.1f, 450);
        glMatrixMode(GL_MODELVIEW); glLoadIdentity();
        float ey = 1.7f + py + sinf(bob) * 0.04f - dip;
        float lookX = sinf(yaw + lookA) * cosf(pitch + lookP), lookY = sinf(pitch + lookP), lookZ = cosf(yaw + lookA) * cosf(pitch + lookP);
        int fpv = (drive >= 0 && (carFP || isBike[drive])) || (riding && gear == 3);
        { static const GLfloat redFog[4] = {0.45f, 0.04f, 0.1f, 1};
          glFogfv(GL_FOG_COLOR, blood ? redFog : fogs[map]); }
        glFogf(GL_FOG_DENSITY, map == 18 ? (menu ? 0.008f : 0.02f) : map == 17 || map == 19 ? (map == 19 ? 0.0075f : menu ? 0.006f : 0.011f) : (map == 15 || map == 5 ? 0.004f : (map ? 0.006f : 0.009f)));
        float cx0 = map ? 72 : 52, cz0 = map ? 72 : 52, orbit = clockT * 0.15f;
        if (map == 6) { float sh = nudgeT > 0 ? sinf(nudgeT * 90) * 0.5f : 0; gluLookAt(72 + sh, 29, camZ - 27, 72 + sh, 0, camZ, 0, 1, 0); }
        else if (menu && map == 9) gluLookAt(72 + sinf(orbit) * 16, 13, 46, 72, 3, 100, 0, 1, 0);
        else if (menu && map == 1) gluLookAt(72 + sinf(orbit) * 25, 11, 72 + cosf(orbit) * 25, 72, 2.5f, 72, 0, 1, 0);
        else if (menu && (map == 3 || map == 4 || map == 7 || map == 8)) gluLookAt(72 + sinf(orbit) * 27, 8.5f, 72 + cosf(orbit) * 27, 72, 0.5f, 72, 0, 1, 0);
        else if (menu && map == 17) gluLookAt(72 + sinf(orbit) * 24, 21, 72 + cosf(orbit) * 24, 72, 1, 72, 0, 1, 0);
        else if (menu && map == 14) gluLookAt(72 + sinf(orbit) * 45, 40, 20 + cosf(orbit) * 16, 72, 8, 84, 0, 1, 0);
        else if (menu && map == 19) gluLookAt(72 + sinf(orbit) * 50, 19, 70 + cosf(orbit) * 46, 72, 6.5f, 72, 0, 1, 0);
        else if (menu && map == 5) gluLookAt(72 + sinf(orbit) * 66, 36, 72 + cosf(orbit) * 66, 72, 0, 72, 0, 1, 0);
        else if (menu && map == 4) gluLookAt(72 + sinf(orbit) * 27, 8.5f, 72 + cosf(orbit) * 27, 72, 0.5f, 72, 0, 1, 0);
        else if (menu) gluLookAt(cx0 + sinf(orbit) * 55, 34, cz0 + cosf(orbit) * 55, cx0, 2, cz0, 0, 1, 0);
        else if (fly == 2) gluLookAt(px - sinf(yaw) * 30, py + 11, pz - cosf(yaw) * 30, px, py + 2, pz, 0, 1, 0);
        else if ((riding && gear != 3) || chair) gluLookAt(px - sinf(yaw) * 6, py + 3.2f, pz - cosf(yaw) * 6, px + sinf(yaw) * 3, py + 0.8f, pz + cosf(yaw) * 3, 0, 1, 0);
        else if (fly) gluLookAt(px - sinf(yaw) * 11, py + 5.5f, pz - cosf(yaw) * 11, px, py + 1.2f, pz, 0, 1, 0);
        else if (drive >= 0 && !fpv) gluLookAt(px - sinf(yaw) * (map == 8 ? 3 : 7), map == 8 ? 1.5f : 3.6f, pz - cosf(yaw) * (map == 8 ? 3 : 7), px + sinf(yaw) * 3, 1, pz + cosf(yaw) * 3, 0, 1, 0);
        else gluLookAt(px, ey, pz, px + lookX, ey + lookY, pz + lookZ, 0, 1, 0);

        nv = 0; bakedView(); if (menu) { roomsSeen = ~0u; eyeX = eyeZ = 72; } else roomsView(px, ey, pz); actorCull = 1;
        actorClear(); camX = px; camZ_ = pz;
        static Vert zshad[90000];
        int zs = 0;
        sky(menu ? cx0 : px, menu ? cz0 : pz);
        int skyN = nv;
        if (map == 6) pinDraw(clockT);
        viewX = menu ? 0 : sinf(yaw); viewZ = menu ? 1 : cosf(yaw);
        if (map == 9) { sides = 5; festDraw(clockT, fsel, menu ? 72 : px, menu ? 56 : pz); }
        if (map == 4) { if (menu) skaterPlace(clockT); drawSkaters(clockT, menu ? 72 : px, menu ? 72 : pz); }
        if (map == 11) drawTrain();
        if (map == 5) drawSea(clockT);
        int seaN = nv - skyN;                            /* the sea lies below deck: keep it out of the mirror */
        if (map == 19) drawSignal(clockT, menu ? 72 : px, menu ? 12 : py, menu ? 70 : pz, menu);
        if (map == 14) drawFrost(clockT, menu ? 72 : px, menu ? 70 : pz);
        catN = coN = 0; if (map == 3 && !menu) { catStart(); catsBuild(paused ? 0 : dt, yaw, zshad, &zs, 90000); }
        for (int i = 0; i < MAXZ; i++) {
            if (map == 3 || (zed[i].hp <= 0 && zed[i].die <= 0)) continue;
            float dx = zed[i].x - px, dz = zed[i].z - pz, d2 = dx * dx + dz * dz;
            if (opt && !inView(zed[i].x, zed[i].y + 0.9f, zed[i].z, 2.2f) && !inView(zed[i].x, -zed[i].y - 0.9f, zed[i].z, 2.2f)) continue;
            if ((blocky && nv > 150000) || d2 > 8100 || dx * sinf(yaw) + dz * cosf(yaw) < -3) continue;   /* not visible */
            sides = d2 < 30 ? 10 : (d2 < 150 ? 7 : (d2 < 600 ? 5 : 4));
            int from = nv;
            zombie(&zed[i], i);
            bakedTint(dbuf, from, nv, zed[i].x, zed[i].y, zed[i].z);
            if (d2 < 250 && nv > from) cast(dbuf, from, nv, zshad, &zs, 90000, zed[i].y);
            
        }
        {
            float dx = clubX + 7 - px, dz = clubZ + 7 - pz, d2 = dx * dx + dz * dz;
            if (d2 < 900 && (!opt || inView(clubX + 7, 2, clubZ + 7, 11))) clubbers(clockT, d2);
        }
        if (hx > -900) {
            rotor += fly == 1 ? dt * 22 : 0;
            int from = nv;
            drawHeli(hx, hy, hz, hyaw, rotor);
            if (hy < 4) bakedTint(dbuf, from, nv, hx, hy, hz);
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
            if (opt && !inView(cars[i].x, (isBike[i] ? bikeY[i] : 0) + 0.8f, cars[i].z, 4.5f)) continue;
            if (!(fpv && i == drive)) drawCar(i);
            bakedTint(dbuf, from, nv, cars[i].x, isBike[i] ? bikeY[i] : 0, cars[i].z);
            cast(dbuf, from, nv, zshad, &zs, 90000, isBike[i] ? bikeY[i] : 0);
        }
        for (int i = 0; i < barN; i++) {
            float dx = bar_[i].x - px, dz = bar_[i].z - pz, d2 = dx * dx + dz * dz;
            if (menu || (d2 < 6400 && dx * sinf(yaw) + dz * cosf(yaw) > -2)) drawBar(i, menu ? 1e9f : d2, clockT);
        }
        for (int i = 0; i < 5; i++) if (drop[i].t > 0) drawDrop(i, clockT);
        for (int i = 0; i < chestN; i++) {
            int from = nv;
            if (opt && !inView(chest[i].x, chest[i].y + 0.7f, chest[i].z, 1.8f)) continue;
            if (i == crateAt && !menu) {                 /* the mystery crate: bigger, black and violet */
                model(chest[i].x, chest[i].z, 0); oy = chest[i].y; int up_ = crateT != 0;
                box(0, 0.33f, 0, 0.85f, 0.33f, 0.42f, RGB(46,32,58)); box(0, up_ ? 0.95f : 0.72f, up_ ? -0.45f : 0, 0.87f, up_ ? 0.34f : 0.07f, up_ ? 0.06f : 0.44f, RGB(58,40,74));
                for (int s = -1; s <= 1; s += 2) box(s * 0.62f, 0.34f, 0, 0.05f, 0.345f, 0.435f, RGB(206,164,72));
                bakedTint(dbuf, from, nv, chest[i].x, chest[i].y, chest[i].z);
                for (int s = -1; s <= 1; s++) { float q = s * 0.3f; box(q, 0.46f, 0.43f, 0.075f, 0.02f, 0.006f, RGB(206,120,255)); box(q + 0.06f, 0.40f, 0.43f, 0.018f, 0.06f, 0.006f, RGB(206,120,255)); box(q, 0.34f, 0.43f, 0.018f, 0.05f, 0.006f, RGB(206,120,255)); box(q, 0.23f, 0.43f, 0.02f, 0.02f, 0.006f, RGB(206,120,255)); }
                if (up_) { int g = crateT > 0 ? (int)(crateT * (6 + crateT * 5)) % 5 : crateGun; static const unsigned gc_[5] = {RGB(196,166,108), RGB(90,88,110), RGB(86,92,104), RGB(60,220,255), RGB(104,128,80)}; static const float gl[5] = {0.5f, 0.3f, 0.55f, 0.32f, 0.62f};
                    oy = chest[i].y + 1.0f + 0.35f * fminf(1, crateT > 0 ? (2.4f - crateT) : 1) + 0.03f * sinf(clockT * 4);
                    if (g >= 0) { box(0, 0, 0, gl[g], 0.06f, 0.05f, gc_[g]); box(-gl[g] * 0.35f, -0.12f, 0, 0.05f, 0.09f, 0.035f, shade(gc_[g], 0.6f)); box(gl[g] * 0.1f, -0.13f, 0, 0.04f, 0.1f, 0.035f, shade(gc_[g], 0.45f)); box(-gl[g] - 0.08f, -0.03f, 0, 0.1f, 0.07f, 0.035f, shade(gc_[g], 0.75f)); box(gl[g] + 0.12f, 0.01f, 0, 0.14f, 0.022f, 0.022f, RGB(40,40,50)); } }
                continue;
            }
            model(chest[i].x, chest[i].z, 0); oy = chest[i].y;
            box(0, 0.25f, 0, 0.5f, 0.25f, 0.32f, RGB(150,90,45));
            box(0, chest[i].open ? 0.8f : 0.57f, chest[i].open ? -0.34f : 0, 0.52f,
                chest[i].open ? 0.3f : 0.09f, chest[i].open ? 0.06f : 0.34f, RGB(255,200,50));
            box(0, 0.3f, 0.33f, 0.07f, 0.1f, 0.02f, RGB(255,230,90));
            for (int s = -1; s <= 1; s += 2) box(s * 0.36f, 0.25f, 0, 0.045f, 0.265f, 0.335f, RGB(225,170,45));
            bakedTint(dbuf, from, nv, chest[i].x, chest[i].y, chest[i].z);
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
        for (int i = 0; i < MAXZ && !menu; i++) { float dx = zed[i].x - px, dz = zed[i].z - pz; if (zed[i].hp > 0 && dx * dx + dz * dz < 3600 && dx * sinf(yaw) + dz * cosf(yaw) > 0) eyes(&zed[i], i, yaw); }
        for (int i = 0; i < 5; i++) if (drop[i].t > 0) { float y = drop[i].y; glowDot(drop[i].x, y + 0.95f, drop[i].z, 0.95f, (dropCol[drop[i].kind] & 0xFFFFFF) | 150u << 24, yaw); disc(drop[i].x, y + 0.06f, drop[i].z, 1.1f, (dropCol[drop[i].kind] & 0xFFFFFF) | 130u << 24); }
        for (int i = 0; i < barN && !menu; i++) { float s = sinf(bar_[i].yaw), c = cosf(bar_[i].yaw); unsigned k = barCol[bar_[i].kind] & 0xFFFFFF; disc(bar_[i].x + s * 0.8f, bar_[i].y + 0.06f, bar_[i].z + c * 0.8f, 1.7f, k | 105u << 24); glowDot(bar_[i].x + s * (bar_[i].kind >= W_MP7 ? -0.3f : 0.5f), bar_[i].y + 1.4f, bar_[i].z + c * (bar_[i].kind >= W_MP7 ? -0.3f : 0.5f), 1.2f, k | 60u << 24, yaw); }
        if (crateAt >= 0 && !menu) { beam(chest[crateAt].x, chest[crateAt].y + 0.5f, chest[crateAt].z, 0.9f, 26, RGBA(170,80,255,95), px, pz); beam(chest[crateAt].x, chest[crateAt].y + 0.5f, chest[crateAt].z, 0.22f, 26, RGBA(220,180,255,120), px, pz); disc(chest[crateAt].x, chest[crateAt].y + 0.08f, chest[crateAt].z, 2.3f, RGBA(170,80,255,150)); }
        for (int i = 0; i < chestN; i++)
            if (!chest[i].open && i != crateAt && (!opt || inView(chest[i].x, chest[i].y, chest[i].z, 2.2f))) {
                disc(chest[i].x, chest[i].y + 0.07f, chest[i].z, 1.8f + sinf(clockT * 3) * 0.25f, RGBA(255,220,80,220));
                disc(chest[i].x, chest[i].y + 0.12f, chest[i].z, 0.9f + sinf(clockT * 4) * 0.1f, RGBA(255,255,180,180));
            }
        if (boom > 0) {
            float r = ((0.45f - boom) * 12 + 0.5f) * boomR;
            for (int k = 0; k < 5; k++)
                disc(boomX, boomY + k * 0.35f * boomR, boomZ, r * (1 - k * 0.15f), RGBA(255,170 - k * 20,50, boom * 500));
        }
        model(0, 0, 0);
        for (int i = 0; i < lavaN; i++) {                              /* molten glow */
            float a = 45 + 35 * sinf(clockT * 2.3f + i * 1.7f);
            flat(lava[i][0], lava[i][1], lava[i][2], lava[i][3], 0.06f, RGBA(255,140,30, a));
        }
        if (lavaN && !paused && frame % 4 == 0) { int i = rand() % lavaN; emit(lava[i][0] + rand() % 100 * 0.01f * (lava[i][2] - lava[i][0]), 0.1f, lava[i][1] + rand() % 100 * 0.01f * (lava[i][3] - lava[i][1]), 1, 0.5f, RGB(255,150,40), -1.5f, 2, 0.05f); }
        for (int i = 0; i < (map ? 0 : 120); i++) {
            float x = -16 - (i * 47 % 160), z = pz + (i * 31 % 41 - 20) * (1 - x * 0.02f);
            if (opt && !inView(x, 0, z, 1.5f)) continue;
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
        if (map == 18 || map == 17) {                /* rain around the player */
            float cx = menu ? 72 : px, cz = menu ? 72 : pz;
            for (int i = 0; i < 220; i++) {
                float x = cx + (i * 73 % 241) * 0.1f - 12, z = cz + (i * 151 % 239) * 0.1f - 12;
                float y = 9 - fmodf(clockT * 11 + i * 0.37f, 9);
                add(x, y, z, RGBA(150,190,255,0)); add(x + 0.012f, y, z, RGBA(150,190,255,0)); add(x, y + 0.6f, z, RGBA(150,190,255,110));
            }
        }
        particles(paused ? 0 : dt, yaw);
        drawGlows(menu ? 72 : px, menu ? 72 : pz, menu ? 0 : yaw, clockT);
        int fxN = nv - fxAt;
        actorShadows(zshad, &zs, 90000);
        mark(1);

        glDisable(GL_BLEND);
        glEnable(GL_DEPTH_TEST);
        glDisable(GL_FOG);
        glDepthMask(GL_FALSE); actorCull = 0;
        glBindBuffer(GL_ARRAY_BUFFER, bkDyn);             /* everything that moves goes to the GPU once */
        glBufferData(GL_ARRAY_BUFFER, nv * sizeof(Vert), dbuf, GL_DYNAMIC_DRAW);
        glBindBuffer(GL_ARRAY_BUFFER, 0);
        catsSend();
        #define MOVING(a, n) (glBindBuffer(GL_ARRAY_BUFFER, bkDyn), draw(0, a, n), glBindBuffer(GL_ARRAY_BUFFER, 0))
        float skyX = menu ? cx0 : px, skyZ = menu ? cz0 : pz;
        int painted = bkOn && bkSky && !blood;
        if (painted) bakedSky(skyX, skyZ);
        MOVING(0, skyN);
        glDepthMask(GL_TRUE);
        glEnable(GL_FOG);
        float gloss = (floorN || bkOn) && mirrorOn ? glossFor(map) : 0;
        if (bkOn) {
            if (gloss > 0) {
                glPushMatrix(); glScalef(1, -1, 1);
                if (painted) { glDisable(GL_FOG); glDepthMask(GL_FALSE); bakedSky(skyX, skyZ); glDepthMask(GL_TRUE); glEnable(GL_FOG); }
                bakedLayer(1, 1);
                MOVING(skyN + seaN, zedN - seaN);
                drawActors(1); catsDraw(1);
                glPopMatrix();
                glClear(GL_DEPTH_BUFFER_BIT);
                bakedGloss(px, pz, gloss);
            } else bakedLayer(0, 0);
            bakedLayer(1, 0); bakedLayer(2, 0);
        } else if (gloss > 0) {
            /* 1. the world upside down, under the floor */
            glPushMatrix(); glScalef(1, -1, 1);
            glBindBuffer(GL_ARRAY_BUFFER, vbo);
            draw(0, floorN, aboveN);
            glBindBuffer(GL_ARRAY_BUFFER, 0);
            MOVING(skyN + seaN, zedN - seaN);
            drawActors(1); catsDraw(1);
            glPopMatrix();
            glClear(GL_DEPTH_BUFFER_BIT);
            /* 2. lay the floor over it, see-through: more mirror further away (Fresnel) */
            static Vert fres[120000];
            for (int i = 0; i < floorN; i++) {
                Vert v = sbuf[i];
                float dx = v.x - px, dz = v.z - pz, d = fminf(1, (dx * dx + dz * dz) / (26.0f * 26.0f));
                v.c = (v.c & 0xFFFFFF) | ((unsigned)(255 * (1 - gloss * (0.55f + 0.75f * d))) << 24);
                fres[i] = v;
            }
            glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
            draw(fres, 0, floorN);
            glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
            glDepthFunc(GL_LEQUAL);
            glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
            draw(fres, 0, floorN);
            glDisable(GL_BLEND); glDepthFunc(GL_LESS);
            /* 3. everything standing on it */
            glBindBuffer(GL_ARRAY_BUFFER, vbo);
            draw(0, floorN, worldN - floorN);
            glBindBuffer(GL_ARRAY_BUFFER, 0);
        } else {
            glBindBuffer(GL_ARRAY_BUFFER, vbo);
            draw(0, 0, worldN);
            glBindBuffer(GL_ARRAY_BUFFER, 0);
        }
        MOVING(skyN, zedN);
        drawActors(0); catsDraw(0);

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
        MOVING(fxAt, fxN);
        glDepthMask(GL_TRUE); glDisable(GL_BLEND);

        /* gun, drawn in view space on top of the world */
        glDisable(GL_FOG);
        glClear(GL_DEPTH_BUFFER_BIT);
        glLoadIdentity();
        int gunAt = nv;
        int keepSkin = skin; if (upg[gun]) skin = 2;
        model(0, 0, 0);
        float gx = aim ? 0 : 0.2f;               /* aiming lines the sights up with center */
        float gy = (aim ? -0.1f : -0.22f) - (reload > 0 || knifeT > 0.15f ? 0.18f : 0) + (aim ? 0 : sinf(bob) * 0.006f);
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
        } else if (gun == 5) {                     /* pistol */
            unsigned steel = RGB(150,154,168);
            skinBox(gx, gy + 0.012f, gz - 0.09f, 0.021f, 0.024f, 0.125f, steel);                     /* slide */
            for (int i = 0; i < 5; i++) box(gx, gy + 0.014f, gz + 0.022f - i * 0.011f, 0.0225f, 0.02f, 0.0025f, RGB(74,76,90));
            skinBox(gx, gy - 0.022f, gz - 0.06f, 0.018f, 0.012f, 0.095f, black);                     /* frame */
            box(gx, gy - 0.075f, gz + 0.012f, 0.019f, 0.055f, 0.028f, black);                        /* grip */
            box(gx + 0.02f, gy - 0.07f, gz + 0.012f, 0.002f, 0.035f, 0.018f, RGB(255,70,160)); box(gx - 0.02f, gy - 0.07f, gz + 0.012f, 0.002f, 0.035f, 0.018f, RGB(255,70,160));
            box(gx, gy + 0.012f, gz - 0.222f, 0.009f, 0.009f, 0.01f, black);
            box(gx, gy - 0.05f, gz - 0.035f, 0.005f, 0.003f, 0.022f, black); box(gx, gy - 0.038f, gz - 0.057f, 0.005f, 0.013f, 0.003f, black);
            muzzle = gz - 0.24f;
        } else if (gun == 4) {                     /* RPG */
            unsigned olive = RGB(90,110,70);
            skinBox(gx, gy, gz, 0.04f, 0.04f, 0.35f, olive);               /* tube */
            skinBox(gx, gy + 0.01f, gz - 0.38f, 0.035f, 0.035f, 0.04f, black);
            skinBox(gx, gy - 0.08f, gz + 0.05f, 0.03f, 0.06f, 0.035f, olive);
            box(gx, gy + 0.04f, gz + 0.05f, 0.015f, 0.015f, 0.04f, black); /* sight */
            muzzle = gz - 0.42f;
        }
        skin = keepSkin;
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
        if (knifeT > 0.15f) { float k = (0.55f - knifeT) / 0.40f, x = 0.30f - 0.50f * k, y = -0.16f + 0.10f * sinf(k * PI); box(x, y, -0.52f, 0.014f, 0.016f, 0.15f, RGB(214,220,232)); box(x, y, -0.35f, 0.03f, 0.022f, 0.018f, RGB(60,60,70)); box(x, y - 0.005f, -0.27f, 0.02f, 0.022f, 0.06f, RGB(40,30,30)); box(x + 0.01f, y - 0.02f, -0.22f, 0.042f, 0.042f, 0.06f, glove); }
        bakedTint(dbuf, gunAt, nv, px, py, pz);
        if (recoil > 0.5f) {
            box(gx, gy + 0.012f, muzzle, 0.022f, 0.004f, 0.004f, RGB(255,190,90));
            box(gx, gy + 0.012f, muzzle, 0.004f, 0.022f, 0.004f, RGB(255,190,90));
            box(gx, gy + 0.012f, muzzle, 0.01f, 0.01f, 0.01f, RGB(255,230,180));
        }
        if (!menu && drive < 0 && !fly && map != 6 && map != 9) draw(dbuf, gunAt, nv - gunAt);
        if (!menu && fpv) {          /* snowmobile cockpit */
            int sledAt = nv;
            model(0, 0, 0);
            float turn = lx * 0.07f, shake = sinf(clockT * 40) * 0.004f * fminf(1, (fabsf(svx) + fabsf(svz)) / 8);
            glRotatef(-lookP * 57.3f, 1, 0, 0); glRotatef(-lookA * 57.3f, 0, 1, 0);
            if (drive >= 0 && isBike[drive]) bikeCockpit(turn, shake);
            else {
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
            float thump = vice > 0 ? expf(-(beatAt % BEAT) / 48000.0f * 6) : 0;            /* neon edges on the beat */
            unsigned edge = vice > 0 ? ((beatAt / BEAT & 1 ? RGB(20,200,255) : RGB(255,30,150)) & 0xFFFFFF) | (unsigned)(40 + 95 * thump) << 24 : (blood ? RGBA(90,0,10,150) : RGBA(12,0,30,120)), clear = edge & 0xFFFFFF;
            add(c[k][0], c[k][1], 0, edge); add(c[j][0], c[j][1], 0, edge); add(in[j][0], in[j][1], 0, clear);
            add(c[k][0], c[k][1], 0, edge); add(in[j][0], in[j][1], 0, clear); add(in[k][0], in[k][1], 0, clear);
        }
        if (!menu && !dead && map != 6) {
            if (banner > 0) text(312, 190, 10, "AIRSTRIKE", RGB(255,200,50));
            if (map == 1) parkHud();
            if (blood && showWave > 0) text(284, 200, 10, "BLOOD MOON", RGB(255,40,60));
            if (drive >= 0 || (riding && gear == 3)) number(450, 440, 8, (int)((drive >= 0 ? fabsf(cars[drive].v) : sqrtf(svx*svx + svz*svz)) * 3.6f), RGB(60,240,220));
        }
        unsigned white = RGB(255,255,255), cross = marker > 0 ? RGB(255,60,60) : white;
        int shooter = map != 6 && map != 9;
        if (map != 6) {
        if (shooter && (!aim || marker > 0)) {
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
        if (health < 100) rect(0, 0, 960, 544, RGBA(170, 0, 16, (100 - health) * 1.3f));
        rect(24, 505, 204, 18, RGBA(0,0,0,140));
        rect(26, 507, fmaxf(0, health) * (perk[P_RUM] ? 1 : 2), 14, perk[P_RUM] ? RGB(255,90,80) : RGB(40,240,200));
        rect(24, 482, 204, 18, RGBA(0,0,0,140));
        rect(26, 484, shield * 2, 14, RGB(60,150,255));
        text(26, 458, 4, "MED", white);   number(80, 458, 4, meds, white);
        text(120, 458, 4, "NADE", white); number(190, 458, 4, nades, white);
        if (!menu && !dead && map != 6) {
            if (fly == 2) text(230, 480, 5, "R POWER  STICK DOWN CLIMB", white);
            else if (fly) text(250, 480, 5, "R UP  L DOWN  X BOMB", white);
            else if (drive < 0 && (px-hx)*(px-hx) + (pz-hz)*(pz-hz) < 12 && fabsf(py - hy) < 1) text(380, 390, 5, "SQUARE FLY", white);
            if (map == 0 && px > clubX + 8.5f && px < clubX + 11 && pz > clubZ + 3 && pz < clubZ + 11)
                text(320, 420, 5, "SQUARE NEXT TRACK", RGB(255,90,200));
        }
        if (!menu && !dead && !paused) {
            if (drive >= 0 && isBike[drive]) {
                static const char *en[4] = {"", "< TWO STROKE >", "< FOUR STROKE >", "< RACE PIPE >"};
                text(480 - strlen(en[engType]) * 8.0f, 500, 4, en[engType], white);
            }
            if (sprinting) text(250, 486, 3, "RUN", RGB(255,220,100));
            if (lastOne && map != 6 && map != 9) text(390, 48, 5, "LAST ONE", RGB(255,60,60));
            if (map == 14 && !chair && fabsf(px - 87.5f) < 3 && fabsf(pz - 40) < 3.5f) text(300, 440, 4, "SQUARE RIDE GONDOLA", RGB(255,240,180));
            if (near_forge(px, pz) && drive < 0) {
                if (upg[gun]) text(400, 390, 5, "UPGRADED", RGB(200,130,255));
                else { text(290, 390, 5, "SQUARE UPGRADE", score >= barCost[P_FORGE] ? RGB(200,130,255) : RGB(150,140,160)); number(580, 390, 5, barCost[P_FORGE], RGB(255,220,100)); }
            }
        }
        if (!menu && map == 99) text(245, 505, 4, gear == 1 ? "SKIS  SQUARE RIDE  TRIANGLE GEAR" : (gear == 2 ? "SNOWBOARD  SQUARE RIDE  TRIANGLE GEAR" : "SNOWMOBILE  SQUARE RIDE  TRIANGLE GEAR"), RGB(30,40,80));
        for (int i = 0; i < planeN && !fly && !menu; i++) {
            float dx = px - plane[i].x, dz = pz - plane[i].z;
            if (py > 1.5f && py < 3 && dx * sinf(plane[i].h) + dz * cosf(plane[i].h) > 5.5f && dx * dx + dz * dz < 100) text(380, 390, 5, "SQUARE FLY", white);
        }
        if (!dead && !menu && !paused && shooter) {
            const char *p = NULL; int cost = 0; unsigned pc = RGB(255,225,120);
            if (nearBar >= 0 && bar_[nearBar].kind >= W_MP7) { int k = bar_[nearBar].kind, had = own[wallGun[k - W_MP7]]; p = had ? "AMMO" : barNote[k]; cost = had ? barCost[k] / 2 : barCost[k]; pc = barCol[k]; }
            else if (nearBar >= 0) { int k = bar_[nearBar].kind; p = barName[k]; cost = (k == P_FORGE ? upg[gun] : perk[k]) ? 0 : barCost[k]; pc = barCol[k]; text(480 - strlen(barNote[k]) * 6.0f, 372, 3, barNote[k], white); }
            else if (near >= 0 && near == crateAt) { if (crateT == 0) { p = "MYSTERY CRATE"; cost = 950; pc = RGB(206,130,255); } else if (crateT < 0 && crateGun >= 0) { static char b[24]; snprintf(b, sizeof(b), "SQUARE TAKE %s", gname[crateGun]); p = b; pc = RGB(206,130,255); } }
            else if (near >= 0) { p = "AMMO AND SUPPLIES"; cost = 250; }
            if (p) { float w = strlen(p) * 16.0f + (cost ? 20 + (cost > 999 ? 80 : 60) : 0), x = 480 - w / 2; rect(x - 14, 334, w + 26, 34, RGBA(8,4,16,150)); text(x, 341, 4, p, pc); if (cost) number(x + strlen(p) * 16.0f + 16, 341, 4, cost, score >= cost ? white : RGB(255,70,70)); }
            if (sayLeft > 0) { float z = sayLeft > 2.3f ? 1 + (sayLeft - 2.3f) * 2 : 1; int a = (int)(255 * fminf(1, sayLeft)); float s = 7 * z; if (strlen(sayT) * 4 * s > 900) s = 900.0f / (strlen(sayT) * 4); text(480 - strlen(sayT) * 2 * s, 96, s, sayT, (sayC & 0xFFFFFF) | (unsigned)a << 24); }
            float tx = 480 - ((deadeye > 0) + (cash > 0)) * 45;                         /* running drops */
            for (int k = 0; k < 2; k++) { float t = k ? cash : deadeye; if (t <= 0) continue; unsigned c = dropCol[k ? D_CASH : D_DEADEYE]; if (t > 5 || ((int)(t * 5) & 1)) { rect(tx, 462, 82, 34, RGBA(8,4,16,160)); rect(tx, 494, 82 * t / 30, 4, c); text(tx + 7, 470, 4, k ? "CASH" : "EYE", c); } tx += 90; }
            if (drive < 0 && !fly) viceBar(clockT);
            for (int k = 0, x = 26; k < 4; k++) if (perk[k]) { rect(x, 418, 34, 34, RGBA(8,4,16,190)); rect(x + 2, 420, 30, 30, shade(barCol[k], 0.55f)); char c[2] = {barName[k][0], 0}; text(x + 10, 426, 5, c, white); x += 40; }
        }
        if (at >= 0 && ride <= 0 && !dead) text(350, 380, 5, "TRIANGLE LIFT", white);
        if (ride > 0.8f && ride < 1.6f) rect(0, 0, 960, 544, RGBA(0,0,0, 200 * (1 - fabsf(ride - 1.2f) / 0.4f)));
        if (shooter) {
        number(790, 495, 7, mags[gun], mags[gun] > 5 ? white : RGB(255,80,80));
        number(860, 505, 5, res[gun], RGB(190,180,220));
        text(790, 465, 5, gname[gun], RGB(40,240,200));
        text(790, 440, 4, upg[gun] ? "UPGRADED" : skin == 0 ? "STANDARD" : (skin == 1 ? "GOLD" : "DIAMOND"), white);
        if (reload > 0) text(430, 320, 5, "RELOAD", white);
        text(410, 18, 5, "ROUND", RGB(255,60,170));
        number(528, 18, 5, wave, white);
        number(840, 18, 5, score, RGB(255,220,100));
        }
        number(200, 18, 3, (int)(fps + 0.5f), RGB(120,255,120));      /* frame rate */
        {   /* radar: you stay in the middle, the world scrolls; up is the same way as the old map */
            const float cx = 100, cy = 118, R = 86, k = 2.4f;
            if (sav.round) { disk(cx, cy, R + 4, RGBA(140,235,160,130)); disk(cx, cy, R + 2, RGBA(8,16,14,215)); }
            else { rect(cx - R - 4, cy - R - 4, 2 * R + 8, 2 * R + 8, RGBA(140,235,160,130)); rect(cx - R - 2, cy - R - 2, 2 * R + 4, 2 * R + 4, RGBA(8,16,14,215)); }
            rect(cx - R, cy - 1, 2 * R, 2, RGBA(120,220,150,45)); rect(cx - 1, cy - R, 2, 2 * R, RGBA(120,220,150,45));
            int span = (int)(R / k) + 1;
            for (int i = ((int)px - span) & ~1; i <= px + span; i += 2)
                for (int j = ((int)pz - span) & ~1; j <= pz + span; j += 2) {
                    if (i < 0 || j < 0 || i >= G || j >= G) continue;
                    if (!(height[i][j] - (map == 14 ? frostH(j + 1) : 0) > 1.2f && (height[i][j] < 8.99f || (map != 5 && map != 15)))) continue;
                    float x0 = fmaxf(cx - R, cx + (px - i - 2) * k), x1 = fminf(cx + R, cx + (px - i) * k);
                    float y0 = fmaxf(cy - R, cy + (pz - j - 2) * k), y1 = fminf(cy + R, cy + (pz - j) * k);
                    if (sav.round) { float ax = fmaxf(fabsf(x0 - cx), fabsf(x1 - cx)), ay = fmaxf(fabsf(y0 - cy), fabsf(y1 - cy)); if (ax * ax + ay * ay > R * R) continue; }
                    if (x1 > x0 && y1 > y0) rect(x0, y0, x1 - x0, y1 - y0, RGBA(165,185,200,150));
                }
            #define RADAR(wx, wz) float x = cx + (px - (wx)) * k, y = cy + (pz - (wz)) * k; \
                if (sav.round) { float ax = x - cx, ay = y - cy, al = sqrtf(ax * ax + ay * ay), ak = al > R - 6 ? (R - 6) / al : 1; x = cx + ax * ak; y = cy + ay * ak; } \
                x = fminf(cx + R - 6, fmaxf(cx - R + 6, x)); y = fminf(cy + R - 6, fmaxf(cy - R + 6, y));
            for (int i = 0; i < chestN; i++)
                if (!chest[i].open) { RADAR(chest[i].x, chest[i].z) float far_ = fmaxf(fabsf(px - chest[i].x), fabsf(pz - chest[i].z)) * k > R ? 0.55f : 1; dot(x, y, 7 * far_, RGB(35,20,0)); dot(x, y, 5.2f * far_, RGB(255,205,30)); }
            static float radarT; radarT += 1 / 60.0f;
            float pulse = 0.5f + 0.5f * sinf(radarT * 7);
            for (int i = 0; i < MAXZ; i++)
                if (zed[i].hp > 0) {
                    RADAR(zed[i].x, zed[i].z)
                    dot(x, y, 9 + pulse * 2, RGBA(255,30,30,70)); dot(x, y, 7.6f, RGB(60,0,0)); dot(x, y, 6, RGB(255,45,40));
                    dot(x - 1.5f, y - 1.5f, 2, RGB(255,150,130));
                }
            #undef RADAR
            float fx = -sinf(yaw), fy = -cosf(yaw);
            for (int o = 0; o < 2; o++) {               /* dark outline, then the arrow */
                float a = o ? 1 : 1.35f;
                unsigned c = o ? RGB(255,225,60) : RGB(20,15,30);
                float tx = cx + fx * 13 * a, ty = cy + fy * 13 * a;
                float nx = cx - fx * 2 * a, ny = cy - fy * 2 * a;
                for (int s = -1; s <= 1; s += 2) {
                    add(tx, ty, 0, c); add(nx, ny, 0, c);
                    add(cx - fx * 8 * a - s * fy * 8 * a, cy - fy * 8 * a + s * fx * 8 * a, 0, c);
                }
            }
        }
        }
        if (speedT > 0) { rect(330, 440, 300, 34, RGBA(8,4,16,200)); text(360, 447, 4, opt ? "CHECKING 2 OF 2" : "CHECKING 1 OF 2", RGB(255,220,100)); }
        if (!menu && !dead && !paused && map != 6 && map != 9 && showWave > 0) {                      /* the round number burns in, then fades */
            float k = 0.5f + 0.5f * sinf(showWave * 7); unsigned a = (unsigned)(255 * fminf(1, fminf(showWave, (4.5f - showWave) * 1.5f))) << 24, c = (RGB(255, 40 + 190 * k, 50 + 180 * k) & 0xFFFFFF) | a;
            text(352, 120, 9, "ROUND", c); number(550, 120, 9, wave, c);
        }
        if (dead) {
            rect(0, 0, 960, 544, RGBA(40,0,30,170));
            text(330, 370, 5, "ROUND", white); number(470, 370, 5, wave, white); text(330, 470, 5, "KILLS", white); number(470, 470, 5, kills, RGB(255,90,90));
            text(330, 420, 5, "SCORE", white); number(470, 420, 5, score, RGB(255,220,100));
            text(312, 200, 10, "GAME OVER", RGB(255,60,120));
            text(348, 300, 6, "PRESS START", white);
            if (menuOn) nv = hudAt;                  /* the postcard takes over */
        }
        if (paused) {
            const char *items[ITEMS] = {"RESUME", skin == 0 ? "< STEEL GUNS >" : (skin == 1 ? "< GOLD GUNS >" : "< DIAMOND GUNS >"), blocky ? "< BLOCKY PEOPLE >" : "< REAL PEOPLE >",
                sav.loaded ? "< START FULLY LOADED >" : "< START WITH A PISTOL >", sav.round ? "< ROUND MINIMAP >" : "< SQUARE MINIMAP >", "< VIEW      >",
                sav.tilt == 0 ? "< TILT AIM OFF >" : (sav.tilt == 1 ? "< TILT AIM ON >" : "< TILT AIM FLIPPED >"), mirrorOn && bkDetail ? "< BEST GRAPHICS >" : (bkDetail ? "< FASTER GRAPHICS >" : "< FASTEST GRAPHICS >"), sav.steady ? "< STEADY 30 FRAMES >" : "< MOST FRAMES >", "RESTART", "MAPS", "SPEED CHECK", "REPORT", "QUIT"};
            rect(0, 0, 960, 544, RGBA(12,4,35, choice == I_SKIN || choice == I_BODY || choice == I_RADAR ? 70 : 190));
            text(366, 24, 10, "PAUSED", RGB(40,240,255));
            for (int i = 0; i < ITEMS; i++) {
                if (i == choice) rect(270, PAUSEY + i * PAUSEH, 420, PAUSEH - 2, RGBA(255,40,170,200));
                text(480 - (strlen(items[i]) * 16 - 4) / 2.0f, PAUSEY + 5 + i * PAUSEH, 4, items[i], white);
                if (i == I_FOV) number(506, PAUSEY + 5 + i * PAUSEH, 4, fov, white);
            }
            { const char *tip = choice == I_START ? "FROM THE NEXT GAME" : choice == I_GRAPHICS ? "FASTER DROPS REFLECTIONS   FASTEST DROPS SURFACE DETAIL TOO" : choice == I_SPEED ? "A 24 SECOND TEST OF HOW FAST THIS MAP RUNS   ENDS THIS GAME" : choice == I_REPORT ? "A CODE TO SCAN WITH HOW THE GAME HAS BEEN RUNNING" : "";
              text(480 - strlen(tip) * 6.0f, 84, 3, tip, RGB(255,220,100)); }
        }
        if (paused && report) repDraw();
        if (menu) {
            nv = hudAt;
            drawMenu(pick);
        }
        if (!menu && !paused && map == 6) {
            text(20, 20, 5, "SCORE", RGB(255,220,100)); number(20, 52, 6, pscore, white);
            text(20, 100, 3, "BEST", RGB(90,240,255)); number(90, 100, 3, hiscore, white);
            text(20, 130, 4, "BALLS", white); number(130, 130, 4, balls, white);
            text(20, 165, 4, "BONUS X", RGB(255,120,200)); number(150, 165, 4, mult, white);
            if (msgT > 0) text(480 - strlen(msg) * 12.0f, 70, 6, msg, RGB(255,230,90));
            text(20, 500, 3, "L AND R FLIP   CROSS LAUNCH   DPAD NUDGE", white);
            if (balls <= 0) { text(345, 230, 8, "GAME OVER", RGB(255,60,150)); text(340, 300, 4, "CROSS PLAY AGAIN", white); }
        }
        if (!menu && !paused && map == 9) {
            static const char *tr[4] = {"BRAINDANCE", "BUMPY BASS", "TECHNO", "HOUSE"};
            text(250, 505, 4, "< > CHANGE SONG", white); text(480 - strlen(tr[fsel]) * 12.0f, 462, 6, tr[fsel], RGB(255,220,100));
        }
        draw(dbuf, hudAt, nv - hudAt);
        if (dead && menuOn && !menu) postcard(dt, map, wave, kills, score);
        glDisableClientState(GL_VERTEX_ARRAY);
        glDisableClientState(GL_COLOR_ARRAY);
        mark(2);
        vglSwapBuffers(GL_FALSE);
        mark(3);
    }
    sceKernelExitProcess(0);
    return 0;
}
#endif
