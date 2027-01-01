/* ====================== The zombies game: points, mystery crate, bars, drops, and the sounds that go with it ====================== */

/* ---------- longer sounds. All of it is made on the build machine (maps/sound.bin); if that is missing, here ---------- */
static const int longN[L_COUNT] = {76800, 62400, 86400, 57600, 33600, 216000, 240000, 48000, 120000, 28800, 16800, 14400, 43200, 96000, 43200, 57600, 33600, 26400};
#define LONG_ALL 1300800
#define AMB_N 288000                              /* 12 s at 24 kHz, loops */
static short longS[LONG_ALL], ambS[AMB_N];
static const short *longP[L_COUNT];
static void longTable(void) { int at = 0; for (int i = 0; i < L_COUNT; i++) { longP[i] = longS + at; at += longN[i]; } }
static void playl(int id, float vol) {
    static int v; int k = 12 + v; v = (v + 1) % 8;
    voice[k].pos = 1 << 30; voice[k].d = longP[id]; voice[k].n = longN[id]; voice[k].vol = vol; voice[k].pos = 0;
}
static float sr(void) { return rand() / (float)RAND_MAX * 2 - 1; }
typedef struct { float a, b; } Reso;
static float reso(Reso *r, float x, float f, float q) {        /* state-variable band-pass: safe to sweep */
    float g = 2 * sinf(PI * f / 48000), h = x - r->a - r->b / q; r->b += g * h; r->a += g * r->b; return r->b / q;
}
/* a throat: rough pulses through three moving vowels */
static void throat(short *o, int n, float f0, float f1, const float *va, const float *vb, float rough, float breath) {
    Reso r[3] = {{0, 0}}; float ph = 0, wob = 0, lp = 0;
    for (int i = 0; i < n; i++) {
        float t = (float)i / n, env = fminf(1, t * 9) * fminf(1, (1 - t) * 3.5f) * (0.75f + 0.25f * sinf(t * 23 + sinf(t * 41)));
        if (i % 480 == 0) wob += (sr() - wob) * 0.5f;
        float f = f0 + (f1 - f0) * t + 9 * sinf(2*PI * 5.3f * i / 48000) * rough + wob * 14 * rough;
        ph += f / 48000; if (ph >= 1) { ph -= 1; lp = 0.65f + 0.35f * sr() * rough; }
        float ns = sr(), x = ((1 - ph) * (1 - ph) * 2 - 0.66f) * lp + ns * breath * (0.35f + 0.65f * (1 - ph)) + sinf(PI * ph) * 0.2f * sinf(2*PI * f * 0.5f * i / 48000) * rough, y = 0;
        for (int k = 0; k < 3; k++) y += reso(&r[k], x, va[k] + (vb[k] - va[k]) * (0.5f - 0.5f * cosf(PI * t)), 7 - k) * (k == 0 ? 2.6f : (k == 1 ? 2.1f : 1.2f));
        o[i] = (short)(tanhf((y + x * 0.12f) * 2.3f) * env * 21000);
    }
}
static void makeLong(void) {
    static const float AH[3] = {640, 1080, 2350}, OH[3] = {420, 800, 2300}, UH[3] = {330, 950, 2100}, EH[3] = {560, 1550, 2450};
    longTable(); srand(99);
    throat((short *)longP[L_GROAN1], longN[L_GROAN1], 82, 58, UH, AH, 1, 0.25f);
    throat((short *)longP[L_GROAN2], longN[L_GROAN2], 70, 96, OH, EH, 1.2f, 0.35f);
    throat((short *)longP[L_GROAN3], longN[L_GROAN3], 108, 66, AH, OH, 0.9f, 0.3f);
    throat((short *)longP[L_GROAN4], longN[L_GROAN4], 58, 74, UH, OH, 1.5f, 0.45f);
    throat((short *)longP[L_BITE], longN[L_BITE], 150, 92, EH, AH, 1.9f, 0.7f);
    float low = 0, l2 = 0;
    for (int id = L_START; id < L_COUNT; id++) {
        short *o = (short *)longP[id]; int n = longN[id]; Reso q[4] = {{0, 0}}; low = l2 = 0;
        for (int i = 0; i < n; i++) {
            float t = i / 48000.0f, ns = sr(), v = 0, e; low += (ns - low) * 0.05f; l2 += (low - l2) * 0.05f;
            if (id == L_START) {                                          /* two great drums, then a dark chord that sags */
                for (int k = 0; k < 3; k++) { float u = t - (k == 0 ? 0 : (k == 1 ? 0.62f : 0.86f)); if (u > 0) v += (sinf(2*PI*(47*u + 3.2f*(1 - expf(-u*22)))) * 1.1f + l2 * 5 * expf(-u*9)) * expf(-u * (k == 2 ? 1.9f : 4)); }
                e = fminf(1, fmaxf(0, t - 0.8f) * 0.9f) * fminf(1, (4.5f - t) * 0.7f); static const float C[5] = {73.4f, 110, 146.8f, 155.6f, 220};
                float s = 0; for (int k = 0; k < 5; k++) { float f = C[k] * (1 - 0.018f * fmaxf(0, t - 2.2f)); s += fmodf(t * f, 1) + fmodf(t * f * 1.006f, 1) - 1; }
                v += reso(&q[0], s, 260 + 520 * e, 1.1f) * e * 0.42f + sinf(2*PI*587.3f*t) * expf(-t * 1.6f) * 0.10f * (1 + sinf(2*PI*6*t) * 0.3f);
            } else if (id == L_END) {                                     /* a far-off choir, rising and letting go */
                e = fminf(1, t * 0.8f) * fminf(1, (5 - t) * 0.45f); static const float C[3][4] = {{146.8f,174.6f,220,293.7f},{130.8f,164.8f,220,261.6f},{138.6f,174.6f,207.7f,277.2f}};
                int c = t < 1.5f ? 0 : (t < 3 ? 1 : 2); float s = 0; static float p[8]; if (!i) memset(p, 0, sizeof(p)); static float f[4]; for (int k = 0; k < 4; k++) { if (!i) f[k] = C[0][k]; f[k] += (C[c][k] - f[k]) * 0.00009f; for (int j = 0; j < 2; j++) { float *g = &p[k * 2 + j]; *g += f[k] * (j ? 1.004f : 0.997f) * (1 + 0.006f * sinf(2*PI*(4.6f + k * 0.3f)*t + k + j)) / 48000; if (*g >= 1) *g -= 1; s += *g * 2 - 1; } }
                s = s * 0.5f + ns * 0.10f; v = (reso(&q[0], s, 620, 5) * 2 + reso(&q[1], s, 1050, 6) * 1.3f + reso(&q[2], s, 2600, 6) * 0.5f) * e * 0.55f + sinf(2*PI*55*t) * e * 0.25f;
            } else if (id == L_GRAB) {                                    /* bright rising shimmer */
                for (int k = 0; k < 5; k++) { static const float C[5] = {392, 523.3f, 659.3f, 784, 1046.5f}; float u = t - k * 0.07f; if (u > 0) v += (sinf(2*PI*C[k]*u) + 0.4f * sinf(2*PI*C[k]*2.01f*u)) * expf(-u * 5) * 0.2f; }
            } else if (id == L_CRATE) {                                   /* a music box that runs faster and faster, then sticks */
                static const int NT[16] = {0,7,12,8, 3,11,15,12, 0,8,14,7, 2,11,17,20}; float u = t + t * t * 0.28f, st = u * 5.2f; int k = (int)st; float w = (st - k) / (5.2f * (1 + 0.56f * t)), f = 440 * powf(2, NT[k & 15] / 12.0f);
                if (t < 2.3f) v = (sinf(2*PI*f*w) * expf(-w * 9) + sinf(2*PI*f*3.01f*w) * expf(-w * 22) * 0.45f) * 0.42f; else { w = t - 2.3f; v = (sinf(2*PI*220*w) + sinf(2*PI*311*w) + sinf(2*PI*659*w) * 0.5f) * expf(-w * 7) * 0.3f; }
            } else if (id == L_HEART) { for (int k = 0; k < 2; k++) { float u = t - k * 0.19f; if (u > 0) v += sinf(2*PI*(52*u + 1.1f*(1 - expf(-u*40)))) * expf(-u * 15) * (k ? 0.8f : 1.1f); } }
            else if (id == L_SPLAT) v = (low * 2.6f * expf(-t * 22) + reso(&q[0], ns, 900 - 1500 * t, 2) * expf(-t * 26) * 1.2f + sinf(2*PI*(150*t - 260*t*t)) * expf(-t * 20) * 0.6f);
            else if (id == L_KNIFE) v = reso(&q[0], ns, 2600 + 5200 * sinf(fminf(1, t * 7) * PI), 1.6f) * sinf(fminf(1, t * 5.5f) * PI) * 0.75f;
            else if (id == L_BUY) { for (int k = 0; k < 2; k++) { float u = t - k * 0.085f; if (u > 0) v += (sinf(2*PI*(k ? 2637 : 1976)*u) + 0.5f * sinf(2*PI*(k ? 5290 : 3960)*u)) * expf(-u * (k ? 6 : 16)) * 0.25f; } v += ns * expf(-t * 130) * 0.5f; }
            else if (id == L_DOWN) { e = expf(-t * 1.3f); v = (sinf(2*PI*(180*t - 38*t*t)) * 0.5f + sinf(2*PI*(127*t - 27*t*t)) * 0.5f + l2 * 3) * e * fminf(1, t * 30); }
            else if (id == L_HISS) { e = fminf(1, t * 25) * expf(-fmaxf(0, t - 0.35f) * 7); v = (reso(&q[0], ns, 3100 + 900 * sinf(t * 9), 1.6f) * 1.1f + reso(&q[1], ns, 6200, 2) * 0.7f + reso(&q[2], ns, 950, 3) * 0.35f * (0.6f + 0.4f * sinf(2*PI*34*t))) * e; }      /* an angry cat */
            else if (id == L_YOWL) { float u = t / 1.2f, f = 330 + 290 * sinf(fminf(1, u * 1.25f) * PI) + 14 * sinf(2*PI*17*t); static float p_; if (!i) p_ = 0; p_ += f / 48000; if (p_ >= 1) p_ -= 1; e = fminf(1, t * 14) * fminf(1, (1.2f - t) * 4); float x = p_ * 2 - 1 + ns * 0.35f; v = (reso(&q[0], x, 800 + 700 * sinf(u * PI), 4) * 1.5f + reso(&q[1], x, 2300 - 500 * u, 6) * 1.0f + reso(&q[2], x, 3600, 7) * 0.5f) * e * 0.62f; }
            else if (id == L_BOING) { float f = 92 + 120 * (1 - expf(-t * 9)) ; static float p_; if (!i) p_ = 0; p_ += f * (1 + 0.16f * sinf(2*PI*24*t) * expf(-t * 4)) / 48000; v = (sinf(2*PI*p_) + 0.45f * sinf(4*PI*p_) + 0.2f * sinf(6*PI*p_)) * expf(-t * 5.5f) * fminf(1, t * 220) * 0.8f + l2 * 5 * expf(-t * 30) + (sinf(2*PI*1210*t) + sinf(2*PI*1873*t) * 0.6f) * expf(-t * 16) * 0.09f; }      /* springs and a tight mat */
            else if (id == L_FOAM) v = (low * 3.2f * expf(-t * 9) + reso(&q[0], ns, 620 - 500 * t, 1.5f) * expf(-t * 12) * 0.7f) * fminf(1, t * 60) + sinf(2*PI*(95*t - 60*t*t)) * expf(-t * 14) * 0.6f;
            o[i] = (short)(tanhf(v * 1.15f) * 23000);
        }
    }
    /* the air of the place: a beating low drone, wind, and something metal a long way off. Every pitch fits the loop exactly */
    Reso w1 = {0, 0}, w2 = {0, 0}; enum { FADE = 24000 }; static float tail[FADE];
    for (int i = 0; i < AMB_N + FADE; i++) {
        float t = i / 24000.0f, ns = sr(), s = 2*PI*t / 12, v = 0;
        v += (sinf(s * 492) + sinf(s * 495) * 0.8f) * (0.30f + 0.10f * sinf(s * 2)) + sinf(s * 659) * 0.10f * (0.5f + 0.5f * sinf(s * 3 + 1)) + sinf(s * 1317) * 0.035f * (0.5f + 0.5f * sinf(s * 5)) + sinf(s * 1395) * 0.03f * (0.5f - 0.5f * sinf(s * 4));
        float wind = reso(&w1, ns, 2 * (330 + 170 * sinf(s * 2 + 0.6f) + 80 * sinf(s * 5)), 3) * (0.5f + 0.32f * sinf(s * 3) + 0.15f * sinf(s * 7 + 2)) + reso(&w2, ns, 2 * (900 + 300 * sinf(s * 3)), 5) * 0.14f * (0.5f + 0.5f * sinf(s * 2 + 2));
        for (int k = 0; k < 3; k++) { float u = fmodf(t + 12 - (1.7f + k * 3.9f), 12); v += (sinf(2*PI*(417 + k * 61)*u) + sinf(2*PI*(1123 + k * 97)*u) * 0.5f) * expf(-u * 1.4f) * 0.022f; }
        v = tanhf(v * 0.9f + wind * 0.9f);
        if (i < FADE) tail[i] = v;
        if (i < AMB_N) ambS[i] = (short)(v * 15000); else { float k = (i - AMB_N) / (float)FADE; ambS[i - AMB_N] = (short)((tail[i - AMB_N] * k + v * (1 - k)) * 15000); }
    }
}
/* every sound in the game, in one file */
static void *const sndBlock[5] = {snd, mus, alt, longS, ambS};
static const int sndSize[5] = {sizeof(snd), sizeof(mus), sizeof(alt), sizeof(longS), sizeof(ambS)};
static void makeAllSound(void) {
    longTable();
#ifndef BAKE
    Disk f = dopen(BK_DIR "/sound.bin");
    if (DOK(f)) {
        int h[6], ok = dread(f, h, sizeof(h)) && h[0] == (int)BK_MAGIC;
        for (int i = 0; i < 5 && ok; i++) ok = h[i + 1] == sndSize[i] && dread(f, sndBlock[i], sndSize[i]);
        dclose(f); if (ok) return;
    }
#endif
    makeSounds(); makeMusic(); makeAlt(); makeLong();
}

/* ---------- bars and the forge: placed against walls you can walk to ---------- */
enum { P_RUM, P_QUICK, P_COFFEE, P_LAST, P_FORGE, W_MP7, W_SCAR, W_LMG, BARS };      /* the last three are guns hanging on walls */
static const int wallGun[3] = {1, 0, 2};
static const char *barName[BARS] = {"IRON RUM", "QUICK MIX", "HOT ESPRESSO", "LAST CALL", "FORGE", "MP7", "SCAR", "LMG"};
static const char *barNote[BARS] = {"DOUBLE HEALTH", "FAST RELOAD", "FASTER FEET", "ONE SECOND CHANCE", "UPGRADES YOUR GUN", "MP7 OFF THE WALL", "SCAR OFF THE WALL", "LMG OFF THE WALL"};
static const int barCost[BARS] = {2500, 3000, 2000, 1500, 3000, 1000, 1500, 2500};
static const unsigned barCol[BARS] = {RGB(255,60,50), RGB(70,255,120), RGB(255,170,50), RGB(70,200,255), RGB(200,90,255), RGB(60,230,255), RGB(255,120,60), RGB(150,255,90)};
static struct { float x, y, z, yaw; int kind; } bar_[BARS];
static int barN, perk[4], own[6];
static int fighting(void) { return map != 6 && map != 9; }
static int farFrom(float x, float z, float ox_, float oz_, float d) { return (x - ox_) * (x - ox_) + (z - oz_) * (z - oz_) > d * d; }
static void placeBars(void) {
    barN = 0; if (!fighting()) return;
    pathfind(startX, 0, startZ);
    unsigned s = 77 + map * 131;
    for (int k = 0; k < BARS; k++) {
        if (k == P_FORGE && forgeX > 0) continue;              /* this map has a real forge */
        for (int t = 0; t < 24000; t++) {
            s = s * 1103515245u + 12345u; int x = 4 + (s >> 8) % 136, z = 4 + (s >> 18) % 136; int loose = t > 14000; float gap = t < 8000 ? 16 : 9;
            if (!flow[0][x][z] || flow[0][x][z] > 110 || onLava(x + 0.5f, z + 0.5f) || !farFrom(x, z, startX, startZ, 7)) continue;
            float h = height[x][z]; int ok = 1, d = (s >> 4) & 3; static const int D[4][2] = {{1,0},{-1,0},{0,1},{0,-1}}; int dx = D[d][0], dz = D[d][1];      /* d points at the wall */
            if (map != 5 && map != 14 && fabsf(h) > 0.6f) continue;
            if (map == 5 && fabsf(h) > 0.01f && h > -2.9f) continue;
            for (int a = -1; a <= 1 && ok; a++) {
                int wx = x + dx + dz * a, wz = z + dz + dx * a;
                if (!loose && (height[wx][wz] < h + 1.9f || height[wx][wz] > 30 || hole[wx][wz])) ok = 0;
                for (int b = loose ? -1 : 0; b < 3 && ok; b++) { int fx = x - dx * b + dz * a, fz = z - dz * b + dx * a; if (fabsf(height[fx][fz] - h) > 0.02f || hole[fx][fz] || !flow[0][fx][fz]) ok = 0; }
            }
            for (int i = 0; i < barN && ok; i++) ok = farFrom(x, z, bar_[i].x, bar_[i].z, gap);
            for (int i = 0; i < chestN && ok; i++) ok = farFrom(x + 0.5f, z + 0.5f, chest[i].x, chest[i].z, 3);
            for (int i = 0; i < carN && ok; i++) ok = farFrom(x, z, cars[i].x, cars[i].z, 4);
            if (!ok) continue;
            bar_[barN].x = x + 0.5f + (loose ? 0 : dx * 0.05f); bar_[barN].z = z + 0.5f + (loose ? 0 : dz * 0.05f); bar_[barN].y = h; bar_[barN].kind = k; bar_[barN++].yaw = atan2f(-dx, -dz);
            if (k < W_MP7) height[x][z] = h + 2.1f;
            break;
        }
    }
}
static void drawBar(int i, float d2, float t) {
    int k = bar_[i].kind; unsigned c = barCol[k], dark = shade(c, 0.28f), lit = shade(c, 0.85f + 0.15f * sinf(t * 5 + i)); float y = bar_[i].y;
    model(bar_[i].x, bar_[i].z, bar_[i].yaw); oy = y; int from = nv;
    if (k >= W_MP7) {                                          /* a neon sign in the shape of the gun */
        static const float line[3][16][4] = {                  /* strokes: x0 y0 x1 y1 */
            {{-.34f,.05f,.22f,.05f},{.22f,.05f,.22f,-.05f},{.22f,-.05f,.06f,-.05f},{.06f,-.05f,.03f,-.26f},{.03f,-.26f,-.06f,-.26f},{-.06f,-.26f,-.05f,-.05f},{-.05f,-.05f,-.34f,-.05f},{-.34f,-.05f,-.34f,.05f},{.22f,0,.40f,0},{-.20f,-.05f,-.22f,-.16f}},
            {{-.20f,.06f,.30f,.06f},{.30f,.06f,.30f,-.04f},{.30f,-.04f,.06f,-.04f},{.06f,-.04f,.02f,-.22f},{.02f,-.22f,-.06f,-.20f},{-.06f,-.20f,-.04f,-.04f},{-.04f,-.04f,-.12f,-.04f},{-.12f,-.04f,-.17f,-.20f},{-.17f,-.20f,-.24f,-.18f},{-.24f,-.18f,-.20f,-.04f},{-.20f,-.04f,-.46f,-.12f},{-.46f,-.12f,-.46f,.05f},{-.46f,.05f,-.20f,.06f},{.30f,.01f,.48f,.01f},{.02f,.10f,-.12f,.10f}},
            {{-.20f,.08f,.26f,.08f},{.26f,.08f,.26f,-.05f},{.26f,-.05f,.12f,-.05f},{.12f,-.05f,.12f,-.24f},{.12f,-.24f,-.08f,-.24f},{-.08f,-.24f,-.08f,-.05f},{-.08f,-.05f,-.20f,-.05f},{-.20f,-.05f,-.24f,-.20f},{-.20f,-.05f,-.46f,-.12f},{-.46f,-.12f,-.46f,.07f},{-.46f,.07f,-.20f,.08f},{.26f,.02f,.50f,.02f},{.40f,.02f,.34f,-.18f},{.40f,.02f,.46f,-.18f}}};
        box(0, 1.70f, -0.37f, 0.56f, 0.34f, 0.025f, RGB(22,18,32)); box(0, 2.05f, -0.35f, 0.57f, 0.012f, 0.03f, shade(c, 0.5f)); box(0, 1.35f, -0.35f, 0.57f, 0.012f, 0.03f, shade(c, 0.5f));
        float flick = sinf(t * 31 + i) * sinf(t * 3.1f + i) > 0.93f ? 0.35f : 1;
        for (int j = 0; j < 16; j++) { const float *q = line[k - W_MP7][j]; float dx = q[2] - q[0], dy = q[3] - q[1], l = sqrtf(dx * dx + dy * dy); if (l < 0.01f) continue;
            for (int w = 0; w < 2; w++) { float n = (w ? 0.006f : 0.016f) / l, z = w ? -0.328f : -0.335f, A[3] = {q[0] - dy * n, 1.74f + q[1] + dx * n, z}, B[3] = {q[2] - dy * n, 1.74f + q[3] + dx * n, z}, C[3] = {q[2] + dy * n, 1.74f + q[3] - dx * n, z}, E[3] = {q[0] + dy * n, 1.74f + q[1] - dx * n, z}; quad(A, B, C, E, w ? shade(RGB(255,250,240), flick) : shade(c, flick)); } }
        return;
    }
    box(0, 1.0f, -0.08f, 0.46f, 1.0f, 0.34f, dark); box(0, 0.06f, 0, 0.5f, 0.06f, 0.42f, RGB(34,34,42));
    box(0, 0.62f, 0.27f, 0.40f, 0.34f, 0.03f, shade(c, 0.5f));
    for (int s = -1; s <= 1; s += 2) { box(s * 0.45f, 1.05f, 0.28f, 0.035f, 0.95f, 0.05f, RGB(206,210,220)); box(s * 0.30f, 0.62f, 0.31f, 0.02f, 0.3f, 0.01f, RGB(206,210,220)); }
    box(0, 0.40f, 0.33f, 0.2f, 0.09f, 0.05f, RGB(18,18,24));
    bakedTint(dbuf, from, nv, bar_[i].x, y, bar_[i].z);
    box(0, 1.36f, 0.275f, 0.37f, 0.30f, 0.015f, shade(c, 0.35f));
    if (k == P_FORGE) { box(0, 1.36f, 0.30f, 0.20f, 0.05f, 0.02f, lit); box(0, 1.27f, 0.30f, 0.06f, 0.08f, 0.02f, lit); box(0, 1.20f, 0.30f, 0.14f, 0.025f, 0.02f, lit); }
    else { box(0, 1.30f, 0.30f, 0.085f, 0.15f, 0.02f, lit); box(0, 1.50f, 0.30f, 0.035f, 0.07f, 0.02f, lit); box(0, 1.31f, 0.322f, 0.06f, 0.05f, 0.004f, RGB(255,255,240)); }
    for (int s = -1; s <= 1; s += 2) box(s * 0.42f, 1.36f, 0.30f, 0.014f, 0.32f, 0.012f, lit);
    box(0, 2.13f, 0, 0.52f, 0.15f, 0.30f, RGB(20,18,28)); box(0, 2.30f, 0, 0.52f, 0.02f, 0.31f, lit); box(0, 1.96f, 0.0f, 0.52f, 0.02f, 0.33f, lit);
    if (d2 > 900) return;
    const char *n = barName[k]; float s = 0.94f / (strlen(n) * 4 - 1), u = -0.47f;                      /* name in lights */
    for (; *n; n++, u += 4 * s) { const char *q = strchr(fontKeys, *n); if (!q) continue; for (int b = 0; b < 15; b++) if (fontBits[q - fontKeys] >> (14 - b) & 1) { float x = u + b % 3 * s, yy = 2.13f + (2.5f - b / 3) * s;
        float A[3] = {x, yy, 0.305f}, B[3] = {x + s, yy, 0.305f}, C[3] = {x + s, yy - s, 0.305f}, E[3] = {x, yy - s, 0.305f}; quad(A, B, C, E, RGB(255,250,235)); } }
}

/* ---------- things the dead leave behind ---------- */
enum { D_AMMO, D_DEADEYE, D_CASH, D_NUKE, DROPS };
static const char *dropName[DROPS] = {"MAX AMMO", "DEADEYE", "DOUBLE CASH", "SKYFIRE"};
static const unsigned dropCol[DROPS] = {RGB(90,255,120), RGB(255,80,70), RGB(255,210,60), RGB(255,140,40)};
static struct { float x, y, z, t; int kind; } drop[5];
static int dropsLeft, dropNext;
static float deadeye, cash, sayLeft; static const char *sayT = ""; static unsigned sayC;
static void shout(const char *t, unsigned c) { sayT = t; sayC = c; sayLeft = 2.6f; }
/* HEAT: kills close together fill it. Full, it can be spent on VICE: the club track, double money and quick hands while it lasts */
static float heat, vice, heatHold;
static void heatUp(float k) { if (vice > 0) { vice = fminf(15, vice + 0.4f); return; } float was = heat; heat = fminf(1, heat + k); heatHold = 3.5f; if (was < 1 && heat >= 1) playl(L_GRAB, 0.6f); }
static void viceTick(float dt, int resting) { if (vice > 0) { vice -= dt; return; } if (!resting && heat < 1 && (heatHold -= dt) <= 0) heat = fmaxf(0, heat - 0.035f * dt); }
static int pay(int n) { return n * (cash > 0 ? 2 : 1) * (vice > 0 ? 2 : 1); }
static void maybeDrop(float x, float y, float z) {
    if (!fighting() || dropsLeft <= 0 || rand() % 20) return;
    for (int i = 0; i < 5; i++) if (drop[i].t <= 0) { drop[i].x = x; drop[i].y = y; drop[i].z = z; drop[i].t = 26; drop[i].kind = dropNext = (dropNext + 1 + rand() % 2) % DROPS; dropsLeft--; playl(L_GRAB, 0.35f); return; }
}
static void drawDrop(int i, float t) {
    if (drop[i].t < 6 && ((int)(drop[i].t * 5) & 1)) return;             /* blinking: nearly gone */
    unsigned c = dropCol[drop[i].kind]; model(drop[i].x, drop[i].z, t * 2.2f); oy = drop[i].y + 0.95f + sinf(t * 2.6f) * 0.08f;
    switch (drop[i].kind) {
    case D_AMMO: box(0, 0, 0, 0.26f, 0.15f, 0.14f, shade(c, 0.55f)); for (int k = -1; k <= 1; k++) { box(k * 0.15f, 0.22f, 0, 0.045f, 0.1f, 0.045f, RGB(232,184,70)); box(k * 0.15f, 0.35f, 0, 0.028f, 0.04f, 0.028f, RGB(206,120,70)); } break;
    case D_DEADEYE: box(0, 0.06f, 0, 0.19f, 0.17f, 0.17f, RGB(240,236,222)); box(0, -0.15f, 0.02f, 0.12f, 0.06f, 0.13f, RGB(224,218,200)); for (int s = -1; s <= 1; s += 2) { box(s * 0.085f, 0.06f, 0.165f, 0.05f, 0.05f, 0.012f, c); } box(0, -0.03f, 0.17f, 0.02f, 0.03f, 0.01f, RGB(30,10,14)); break;
    case D_CASH: for (int k = 0; k < 2; k++) { model(drop[i].x, drop[i].z, t * 2.2f); oy = drop[i].y + 0.95f + k * 0.2f - 0.1f; box(0, 0, 0, 0.25f, 0.075f, 0.13f, RGB(90,190,110)); box(0, 0, 0, 0.06f, 0.08f, 0.135f, c); } break;
    default: box(0, 0.02f, 0, 0.1f, 0.24f, 0.1f, c); box(0, 0.30f, 0, 0.055f, 0.06f, 0.055f, RGB(255,230,190)); for (int s = -1; s <= 1; s += 2) { box(s * 0.13f, -0.2f, 0, 0.05f, 0.08f, 0.02f, RGB(70,70,84)); box(0, -0.2f, s * 0.13f, 0.02f, 0.08f, 0.05f, RGB(70,70,84)); } }
}

/* ---------- mystery crate: one of the chests, and it does not stay for ever ---------- */
static int crateAt = -1, crateUses, crateGun = -1; static float crateT;         /* crateT > 0: spinning; -8..0: gun waiting to be taken */
static const char *gname[6] = {"SCAR", "MP7", "LMG", "RAY", "RPG", "PISTOL"};
static void crateMove(void) { int was = crateAt; if (!fighting() || chestN < 1) { crateAt = -1; return; } for (int k = 0; k < 20; k++) { crateAt = rand() % chestN; if (crateAt != was && farFrom(chest[crateAt].x, chest[crateAt].z, startX, startZ, 10)) break; } crateUses = 0; crateGun = -1; }

/* camera-facing soft light, and a tall beam */
static void glowDot(float x, float y, float z, float r, unsigned c, float yaw) {
    float rx = -cosf(yaw), rz = sinf(yaw); unsigned e = c & 0xFFFFFF;
    for (int i = 0; i < 6; i++) { float a = i * PI / 3, b = a + PI / 3; add(x, y, z, c); add(x + rx * cosf(a) * r, y + sinf(a) * r, z + rz * cosf(a) * r, e); add(x + rx * cosf(b) * r, y + sinf(b) * r, z + rz * cosf(b) * r, e); }
}
static void beam(float x, float y, float z, float w, float h, unsigned c, float px, float pz) {
    float dx = px - x, dz = pz - z, l = sqrtf(dx * dx + dz * dz) + 0.01f, rx = dz / l * w, rz = -dx / l * w; unsigned e = c & 0xFFFFFF;
    for (int s = -1; s <= 1; s += 2) { add(x, y, z, c); add(x + s * rx, y, z + s * rz, e); add(x + s * rx, y + h, z + s * rz, e); add(x, y, z, c); add(x + s * rx, y + h, z + s * rz, e); add(x, y + h, z, e); }
}
static void sway(const Zombie *e, int i, float *lean, float *roll) { *lean = 9 + 5 * sinf(e->t * 3.5f + i); *roll = 7 * sinf(e->t * 3.5f + i * 1.7f); }
static void eyes(const Zombie *e, int i, float yaw) {
#ifndef BAKE
    if (map == 3 && e->hp > 0) { const float (*p)[3] = catS[i].eye; float fx = sinf(e->yaw), fz = cosf(e->yaw), to = fx * (camX - e->x) + fz * (camZ_ - e->z); if (to > 0) for (int k = 0; k < 2; k++) glowDot(p[k][0] + fx * 0.03f, p[k][1], p[k][2] + fz * 0.03f, 0.075f * catSize(e), (catEye[(i * 5 + i / 6) % COATS] & 0xFFFFFF) | 85u << 24, yaw); return; }
#endif
    if (e->hp <= 0 || map == 3 || blocky) return;
    float l, r, sc = e->kind == 2 ? 1.22f : 1; sway(e, i, &l, &r); l *= PI / 180; r *= PI / 180; float s = sinf(e->yaw), c = cosf(e->yaw), up = e->rise > 0 ? -1.9f * e->rise / RISE : 0;
    for (int k = -1; k <= 1; k += 2) {
        float x = k * 0.0345f, y = 1.757f, z = 0.125f, a = x * cosf(r) - y * sinf(r), b = x * sinf(r) + y * cosf(r), h = b * cosf(l) - z * sinf(l), f = b * sinf(l) + z * cosf(l);
        glowDot(e->x + (a * c + f * s) * sc, e->y + up + h * sc, e->z + (-a * s + f * c) * sc, 0.042f * sc, RGBA(255,150,30,235), yaw);
    }
}
