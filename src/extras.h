/* ====================== Recorded voices, the map picker's pictures, and the report you can scan ====================== */
#ifdef __vita__
#include <psp2/power.h>
static void fullSpeed(void) { scePowerSetArmClockFrequency(444); scePowerSetBusClockFrequency(222); scePowerSetGpuClockFrequency(222); scePowerSetGpuXbarClockFrequency(166); }
#else
static void fullSpeed(void) {}
#endif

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
    voiceAt((near_ || e->kind == 1 || wave > 6) && rand() % 3 ? V_RAGE : V_MOAN, e->x, e->y, e->z, px, py, pz, yaw, throatOf(e, who), near_ ? 1.0f : 0.8f);
    return 0.45f + 1.9f / (1 + alive * 0.22f) + rand() % 100 * 0.011f;
}

/* ---------- the map picker ---------- */
#define PICW 1024
#define PICH 512
static int menuOn, picNow = -1, picSlot; static float picT, dwell; static GLuint picTex[2];
static int picLoad(int i) {
    static unsigned char pic[PICW * PICH / 2]; char path[64]; snprintf(path, sizeof(path), BK_DIR "/p%02d.bin", i);
    Disk f = dopen(path); if (!DOK(f)) return 0;
    int ok = dread(f, pic, sizeof(pic)); dclose(f); if (!ok) return 0;
    picSlot ^= 1; glBindTexture(GL_TEXTURE_2D, picTex[picSlot]);
    glCompressedTexImage2D(GL_TEXTURE_2D, 0, GL_COMPRESSED_RGB_S3TC_DXT1_EXT, PICW, PICH, 0, sizeof(pic), pic); sceGxmTransferFinish(); texSetup(GL_CLAMP_TO_EDGE, GL_LINEAR);
    glBindTexture(GL_TEXTURE_2D, 0); picNow = i; return 1;
}
static void menuInit(void) { glGenTextures(2, picTex); menuOn = picLoad(0) && picLoad(0); if (menuOn) preStart(); }
static void picQuad(int slot, unsigned alpha, float t) {
    float z = 0.06f + 0.05f * sinf(t * 0.21f), u = z * (0.5f + 0.5f * sinf(t * 0.13f)), v = z * (0.5f + 0.5f * cosf(t * 0.17f)), w = 1 - z;             /* a slow drift keeps it alive */
    static Vert q[4]; static float uv[8]; static const int X[4] = {0, 960, 960, 0}, Y[4] = {0, 0, 544, 544};
    for (int i = 0; i < 4; i++) { Vert k = {X[i], Y[i], 0, 0xFFFFFF | alpha << 24}; q[i] = k; uv[i * 2] = u + (X[i] ? w : 0); uv[i * 2 + 1] = v + (Y[i] ? w : 0); }
    glBindTexture(GL_TEXTURE_2D, picTex[slot]); glVertexPointer(3, GL_FLOAT, sizeof(Vert), q); glColorPointer(4, GL_UNSIGNED_BYTE, sizeof(Vert), &q[0].c); glTexCoordPointer(2, GL_FLOAT, 0, uv); glDrawArrays(GL_QUADS, 0, 4);
}
static void menuDraw(int pick, float dt, int loading) {
    if (pick != picNow) { if (picLoad(pick)) picT = 0; picNow = pick; dwell = 0; preWant = -1; }
    dwell += dt; picT += dt; if (dwell > 0.25f || loading) preWant = ids[pick] == loadedMap ? -1 : ids[pick];
    glDisable(GL_FOG); glDisable(GL_DEPTH_TEST); glDepthMask(GL_TRUE); glClearColor(0, 0, 0, 1); glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glMatrixMode(GL_TEXTURE); glLoadIdentity(); glMatrixMode(GL_PROJECTION); glLoadIdentity(); glOrtho(0, 960, 544, 0, -1, 1); glMatrixMode(GL_MODELVIEW); glLoadIdentity();
    glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glEnableClientState(GL_VERTEX_ARRAY); glEnableClientState(GL_COLOR_ARRAY); glEnableClientState(GL_TEXTURE_COORD_ARRAY); glEnable(GL_TEXTURE_2D);
    if (picT < 0.25f) picQuad(picSlot ^ 1, 255, clockT);
    picQuad(picSlot, (unsigned)(255 * fminf(1, picT * 4)), clockT);
    glDisableClientState(GL_TEXTURE_COORD_ARRAY); glDisable(GL_TEXTURE_2D); glBindTexture(GL_TEXTURE_2D, 0);
    buf = dbuf; cap = 220000; nv = 0; drawMenu(pick);
    if (loading) { rect(330, 236, 300, 64, RGBA(10, 3, 24, 225)); text(480 - 7 * 16 + 4, 250, 8, "LOADING", RGB(255, 220, 100)); }
    draw(dbuf, 0, nv); glDisableClientState(GL_VERTEX_ARRAY); glDisableClientState(GL_COLOR_ARRAY); vglSwapBuffers(GL_FALSE);
    if (loading) { glFinish(); preStop(); }
}

/* ---------- report: real numbers from this Vita, as a code to scan ---------- */
static struct { float sum, worst; int n, slow, most; } rep; static int report; static char repText[155];
static void repReset(void) { memset(&rep, 0, sizeof(rep)); }
static void repFrame(float ms) {
    static int skip; if (!rep.n && !rep.sum) { rep.sum = 0.001f; skip = 20; } if (skip > 0) { skip--; return; }        /* let it settle */
    if (ms > 1500) return;                       /* the console was asleep */
    rep.sum += ms; rep.n++; if (ms > rep.worst) rep.worst = ms; if (ms > 50) rep.slow++;
    int z = 0; for (int i = 0; i < MAXZ; i++) z += zed[i].hp > 0; if (z > rep.most) rep.most = z;
}
static void repMake(int m, int w, float q) {
    snprintf(repText, sizeof(repText), "DN2 M%d W%d FPS%d WORST%d SLOW%d/%d Z%d Q%d BOOT%u LOAD%u MAKE%u READ%u UNPK%u SEND%u BARS%u", m, w, rep.sum > 1 ? (int)(rep.n * 1000 / rep.sum + 0.5f) : 0, (int)rep.worst, rep.slow, rep.n, rep.most, (int)(q * 100), tm.boot, tm.load, tm.make, tm.read, tm.unpack, tm.send, tm.bars);
}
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
    text(232, 490, 4, "SCAN THIS AND SEND ME THE TEXT", RGB(255, 220, 100)); text(372, 518, 3, "CIRCLE TO GO BACK", RGB(255, 255, 255));
}
