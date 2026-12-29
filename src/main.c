/* VICE DEAD - first-person zombie survival, Miami sunset (PS Vita, vitaGL)
 * Left stick move | Right stick look | R fire | L aim | Square reload
 * Cross jump | Circle sprint | Triangle swap gun | Start pause */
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
#define N 72                /* map is N x N cells of 2m = 144m */
#define MAXZ 24
#define RGBA(r,g,b,a) ((unsigned)(r)|(unsigned)(g)<<8|(unsigned)(b)<<16|(unsigned)(a)<<24)
#define RGB(r,g,b) RGBA(r,g,b,255)

typedef struct { float x, y, z; unsigned c; } Vert;
static Vert sbuf[80000], dbuf[40000], *buf = sbuf;
static int nv, cap = 80000;
static float height[N][N];          /* >0 where a building stands */
static int flow[N][N];              /* path distance to the player */
static float ox, oz, oc = 1, os, tall = 1; /* model transform */

/* ---------- Sound: synthesized at startup, mixed on its own thread ---------- */
enum { S_RIFLE, S_MP7, S_HURT, S_CLICK, S_COUNT };
#define SLEN 24000                      /* 0.5 s at 48 kHz */
static short snd[S_COUNT][SLEN];
static struct { const short *d; volatile int pos; } voice[8];

static void play(int id) {
    static int v;
    voice[v].pos = SLEN;                /* stop before swapping the sample */
    voice[v].d = snd[id];
    voice[v].pos = 0;
    v = (v + 1) % 8;
}
static void makeSounds(void) {
    float low = 0;
    for (int i = 0; i < SLEN; i++) {
        float t = i / 48000.0f, n = rand() / (float)RAND_MAX * 2 - 1;
        low += (n - low) * 0.12f;
        float v[S_COUNT];
        v[S_RIFLE] = (n * 0.45f + low * 1.6f) * expf(-t * 22) + sinf(2*PI*(110*t - 80*t*t)) * expf(-t * 18) * 0.7f;
        v[S_MP7] = (n * 0.55f + low) * expf(-t * 38) + sinf(2*PI*180*t) * expf(-t * 35) * 0.4f;
        /* glassy shield crack plus a body thud */
        v[S_HURT] = (sinf(2*PI*2100*t) + sinf(2*PI*3170*t) + sinf(2*PI*4430*t)) * 0.16f * expf(-t * 11)
                  + n * 0.5f * expf(-t * 40) + sinf(2*PI*(190*t - 170*t*t)) * expf(-t * 9) * 0.7f;
        v[S_CLICK] = n * expf(-t * 250) * 0.6f + (t > 0.12f ? n * expf(-(t - 0.12f) * 200) * 0.6f : 0);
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
            for (int v = 0; v < 8; v++)
                if (voice[v].d && voice[v].pos < SLEN) mix += voice[v].d[voice[v].pos++];
            out[b][i] = mix > 32767 ? 32767 : (mix < -32768 ? -32768 : mix);
        }
        sceAudioOutOutput(port, out[b]);
    }
    return 0;
}

static void add(float x, float y, float z, unsigned c) {
    if (nv < cap) { Vert v = {x, y, z, c}; buf[nv++] = v; }
}
static void model(float x, float z, float yaw) { ox = x; oz = z; oc = cosf(yaw); os = sinf(yaw); }
static void local(float x, float y, float z, unsigned c) {
    add(ox + x * oc + z * os, y * tall, oz - x * os + z * oc, c);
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
    static const float S[5] = {1.0f, 0.55f, 1.1f, 0.72f, 0.85f};
    float p[8][3];
    for (int i = 0; i < 8; i++) {
        p[i][0] = x + ((i & 1) ? hx : -hx);
        p[i][1] = y + ((i & 2) ? hy : -hy);
        p[i][2] = z + ((i & 4) ? hz : -hz);
    }
    for (int f = 0; f < 5; f++)
        quad(p[F[f][0]], p[F[f][1]], p[F[f][2]], p[F[f][3]], shade(c, S[f] > 1 ? 1 : S[f]));
}
static void flat(float x0, float z0, float x1, float z1, float y, unsigned c) {
    float a[3] = {x0, y, z0}, b[3] = {x1, y, z0}, d[3] = {x0, y, z1}, e[3] = {x1, y, z1};
    quad(a, b, e, d, c);
}

/* ---------- City ---------- */
static void palm(float x, float z) {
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
}

static void building(int cx, int cz, int w, int d, float h) {
    static const unsigned pastel[5] = {RGB(235,130,160), RGB(110,200,185), RGB(240,170,125),
                                       RGB(125,165,220), RGB(175,140,210)};
    static const unsigned neon[3] = {RGB(255,40,170), RGB(30,240,255), RGB(190,90,255)};
    for (int i = cx; i < cx + w; i++)
        for (int j = cz; j < cz + d; j++) height[i][j] = h;
    float hx = w, hz = d, x = cx * 2 + hx, z = cz * 2 + hz;
    unsigned c = pastel[rand() % 5], n = neon[rand() % 3];
    model(0, 0, 0);
    box(x, h / 2, z, hx, h / 2, hz, c);
    box(x, h + 0.15f, z, hx + 0.15f, 0.15f, hz + 0.15f, n);        /* neon roofline */
    box(x, 3.0f, z, hx + 0.5f, 0.1f, hz + 0.5f, n);                /* awning */
    for (int side = 0; side < 4; side++) {
        float half = side < 2 ? hx : hz, out = (side < 2 ? hz : hx) + 0.03f;
        model(x, z, side < 2 ? side * PI : (side == 2 ? PI / 2 : -PI / 2));
        for (float wy = 1.5f; wy < h - 0.8f; wy += 2.8f)
            for (float u = -half + 1.5f; u < half - 0.8f; u += 2.6f) {
                unsigned wc = rand() % 3 ? RGB(45,40,85) : (rand() & 1 ? RGB(255,215,130) : RGB(150,235,255));
                float a[3] = {u - 0.6f, wy - 0.7f, out}, b[3] = {u + 0.6f, wy - 0.7f, out};
                float e[3] = {u + 0.6f, wy + 0.7f, out}, f[3] = {u - 0.6f, wy + 0.7f, out};
                quad(a, b, e, f, wc);
            }
    }
}

static void city(void) {
    srand(7);                                   /* same city every run */
    model(0, 0, 0);
    flat(0, 0, 144, 144, 0, RGB(55,45,72));                         /* asphalt */
    flat(-14, -100, 0, 250, -0.02f, RGB(215,165,125));              /* beach */
    flat(-250, -100, -14, 250, -0.05f, RGB(40,110,145));            /* ocean */
    flat(144, -100, 250, 250, -0.02f, RGB(60,45,70));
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
            if (!park) {
                if (rand() % 3 == 0) {              /* two small houses */
                    building(cx + 5, cz + 5, 6, 2, 4.5f);
                    building(cx + 5, cz + 9, 6, 2, 4.5f);
                } else building(cx + 5, cz + 5, 6, 6, 7 + rand() % 12);
            }
            palm(x + 8.6f, z + 8.6f); palm(x + 23.4f, z + 23.4f);
            if (park) { palm(x + 13, z + 19); palm(x + 20, z + 12); }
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
    for (int i = 0; i < 24; i++) {                  /* setting sun over the ocean */
        float a = i * PI / 12, b = a + PI / 12;
        local(-190, 26, 0, RGB(255,235,140));
        local(-190, 26 + sinf(a) * 24, cosf(a) * 24, RGB(255,90,130));
        local(-190, 26 + sinf(b) * 24, cosf(b) * 24, RGB(255,90,130));
    }
}

/* ---------- Collision and pathfinding ---------- */
static int solid(float x, float z) {
    if (x < 0.5f || z < 0.5f || x >= 143.5f || z >= 143.5f) return 1;
    return height[(int)(x / 2)][(int)(z / 2)] > 0;
}
static void walk(float *x, float *z, float dx, float dz) {
    const float r = 0.4f;
    float nx = *x + dx;
    if (!solid(nx - r, *z - r) && !solid(nx + r, *z - r) && !solid(nx - r, *z + r) && !solid(nx + r, *z + r)) *x = nx;
    float nz = *z + dz;
    if (!solid(*x - r, nz - r) && !solid(*x + r, nz - r) && !solid(*x - r, nz + r) && !solid(*x + r, nz + r)) *z = nz;
}
static void pathfind(float px, float pz) {          /* breadth-first flood */
    static int q[N * N];
    int head = 0, tail = 0, sx = px / 2, sz = pz / 2;
    memset(flow, 0, sizeof(flow));
    flow[sx][sz] = 1; q[tail++] = sx * N + sz;
    while (head < tail) {
        int x = q[head] / N, z = q[head++] % N;
        const int d[4][2] = {{1,0},{-1,0},{0,1},{0,-1}};
        for (int i = 0; i < 4; i++) {
            int a = x + d[i][0], b = z + d[i][1];
            if (a < 0 || b < 0 || a >= N || b >= N || flow[a][b] || height[a][b] > 0) continue;
            flow[a][b] = flow[x][z] + 1; q[tail++] = a * N + b;
        }
    }
}

/* ---------- HUD: rectangles, tiny 3x5 font ---------- */
static void rect(float x, float y, float w, float h, unsigned c) {
    add(x, y, 0, c); add(x + w, y, 0, c); add(x + w, y + h, 0, c);
    add(x, y, 0, c); add(x + w, y + h, 0, c); add(x, y + h, 0, c);
}
static void text(float x, float y, float s, const char *t, unsigned c) {
    static const char *keys = "0123456789ACDEGLMOPRSTVWFIQU";
    static const int font[] = {075557,026227,071747,071717,055711,074717,074757,071111,075757,075717,
        025755,034443,065556,074747,034553,044447,057755,025552,065644,065655,034216,072222,055552,055775,074744,072227,025563,055557};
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

typedef struct { float x, z, yaw, t, hit, atk, die; int hp; } Zombie;
static Zombie zed[MAXZ];

/* Infected Miami party crowd: adult women, several skin tones and outfits */
static void zombie(const Zombie *e, int i) {
    static const unsigned skins[4] = {RGB(245,195,165), RGB(215,155,110), RGB(175,115,80), RGB(125,80,58)};
    static const unsigned tops[5] = {RGB(255,45,150), RGB(30,220,235), RGB(245,245,250), RGB(150,70,235), RGB(35,30,45)};
    static const unsigned hairs[4] = {RGB(35,25,30), RGB(245,205,110), RGB(150,60,35), RGB(255,100,185)};
    unsigned skin = skins[i % 4], top = tops[i % 5], hair = hairs[(i / 2) % 4];
    unsigned bottom = tops[(i + 3) % 5], boots = i % 3 ? RGB(35,28,40) : RGB(240,240,245);
    if (e->hit > 0) skin = top = bottom = RGB(255,255,255);
    float w = sinf(e->t * 7), sway = sinf(e->t * 3.5f) * 0.05f;
    model(e->x, e->z, e->yaw);
    tall = e->hp > 0 ? 1 : fmaxf(0.08f, e->die / 0.6f);          /* collapse */
    for (int s = -1; s <= 1; s += 2) {
        float step = w * s * 0.18f, arm = w * s * 0.07f;
        box(s * 0.12f, 0.69f, step * 0.5f, 0.085f, 0.21f, 0.095f, skin);          /* thigh */
        box(s * 0.12f, 0.29f, step, 0.072f, 0.21f, 0.08f, boots);                 /* tall boot */
        box(s * 0.12f, 0.05f, step + 0.05f, 0.08f, 0.05f, 0.14f, boots);
        box(s * 0.30f + sway, 1.39f, 0.15f, 0.06f, 0.07f, 0.14f, i & 1 ? top : skin);  /* upper arm */
        box(s * 0.30f + sway, 1.35f + arm, 0.45f, 0.048f, 0.048f, 0.19f, skin);   /* forearm */
        box(s * 0.30f + sway, 1.34f + arm, 0.68f, 0.055f, 0.03f, 0.06f, skin);    /* hand */
        box(s * 0.30f + sway, 1.34f + arm, 0.75f, 0.045f, 0.015f, 0.02f, tops[0]); /* nails */
        box(s * 0.07f + sway, 1.82f, 0.335f, 0.038f, 0.022f, 0.006f, RGB(255,60,200)); /* glowing eyes */
        box(s * 0.175f + sway, 1.71f, 0.22f, 0.012f, 0.045f, 0.03f, RGB(255,200,60));  /* hoops */
    }
    box(0, 0.94f, 0.02f, 0.21f, 0.09f, 0.13f, bottom);               /* shorts */
    if (i % 3 == 0) box(0, 0.84f, 0.02f, 0.23f, 0.09f, 0.15f, bottom);  /* or a skirt */
    box(0, 1.05f, 0.04f, 0.19f, 0.022f, 0.125f, RGB(255,200,60));    /* belt */
    box(0, 1.17f, 0.06f, 0.15f, 0.11f, 0.095f, skin);                /* midriff */
    box(sway, 1.37f, 0.10f, 0.22f, 0.10f, 0.13f, top);               /* crop top */
    box(sway, 1.52f, 0.12f, 0.23f, 0.05f, 0.12f, skin);              /* shoulders */
    box(sway, 1.62f, 0.15f, 0.065f, 0.06f, 0.065f, skin);            /* neck */
    box(sway, 1.81f, 0.17f, 0.15f, 0.16f, 0.16f, skin);              /* head */
    box(sway, 1.985f, 0.15f, 0.18f, 0.045f, 0.19f, hair);            /* hair: top */
    box(sway, 1.72f, -0.02f, 0.18f, 0.25f, 0.05f, hair);             /* back */
    for (int s = -1; s <= 1; s += 2)
        box(s * 0.165f + sway, 1.80f, 0.13f, 0.025f, 0.17f, 0.12f, hair); /* sides */
    if (i & 1) box(sway - w * 0.06f, 1.43f, -0.07f, 0.09f, 0.22f, 0.04f, hair); /* long ends */
    box(sway, 1.72f, 0.335f, 0.052f, 0.018f, 0.006f, RGB(215,30,85)); /* lips */
    tall = 1;
}

static void draw(const Vert *base, int first, int count) {
    glVertexPointer(3, GL_FLOAT, sizeof(Vert), (const char *)base);
    glColorPointer(4, GL_UNSIGNED_BYTE, sizeof(Vert), (const char *)base + offsetof(Vert, c));
    for (; count > 0; first += 30000, count -= 30000)
        glDrawArrays(GL_TRIANGLES, first, count > 30000 ? 30000 : count);
}

/* ---------- Game ---------- */
int main(void) {
    vglInitExtended(0x100000, 960, 544, 0x1000000, SCE_GXM_MULTISAMPLE_2X);
    sceCtrlSetSamplingMode(SCE_CTRL_MODE_ANALOG);

    makeSounds();
    SceUID th = sceKernelCreateThread("audio", audioThread, 0x10000100, 0x10000, 0, 0, NULL);
    sceKernelStartThread(th, 0, NULL);
    int gun = 0, paused = 0, choice = 0, mags[2], res[2];
    float hitX = 0, hitZ = 0, hitT = 0;     /* where the last damage came from */
    city();
    int worldN = nv;
    GLuint vbo;
    glGenBuffers(1, &vbo);
    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    glBufferData(GL_ARRAY_BUFFER, worldN * sizeof(Vert), sbuf, GL_STATIC_DRAW);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    buf = dbuf; cap = 40000;

    const GLfloat fog[4] = {0.75f, 0.32f, 0.55f, 1};
    glFogi(GL_FOG_MODE, GL_EXP2);
    glFogf(GL_FOG_DENSITY, 0.011f);
    glFogfv(GL_FOG_COLOR, fog);

    float px = 52, pz = 52, py = 0, vy = 0, yaw = 0, pitch = 0, health, hurt, cool, reload;
    float spawnT, recoil = 0, marker = 0, bob = 0;
    int wave, left, score, frame = 0, dead = 0, restart = 1;
    unsigned prev = 0;
    SceUInt64 last = sceKernelGetProcessTimeWide();

    for (;;) {
        if (restart) {
            memset(zed, 0, sizeof(zed));
            px = 52; pz = 52; health = 100; hurt = cool = reload = 0; spawnT = 3;
            mags[0] = 30; res[0] = 180; mags[1] = 40; res[1] = 240;
            gun = paused = 0; hitT = 0; wave = 1; left = 8; score = dead = restart = 0;
            pathfind(px, pz);
        }
        SceUInt64 now = sceKernelGetProcessTimeWide();
        float dt = fminf((now - last) / 1000000.0f, 0.05f);
        last = now;

        SceCtrlData pad;
        sceCtrlPeekBufferPositive(0, &pad, 1);
        unsigned hit = pad.buttons & ~prev;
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
            if (hit & SCE_CTRL_UP) choice = (choice + 2) % 3;
            if (hit & SCE_CTRL_DOWN) choice = (choice + 1) % 3;
            if (hit & SCE_CTRL_START) paused = 0;
            if (hit & SCE_CTRL_CROSS) {
                if (choice == 0) paused = 0;
                else if (choice == 1) restart = 1;
                else break;
            }
        } else if (hit & SCE_CTRL_START) { paused = 1; choice = 0; }
        else {
            /* look: squared response for fine aiming */
            yaw -= rx * fabsf(rx) * (aim ? 1.4f : 3.2f) * dt;
            pitch = fminf(1.2f, fmaxf(-1.2f, pitch - ry * fabsf(ry) * (aim ? 1.0f : 2.2f) * dt));
            float sp = (pad.buttons & SCE_CTRL_CIRCLE) && !aim ? 8 : (aim ? 2.5f : 5);
            float fx = sinf(yaw), fz = cosf(yaw);
            walk(&px, &pz, (-fx * ly - fz * lx) * sp * dt, (-fz * ly + fx * lx) * sp * dt);
            bob += (fabsf(lx) + fabsf(ly)) * sp * dt * 1.6f;
            if ((hit & SCE_CTRL_CROSS) && py <= 0) vy = 4.5f;
            vy -= 13 * dt; py = fmaxf(0, py + vy * dt);

            /* weapon */
            cool -= dt; hitT -= dt;
            int size = gun ? 40 : 30;
            if (hit & SCE_CTRL_TRIANGLE) { gun ^= 1; reload = 0; cool = 0.25f; play(S_CLICK); }
            else if (reload > 0) {
                reload -= dt;
                if (reload <= 0) {
                    int take = size - mags[gun] < res[gun] ? size - mags[gun] : res[gun];
                    mags[gun] += take; res[gun] -= take;
                }
            } else if (((hit & SCE_CTRL_SQUARE) || mags[gun] == 0) && mags[gun] < size && res[gun] > 0) {
                reload = gun ? 1.2f : 1.5f; play(S_CLICK);
            } else if ((pad.buttons & SCE_CTRL_RTRIGGER) && cool <= 0 && mags[gun] > 0) {
                mags[gun]--; cool = gun ? 0.065f : 0.11f; recoil = 1;
                play(gun ? S_MP7 : S_RIFLE);
                float dx = fx * cosf(pitch), dy = sinf(pitch), dz = fz * cosf(pitch);
                float reach = 0;               /* how far before a wall or floor */
                for (; reach < 60; reach += 0.25f) {
                    float x = px + dx * reach, y = 1.7f + py + dy * reach, z = pz + dz * reach;
                    if (y < 0 || (x >= 0 && z >= 0 && x < 144 && z < 144 && y < height[(int)(x/2)][(int)(z/2)])) break;
                }
                Zombie *best = 0; int head = 0;
                for (int i = 0; i < MAXZ; i++) {
                    Zombie *e = &zed[i];
                    if (e->hp <= 0) continue;
                    float t = ((e->x - px) * dx + (e->z - pz) * dz) / (dx * dx + dz * dz);
                    float ex = px + dx * t - e->x, ez = pz + dz * t - e->z, y = 1.7f + py + dy * t;
                    if (t > 0 && t < reach && ex * ex + ez * ez < 0.22f && y > 0 && y < 2.05f) {
                        reach = t; best = e; head = y > 1.6f;
                    }
                }
                if (best) {
                    best->hp -= (head ? 3 : 1) * (gun ? 1 : 2); best->hit = 0.08f; marker = 0.12f;
                    if (best->hp <= 0) { best->die = 0.6f; score += head ? 100 : 60; res[gun] += 5; }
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
                        if (!solid(x, z) && d > 400 && d < 2500) {
                            e->x = x; e->z = z; e->hp = 4 + wave; e->hit = 0; e->atk = 0.5f;
                            e->t = rand() % 100; left--; spawnT = 0.5f;
                        }
                    }
                    continue;
                }
                alive++;
                e->t += dt; e->hit -= dt; e->atk -= dt;
                float tx = px, tz = pz, dx = px - e->x, dz = pz - e->z;
                int cx = e->x / 2, cz = e->z / 2;
                if (dx * dx + dz * dz > 9) {       /* follow the flow field */
                    int best = flow[cx][cz] ? flow[cx][cz] : 99999;
                    for (int a = -1; a <= 1; a += 2) {
                        if (cx + a >= 0 && cx + a < N && flow[cx+a][cz] && flow[cx+a][cz] < best)
                            { best = flow[cx+a][cz]; tx = (cx + a) * 2 + 1; tz = cz * 2 + 1; }
                        if (cz + a >= 0 && cz + a < N && flow[cx][cz+a] && flow[cx][cz+a] < best)
                            { best = flow[cx][cz+a]; tx = cx * 2 + 1; tz = (cz + a) * 2 + 1; }
                    }
                }
                e->yaw = atan2f(tx - e->x, tz - e->z);
                float s = fminf(4.2f, 1.5f + wave * 0.25f + (i % 4) * 0.2f) * dt;
                if (dx * dx + dz * dz > 1.4f) walk(&e->x, &e->z, sinf(e->yaw) * s, cosf(e->yaw) * s);
                else if (py < 1 && e->atk <= 0) {
                    health -= 14; hurt = 4; e->atk = 0.9f;
                    hitX = e->x; hitZ = e->z; hitT = 1.2f; play(S_HURT);
                }
            }
            if (left == 0 && alive == 0) { wave++; left = 5 + wave * 3; spawnT = 5; res[0] += 90; res[1] += 120; }
            hurt -= dt;
            if (hurt <= 0) health = fminf(100, health + 25 * dt);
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
        gluLookAt(px, ey, pz, px + sinf(yaw) * cosf(pitch), ey + sinf(pitch),
                  pz + cosf(yaw) * cosf(pitch), 0, 1, 0);

        nv = 0;
        sky(px, pz);
        int skyN = nv;
        for (int i = 0; i < MAXZ; i++)
            if (zed[i].hp > 0 || zed[i].die > 0) zombie(&zed[i], i);
        int zedN = nv - skyN;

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
            box(gx, gy, gz, 0.04f, 0.055f, 0.15f, metal);
            box(gx, gy + 0.005f, gz - 0.19f, 0.032f, 0.038f, 0.045f, black);
            box(gx, gy + 0.01f, gz - 0.26f, 0.014f, 0.014f, 0.03f, black);
            box(gx, gy - 0.1f, gz + 0.04f, 0.028f, 0.065f, 0.038f, black);   /* grip */
            box(gx, gy - 0.2f, gz + 0.04f, 0.022f, 0.05f, 0.028f, metal);    /* magazine */
            box(gx, gy - 0.095f, gz - 0.13f, 0.021f, 0.05f, 0.022f, black);  /* foregrip */
            box(gx, gy + 0.01f, gz + 0.19f, 0.024f, 0.028f, 0.05f, black);   /* stock */
            muzzle = gz - 0.32f;
        } else {                                 /* rifle */
            box(gx, gy, gz, 0.038f, 0.055f, 0.2f, metal);
            box(gx, gy + 0.012f, gz - 0.32f, 0.016f, 0.016f, 0.13f, black);
            box(gx, gy - 0.005f, gz - 0.24f, 0.033f, 0.038f, 0.07f, RGB(140,95,65));
            box(gx, gy - 0.12f, gz - 0.05f, 0.026f, 0.075f, 0.04f, black);
            box(gx, gy - 0.1f, gz + 0.1f, 0.025f, 0.055f, 0.03f, black);
            muzzle = gz - 0.48f;
        }
        for (int s = -1; s <= 1; s += 2) {       /* two rear posts */
            box(gx + s * 0.022f, gy + 0.077f, gz + 0.12f, 0.007f, 0.023f, 0.008f, black);
            box(gx + s * 0.022f, gy + 0.095f, gz + 0.129f, 0.003f, 0.003f, 0.001f, RGB(60,255,120));
        }
        box(gx, gy + 0.077f, gz - 0.19f, 0.005f, 0.023f, 0.006f, black);     /* front post */
        box(gx, gy + 0.096f, gz - 0.183f, 0.004f, 0.004f, 0.001f, RGB(255,70,50));
        box(gx + 0.03f, gy - 0.11f, gz + 0.07f, 0.045f, 0.045f, 0.06f, glove);
        box(gx - 0.04f, gy - 0.08f, gz - 0.16f, 0.038f, 0.038f, 0.055f, glove);
        if (recoil > 0.5f) {
            box(gx, gy + 0.012f, muzzle, 0.06f, 0.01f, 0.01f, RGB(255,220,90));
            box(gx, gy + 0.012f, muzzle, 0.01f, 0.06f, 0.01f, RGB(255,220,90));
            box(gx, gy + 0.012f, muzzle, 0.025f, 0.025f, 0.025f, RGB(255,255,220));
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
        number(790, 495, 7, mags[gun], mags[gun] > 5 ? white : RGB(255,80,80));
        number(860, 505, 5, res[gun], RGB(190,180,220));
        text(790, 465, 5, gun ? "MP7" : "RIFLE", RGB(40,240,200));
        if (reload > 0) text(430, 320, 5, "RELOAD", white);
        text(410, 18, 5, "WAVE", RGB(255,60,170));
        number(500, 18, 5, wave, white);
        number(840, 18, 5, score, RGB(255,220,100));
        rect(14, 14, 144, 144, RGBA(10,5,30,150));              /* minimap */
        for (int i = 0; i < N; i++)
            for (int j = 0; j < N; j += 2)
                if (height[i][j] > 0 && i % 2) rect(156 - i * 2, 154 - j * 2, 4, 4, RGBA(170,140,210,170));
        for (int i = 0; i < MAXZ; i++)
            if (zed[i].hp > 0) rect(156 - zed[i].x, 156 - zed[i].z, 4, 4, RGB(255,50,50));
        rect(155 - px, 155 - pz, 6, 6, RGB(40,255,220));
        rect(157 - px + -sinf(yaw) * 8, 157 - pz - cosf(yaw) * 8, 3, 3, white);
        if (dead) {
            rect(0, 0, 960, 544, RGBA(40,0,30,170));
            text(312, 200, 10, "GAME OVER", RGB(255,60,120));
            text(348, 300, 6, "PRESS START", white);
        }
        if (paused) {
            static const char *items[3] = {"RESUME", "RESTART", "QUIT"};
            rect(0, 0, 960, 544, RGBA(12,4,35,190));
            text(366, 110, 10, "PAUSED", RGB(40,240,255));
            for (int i = 0; i < 3; i++) {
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
