/* ====================== The cats: one smooth skin over 23 bones, shaped once, then bent and lit every frame ====================== */
enum { B_HIP, B_SPINE, B_CHEST, B_NECK, B_HEAD, B_JAW, B_TAIL, B_FL = 11, B_FR = 14, B_HL = 17, B_HR = 20, BONES = 23 };
static const signed char boneUp[BONES] = {-1, 0, 1, 2, 3, 4, 0, 6, 7, 8, 9, 2, 11, 12, 2, 14, 15, 0, 17, 18, 0, 20, 21};
static float bonePt[BONES][3] = {{0,.80f,-.45f},{0,.84f,-.05f},{0,.82f,.28f},{0,.92f,.48f},{0,1.08f,.62f},{0,1.035f,.70f},
    {0,.90f,-.64f},{0,.90f,-.82f},{0,.90f,-.99f},{0,.90f,-1.16f},{0,.90f,-1.33f},
    {-.14f,.78f,.34f},{-.15f,.50f,.28f},{-.15f,.12f,.35f},{.14f,.78f,.34f},{.15f,.50f,.28f},{.15f,.12f,.35f},
    {-.15f,.78f,-.42f},{-.17f,.52f,-.31f},{-.18f,.27f,-.55f},{.15f,.78f,-.42f},{.17f,.52f,-.31f},{.18f,.27f,-.55f}};
#define COATS 6
#define CATV 5200
#define CATI 27000
typedef struct { float p[3], n[3]; unsigned char a, b, w, glow; } CVert;                    /* bones a and b, w parts of 255 belong to b; glow: shines by itself */
static CVert catV[CATV]; static unsigned catC[COATS][CATV]; static unsigned short catIx[CATI]; static int cvN, ciN;
static struct { int v0, v, i0, i; } catLod[3];
static const unsigned catEye[COATS] = {RGB(190,255,60), RGB(255,196,40), RGB(120,255,90), RGB(255,160,30), RGB(90,220,255), RGB(214,255,70)};

/* ---- fur: every coat answers "what colour here?" ---- */
enum { F_BODY, F_HEAD, F_LEG, F_TAIL, F_JAW, F_EAR };
static float nz(float x, float y, float z) { return sinf(x * 1.7f + sinf(y * 2.3f + z)) * sinf(y * 1.9f + sinf(z * 2.1f + x * 1.3f)) * sinf(z * 1.6f + sinf(x * 2.7f + y)); }
/* s: along the part 0..1, top: 1 along the spine, -1 underneath */
static unsigned fur(int coat, int part, float s, float top, const float *p) {
    unsigned c, dark; float st = 0, x = p[0], y = p[1], z = p[2], wob = nz(x * 9, y * 9, z * 9);
    static const unsigned base[COATS] = {RGB(216,122,44), RGB(126,124,128), RGB(38,36,42), RGB(238,230,216), RGB(222,202,172), RGB(150,112,72)};
    static const unsigned mark_[COATS] = {RGB(150,66,18), RGB(44,44,52), RGB(24,22,28), RGB(206,112,40), RGB(66,46,40), RGB(54,36,24)};
    static const unsigned under_[COATS] = {RGB(246,214,172), RGB(196,194,194), RGB(236,234,232), RGB(244,238,228), RGB(240,226,202), RGB(214,186,146)};
    c = base[coat]; dark = mark_[coat]; int tabby = coat == 0 || coat == 1 || coat == 5;
    if (tabby) {
        if (part == F_BODY) st = sinf(z * 46 + wob * 2.2f + (1 - top) * 2.0f) * (0.35f + 0.65f * fmaxf(0, top + 0.55f)) + (top > 0.93f ? 0.9f : 0);              /* ribs of stripes off a dark spine */
        else if (part == F_LEG) st = sinf(s * 42 + wob * 1.6f) * (s > 0.12f && s < 0.8f ? 1 : 0.2f);
        else if (part == F_TAIL) st = sinf(s * 40) + (s > 0.86f ? 1.5f : 0);
        else if (part == F_HEAD) st = top > 0.25f ? sinf(fabsf(x) * 120 + 1.2f) * (z < 0.80f ? 1 : 0) * fminf(1, top * 2) : (fabsf(x) > 0.08f ? sinf(y * 110 + fabsf(x) * 30) * 0.8f : 0);      /* the M on the brow, lines off the eyes */
        c = blend2(c, dark, fminf(0.88f, fmaxf(0, st - 0.15f) * 2.2f));
    } else if (coat == 3) {                                  /* calico: big soft patches */
        float a = nz(x * 5 + 2, y * 4, z * 5.2f) + 0.10f * wob, b = nz(x * 4.6f + 7, y * 5, z * 4.4f + 3) + 0.10f * wob;
        if (part != F_JAW && (top > -0.4f || part != F_BODY)) { if (a > 0.10f) c = blend2(c, dark, fminf(1, (a - 0.10f) * 14)); if (b > 0.14f) c = blend2(c, RGB(44,38,40), fminf(1, (b - 0.14f) * 14)); }
    } else if (coat == 4) {                                  /* dark face, feet, ears and tail */
        float k = part == F_LEG ? (s - 0.25f) * 1.8f : (part == F_TAIL ? 0.5f + s : (part == F_HEAD || part == F_JAW ? fmaxf(0, z - 0.68f) * 7 : (part == F_EAR ? 1 : 0)));
        c = blend2(c, dark, fminf(0.95f, fmaxf(0, k)));
    }
    float w = 0;                                             /* pale bib, belly, muzzle and socks */
    if (part == F_BODY) w = fmaxf(0, (-top - (z > 0.3f ? -0.25f : 0.45f)) * 4);
    if (part == F_HEAD) w = fmaxf(0, (z - 0.84f) * 14) * (top < 0.35f) + fmaxf(0, (-top - 0.45f) * 4);
    if (part == F_JAW) w = 1;
    if (part == F_LEG) w = coat == 2 || coat == 0 ? fmaxf(0, (s - 0.72f) * 12) : 0;
    if (part == F_TAIL && coat == 2) w = fmaxf(0, (s - 0.86f) * 16);
    if (coat != 4) c = blend2(c, under_[coat], fminf(0.94f, w));
    /* hair: fine streaks that run with the body */
    float a = atan2f(y - 0.8f, x + 0.001f), h = part == F_LEG ? nz(x * 60, y * 9, z * 60) : nz(a * 17, z * 15, y * 30 + x * 20); c = shade(c, 0.97f + 0.24f * h);
    /* and what has happened to it since */
    float g = speck(x * 0.8f + coat, y * 0.8f, z * 0.8f + coat * 0.7f), gore = fmaxf(0, g - 0.70f) * 4.5f;
    if (part == F_HEAD || part == F_JAW) gore += fmaxf(0, (z - 0.855f) * 9) * (top < 0.1f ? 0.75f : 0.05f);
    if (part == F_BODY) { float d = (z - 0.10f) * (z - 0.10f) * 30 + (y - 0.86f) * (y - 0.86f) * 60; if (x > 0.05f && d < 1) { c = blend2(c, sinf(z * 90 + y * 12) > 0.2f ? RGB(214,196,168) : RGB(96,12,16), fminf(1, (1 - d) * 3)); gore *= 0.3f; } }   /* ribs showing */
    if (part == F_LEG && s > 0.86f) gore += 0.28f;
    return blend2(shade(c, 0.80f + 0.20f * speck(y + 3, z * 1.4f, x)), RGB(84,8,12), fminf(0.85f, gore));
}
/* ---- shaping ---- */
typedef struct { float x, y, z, rx, up, dn; } Ring;          /* centre, half width, height above and below the centre line */
static int cvAdd(const float *p, const float *n, int a, int b, float w, int glow) {
    if (cvN >= CATV) return 0; CVert *v = &catV[cvN]; memcpy(v->p, p, 12); float l = sqrtf(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]) + 1e-9f; for (int k = 0; k < 3; k++) v->n[k] = n[k] / l;
    v->a = a; v->b = b; v->w = (unsigned char)(255 * fminf(1, fmaxf(0, w))); v->glow = glow; return cvN++;
}
static void ctri(int a, int b, int c) { if (ciN + 3 > CATI) return; int o = catLod[lod].v0; catIx[ciN++] = a - o; catIx[ciN++] = b - o; catIx[ciN++] = c - o; }
static void boneOf(int part, int leg, float s, const float *p, int *a, int *b, float *w) {
    *w = 0;
    if (part == F_BODY) { static const float cut[4][2] = {{-.34f,-.04f},{.06f,.28f},{.42f,.56f},{.60f,.67f}}; int i = 0; while (i < 3 && p[2] > (cut[i][1] + cut[i + 1][0]) / 2) i++; *a = i; *b = i + 1; *w = (p[2] - cut[i][0]) / (cut[i][1] - cut[i][0]); }
    else if (part == F_HEAD || part == F_EAR) *a = *b = B_HEAD;
    else if (part == F_JAW) *a = *b = B_JAW;
    else if (part == F_TAIL) { float t = s * 4.99f; int i = (int)t; *a = B_TAIL + i; *b = i < 4 ? *a + 1 : *a; *w = (t - i - 0.55f) * 2.2f; }
    else { float y = p[1], k1 = leg >= B_HL ? 0.52f : 0.50f, k2 = leg >= B_HL ? 0.27f : 0.12f, g = 0.07f; if (y > (k1 + k2) / 2) { *a = leg; *b = leg + 1; *w = (k1 + g - y) / (2 * g); } else { g = leg >= B_HL ? 0.05f : 0.035f; *a = leg + 1; *b = leg + 2; *w = (k2 + g - y) / (2 * g); } }
    *w = fminf(1, fmaxf(0, *w)); *w = *w * *w * (3 - 2 * *w);
}
static void loft(const Ring *r, int n, int rows, int cols, int part, int leg) {
    int first = cvN; static float P[64][40][3];
    for (int i = 0; i < rows; i++) {
        float t = (float)i / (rows - 1) * (n - 1.0001f); int k = (int)t; t -= k; const Ring *q[4] = {&r[k ? k - 1 : 0], &r[k], &r[k + 1], &r[k + 2 < n ? k + 2 : n - 1]}; float v[6], d[3];
        for (int j = 0; j < 6; j++) { float A = (&q[0]->x)[j], B = (&q[1]->x)[j], C = (&q[2]->x)[j], D = (&q[3]->x)[j]; v[j] = 0.5f * (2 * B + (C - A) * t + (2 * A - 5 * B + 4 * C - D) * t * t + (3 * B - A - 3 * C + D) * t * t * t); if (j < 3) d[j] = 0.5f * ((C - A) + 2 * (2 * A - 5 * B + 4 * C - D) * t + 3 * (3 * B - A - 3 * C + D) * t * t); }
        float l = sqrtf(d[1] * d[1] + d[2] * d[2]) + 1e-6f, uy = d[2] / l, uz = -d[1] / l;                    /* up, square to the way it runs */
        if (part == F_TAIL) { uy = -uy; uz = -uz; } if (part == F_HEAD || part == F_JAW) { uy = 1; uz = 0; }
        for (int j = 0; j < cols; j++) { float a = j * 2 * PI / cols, c = cosf(a), s = sinf(a), h = c > 0 ? c * v[4] : c * v[5]; P[i][j][0] = v[0] + s * fmaxf(v[3], 0.002f); P[i][j][1] = v[1] + uy * h; P[i][j][2] = v[2] + uz * h; }
    }
    for (int i = 0; i < rows; i++) for (int j = 0; j < cols; j++) {
        int a = i ? i - 1 : 0, b = i < rows - 1 ? i + 1 : i, c = (j + cols - 1) % cols, d = (j + 1) % cols, A, B; float u[3], w[3], nn[3], mid[3] = {0, 0, 0}, out = 0, k;
        for (int q = 0; q < 3; q++) { u[q] = P[b][j][q] - P[a][j][q]; w[q] = P[i][d][q] - P[i][c][q]; for (int e = 0; e < cols; e++) mid[q] += P[i][e][q] / cols; }
        nn[0] = u[1] * w[2] - u[2] * w[1]; nn[1] = u[2] * w[0] - u[0] * w[2]; nn[2] = u[0] * w[1] - u[1] * w[0];
        if (i == 0 || i == rows - 1) for (int q = 0; q < 3; q++) nn[q] = 0;
        for (int q = 0; q < 3; q++) out += nn[q] * (P[i][j][q] - mid[q]); if (out < 0) for (int q = 0; q < 3; q++) nn[q] = -nn[q];
        if (i == 0 || i == rows - 1) { int o = i ? i - 1 : 1; for (int q = 0; q < 3; q++) nn[q] = P[i][j][q] - P[o][j][q]; }
        float s = (float)i / (rows - 1); boneOf(part, leg, s, P[i][j], &A, &B, &k); int id = cvAdd(P[i][j], nn, A, B, k, 0);
        for (int q = 0; q < COATS; q++) catC[q][id] = fur(q, part, s, cosf(j * 2 * PI / cols), P[i][j]);
    }
    for (int i = 0; i + 1 < rows; i++) for (int j = 0; j < cols; j++) { int a = first + i * cols + j, b = first + i * cols + (j + 1) % cols; ctri(a, b, b + cols); ctri(a, b + cols, a + cols); }
}
static const Ring headR[11] = {{0,1.08f,.47f,.02f,.02f,.02f},{0,1.09f,.50f,.095f,.090f,.08f},{0,1.10f,.56f,.152f,.142f,.12f},{0,1.10f,.635f,.174f,.160f,.135f},{0,1.10f,.71f,.172f,.153f,.136f},
    {0,1.095f,.765f,.152f,.128f,.126f},{0,1.068f,.808f,.114f,.084f,.090f},{0,1.048f,.845f,.087f,.064f,.058f},{0,1.042f,.885f,.070f,.050f,.042f},{0,1.040f,.912f,.046f,.036f,.028f},{0,1.040f,.922f,.012f,.012f,.010f}};
/* how far forward the face is at x, y */
static float faceZ(float x, float y) {
    for (float z = 0.920f; z > 0.5f; z -= 0.002f) { int k = 0; while (k < 9 && z > headR[k + 1].z) k++; float t = (z - headR[k].z) / (headR[k + 1].z - headR[k].z); const Ring *a = &headR[k], *b = a + 1;
        float cy = a->y + (b->y - a->y) * t, rx = a->rx + (b->rx - a->rx) * t, h = y > cy ? a->up + (b->up - a->up) * t : a->dn + (b->dn - a->dn) * t, u = x / rx, v = (y - cy) / h; if (u * u + v * v < 1) return z; }
    return 0.6f;
}
/* a flat patch laid on the face: n points round a middle */
static void decal(const float (*q)[2], int n, float cx, float cy, float lift, const unsigned *c, int coats, unsigned edge, int glow) {
    float m[3] = {cx, cy, faceZ(cx, cy) + lift}, nn[3] = {cx * 4, 0.1f, 1}; int o = cvAdd(m, nn, B_HEAD, B_HEAD, 0, glow), f = cvN;
    for (int k = 0; k < COATS; k++) catC[k][o] = c[coats ? k : 0];
    for (int i = 0; i < n; i++) { float x = cx + q[i][0], y = cy + q[i][1], p[3] = {x, y, faceZ(x, y) + lift}; int id = cvAdd(p, nn, B_HEAD, B_HEAD, 0, glow); for (int k = 0; k < COATS; k++) catC[k][id] = edge ? edge : c[coats ? k : 0]; }
    for (int i = 0; i < n; i++) ctri(o, f + i, f + (i + 1) % n);
}
/* the same on a flat plane that looks the way n does: eyes and nose, which must not lie back along the skull */
static void plate(const float (*q)[2], int n, const float *at, const float *nn, float lift, const unsigned *c, int coats, int glow) {
    float l = sqrtf(nn[0] * nn[0] + nn[1] * nn[1] + nn[2] * nn[2]), nq[3] = {nn[0] / l, nn[1] / l, nn[2] / l}, h = sqrtf(nq[0] * nq[0] + nq[2] * nq[2]), U[3] = {nq[2] / h, 0, -nq[0] / h}, V[3] = {nq[1] * U[2] - nq[2] * U[1], nq[2] * U[0] - nq[0] * U[2], nq[0] * U[1] - nq[1] * U[0]}; if (V[1] < 0) for (int k = 0; k < 3; k++) V[k] = -V[k];
    int f = cvN; for (int i = -1; i < n; i++) { float x = i < 0 ? 0 : q[i][0], y = i < 0 ? 0 : q[i][1], bulge = lift - (x * x + y * y) * 5.0f, p[3]; for (int k = 0; k < 3; k++) p[k] = at[k] + U[k] * x + V[k] * y + nq[k] * bulge; int id = cvAdd(p, nq, B_HEAD, B_HEAD, 0, glow); for (int k = 0; k < COATS; k++) catC[k][id] = glow && coats ? shade(c[k], i < 0 ? 1.1f : 0.72f) : c[coats ? k : 0]; }
    for (int i = 0; i < n; i++) ctri(f, f + 1 + i, f + 1 + (i + 1) % n);
}
static void spike(const float *a, const float *b, const float *tip, int bone, unsigned c, unsigned ce) { float n[3] = {a[0] * 2, 0.4f, 1}; int i = cvAdd(a, n, bone, bone, 0, 0), j = cvAdd(b, n, bone, bone, 0, 0), k = cvAdd(tip, n, bone, bone, 0, 0); for (int q = 0; q < COATS; q++) { catC[q][i] = catC[q][j] = c; catC[q][k] = ce; } ctri(i, j, k); }
static void catShape(void) {
    static const Ring body[12] = {{0,.89f,-.71f,.02f,.02f,.02f},{0,.88f,-.67f,.10f,.085f,.10f},{0,.865f,-.56f,.168f,.15f,.18f},{0,.85f,-.40f,.182f,.165f,.20f},{0,.85f,-.20f,.158f,.150f,.165f},{0,.84f,0,.168f,.155f,.185f},
        {0,.83f,.18f,.186f,.170f,.225f},{0,.835f,.33f,.180f,.175f,.235f},{0,.875f,.45f,.152f,.155f,.205f},{0,.95f,.54f,.128f,.125f,.155f},{0,1.03f,.60f,.115f,.105f,.125f},{0,1.08f,.65f,.07f,.06f,.07f}};
    static const Ring jaw[6] = {{0,1.020f,.69f,.03f,.02f,.02f},{0,1.012f,.73f,.085f,.016f,.045f},{0,1.006f,.79f,.080f,.012f,.040f},{0,1.006f,.84f,.060f,.010f,.032f},{0,1.008f,.885f,.040f,.008f,.024f},{0,1.010f,.905f,.012f,.005f,.01f}};
    static const Ring fore[11] = {{.10f,.90f,.29f,.03f,.04f,.04f},{.118f,.84f,.31f,.070f,.10f,.10f},{.138f,.72f,.335f,.074f,.10f,.105f},{.150f,.60f,.315f,.062f,.075f,.085f},{.152f,.49f,.285f,.050f,.058f,.066f},{.152f,.34f,.310f,.041f,.046f,.046f},{.152f,.18f,.342f,.036f,.040f,.038f},{.152f,.10f,.355f,.040f,.044f,.042f},{.152f,.060f,.390f,.056f,.040f,.048f},{.152f,.045f,.455f,.058f,.042f,.036f},{.152f,.036f,.515f,.034f,.022f,.024f}};
    static const Ring hind[12] = {{.08f,.90f,-.44f,.03f,.05f,.05f},{.115f,.84f,-.43f,.072f,.14f,.13f},{.142f,.73f,-.40f,.084f,.160f,.150f},{.158f,.61f,-.345f,.076f,.115f,.125f},{.168f,.50f,-.335f,.058f,.070f,.085f},{.174f,.40f,-.425f,.045f,.050f,.058f},{.178f,.29f,-.535f,.034f,.036f,.046f},{.180f,.20f,-.548f,.033f,.036f,.036f},{.180f,.10f,-.535f,.038f,.040f,.040f},{.180f,.056f,-.500f,.054f,.040f,.046f},{.180f,.043f,-.425f,.056f,.040f,.035f},{.180f,.035f,-.360f,.032f,.020f,.024f}};
    static const Ring tail[8] = {{0,.90f,-.60f,.05f,.05f,.05f},{0,.90f,-.72f,.052f,.052f,.052f},{0,.90f,-.90f,.046f,.046f,.046f},{0,.90f,-1.08f,.046f,.046f,.046f},{0,.90f,-1.26f,.050f,.050f,.050f},{0,.90f,-1.40f,.052f,.052f,.052f},{0,.90f,-1.49f,.040f,.040f,.040f},{0,.90f,-1.53f,.006f,.006f,.006f}};
    static const int R[3][5][2] = {{{34,26},{26,28},{9,12},{20,12},{20,8}}, {{16,13},{14,16},{4,7},{11,7},{9,5}}, {{9,7},{7,8},{0,0},{7,4},{5,3}}};
    int keep = lod;
    for (lod = 0; lod < 3; lod++) {
        catLod[lod].v0 = cvN; catLod[lod].i0 = ciN; const int (*q)[2] = R[lod];
        loft(body, 12, q[0][0], q[0][1], F_BODY, 0); loft(headR, 11, q[1][0], q[1][1], F_HEAD, 0); loft(tail, 8, q[4][0], q[4][1], F_TAIL, 0);
        if (q[2][0]) loft(jaw, 6, q[2][0], q[2][1], F_JAW, 0);
        for (int s = -1; s <= 1; s += 2) {
            Ring g[12]; for (int i = 0; i < 11; i++) { g[i] = fore[i]; g[i].x *= s; } loft(g, 11, q[3][0], q[3][1], F_LEG, s < 0 ? B_FL : B_FR);
            for (int i = 0; i < 12; i++) { g[i] = hind[i]; g[i].x *= s; } loft(g, 12, q[3][0], q[3][1], F_LEG, s < 0 ? B_HL : B_HR);
            /* ears: a curved leaf, pink inside. The left one has been chewed */
            int m = lod == 0 ? 6 : (lod == 1 ? 3 : 1), f = cvN;
            for (int side = 0; side < 2; side++) for (int i = 0; i <= m; i++) for (int j = -1; j <= 1; j++) {
                float t = (float)i / m, h = s < 0 ? 0.125f : 0.165f, w = 0.062f * (1 - t * (s < 0 ? 0.72f : 0.94f)) * (1 + 0.5f * t * (1 - t)), bow = (1 - j * j) * 0.030f * (1 - t) * (side ? 0.6f : 1);
                float p[3] = {s * (0.098f + t * 0.040f) + j * w * 0.86f, 1.195f + t * h - (j * s > 0 ? 0.045f * (1 - t) : 0), 0.625f - bow + t * 0.012f + j * s * -0.022f + (side ? 0.004f : 0)}, n[3] = {s * 0.3f + j * 0.5f, 0.3f, side ? 1 : -1}; int id = cvAdd(p, n, B_HEAD, B_HEAD, 0, 0);
                for (int k = 0; k < COATS; k++) catC[k][id] = side ? blend2(RGB(206,128,124), fur(k, F_EAR, t, 0, p), j ? 0.55f : t * 0.5f) : fur(k, F_EAR, t, 1, p); }
            for (int side = 0; side < 2; side++) for (int i = 0; i < m; i++) for (int j = 0; j < 2; j++) { int a = f + (side * (m + 1) + i) * 3 + j; ctri(a, a + 1, a + 4); ctri(a, a + 4, a + 3); }
            /* eyes: an almond tilted up at the outer corner. Dark lid, lit iris, a slit, a spark */
            static const float al[10][2] = {{-.040f,-.006f},{-.026f,.012f},{-.006f,.0225f},{.014f,.022f},{.032f,.013f},{.043f,.004f},{.030f,-.009f},{.010f,-.0175f},{-.010f,-.0185f},{-.028f,-.013f}};
            float e1[10][2], e2[10][2], E[3] = {s * 0.072f, 1.112f, faceZ(0.072f, 1.112f)}, Nn[3] = {s * 0.50f, 0.16f, 1}; unsigned lid = RGB(22,14,16), dk = RGB(8,8,8), spark = RGB(255,255,240), rim[COATS]; for (int k = 0; k < COATS; k++) rim[k] = catEye[k];
            int n = lod == 2 ? 5 : 10, st = 10 / n;
            for (int i = 0; i < n; i++) { float x = al[i * st][0], y = al[i * st][1]; y += x * 0.34f; x *= 1.12f; y *= 1.18f; int o = s < 0 ? n - 1 - i : i; e1[o][0] = s * x * 1.30f; e1[o][1] = y * 1.38f; e2[o][0] = s * x; e2[o][1] = y; }
            if (lod < 2) plate(e1, n, E, Nn, 0.007f, &lid, 0, 0);
            plate(e2, n, E, Nn, 0.011f, rim, 1, 1);
            if (lod < 2) { static const float sl[4][2] = {{-.0065f,0},{0,.0205f},{.0065f,0},{0,-.0175f}}; plate(sl, 4, E, Nn, 0.0135f, &dk, 0, 1); }
            if (lod == 0) { static const float sp[4][2] = {{-.016f,.010f},{-.011f,.015f},{-.006f,.010f},{-.011f,.005f}}; plate(sp, 4, E, Nn, 0.0145f, &spark, 0, 1); }
            if (lod < 2) {                                   /* mouth: from under the nose, out and up; whiskers; fangs; claws; cheek tufts */
                static const float mo[5][2] = {{0,1.0135f},{.016f,1.006f},{.034f,1.007f},{.052f,1.015f},{.072f,1.026f}}; int a = 0;
                for (int i = 0; i < 5; i++) { float w = i == 4 ? 0.001f : 0.0042f, n_[3] = {0, 0, 1}; for (int d = -1; d <= 1; d += 2) { float x = s * mo[i][0], y = mo[i][1] + d * w, p[3] = {x, y, faceZ(x, y) + 0.004f}; int id = cvAdd(p, n_, B_HEAD, B_HEAD, 0, 0); for (int k = 0; k < COATS; k++) catC[k][id] = RGB(34,10,12); if (d > 0 && i) { ctri(a, id - 1, id); ctri(a, id, a + 1); } if (d > 0) a = id - 1; } }
                for (int i = 0; i < (lod ? 2 : 4); i++) { float y = 1.045f - i * 0.011f, x = s * (0.050f + i * 0.004f), z = faceZ(x, y), A[3] = {x, y + 0.0010f, z}, B[3] = {x, y - 0.0010f, z}, C[3] = {s * (0.235f - i * 0.012f), y + 0.040f - i * 0.030f, z - 0.055f}; spike(A, B, C, B_HEAD, RGB(238,234,226), RGB(214,210,204)); }
                { float x = s * 0.030f, y = 1.012f, z = faceZ(x, y) - 0.004f, A[3] = {x - 0.007f, y, z}, B[3] = {x + 0.007f, y, z}, C[3] = {x, y - 0.036f, z + 0.002f}; spike(A, B, C, B_HEAD, RGB(246,238,214), RGB(222,206,170)); }
                if (!lod) for (int i = 0; i < 3; i++) { float x = s * 0.152f + (i - 1) * 0.026f, z = 0.505f - (i != 1) * 0.008f, A[3] = {x - 0.006f, 0.034f, z}, B[3] = {x + 0.006f, 0.034f, z}, C[3] = {x, 0.006f, z + 0.034f}; spike(A, B, C, s < 0 ? B_FL + 2 : B_FR + 2, RGB(226,214,186), RGB(120,90,70));
                    A[0] -= s * 0.152f - s * 0.18f; B[0] -= s * 0.152f - s * 0.18f; C[0] -= s * 0.152f - s * 0.18f; A[2] -= 0.875f; B[2] -= 0.875f; C[2] -= 0.875f; spike(A, B, C, s < 0 ? B_HL + 2 : B_HR + 2, RGB(226,214,186), RGB(120,90,70)); }
                if (!lod) for (int i = 0; i < 5; i++) { float y = 1.085f - i * 0.024f, A[3] = {s * 0.155f, y + 0.014f, 0.675f}, B[3] = {s * 0.155f, y - 0.014f, 0.655f}, C[3] = {s * (0.196f + (i & 1) * 0.012f), y - 0.030f, 0.630f}; int v = cvN; spike(A, B, C, B_HEAD, 0, 0); for (int k = 0; k < COATS; k++) for (int j = 0; j < 3; j++) catC[k][v + j] = shade(fur(k, F_HEAD, 0.5f, -0.2f, A), j == 2 ? 1.15f : 0.95f); }
            }
        }
        {   static const float no[4][2] = {{-.019f,.011f},{.019f,.011f},{.006f,-.010f},{-.006f,-.010f}}; unsigned pink[COATS] = {RGB(214,112,108), RGB(150,84,86), RGB(52,36,40), RGB(224,132,128), RGB(70,46,46), RGB(150,76,70)}; float at[3] = {0, 1.056f, 0.922f}, nq[3] = {0, 0.35f, 1}; plate(no, 4, at, nq, 0.004f, pink, 1, 0); }
        if (!lod) { static const float mid[4][2] = {{-.0025f,.012f},{.0025f,.012f},{.0025f,-.014f},{-.0025f,-.014f}}; unsigned c = RGB(40,14,16); decal(mid, 4, 0, 1.028f, 0.005f, &c, 0, 0, 0); }
        if (lod < 2) { static const Ring tongue[4] = {{0,1.014f,.75f,.030f,.006f,.002f},{0,1.018f,.80f,.034f,.008f,.002f},{0,1.018f,.855f,.026f,.007f,.002f},{0,1.014f,.885f,.006f,.003f,.002f}}; int v = cvN; loft(tongue, 4, 4, 6, F_JAW, 0); for (; v < cvN; v++) for (int k = 0; k < COATS; k++) catC[k][v] = RGB(170,52,62); }
        catLod[lod].v = cvN - catLod[lod].v0; catLod[lod].i = ciN - catLod[lod].i0;
    }
    lod = keep;
}
/* ---- moving ---- */
typedef float M34[12];
static struct { float x, z, phase, spd, run, ball[7][4], eye[2][3]; } catS[MAXZ];       /* ball: where it can be hit. 0 is the head */
static float catBall[7][5] = {{B_HEAD,0,1.10f,.68f,.215f},{B_CHEST,0,.82f,.30f,.26f},{B_SPINE,0,.84f,-.02f,.235f},{B_HIP,0,.84f,-.42f,.26f},{B_FL,0,.42f,.32f,.19f},{B_HIP,0,.42f,-.40f,.21f},{B_NECK,0,.98f,.52f,.19f}};
static void xf(const float *m, const float *p, float *o) { for (int k = 0; k < 3; k++) o[k] = m[k * 4] * p[0] + m[k * 4 + 1] * p[1] + m[k * 4 + 2] * p[2] + m[k * 4 + 3]; }
static void mulM(const float *a, const float *b, float *o) { for (int i = 0; i < 3; i++) for (int j = 0; j < 4; j++) o[i * 4 + j] = a[i * 4] * b[j] + a[i * 4 + 1] * b[4 + j] + a[i * 4 + 2] * b[8 + j] + (j == 3 ? a[i * 4 + 3] : 0); }
static void rotM(float x, float y, float z, const float *at, float *m) {        /* turn about a point: z, then x, then y */
    float cx = cosf(x), sx = sinf(x), cy = cosf(y), sy = sinf(y), cz = cosf(z), sz = sinf(z);
    m[0] = cy * cz + sy * sx * sz; m[1] = -cy * sz + sy * sx * cz; m[2] = sy * cx; m[4] = cx * sz; m[5] = cx * cz; m[6] = -sx; m[8] = -sy * cz + cy * sx * sz; m[9] = sy * sz + cy * sx * cz; m[10] = cy * cx;
    for (int k = 0; k < 3; k++) m[k * 4 + 3] = at[k] - (m[k * 4] * at[0] + m[k * 4 + 1] * at[1] + m[k * 4 + 2] * at[2]);
}
static float ease(float a, float b, float x) { x = fminf(1, fmaxf(0, (x - a) / (b - a))); return x * x * (3 - 2 * x); }
#define LEAP_UP 0.38f                                         /* crouch, then the jump itself */
#define LEAP 0.95f
static float catSize(const Zombie *e) { return e->kind == 2 ? 1.5f : (e->kind == 1 ? 1.02f : 1.17f); }
static void catPose(const Zombie *e, int id, float dt, M34 *M) {
    __typeof__(catS[0]) *s = &catS[id]; float a[BONES][3]; memset(a, 0, sizeof(a)); float t = e->t, mx = e->x - s->x, mz = e->z - s->z, d = sqrtf(mx * mx + mz * mz), size = catSize(e);
    s->x = e->x; s->z = e->z; if (d > 1.5f) { d = 0; s->phase = id * 0.37f; } if (dt > 0) s->spd += (d / dt - s->spd) * fminf(1, dt * 10);
    s->run += ((s->spd > 3.1f ? 1 : 0) - s->run) * fminf(1, dt * 6); s->phase += d / (size * (0.90f + 1.35f * s->run));
    float go = fminf(1, s->spd / 0.8f), run = s->run, w = 1 - run, ph = s->phase * 2 * PI, drop_ = 0, pitch = 0, roll = 0, hop = 0;
    static const float beatW[4] = {0.25f, 0.75f, 0, 0.5f}, beatR[4] = {0.50f, 0.60f, 0, 0.09f};
    for (int l = 0; l < 4; l++) {
        float f = ph + 2 * PI * (beatW[l] * w + beatR[l] * run), A = (0.42f * w + 0.72f * run) * go, sw = -A * cosf(f), up = fmaxf(0, -sinf(f)) * go * (0.75f * w + 1.25f * run); int b = B_FL + l * 3;
        if (l < 2) { a[b][0] = sw + up * 0.30f; a[b + 1][0] = -up * 0.95f; a[b + 2][0] = up * 1.25f; } else { a[b][0] = sw - up * 0.50f; a[b + 1][0] = up * 0.95f; a[b + 2][0] = -up * 0.85f; }
    }
    float flex = sinf(ph + 0.6f) * run * go;                                                                        /* the back gathers and stretches in a gallop */
    a[B_SPINE][0] = flex * 0.26f; a[B_CHEST][0] = flex * 0.18f; pitch = -flex * 0.20f; hop = run * go * 0.07f * (1 + cosf(ph * 1 + 2.4f));
    a[B_SPINE][1] = sinf(ph) * 0.09f * w * go; a[B_HIP][2] = sinf(ph) * 0.05f * w * go; a[B_CHEST][1] = -sinf(ph) * 0.07f * w * go;
    a[B_NECK][0] = 0.14f - 0.22f * run - flex * 0.30f + sinf(ph * 2) * 0.05f * w * go; a[B_HEAD][0] = -0.02f + 0.14f * run - flex * 0.10f + sinf(t * 1.7f) * 0.04f;
    { float X = camX - e->x, Z = camZ_ - e->z, r = sqrtf(X * X + Z * Z) + 0.3f, k = fminf(0.75f, 0.9f / r); a[B_NECK][0] -= k * 0.55f; a[B_HEAD][0] -= k * 0.45f; }      /* it looks up at you */
    float tw = sinf(t * 2.3f + id) * sinf(t * 0.71f + id * 2); tw = tw > 0.72f ? sinf(t * 46) * 0.16f : 0;                /* something in there is still misfiring */
    a[B_HEAD][2] = 0.16f * sinf(t * 0.9f + id * 1.7f) + tw; a[B_HEAD][1] = tw * 0.8f - a[B_CHEST][1]; a[B_JAW][0] = 0.16f + 0.10f * sinf(t * 3.1f + id) + 0.15f * run;
    for (int i = 0; i < 5; i++) { float k = i * 0.75f; a[B_TAIL + i][1] = sinf(t * (2.6f + run * 4) - k) * (0.20f + 0.10f * i) * (1 - 0.4f * run); a[B_TAIL + i][0] = (i ? 0.20f : -0.35f) * w + (i ? 0.06f : 0.25f) * run + sinf(t * 1.3f - k) * 0.08f; }
    if (e->hp > 0 && e->leap > 0) {                                                                                   /* down, wriggle, go */
        float q = LEAP - e->leap; if (q < LEAP_UP) { float k = ease(0, 0.16f, q); a[B_SPINE][0] += 0.16f * k; a[B_HIP][1] = sinf(q * 38) * 0.10f * k; pitch += 0.14f * k; for (int l = 0; l < 2; l++) { int b = B_FL + l * 3; a[b][0] += 0.75f * k; a[b + 1][0] -= 1.35f * k; a[b + 2][0] += 0.62f * k; b = B_HL + l * 3; a[b][0] -= 0.55f * k; a[b + 1][0] += 0.95f * k; a[b + 2][0] -= 0.55f * k; } a[B_NECK][0] -= 0.2f * k; }
        else { float k = (q - LEAP_UP) / (LEAP - LEAP_UP), up = ease(0, 0.18f, k), dn = ease(0.72f, 1, k); hop = 4 * 0.62f * k * (1 - k); pitch = -0.50f * up * (1 - k * 1.7f); a[B_JAW][0] = 0.85f; a[B_NECK][0] = -0.10f; a[B_SPINE][0] = -0.10f * (1 - dn);
            for (int l = 0; l < 2; l++) { int b = B_FL + l * 3; a[b][0] = -1.30f * up + 0.45f * dn; a[b + 1][0] = -0.25f; a[b + 2][0] = -0.35f * (1 - dn); b = B_HL + l * 3; a[b][0] = 0.95f * up - 1.50f * dn; a[b + 1][0] = -0.35f * up + 0.9f * dn; a[b + 2][0] = 0.55f * up - 0.9f * dn; } }
    } else if (e->hp > 0 && e->atk > 0.38f && e->rise <= 0 && e->leap <= 0 && e->bit) {                          /* up on the back legs, and a swipe */
        float q = (0.9f - e->atk) / 0.52f, up = ease(0, 0.28f, q) * (1 - ease(0.62f, 1, q)), cut = ease(0.25f, 0.55f, q); pitch -= 0.62f * up; a[B_JAW][0] = 0.25f + 0.65f * up; a[B_NECK][0] += 0.38f * up; int m = id & 1;
        a[B_FL + m * 3][0] = (-2.0f + 1.5f * cut) * up; a[B_FL + m * 3][1] = (m ? 1 : -1) * (0.5f - 1.1f * cut) * up; a[B_FL + m * 3 + 1][0] = -0.45f * up; a[B_FL + 3 - m * 3][0] = -0.75f * up; a[B_FL + 4 - m * 3][0] = -0.8f * up;
        for (int l = 0; l < 2; l++) { a[B_HL + l * 3][0] = 0.30f * up; a[B_HL + l * 3 + 1][0] = 0.25f * up; }
    }
    if (e->hp <= 0) { float k = ease(0, 0.42f, DIE - e->die); roll = 1.50f * k * (id & 1 ? 1 : -1); hop = 0; pitch = 0; a[B_JAW][0] = 0.5f * k; for (int l = 0; l < 4; l++) { int b = B_FL + l * 3; a[b][0] = (l < 2 ? -0.55f : 0.45f) * k + 0.15f * (l & 1); a[b + 1][0] = (l < 2 ? -0.5f : 0.35f) * k; } a[B_NECK][0] = -0.35f * k; a[B_TAIL][0] = -0.1f; }
    if (e->rise > 0) { float k = e->rise / RISE; pitch = -0.75f * k; for (int l = 0; l < 2; l++) { a[B_FL + l * 3][0] = -1.6f * k + 0.5f * sinf(t * 9 + l * PI) * k; a[B_FL + l * 3 + 1][0] = -0.5f * k; } a[B_JAW][0] = 0.5f; drop_ = 1.35f * k; }
    a[B_HIP][0] += pitch; a[B_HIP][2] += roll;
    for (int b = 0; b < BONES; b++) { M34 r; rotM(a[b][0], a[b][1], a[b][2], bonePt[b], r); if (boneUp[b] < 0) memcpy(M[b], r, sizeof(M34)); else mulM(M[(int)boneUp[b]], r, M[b]); }
    /* stand on whatever paw is lowest */
    float low = 9; static const float paw[4][3] = {{-.15f,0,.44f},{.15f,0,.44f},{-.18f,0,-.42f},{.18f,0,-.42f}}; for (int l = 0; l < 4; l++) { float o[3]; xf(M[B_FL + l * 3 + 2], paw[l], o); if (o[1] < low) low = o[1]; }
    if (e->hp <= 0) { float k = ease(0, 0.42f, DIE - e->die), o = 0; low = low * (1 - k) + (0.62f - 0.19f) * k + o; drop_ = fmaxf(0, 0.8f - e->die) * 0.6f; }
    float sy = sinf(e->yaw) * size, cy = cosf(e->yaw) * size; M34 W = {cy, 0, sy, e->x, 0, size, 0, e->y + (hop - low) * size - drop_ * size, -sy, 0, cy, e->z};
    for (int b = 0; b < BONES; b++) { M34 r; mulM(W, M[b], r); memcpy(M[b], r, sizeof(M34)); }
    for (int i = 0; i < 7; i++) { xf(M[(int)catBall[i][0]], catBall[i] + 1, s->ball[i]); s->ball[i][3] = catBall[i][4] * size; }
    for (int i = 0; i < 2; i++) { float p[3] = {i ? 0.080f : -0.080f, 0.933f, 0.80f}; xf(M[B_HEAD], p, s->eye[i]); }
}
/* ---- skin, light and hand over ---- */
#define COUT 26000
static Vert catOut[COUT]; static int coN, catN; static struct { short v0, lod; float x, y, z; } catQ[MAXZ]; static GLuint catVb, catIb;
static int skinCat(const M34 *M, int l, int coat, int white, const int *k, Vert *o) {
    const CVert *v = &catV[catLod[l].v0]; const unsigned *c = &catC[coat][catLod[l].v0]; int n = catLod[l].v;
    for (int i = 0; i < n; i++, v++, o++) {
        const float *m = M[v->a]; float x = v->p[0], y = v->p[1], z = v->p[2], X = m[0] * x + m[1] * y + m[2] * z + m[3], Y = m[4] * x + m[5] * y + m[6] * z + m[7], Z = m[8] * x + m[9] * y + m[10] * z + m[11];
        if (v->w) { const float *q = M[v->b]; float w = v->w * (1 / 255.0f); X += (q[0] * x + q[1] * y + q[2] * z + q[3] - X) * w; Y += (q[4] * x + q[5] * y + q[6] * z + q[7] - Y) * w; Z += (q[8] * x + q[9] * y + q[10] * z + q[11] - Z) * w; }
        o->x = X; o->y = Y; o->z = Z; if (white) { o->c = 0xFFFFFFFFu; continue; } if (v->glow) { o->c = c[i]; continue; }
        float nx = m[0] * v->n[0] + m[1] * v->n[1] + m[2] * v->n[2], ny = m[4] * v->n[0] + m[5] * v->n[1] + m[6] * v->n[2], nz_ = m[8] * v->n[0] + m[9] * v->n[1] + m[10] * v->n[2];
        float d = ny * 0.62f + nx * 0.34f + nz_ * 0.26f, L = 0.74f + (d > 0 ? 0.48f : 0.30f) * d; float face = nx * viewX + nz_ * viewZ; if (face > -0.35f) L += (face + 0.35f) * 0.34f;       /* light from above, a cool edge where it turns away */
        int li = L < 0.3f ? 77 : (int)(L * 256); unsigned q = c[i]; int r = (q & 255) * li * k[0] >> 16, g = (q >> 8 & 255) * li * k[1] >> 16, b = (q >> 16 & 255) * li * k[2] >> 16; o->c = 0xFF000000u | (r > 255 ? 255 : r) | (g > 255 ? 255 : g) << 8 | (b > 255 ? 255 : b) << 16;
    }
    return n;
}
static float lowY(float y) { return y < 0.12f ? y : (y < 0.62f ? 0.12f + (y - 0.12f) * 0.64f : y - 0.18f); }      /* drawn leggy, worn short: cats are mostly body */
static void catStart(void) {
    if (cvN) return;
    catShape(); for (int i = 0; i < cvN; i++) catV[i].p[1] = lowY(catV[i].p[1]); for (int i = 0; i < BONES; i++) bonePt[i][1] = lowY(bonePt[i][1]); for (int i = 0; i < 7; i++) catBall[i][2] = lowY(catBall[i][2]);
    glGenBuffers(1, &catVb); glGenBuffers(1, &catIb);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, catIb); glBufferData(GL_ELEMENT_ARRAY_BUFFER, ciN * 2, catIx, GL_STATIC_DRAW); glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0); memset(catS, 0, sizeof(catS));
}
/* pose every cat (they are hit where they are drawn), skin those on the screen, lay their shadows */
static void catsBuild(float dt, float yaw, Vert *sh, int *zs, int shMax) {
    static M34 M[BONES]; static Vert far_[1000]; int near0 = 0, near1 = 0; coN = catN = 0;
    for (int i = 0; i < MAXZ; i++) {
        const Zombie *e = &zed[i]; if (e->hp <= 0 && e->die <= 0) continue;
        catPose(e, i, dt, M); float dx = e->x - camX, dz = e->z - camZ_, d2 = dx * dx + dz * dz; if (d2 > 8100 || !inView(e->x, e->y + 0.8f, e->z, 2.0f)) { if (!inView(e->x, -e->y - 0.8f, e->z, 2.0f) || d2 > 900) continue; }
        int l = d2 < 40 * quality && near0 < 3 ? 0 : (d2 < 260 * quality && near1 < 7 ? 1 : 2), k[3] = {256, 256, 256}; near0 += l == 0; near1 += l == 1; if (coN + catLod[l].v > COUT) break;
        Vert w = {e->x, e->y, e->z, 0xFFFFFFFFu}; bakedTint(&w, 0, 1, e->x, e->y, e->z); k[0] = (w.c & 255) + 24; k[1] = (w.c >> 8 & 255) + 24; k[2] = (w.c >> 16 & 255) + 30;
        int coat = (i * 5 + i / 6) % COATS; catQ[catN].v0 = coN; catQ[catN].lod = l; catQ[catN].x = e->x; catQ[catN].y = e->y; catQ[catN++].z = e->z; coN += skinCat((const M34 *)M, l, coat, e->hit > 0, k, catOut + coN);
        if (d2 < 260 && *zs + catLod[2].i < shMax) { const Vert *o = &catOut[catQ[catN - 1].v0]; if (l < 2) { skinCat((const M34 *)M, 2, coat, 1, k, far_); o = far_; }
            const unsigned short *ix = &catIx[catLod[2].i0]; for (int j = 0; j < catLod[2].i; j++) { Vert v = o[ix[j]]; float up = v.y - e->y; v.x += up * SUNX; v.z += up * SUNZ; v.y = e->y + 0.045f; v.c = SHADOW; sh[(*zs)++] = v; } }
    }
    (void)yaw;
}
static void catsSend(void) { if (!coN) return; glBindBuffer(GL_ARRAY_BUFFER, catVb); glBufferData(GL_ARRAY_BUFFER, coN * sizeof(Vert), catOut, GL_DYNAMIC_DRAW); glBindBuffer(GL_ARRAY_BUFFER, 0); }
static void catsDraw(int mirror) {
    if (!catN) return;
    glBindBuffer(GL_ARRAY_BUFFER, catVb); glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, catIb);
    for (int i = 0; i < catN; i++) {
        float dx = catQ[i].x - camX, dz = catQ[i].z - camZ_; if (!inView(catQ[i].x, mirror ? -catQ[i].y - 0.8f : catQ[i].y + 0.8f, catQ[i].z, 2.0f) || (mirror && dx * dx + dz * dz > 900)) continue;
        const char *p = (const char *)0 + catQ[i].v0 * sizeof(Vert); glVertexPointer(3, GL_FLOAT, sizeof(Vert), p); glColorPointer(4, GL_UNSIGNED_BYTE, sizeof(Vert), p + offsetof(Vert, c)); if (tinted) glTexCoordPointer(2, GL_FLOAT, sizeof(Vert), p);
        glDrawElements(GL_TRIANGLES, catLod[catQ[i].lod].i, GL_UNSIGNED_SHORT, (const char *)0 + catLod[catQ[i].lod].i0 * 2);
    }
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0); glBindBuffer(GL_ARRAY_BUFFER, 0);
}
/* a shot from p along d: how far to this cat (in lengths of d), or -1. The head counts as the head only if it is what you hit first */
static float catShot(int id, float px, float py, float pz, float dx, float dy, float dz, int *head) {
    float best = -1, dd = dx * dx + dy * dy + dz * dz;
    for (int i = 0; i < 7; i++) { const float *b = catS[id].ball[i]; float ox_ = px - b[0], oy_ = py - b[1], oz_ = pz - b[2], B = ox_ * dx + oy_ * dy + oz_ * dz, C = ox_ * ox_ + oy_ * oy_ + oz_ * oz_ - b[3] * b[3], D = B * B - dd * C; if (D < 0) continue; float t = (-B - sqrtf(D)) / dd; if (t > 0 && (best < 0 || t < best)) { best = t; *head = i == 0; } }
    return best;
}
