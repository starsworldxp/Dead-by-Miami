/* ====================== Recorded voices, the map picker's pictures, and the report you can scan ====================== */
#ifdef __vita__
#include <psp2/power.h>
static void fullSpeed(void) { scePowerSetArmClockFrequency(444); scePowerSetBusClockFrequency(222); scePowerSetGpuClockFrequency(222); scePowerSetGpuXbarClockFrequency(166); }
#else
static void fullSpeed(void) {}
#endif

static int keepBest(int m, int w, int score); static void repDraw(void); static int report;
enum { I_RESUME, I_SKIN, I_BODY, I_START, I_RADAR, I_FOV, I_TILT, I_GRAPHICS, I_STEADY, I_AGAIN, I_MAPS, I_SPEED, I_REPORT, I_QUIT, ITEMS };
#define PAUSEY 108
#define PAUSEH 30
/* the heat bar, under the crosshair at the foot of the screen */
static void viceBar(float t) {
    float k = vice > 0 ? vice / 15 : heat; unsigned c = vice > 0 ? (beatAt / BEAT & 1 ? RGB(60,230,255) : RGB(255,60,170)) : (heat >= 1 ? RGB(255,90 + 80 * sinf(t * 9),190) : RGB(255,60,150));
    if (k <= 0.01f) return;
    rect(388, 518, 184, 12, RGBA(8,4,16,160)); rect(390, 520, 180 * k, 8, c);
    if (vice <= 0 && heat >= 1) text(480 - 30 * 6 + 2, 502, 3, "TAP THE BACK TWICE OR PAD LEFT", RGB(255,200,235));
}
/* ---------- voices: maps/voices.bin, made from tools/bake/voices ---------- */
enum { V_MOAN, V_RAGE, V_BITE, V_PAIN, V_DEATH, V_SPLAT, V_KINDS };
#define VOX_MAX 1000000
static short voxS[VOX_MAX]; static struct { int at, n; } voxC[64]; static int voxFirst[V_KINDS], voxMany[V_KINDS], voxOn;
static void voicesLoad(void) {
    Disk f = dopen(BK_DIR "/voices.bin"); int h[2], t[128], at = 0; if (!DOK(f)) return;
    if (dread(f, h, 8) && h[0] == (int)BK_MAGIC && h[1] > 0 && h[1] <= 64 && dread(f, t, h[1] * 8)) {
        int ok = 1;
        for (int i = 0; i < h[1] && ok; i++) { int k = t[i * 2]; ok = k >= 0 && k < V_KINDS && t[i * 2 + 1] > 2 && at + t[i * 2 + 1] <= VOX_MAX; if (!ok) break; if (!voxMany[k]++) voxFirst[k] = i; voxC[i].at = at; voxC[i].n = t[i * 2 + 1]; at += voxC[i].n; }
        voxOn = ok && dread(f, voxS, at * 2); for (int k = 0; k < V_KINDS; k++) if (!voxMany[k]) voxOn = 0;
    }
    dclose(f);
}
static void voxPlay(int kind, float pitch, float left, float right, float clear) {
    static int last[V_KINDS]; int c = -1, k = rand() % voxMany[kind]; if (k == last[kind]) k = (k + 1) % voxMany[kind];       /* never the same one twice running */
    last[kind] = k; k += voxFirst[kind]; unsigned far = 0;
    for (int i = 0; i < 10 && c < 0; i++) if (vox[i].pos >= vox[i].end) c = i;
    if (c < 0) { if (kind == V_MOAN) return; for (int i = 0; i < 10; i++) if (vox[i].pos >= far) { far = vox[i].pos; c = i; } }
    vox[c].end = 0; vox[c].d = voxS + voxC[k].at; vox[c].step = (unsigned)(2048 * pitch); vox[c].l = left; vox[c].r = right; vox[c].lp = clear; vox[c].z = 0; vox[c].pos = 0;
    __sync_synchronize(); vox[c].end = (unsigned)(voxC[k].n - 2) << 12;
}
/* heard from where it stands: quieter and duller further off, and to the proper side */
static void voiceAt(int kind, float x, float y, float z, float px, float py, float pz, float yaw, float throat, float loud) {
    if (!voxOn) { playl(kind == V_BITE ? L_BITE : L_GROAN1 + rand() % 4, kind == V_BITE ? 0.9f : 0.4f); return; }
    float dx = x - px, dz = z - pz, d = sqrtf(dx * dx + dz * dz + (y - py) * (y - py)) + 0.01f, v = loud / (1 + d * d / 70);
    if (d > 45) return;
    float pan = d < 0.6f ? 0 : (-dx * cosf(yaw) + dz * sinf(yaw)) / d * 0.75f, behind = (dx * sinf(yaw) + dz * cosf(yaw)) / d < -0.2f;
    voxPlay(kind, throat * (0.95f + rand() % 100 * 0.001f), v * sqrtf(0.5f - pan * 0.5f) * 1.3f, v * sqrtf(0.5f + pan * 0.5f) * 1.3f, fmaxf(0.10f, (behind ? 0.5f : 0.9f) - d * 0.022f));
}
static float throatOf(const Zombie *e, int i) { return (e->kind == 2 ? 0.74f : (e->kind == 1 ? 1.05f : 0.95f)) * (0.90f + (i * 7 % 11) * 0.018f); }      /* each keeps its own voice */
static void splat(void) { if (voxOn) voxPlay(V_SPLAT, 0.9f + rand() % 100 * 0.003f, 0.75f, 0.75f, 0.95f); else playl(L_SPLAT, 1); }
/* one of the living dead speaks, nearer ones more often; returns the wait before the next */
static float crowd(float px, float py, float pz, float yaw, int alive) {
    int who = -1; float best = 1e9f;
    for (int i = 0; i < MAXZ; i++) { if (zed[i].hp <= 0) continue; float dx = zed[i].x - px, dz = zed[i].z - pz, s = (sqrtf(dx * dx + dz * dz) + 3) * (0.4f + rand() % 100 * 0.012f); if (s < best) { best = s; who = i; } }
    if (who < 0) return 0.5f;
    const Zombie *e = &zed[who]; float dx = e->x - px, dz = e->z - pz; int near_ = dx * dx + dz * dz < 64;
    if (map == 3) { playl(near_ || rand() % 3 == 0 ? L_HISS : L_YOWL, fminf(0.9f, 5 / (4 + sqrtf(dx * dx + dz * dz)))); return 0.8f + 2.4f / (1 + alive * 0.22f) + rand() % 100 * 0.013f; }
    voiceAt((near_ || e->kind == 1 || wave > 6) && rand() % 3 ? V_RAGE : V_MOAN, e->x, e->y, e->z, px, py, pz, yaw, throatOf(e, who), near_ ? 1.0f : 0.8f);
    return 0.45f + 1.9f / (1 + alive * 0.22f) + rand() % 100 * 0.011f;
}

/* ---------- the map picker ---------- */
static int menuOn, picNow = -1, picSlot, picShown = -1; static float dwell, picFade = 1; static GLuint picTex[2];
static void picSend(void) {                                  /* the picture that was read, to the graphics chip */
    picSlot ^= 1; glBindTexture(GL_TEXTURE_2D, picTex[picSlot]);
    glCompressedTexImage2D(GL_TEXTURE_2D, 0, GL_COMPRESSED_RGB_S3TC_DXT1_EXT, PICW, PICH, 0, sizeof(pic), pic); sceGxmTransferFinish(); texSetup(GL_CLAMP_TO_EDGE, GL_LINEAR);
    glBindTexture(GL_TEXTURE_2D, 0);
}
static int picLoad(int i) {                                  /* straight away, with no thread about */
    picStop();
    if (!picRead(i)) return 0;
    picHave = -1; picSend(); picShown = i; return 1;
}
static GLuint cardTex;
static void menuInit(void) {                                 /* one sheet holds every card, name and prompt, so browsing never touches the memory card */
    glGenTextures(2, picTex); glGenTextures(1, &cardTex); Disk f = dopen(BK_DIR "/cards.bin"); if (!DOK(f)) return;
    unsigned char *p = (unsigned char *)sbuf; if (dread(f, p, 1024 * 1024 / 2)) {
        glBindTexture(GL_TEXTURE_2D, cardTex); glCompressedTexImage2D(GL_TEXTURE_2D, 0, GL_COMPRESSED_RGB_S3TC_DXT1_EXT, 1024, 1024, 0, 1024 * 1024 / 2, p); sceGxmTransferFinish(); texSetup(GL_CLAMP_TO_EDGE, GL_LINEAR); glBindTexture(GL_TEXTURE_2D, 0); menuOn = 1; picLoad(0); preStart(); }
    dclose(f);
}
static void picQuad(int slot, unsigned alpha, float t, float x0, float y0, float x1, float y1) {
    float z = 0.06f + 0.05f * sinf(t * 0.21f), w = 1 - z, tall_ = fminf(w, w * 2 * (y1 - y0) / (x1 - x0));             /* never stretched: a wide frame shows less of the top and bottom */
    float u = z * (0.5f + 0.5f * sinf(t * 0.13f)), v = (1 - tall_) * (0.48f + 0.10f * cosf(t * 0.17f));                  /* a slow drift keeps it alive */
    static Vert q[4]; static float uv[8]; float X[4] = {x0, x1, x1, x0}, Y[4] = {y0, y0, y1, y1};
    for (int i = 0; i < 4; i++) { Vert k = {X[i], Y[i], 0, 0xFFFFFF | alpha << 24}; q[i] = k; uv[i * 2] = u + (i == 1 || i == 2 ? w : 0); uv[i * 2 + 1] = v + (i > 1 ? tall_ : 0); }
    glBindTexture(GL_TEXTURE_2D, picTex[slot]); glVertexPointer(3, GL_FLOAT, sizeof(Vert), q); glColorPointer(4, GL_UNSIGNED_BYTE, sizeof(Vert), &q[0].c); glTexCoordPointer(2, GL_FLOAT, 0, uv); glDrawArrays(GL_QUADS, 0, 4);
}
/* a postmark: a ring, its round, and wavy lines. Bronze, silver, gold */
static void stamp(float x, float y, float r, int k, int got) {
    static const unsigned C[3] = {RGB(214,130,70), RGB(205,214,230), RGB(255,210,70)}; static const int R_[3] = {5, 10, 15};
    unsigned c = got ? C[k] : RGBA(150,140,170,70); disk(x, y, r, c); disk(x, y, r * 0.84f, got ? RGB(38,16,50) : RGBA(20,10,34,160)); number(x - (R_[k] > 9 ? r * 0.56f : r * 0.24f), y - r * 0.4f, r * 0.16f, R_[k], c);
}
/* true when this beats the best round on this map */
static int keepBest(int m, int w, int score) {
    int better = 0; if (m >= 0 && m < 24 && fighting()) { better = w > sav.best[m]; if (better) sav.best[m] = w; if (score > sav.score[m]) sav.score[m] = score; }
    sav.pinball = hiscore; saveWrite(); return better;
}
/* game over: a postcard from wherever it got you */
static float cardT; static int cardNew;
static void postcard(float dt, int m, int w, int kills, int score) {
    int at = 0; for (int i = 0; i < MAPS; i++) if (ids[i] == m) at = i;
    if (cardT == 0) picLoad(at);
    float was = cardT; cardT += dt; if (cardT < 1.1f) { nv = 0; rect(0, 0, 960, 544, RGBA(120,0,20,(unsigned)(200 * fminf(1, cardT)))); draw(dbuf, 0, nv); return; }
    float in = fminf(1, (cardT - 1.1f) * 3), drop_ = (1 - in) * (1 - in) * 560; unsigned white = RGB(255,255,255), ink = RGB(60,36,70), pink = RGB(255,50,140);
    nv = 0; rect(0, 0, 960, 544, RGBA(14,4,26,235)); rect(64, 26 - drop_ + 8, 840, 478, RGBA(0,0,0,120)); rect(56, 22 - drop_, 840, 478, RGB(250,244,230)); draw(dbuf, 0, nv);
    glEnableClientState(GL_TEXTURE_COORD_ARRAY); glEnable(GL_TEXTURE_2D); glMatrixMode(GL_TEXTURE); glLoadIdentity(); glMatrixMode(GL_MODELVIEW);
    picQuad(picSlot, 255, clockT, 74, 40 - drop_, 878, 360 - drop_);
    glDisableClientState(GL_TEXTURE_COORD_ARRAY); glDisable(GL_TEXTURE_2D); glBindTexture(GL_TEXTURE_2D, 0);
    nv = 0; float y = -drop_, s = 13; const char *n = mapName[at]; if (strlen(n) * 4 * s > 760) s = 760.0f / (strlen(n) * 4);
    text(98, 58 + y, 4, "GREETINGS FROM", ink); text(96, 56 + y, 4, "GREETINGS FROM", white); text(100, 92 + y, s, n, ink); text(96, 88 + y, s, n, RGB(255,214,70));
    text(92, 380 + y, 6, "WISH YOU WERE HERE", pink);
    text(92, 428 + y, 4, "ROUND", ink); number(184, 428 + y, 4, w, pink); text(250, 428 + y, 4, "KILLS", ink); number(342, 428 + y, 4, kills, pink); text(420, 428 + y, 4, "SCORE", ink); number(512, 428 + y, 4, score, pink);
    text(92, 462 + y, 3, "BEST ROUND HERE", RGB(130,110,130)); number(284, 462 + y, 3, sav.best[m], ink); text(340, 462 + y, 3, "KILLS EVER", RGB(130,110,130)); number(472, 462 + y, 3, sav.kills, ink);
    for (int k = 0; k < 3; k++) {                          /* stamped one after another */
        float t = cardT - 1.7f - k * 0.35f; int got = stamps(m) > k; if (t < 0) continue;
        if (got && was - 1.7f - k * 0.35f < 0) { play(S_CLICK); playl(L_SPLAT, 0.5f); }
        stamp(700 + k * 72, 430 + y, 32 * (got ? 1 + 1.6f * fmaxf(0, 1 - t * 7) : 1), k, got);
    }
    if (cardNew && cardT > 2.2f && ((int)(cardT * 3) & 3)) text(604, 378 + y, 4, "NEW BEST ROUND", RGB(230,90,20));
    if (cardT > 2) { text(228, 512, 4, "START  AGAIN", white); text(560, 512, 4, "CIRCLE  MAPS", white); }
    draw(dbuf, 0, nv);
}
/* ---- the picker: the chosen map's picture on top, 20 cards in two rows under it. Places on the sheet match tools/art/cards.py ---- */
#define CARDW 94
#define PICB 300                                             /* where the picture ends */
static float cardX(int i) { return 1 + i % 10 * 96; }
static float cardY(int i) { return i < 10 ? 350 : 447; }
static int cardAt(int x, int y) { for (int i = 0; i < MAPS; i++) if (x >= cardX(i) - 1 && x < cardX(i) + CARDW + 1 && y >= cardY(i) - 1 && y < cardY(i) + CARDW + 2) return i; return -1; }
static Vert cq[480]; static float cuv[960]; static int cqN;
static void sheet(float u, float v, float w, float h, float x, float y, float k, unsigned c) {       /* a piece of the sheet, k times its size */
    if (cqN > 476) return;
    float X[4] = {x, x + w * k, x + w * k, x}, Y[4] = {y, y, y + h * k, y + h * k}, U[4] = {u, u + w, u + w, u}, V[4] = {v, v, v + h, v + h};
    for (int i = 0; i < 4; i++) { Vert q = {X[i], Y[i], 0, c}; cuv[cqN * 2] = U[i] / 1024; cuv[cqN * 2 + 1] = V[i] / 1024; cq[cqN++] = q; }
}
static void slab_(float x, float y, float w, float h, unsigned c) { int n = cqN; sheet(1019, 1019, 2, 2, x, y, 1, c); if (cqN > n) { cq[n + 1].x = cq[n + 2].x = x + w; cq[n + 2].y = cq[n + 3].y = y + h; } }      /* plain colour */
static void sheetDraw(void) {
    glBindTexture(GL_TEXTURE_2D, cardTex); glVertexPointer(3, GL_FLOAT, sizeof(Vert), cq); glColorPointer(4, GL_UNSIGNED_BYTE, sizeof(Vert), &cq[0].c); glTexCoordPointer(2, GL_FLOAT, 0, cuv); glDrawArrays(GL_QUADS, 0, cqN);
}
static void menuDraw(int pick, float dt, int loading) {
    static float grow; if (pick != picNow) { picNow = pick; dwell = 0; grow = 0; preWant = -1; }
    dwell += dt; grow = fminf(1, grow + dt * 7); if (dwell > 0.3f || loading) preWant = ids[pick] == loadedMap ? -1 : ids[pick];       /* read it ready while you look */
    if (picShown != pick && !loading) {                      /* the picture comes in the background, then fades in over the last one */
        if (!preOk) { if (picLoad(pick)) picFade = 0; picShown = pick; }
        else if (picHave == pick) { picSend(); picShown = pick; picFade = 0; picWant = -1; picHave = -1; }
        else picWant = pick;
    }
    picFade = fminf(1, picFade + dt * 5);
    glDisable(GL_FOG); glDisable(GL_DEPTH_TEST); glDepthMask(GL_TRUE); glClearColor(17 / 255.0f, 22 / 255.0f, 27 / 255.0f, 1); glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glMatrixMode(GL_TEXTURE); glLoadIdentity(); glMatrixMode(GL_PROJECTION); glLoadIdentity(); glOrtho(0, 960, 544, 0, -1, 1); glMatrixMode(GL_MODELVIEW); glLoadIdentity();
    glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glEnableClientState(GL_VERTEX_ARRAY); glEnableClientState(GL_COLOR_ARRAY); glEnableClientState(GL_TEXTURE_COORD_ARRAY); glEnable(GL_TEXTURE_2D);
    static int seen1; seen1 += picShown == pick && picFade == 0;
    if (picFade < 1 && seen1 > 1) picQuad(picSlot ^ 1, 255, clockT, 0, 0, 960, PICB);
    if (picShown >= 0) picQuad(picSlot, (unsigned)(255 * picFade), clockT, 0, 0, 960, PICB);
    const unsigned white = 0xFFFFFFFFu, dim = RGB(170,174,180), orange = RGB(240,142,62), gold = RGB(255,214,70); int m = ids[pick], best = sav.best[m]; cqN = 0;
    for (int k = 0; k < 12; k++) { slab_(0, k * 4, 960, 4, RGBA(10,14,18, 150 - k * 12)); slab_(0, PICB - 4 - k * 3, 960, 3, RGBA(17,22,27, 120 - k * 10)); }      /* darker where words go */
    slab_(0, PICB, 960, 544 - PICB, RGB(17,22,27)); slab_(0, PICB, 960, 2, orange); slab_(0, PICB + 2, 960, 44, RGB(24,31,37));
    for (int i = 0; i < MAPS; i++) if (i != pick) sheet(i % 10 * 96 + 1, i / 10 * 96 + 1, CARDW, CARDW, cardX(i), cardY(i), 1, dim);
    float k = 1 + 0.10f * grow, x = fminf(960 - CARDW * k - 4, fmaxf(4, cardX(pick) - CARDW * (k - 1) / 2)), y = fminf(540 - CARDW * k, cardY(pick) - CARDW * (k - 1) / 2), w = CARDW * k;
    for (int g = 0; g < 4; g++) { float q = 4 + g * 2.0f; slab_(x - q, y - q, w + q * 2, w + q * 2, RGBA(240,120,40, 34)); }
    slab_(x - 3, y - 3, w + 6, w + 6, white); sheet(pick % 10 * 96 + 1, pick / 10 * 96 + 1, CARDW, CARDW, x, y, k, white);
    sheetDraw();
    cqN = 0; glBlendFunc(GL_ONE, GL_ONE);                   /* words: light added to what is there */
    sheet(0, 650, 256, 50, 14, 2, 0.94f, white); sheet(296, 656, 200, 44, 262, 5, 1, white);
    if (loading) sheet(400, 704, 130, 44, 816, 6, 1, white); else sheet(0, 704, 340, 44, 612, 6, 1, grow < 1 || sinf(clockT * 3) > -0.6f ? white : RGB(190,190,186));
    sheet(pick % 3 * 340 + 4, 202 + pick / 3 * 62, 330, 58, 480 - 168 * 0.8f, PICB + 1, 0.8f, gold);
    if (best > 0) { sheet(600, 708, 112, 34, 14, PICB + 7, 1, white); int d[3], n = 0; for (int v = best; v && n < 3; v /= 10) d[n++] = v % 10; for (int i = 0; i < n; i++) sheet(d[n - 1 - i] * 28, 752, 28, 40, 130 + i * 20, PICB + 3, 0.95f, white); }
    else if (m != 6 && m != 9) sheet(740, 708, 150, 34, 14, PICB + 7, 1, white);
    sheetDraw(); glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDisableClientState(GL_TEXTURE_COORD_ARRAY); glDisable(GL_TEXTURE_2D); glBindTexture(GL_TEXTURE_2D, 0);
    buf = dbuf; cap = 220000; nv = 0;
    if (m != 6 && m != 9) for (int q = 0; q < 3; q++) stamp(846 + q * 44, PICB + 24, 18, q, stamps(m) > q);
    if (report) { nv = 0; repDraw(); }
    draw(dbuf, 0, nv); glDisableClientState(GL_VERTEX_ARRAY); glDisableClientState(GL_COLOR_ARRAY); vglSwapBuffers(GL_FALSE);
    if (loading) { glFinish(); picStop(); preStop(); }
}

/* ---------- report: real numbers from this Vita, as a code to scan ---------- */
/* Every frame is timed in four parts: game logic, building the picture, handing it to the graphics chip, waiting for that chip.
 * rep[0] and [1] are the speed test's old and new drawing, rep[2] is normal play */
#define BENCH_LEG 6
#define BENCH_T (4 * BENCH_LEG)
static struct { float sum, worst, part[4]; int n, slow, most; unsigned short bin[100]; } rep[3]; static int repOn = 2; static float speedT; static char repText[155];
static float partNow[4];
static void mark(int k) { static SceUInt64 t; SceUInt64 n = sceKernelGetProcessTimeWide(); if (k >= 0) partNow[k] = (n - t) / 1000.0f; t = n; }
static void repReset(void) { memset(&rep[2], 0, sizeof(rep[2])); repOn = 2; }
static void repFrame(float ms) {
    static int skip; if (repOn < 0) return; __typeof__(rep[0]) *r = &rep[repOn];
    if (!r->n && !r->sum) { r->sum = 0.001f; skip = 20; } if (skip > 0) { skip--; return; }        /* let it settle */
    if (ms > 1500) return;                       /* the console was asleep */
    r->sum += ms; r->n++; if (ms > r->worst) r->worst = ms; if (ms > 50) r->slow++; r->bin[ms < 99 ? (int)ms : 99]++;
    for (int k = 0; k < 4; k++) r->part[k] += partNow[k];
    int z = 0; for (int i = 0; i < MAXZ; i++) z += zed[i].hp > 0; if (z > r->most) r->most = z;
}
static int repLow(int k) { int want = rep[k].n / 100 + 1, i = 99; for (int c = 0; i > 1 && (c += rep[k].bin[i]) < want; i--) {} return 1000 / (i + 1); }      /* the slowest 1 in 100 */
static int repText1(char *o, int room, int k) {
    float n = rep[k].n > 0 ? rep[k].n : 1;
    return snprintf(o, room, "%d/%d/%d T%d-%d-%d-%d", rep[k].sum > 1 ? (int)(rep[k].n * 1000 / rep[k].sum + 0.5f) : 0, repLow(k), (int)rep[k].worst, (int)(rep[k].part[0] / n * 10), (int)(rep[k].part[1] / n * 10), (int)(rep[k].part[2] / n * 10), (int)(rep[k].part[3] / n * 10));
}
static void repMake(int m, int w, float q) {
    char a[64]; repText1(a, sizeof(a), 2);
    snprintf(repText, sizeof(repText), "DN4 M%d W%d F%s S%d/%d Z%d Q%d B%u L%u M%u R%u U%u V%u P%u %s", m, w, a, rep[2].slow, rep[2].n, rep[2].most, (int)(q * 100), tm.boot, tm.load, tm.make, tm.read, tm.unpack, tm.send, tm.bars, sav.steady ? "LOCK" : "FREE");
}
static void benchMake(int m) { char a[64], b[64]; repText1(a, sizeof(a), 0); repText1(b, sizeof(b), 1); snprintf(repText, sizeof(repText), "DN4 TEST M%d OLD %s NEW %s N%d/%d L%u", m, a, b, rep[0].n, rep[1].n, tm.load); }
/* QR code, version 5, low correction, capitals and digits: up to 154 characters */
#define QN 37
static unsigned char qm[QN][QN], qf[QN][QN];
static void qset(int x, int y, int v) { if (x >= 0 && y >= 0 && x < QN && y < QN) { qm[y][x] = v; qf[y][x] = 1; } }
static int qmul(int a, int b) { int r = 0; for (; b; b >>= 1) { if (b & 1) r ^= a; a = a << 1 ^ (a & 128 ? 0x11D : 0); } return r; }
static void qrMake(const char *t) {
    static const char *A = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ $%*+-./:"; unsigned char d[134] = {0}; int bit = 0, n = strlen(t);
#define PUT(v, k) for (int z_ = (k) - 1; z_ >= 0; z_--, bit++) if ((v) >> z_ & 1) d[bit >> 3] |= 128 >> (bit & 7)
    if (n > 154) n = 154;
    PUT(2, 4); PUT(n, 9);
    for (int i = 0; i < n; i += 2) { const char *p = strchr(A, t[i]); int a = p ? p - A : 36; if (i + 1 < n) { p = strchr(A, t[i + 1]); a = a * 45 + (p ? p - A : 36); PUT(a, 11); } else PUT(a, 6); }
    for (int k = 0; k < 4 && bit < 864; k++) bit++;
    bit = (bit + 7) & ~7; for (int k = bit >> 3, o = 0; k < 108; k++, o ^= 1) d[k] = o ? 0x11 : 0xEC;
#undef PUT
    unsigned char g[27] = {1}; int root = 1; for (int i = 0; i < 26; i++) { for (int j = i + 1; j > 0; j--) g[j] ^= qmul(g[j - 1], root); root = qmul(root, 2); }
    unsigned char e[134]; memcpy(e, d, 108); memset(e + 108, 0, 26); for (int i = 0; i < 108; i++) { int c = e[i]; if (c) for (int j = 1; j < 27; j++) e[i + j] ^= qmul(g[j], c); }
    memcpy(d + 108, e + 108, 26);
    memset(qm, 0, sizeof(qm)); memset(qf, 0, sizeof(qf));
    for (int i = 0; i < QN; i++) { qset(i, 6, !(i & 1)); qset(6, i, !(i & 1)); }
    for (int c = 0; c < 3; c++) for (int y = -1; y < 8; y++) for (int x = -1; x < 8; x++) { int r = abs(x - 3) > abs(y - 3) ? abs(x - 3) : abs(y - 3); qset((c == 1 ? QN - 7 : 0) + x, (c == 2 ? QN - 7 : 0) + y, r != 2 && r != 4); }
    for (int y = -2; y < 3; y++) for (int x = -2; x < 3; x++) { int r = abs(x) > abs(y) ? abs(x) : abs(y); qset(30 + x, 30 + y, r != 1); }
    int fm = 0x77C4;                                                    /* low correction, mask 0 */
    for (int i = 0; i < 15; i++) { int v = fm >> i & 1;
        if (i < 6) qset(8, i, v); else if (i < 8) qset(8, i + 1, v); else if (i == 8) qset(7, 8, v); else qset(14 - i, 8, v);
        if (i < 8) qset(QN - 1 - i, 8, v); else qset(8, QN - 15 + i, v); }
    qset(8, QN - 8, 1);
    int b = 0; for (int r = QN - 1; r > 0; r -= 2) { if (r == 6) r = 5; for (int v = 0; v < QN; v++) for (int j = 0; j < 2; j++) { int x = r - j, y = (r + 1) & 2 ? v : QN - 1 - v; if (qf[y][x]) continue; int q = b < 1072 ? d[b >> 3] >> (7 - (b & 7)) & 1 : 0; b++; qm[y][x] = q ^ !((x + y) & 1); } }
}
static void repDraw(void) {
    static char made[155]; if (strcmp(made, repText)) { qrMake(repText); strcpy(made, repText); }
    const int s = 10, x0 = 300, y0 = 62; rect(0, 0, 960, 544, RGBA(12, 4, 35, 255)); rect(x0 - 40, y0 - 40, QN * s + 80, QN * s + 80, RGB(255, 255, 255));
    for (int y = 0; y < QN; y++) for (int x = 0; x < QN; x++) if (qm[y][x]) rect(x0 + x * s, y0 + y * s, s, s, RGB(0, 0, 0));
    { int k = strstr(repText, "TEST") ? 1 : 2; float f = rep[k].n ? 1000 * rep[k].n / rep[k].sum : 0;                        /* the answer in plain words, beside the code */
      const char *w = f >= 50 ? "VERY SMOOTH" : f >= 29 ? "SMOOTH" : f >= 24 ? "PLAYABLE" : "SLOW"; text(28, 190, 3, "THIS MAP RUNS AT", RGB(255,255,255)); number(28, 216, 12, (int)(f + 0.5f), RGB(255,220,100)); text(28, 290, 3, "FRAMES A SECOND", RGB(255,255,255)); text(28, 316, 4, w, RGB(60,230,200)); }
    text(292, 490, 4, "SCAN FOR THE FULL REPORT", RGB(255, 220, 100)); text(372, 518, 3, "CIRCLE TO GO BACK", RGB(255, 255, 255));
}
