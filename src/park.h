/* ====================== The trampoline park: hall 64 x 64 m and 17 m high ====================== */
#define tube tubeFit
enum { T_MAT = 1, T_FOAM = 2, T_UPMAT = 4, T_SLIDE = 8 };     /* what the floor of a cell does; UPMAT and SLIDE belong to the upper layer */
#define PARKH 17
#define GAL 5.0f                                              /* the gallery that runs round three walls */
static const unsigned PK[7] = {RGB(244,196,32), RGB(236,52,138), RGB(126,62,196), RGB(28,112,226), RGB(56,186,92), RGB(238,112,28), RGB(26,26,40)};
#define GOLD RGB(244,190,40)
#define MATC RGB(30,30,38)
static const int pitR[3][4] = {{45,82,55,94}, {58,82,74,94}, {78,82,90,94}};
static void foamCube(float x, float y, float z, float h, float yaw, float tip, unsigned c) {        /* a foam block lying any old how; no underside */
    float cy = cosf(yaw), sy = sinf(yaw), ct = cosf(tip), st = sinf(tip), p[8][3];
    for (int i = 0; i < 8; i++) { float a = i & 1 ? h : -h, b = i & 2 ? h : -h, d = i & 4 ? h : -h, u = a * ct - b * st, v = a * st + b * ct; p[i][0] = x + u * cy + d * sy; p[i][1] = y + v; p[i][2] = z - u * sy + d * cy; }
    static const int f[5][4] = {{2,3,7,6},{0,1,3,2},{5,4,6,7},{4,0,2,6},{1,5,7,3}}; static const float k[5] = {1.05f, 0.82f, 0.78f, 0.88f, 0.84f};
    for (int i = 0; i < 5; i++) quad(p[f[i][0]], p[f[i][1]], p[f[i][2]], p[f[i][3]], shade(c, k[i]));
}
static void foamPit(const int *r, const int *pal, int n) {
    for (int i = r[0]; i < r[2]; i++) for (int j = r[1]; j < r[3]; j++) { int e = i == r[0] || j == r[1] || i == r[2] - 1 || j == r[3] - 1; height[i][j] = e ? -0.5f : -1.0f; tramp[i][j] = T_FOAM; }      /* the edge is shallower: a way out for anyone */
    flat(r[0], r[1], r[2], r[3], -0.30f, RGB(26,30,70));
    for (float x = r[0] + 0.27f; x < r[2] - 0.1f; x += 0.50f) for (float z = r[1] + 0.27f; z < r[3] - 0.1f; z += 0.50f) {
        float a = x + frand(0.10f), b = z + frand(0.10f); a = fminf(r[2] - 0.34f, fmaxf(r[0] + 0.34f, a)); b = fminf(r[3] - 0.34f, fmaxf(r[1] + 0.34f, b));
        foamCube(a, -0.24f + rand() % 100 * 0.0018f, b, 0.265f, rand() % 100 * 0.0157f, (rand() % 100 - 50) * 0.011f, shade(PK[pal[rand() % n]], 0.86f + rand() % 100 * 0.0026f)); }
    float w = 0.34f;                                          /* a fat padded rim */
    deco(r[0] - w, r[1] - w, r[2] + w, r[1], -0.30f, 0.05f, GOLD); deco(r[0] - w, r[3], r[2] + w, r[3] + w, -0.30f, 0.05f, GOLD); deco(r[0] - w, r[1], r[0], r[3], -0.30f, 0.05f, GOLD); deco(r[2], r[1], r[2] + w, r[3], -0.30f, 0.05f, GOLD);
}
/* a bed of springs, nx by nz, each w by d; pads between in two colours */
static void matBed(float x, float z, float w, float d, int nx, int nz, unsigned a, unsigned b, float y, int kind) {
    for (int i = (int)x; i < (int)(x + nx * w); i++) for (int j = (int)z; j < (int)(z + nz * d); j++) tramp[i][j] |= kind;
    model(0, 0, 0); const float p = 0.42f, g = 0.10f;
    for (int i = 0; i < nx; i++) for (int j = 0; j < nz; j++) {
        float X = x + i * w, Z = z + j * d; unsigned c = (i + j) & 1 ? a : b;
        flat(X, Z, X + w, Z + p, y, c); flat(X, Z + d - p, X + w, Z + d, y, c); flat(X, Z + p, X + p, Z + d - p, y, shade(c, 0.93f)); flat(X + w - p, Z + p, X + w, Z + d - p, y, shade(c, 0.93f));
        flat(X + p, Z + p, X + w - p, Z + p + g, y + 0.012f, GOLD); flat(X + p, Z + d - p - g, X + w - p, Z + d - p, y + 0.012f, GOLD); flat(X + p, Z + p + g, X + p + g, Z + d - p - g, y + 0.012f, GOLD); flat(X + w - p - g, Z + p + g, X + w - p, Z + d - p - g, y + 0.012f, GOLD);
        flat(X + p + g, Z + p + g, X + w - p - g, Z + d - p - g, y - 0.02f, shade(MATC, (i * 3 + j) % 4 * 0.05f + 0.95f));
        float cx = X + w / 2, cz = Z + d / 2; flat(cx - 0.5f, cz - 0.06f, cx + 0.5f, cz + 0.06f, y - 0.008f, GOLD); flat(cx - 0.06f, cz - 0.5f, cx + 0.06f, cz + 0.5f, y - 0.004f, GOLD);
    }
}
/* a sheet of netting between posts: shots go through, people do not */
static void netWall(float x0, float z0, float x1, float z1, float h, int solid_, unsigned c) {
    float dx = x1 - x0, dz = z1 - z0, l = sqrtf(dx * dx + dz * dz); int n = (int)(l / 2 + 0.5f); if (n < 1) n = 1; model(0, 0, 0);
    for (int i = 0; i <= n; i++) { float t = (float)i / n; tube(x0 + dx * t, 0, z0 + dz * t, 0.07f, x0 + dx * t, h, z0 + dz * t, 0.07f, 1, c); tube(x0 + dx * t, 0, z0 + dz * t, 0.15f, x0 + dx * t, 1.5f, z0 + dz * t, 0.15f, 1, PK[(i + (int)x0) % 6]); }
    for (float y = 0.25f; y < h; y += 0.25f) { float a[3] = {x0, y, z0}, b[3] = {x1, y, z1}, d[3] = {x1, y + 0.022f, z1}, e[3] = {x0, y + 0.022f, z0}; quad(a, b, d, e, RGB(150,156,176)); }
    for (int i = 0; i < (int)(l * 4); i++) { float t = (i + 0.5f) / (l * 4), X = x0 + dx * t, Z = z0 + dz * t, ux = dx / l * 0.011f, uz = dz / l * 0.011f, a[3] = {X - ux, 0.1f, Z - uz}, b[3] = {X + ux, 0.1f, Z + uz}, d[3] = {X + ux, h, Z + uz}, e[3] = {X - ux, h, Z - uz}; quad(a, b, d, e, RGB(150,156,176)); }
    tube(x0, h, z0, 0.06f, x1, h, z1, 0.06f, 1, c); if (!solid_) return;
    for (float t = 0.25f; t < l; t += 0.5f) { int i = (int)(x0 + dx * t / l + (dz != 0 ? 0.01f : 0)), j = (int)(z0 + dz * t / l + (dx != 0 ? 0.01f : 0)); height[i][j] = h; pane[i][j] = 1; }
}
/* a floor in the air. Rails are kerbs with netting; gaps are left where you land */
static void gallery(int x0, int z0, int x1, int z1, float y, unsigned c, unsigned edge) {
    roof(x0, z0, x1, z1, y); deco(x0, z0, x1, z1, y - 0.42f, y - 0.06f, RGB(44,46,66)); model(0, 0, 0);
    for (int i = x0; i < x1; i += 2) for (int j = z0; j < z1; j += 2) flat(i + 0.02f, j + 0.02f, fminf(x1, i + 2) - 0.02f, fminf(z1, j + 2) - 0.02f, y, shade(c, ((i + j) / 2 & 1) ? 1 : 0.86f));
    flat(x0, z0, x1, z1, y - 0.012f, RGB(20,20,30));
    (void)edge;
}
static void railA(int x0, int z0, int x1, int z1, float y, unsigned c) {      /* one cell wide, either way */
    int alongZ = z1 - z0 > x1 - x0; float X0 = x0 + 0.42f, X1 = x1 - 0.42f, Z0 = z0 + 0.42f, Z1 = z1 - 0.42f; if (alongZ) { Z0 = z0; Z1 = z1; } else { X0 = x0; X1 = x1; }
    for (int i = x0; i < x1; i++) for (int j = z0; j < z1; j++) upB[i][j] = y + 1.05f;
    deco(X0 - 0.08f, Z0, X1 + 0.08f, Z1, y, y + 0.22f, c); deco(X0, Z0, X1, Z1, y + 1.0f, y + 1.1f, RGB(232,236,244)); model(0, 0, 0); int n = alongZ ? z1 - z0 : x1 - x0;
    for (int i = 0; i <= n; i++) { float a = alongZ ? (X0 + X1) / 2 : x0 + i, b = alongZ ? z0 + i : (Z0 + Z1) / 2; tube(a, y, b, 0.035f, a, y + 1, b, 0.035f, 1, RGB(214,218,230)); }
    for (int k = 1; k < 4; k++) { if (alongZ) deco((X0 + X1) / 2 - 0.012f, Z0, (X0 + X1) / 2 + 0.012f, Z1, y + 0.2f + k * 0.2f, y + 0.22f + k * 0.2f, RGB(170,176,196)); else deco(X0, (Z0 + Z1) / 2 - 0.012f, X1, (Z0 + Z1) / 2 + 0.012f, y + 0.2f + k * 0.2f, y + 0.22f + k * 0.2f, RGB(170,176,196)); }
}
/* a ledge hung on cables, with a mat on top or not */
static void ledge(int x0, int z0, int x1, int z1, float y, int mat, unsigned c) {
    roof(x0, z0, x1, z1, y); deco(x0, z0, x1, z1, y - 0.45f, y - 0.03f, c); deco(x0 - 0.06f, z0 - 0.06f, x1 + 0.06f, z1 + 0.06f, y - 0.30f, y - 0.20f, GOLD);
    if (mat) matBed(x0, z0, (x1 - x0), (z1 - z0), 1, 1, shade(c, 1.1f), shade(c, 1.1f), y, T_UPMAT); else { model(0, 0, 0); for (int i = x0; i < x1; i++) for (int j = z0; j < z1; j++) flat(i, j, i + 1, j + 1, y, (i + j) & 1 ? GOLD : RGB(30,30,42)); }
    model(0, 0, 0); for (int k = 0; k < 4; k++) { float X = k & 1 ? x1 - 0.1f : x0 + 0.1f, Z = k & 2 ? z1 - 0.1f : z0 + 0.1f; tube(X, y - 0.2f, Z, 0.035f, X, PARKH, Z, 0.035f, 1, RGB(200,204,214)); }
    deco(x0 + 0.3f, z0 + 0.3f, x1 - 0.3f, z0 + 0.42f, y - 0.52f, y - 0.45f, RGB(120,240,255)); deco(x0 + 0.3f, z1 - 0.42f, x1 - 0.3f, z1 - 0.3f, y - 0.52f, y - 0.45f, RGB(120,240,255));
}
/* leaning mats: they throw you back and up */
static struct { float x0, x1, z; } wallMat[6]; static int wallMatN;
static void lean(float x0, float x1, float z) {                /* foot at z, top 2.2 m behind and 3.4 m up */
    int n = (int)((x1 - x0) / 3 + 0.5f); float w = (x1 - x0) / n; model(0, 0, 0);
    for (int i = 0; i < n; i++) {
        float a = x0 + i * w, b = a + w, T = 3.4f, D = 2.0f; unsigned c = PK[(i * 2 + 1) % 6];
        #define LQ(u0,v0,u1,v1,o,col) { float p0[3] = {a + w * u0, T * v0 + o, z - D * v0 + o}, p1[3] = {a + w * u1, T * v0 + o, z - D * v0 + o}, p2[3] = {a + w * u1, T * v1 + o, z - D * v1 + o}, p3[3] = {a + w * u0, T * v1 + o, z - D * v1 + o}; quad(p0, p1, p2, p3, col); }
        LQ(0, 0, 1, 0.10f, 0, c) LQ(0, 0.90f, 1, 1, 0, c) LQ(0, 0.10f, 0.13f, 0.90f, 0, shade(c, 0.94f)) LQ(0.87f, 0.10f, 1, 0.90f, 0, shade(c, 0.94f)) LQ(0.13f, 0.10f, 0.87f, 0.90f, -0.02f, MATC)
        LQ(0.13f, 0.10f, 0.87f, 0.125f, 0.01f, GOLD) LQ(0.13f, 0.875f, 0.87f, 0.90f, 0.01f, GOLD) LQ(0.13f, 0.10f, 0.16f, 0.90f, 0.01f, GOLD) LQ(0.84f, 0.10f, 0.87f, 0.90f, 0.01f, GOLD) LQ(0.38f, 0.485f, 0.62f, 0.515f, 0.004f, GOLD) LQ(0.485f, 0.42f, 0.515f, 0.58f, 0.004f, GOLD)
    }
    deco(x0, z - 2.3f, x1, z - 2.0f, 0, 3.45f, RGB(36,38,58)); model(0, 0, 0); for (float u = x0; u < x1 - 0.1f; u += 1.5f) { float p[3] = {u, 0.1f, z - 2.32f}, q[3] = {u + 1.5f, 0.1f, z - 2.32f}, r[3] = {u + 1.5f, 3.35f, z - 2.32f}, t[3] = {u, 3.35f, z - 2.32f}; int k = (int)(u * 2); quad(p, q, k & 1 ? t : r, k & 1 ? t : r, PK[k % 6]); quad(k & 1 ? q : p, r, t, t, PK[(k + 2) % 6]); } for (int s = 0; s < 2; s++) { float X = s ? x1 : x0, p[3] = {X, 0, z}, q[3] = {X, 0, z - 2}, r[3] = {X, 3.4f, z - 2}; model(0, 0, 0); quad(p, q, r, r, PK[s ? 1 : 3]); }
    solid((int)x0, (int)z - 2, (int)x1, (int)z, 3.4f); if (wallMatN < 6) { wallMat[wallMatN].x0 = x0; wallMat[wallMatN].x1 = x1; wallMat[wallMatN++].z = z; }
}
/* the walls: a great shard pattern in every colour */
static void mural(int side) {
    model(0, 0, 0); srand(40 + side);
    for (int u = 0; u < 16; u++) for (int v = 0; v < 3; v++) {
        float a = 40 + u * 4, b = a + 4, y0 = v * 4.2f, y1 = y0 + 4.2f, mx = a + 1 + rand() % 200 * 0.01f, my = y0 + 1 + rand() % 220 * 0.01f; unsigned c[4]; int was = -1; for (int k = 0; k < 4; k++) { int q; do q = rand() % 7; while (q == was); was = q; c[k] = shade(PK[q], 0.98f + rand() % 16 * 0.01f); }
        float P[5][3]; const float U[5] = {a, b, b, a, mx}, V[5] = {y0, y0, y1, y1, my}; for (int k = 0; k < 5; k++) { P[k][0] = side < 2 ? U[k] : (side == 2 ? 40.02f : 103.98f); P[k][1] = V[k]; P[k][2] = side < 2 ? (side ? 103.98f : 40.02f) : U[k]; }
        for (int k = 0; k < 4; k++) quad(P[k], P[(k + 1) & 3], P[4], P[4], c[k]);
    }
    for (int u = 40; u < 104; u += 8) { float e = side & 1 ? 103.97f : 40.03f, a[3], b[3], c[3], d[3]; if (side < 2) { a[0] = d[0] = u; b[0] = c[0] = u + 8; a[2] = b[2] = c[2] = d[2] = e; } else { a[2] = d[2] = u; b[2] = c[2] = u + 8; a[0] = b[0] = c[0] = d[0] = e; } a[1] = b[1] = 12.6f; c[1] = d[1] = PARKH; quad(a, b, c, d, RGB(58,62,104)); }
}
static void neonText(float x, float y, float z, int face, float s, const char *t, unsigned c) {      /* letters on a dark board, a bright bar over and under */
    float w = (strlen(t) * 4 - 1) * s / 2 + s * 1.6f, h = s * 2.5f; int ax = face < 2; float o = face == 0 || face == 2 ? -0.10f : 0.10f;
    if (ax) deco(x - w, fminf(z, z + o), x + w, fmaxf(z, z + o), y - h - s * 1.3f, y + h + s * 1.3f, RGB(20,18,34)); else deco(fminf(x, x + o), z - w, fmaxf(x, x + o), z + w, y - h - s * 1.3f, y + h + s * 1.3f, RGB(20,18,34));
    float q = -o * 0.4f; for (int k = -1; k <= 1; k += 2) { float yy = y + k * (h + s * 1.0f); if (ax) deco(x - w, fminf(z, z + q), x + w, fmaxf(z, z + q), yy - s * 0.16f, yy + s * 0.16f, c); else deco(fminf(x, x + q), z - w, fmaxf(x, x + q), z + w, yy - s * 0.16f, yy + s * 0.16f, c); }
    sign3d(x + (ax ? 0 : -o * 0.3f), y + h, z + (ax ? -o * 0.3f : 0), face ^ 1, s, t, c);
}
static void hoop(float x, float z) {                            /* rim 4.3 m up, faces the run-up */
    K(x - 1.05f, z + 0.72f, x + 1.05f, z + 0.82f, 3.95f, 5.5f, RGB(236,238,244)); K(x - 0.40f, z + 0.70f, x + 0.40f, z + 0.72f, 4.35f, 4.95f, PK[5]); K(x - 0.32f, z + 0.69f, x + 0.32f, z + 0.70f, 4.43f, 4.87f, RGB(236,238,244));
    model(0, 0, 0); for (int k = 0; k < 14; k++) { float a = k * 2 * PI / 14, b = a + 2 * PI / 14, r = 0.46f; tube(x + cosf(a) * r, 4.3f, z + 0.2f + sinf(a) * r, 0.032f, x + cosf(b) * r, 4.3f, z + 0.2f + sinf(b) * r, 0.032f, 1, RGB(255,96,30));
        float A[3] = {x + cosf(a) * r, 4.28f, z + 0.2f + sinf(a) * r}, B[3] = {A[0] + 0.02f, 4.28f, A[2] + 0.02f}, C[3] = {x + cosf(b) * 0.27f + 0.02f, 3.75f, z + 0.22f + sinf(b) * 0.27f}, D[3] = {C[0] - 0.02f, 3.75f, C[2] - 0.02f}; quad(A, B, C, D, RGB(240,240,246)); float E[3] = {x + cosf(b) * r, 4.28f, z + 0.2f + sinf(b) * r}, F[3] = {E[0] + 0.02f, 4.28f, E[2] + 0.02f}, H_[3] = {x + cosf(a) * 0.27f + 0.02f, 3.75f, z + 0.22f + sinf(a) * 0.27f}, I_[3] = {H_[0] - 0.02f, 3.75f, H_[2] - 0.02f}; quad(E, F, H_, I_, RGB(240,240,246)); }
    K(x - 0.16f, z + 0.9f, x + 0.16f, z + 1.25f, 0, 4.9f, RGB(36,38,58)); K(x - 0.12f, z + 0.6f, x + 0.12f, z + 1.0f, 4.15f, 4.28f, RGB(255,96,30)); K(x - 0.34f, z + 0.72f, x + 0.34f, z + 1.42f, 0, 1.9f, PK[3]);
}
static void slide(float x0, float x1, unsigned c) {           /* from the gallery at z 98 down into the foam at z 88 */
    for (int j = 88; j < 98; j++) for (int i = (int)x0; i < (int)x1; i++) { roofH[i][j] = (j - 87) * 0.5f; tramp[i][j] |= T_SLIDE; }
    model(0, 0, 0); float r = (x1 - x0) / 2, m = (x0 + x1) / 2;
    for (int k = 0; k < 10; k++) { float za = 98 - k, zb = za - 1, ya = GAL - k * 0.5f - 0.02f, yb = ya - 0.5f; for (int s = 0; s < 8; s++) { float a = -1.25f + s * 2.5f / 8, b = a + 2.5f / 8, A[3] = {m + sinf(a) * r, ya + (1 - cosf(a)) * 0.9f, za}, B[3] = {m + sinf(b) * r, ya + (1 - cosf(b)) * 0.9f, za}, C[3] = {B[0], yb + (1 - cosf(b)) * 0.9f, zb}, D[3] = {A[0], yb + (1 - cosf(a)) * 0.9f, zb}; quad(A, B, C, D, shade(c, s == 3 || s == 4 ? 1.12f : 0.95f)); }
        for (int s = -1; s <= 1; s += 2) tube(m + s * r * 0.95f, ya + 0.62f, za, 0.09f, m + s * r * 0.95f, yb + 0.62f, zb, 0.09f, 1, GOLD); }
    for (int s = -1; s <= 1; s += 2) for (int k = 0; k < 2; k++) { float z = 96 - k * 3.5f, y = GAL - (98 - z) * 0.5f; tube(m + s * r * 0.7f, 0, z, 0.07f, m + s * r * 0.7f, y, z, 0.07f, 1, RGB(190,196,210)); }
}
static void trampolinePark(void) {
    lampN = 0; wallMatN = 0; model(0, 0, 0);
    for (int i = 0; i < 16; i++) light(47 + i % 4 * 16.6f, 47 + i / 4 * 16.6f, 23, i % 3 == 0 ? RGB(255,244,228) : (i % 3 == 1 ? RGB(236,240,255) : RGB(255,236,246)));
    /* ground: a bright padded deck */
    for (int x = 40; x < 104; x += 2) for (int z = 40; z < 104; z += 2) {
        int bed = (z >= 54 && z < 78 && x >= 54 && x < 90), pit = 0; for (int k = 0; k < 3; k++) if (x + 1 > pitR[k][0] && x < pitR[k][2] && z + 1 > pitR[k][1] && z < pitR[k][3]) pit = 1;
        if (bed) continue; unsigned c = z < 52 ? ((x + z) / 2 % 7 == 0 ? PK[(x / 2) % 6] : ((x / 2 + z / 2) & 1 ? RGB(74,70,112) : RGB(84,80,126))) : (((x / 4 + z / 4) & 1) ? RGB(104,60,168) : RGB(40,96,196));
        if (!pit) { flat(x, z, x + 2, z + 2, 0, c); continue; }
        for (int i = 0; i < 2; i++) for (int j = 0; j < 2; j++) { int in = 0; for (int k = 0; k < 3; k++) in |= x + i >= pitR[k][0] && x + i < pitR[k][2] && z + j >= pitR[k][1] && z + j < pitR[k][3]; if (!in) flat(x + i, z + j, x + i + 1, z + j + 1, 0, c); } }
    for (int s = 0; s < 4; s++) mural(s); srand(11);
    solid(39, 39, 105, 40, PARKH); solid(39, 104, 105, 105, PARKH); solid(39, 40, 40, 104, PARKH); solid(104, 40, 105, 104, PARKH);
    /* roof: black trusses, bright square lamps, runs of coloured tube */
    model(0, 0, 0); for (int x = 40; x < 104; x += 8) for (int z = 40; z < 104; z += 8) flat(x, z, x + 8, z + 8, PARKH, RGB(50,54,86));
    for (int z = 44; z < 104; z += 8) { K(40, z - 0.09f, 104, z + 0.09f, 15.2f, 15.36f, RGB(30,32,46)); K(40, z - 0.09f, 104, z + 0.09f, 16.5f, 16.66f, RGB(30,32,46)); model(0, 0, 0); for (int x = 40; x < 104; x += 2) { tube(x, 15.3f, z, 0.045f, x + 1, 16.55f, z, 0.045f, 1, RGB(44,46,64)); tube(x + 1, 16.55f, z, 0.045f, x + 2, 15.3f, z, 0.045f, 1, RGB(44,46,64)); } }
    for (int i = 0; i < 7; i++) for (int j = 0; j < 7; j++) { float x = 44 + i * 9.33f, z = 48 + j * 8; if (z > 103) continue; K(x - 0.95f, z - 0.95f, x + 0.95f, z + 0.95f, 15.9f, 16.1f, RGB(60,62,80)); K(x - 0.78f, z - 0.78f, x + 0.78f, z + 0.78f, 15.84f, 15.9f, RGB(255,252,240)); }
    static const unsigned TB[4] = {RGB(255,60,150), RGB(60,190,255), RGB(255,140,30), RGB(70,255,120)};
    for (int k = 0; k < 8; k++) { float x = 48 + k * 7.0f; K(x - 0.07f, 42, x + 0.07f, 102, 14.9f, 15.02f, TB[k & 3]); }
    /* main court */
    matBed(54, 54, 6, 6, 6, 4, PK[1], PK[3], 0, T_MAT);
    /* dodgeball, and the run-up to the hoops */
    matBed(43, 54, 5, 6, 2, 4, PK[5], PK[2], 0.005f, T_MAT); matBed(91, 54, 5, 6, 2, 3, PK[4], PK[3], 0.005f, T_MAT);
    flat(43, 65.85f, 53, 66.15f, 0.03f, RGB(240,240,246)); for (int k = 0; k < 20; k++) O(44 + rand() % 90 * 0.1f, 0.20f, 62 + rand() % 80 * 0.1f, 0.20f, k % 3 ? PK[5] : PK[1]);
    for (int k = 0; k < 10; k++) flat(91 + k, 72, 92 + k, 78, 0.012f, k & 1 ? RGB(236,238,244) : PK[3]);
    hoop(93.5f, 75.6f); hoop(98.5f, 75.6f); solid(93, 76, 94, 77, 2); solid(98, 76, 99, 77, 2);
    netWall(53.5f, 54, 53.5f, 63, 3.6f, 1, RGB(236,238,246)); netWall(53.5f, 69, 53.5f, 78, 3.6f, 1, RGB(236,238,246)); netWall(90.5f, 54, 90.5f, 62, 3.6f, 1, RGB(236,238,246)); netWall(90.5f, 68, 90.5f, 78, 3.6f, 1, RGB(236,238,246));
    lean(47, 54, 54); lean(54, 69, 54); lean(75, 90, 54); lean(90, 97, 54);
    /* pits */
    { static const int a[3] = {3,2,3}, b[4] = {5,2,3,5}, c[4] = {4,3,0,1}; foamPit(pitR[0], a, 3); foamPit(pitR[1], b, 4); foamPit(pitR[2], c, 4); }
    /* beams over the middle pit */
    for (int k = 0; k < 2; k++) { int x = k ? 69 : 62; for (int z = 82; z < 94; z++) { height[x][z] = 0.5f; tramp[x][z] = 0; } for (int e = 0; e < 2; e++) { float z = e ? 94 : 80.9f; if (!e) height[x][81] = 0.5f; else height[x][94] = 0.5f; K(x - 0.3f, z, x + 1.3f, z + 1.1f, 0, 0.5f, MATC); K(x - 0.32f, z - 0.01f, x + 1.32f, z + 1.11f, 0.40f, 0.44f, GOLD); }
        model(0, 0, 0); if (!k) { tube(x + 0.5f, 0.14f, 82, 0.36f, x + 0.5f, 0.14f, 94, 0.36f, 1, PK[5]); for (int q = 0; q < 6; q++) tube(x + 0.5f, 0.14f, 82.6f + q * 2, 0.375f, x + 0.5f, 0.14f, 83.2f + q * 2, 0.375f, 1, RGB(246,226,200)); } else { K(x + 0.22f, 82, x + 0.78f, 94, 0.28f, 0.5f, RGB(168,172,186)); K(x + 0.3f, 82, x + 0.7f, 94, -0.3f, 0.28f, RGB(96,100,120)); } }
    /* ninja run over the third pit: stepping pads, rings, a cargo net */
    {   static const int P_[10][2] = {{80,82},{81,84},{80,86},{81,88},{80,90},{81,92},{87,92},{86,89},{87,86},{86,83}};
        for (int i = 0; i < 10; i++) { int x = P_[i][0], z = P_[i][1]; height[x][z] = height[x][z + 1] = 0.5f; tramp[x][z] = tramp[x][z + 1] = 0; model(0, 0, 0); tube(x + 0.5f, -0.3f, z + 1, 0.30f, x + 0.5f, 0.3f, z + 1, 0.30f, 1, RGB(60,62,84)); tube(x + 0.5f, 0.28f, z + 1, 0.72f, x + 0.5f, 0.5f, z + 1, 0.72f, 1, PK[i % 6]); }
        for (int s = 0; s < 2; s++) { float x = s ? 88.4f : 79.6f; for (int e = 0; e < 2; e++) { float z = e ? 94.6f : 81.4f; K(x - 0.14f, z - 0.14f, x + 0.14f, z + 0.14f, 0, 4.4f, PK[0]); } K(x - 0.1f, 81.3f, x + 0.1f, 94.7f, 4.3f, 4.5f, PK[0]); }
        for (int k = 0; k < 13; k++) K(79.6f, 82 + k - 0.04f, 88.4f, 82.08f + k - 0.04f, 4.34f, 4.42f, RGB(210,214,226));
        model(0, 0, 0); for (int k = 0; k < 9; k++) { float x = 84, z = 83 + k * 1.25f; tube(x, 4.4f, z, 0.016f, x, 3.0f, z, 0.016f, 1, RGB(230,230,236)); for (int q = 0; q < 8; q++) { float a = q * PI / 4, b = a + PI / 4; tube(x + cosf(a) * 0.17f, 2.83f + sinf(a) * 0.17f, z, 0.022f, x + cosf(b) * 0.17f, 2.83f + sinf(b) * 0.17f, z, 0.022f, 1, k & 1 ? PK[1] : PK[3]); } } }
    /* galleries: west, north, east; stairs at both south ends */
    gallery(40, 52, 44, 98, GAL, RGB(96,62,170), PK[1]); gallery(40, 98, 104, 104, GAL, RGB(44,104,196), PK[3]); gallery(100, 52, 104, 98, GAL, RGB(196,58,128), PK[0]);
    for (int k = 0; k < 10; k++) for (int s = 0; s < 2; s++) { int x = s ? 100 : 40; float h = 0.5f * (k + 1); solid(x, 42 + k, x + 4, 43 + k, h); K(x, 42 + k, x + 4, 43 + k, 0, h, k & 1 ? RGB(58,56,92) : RGB(68,66,106)); K(x, 42 + k, x + 4, 42.12f + k, h - 0.10f, h + 0.01f, s ? PK[0] : PK[1]); }
    for (int s = 0; s < 2; s++) { float x = s ? 99.9f : 44.1f; model(0, 0, 0); for (int k = 0; k <= 5; k++) tube(x, k, 42 + k * 2, 0.045f, x, k + 1.0f, 42 + k * 2, 0.045f, 1, RGB(224,228,238)); tube(x, 1.0f, 42, 0.05f, x, 6.0f, 52, 0.05f, 1, GOLD); K(s ? 100 : 43.94f, 42, s ? 100.06f : 44, 52, 0, 0.5f, RGB(40,42,60)); }
    railA(43, 52, 44, 60, GAL, PK[1]); railA(43, 66, 44, 97, GAL, PK[1]); railA(100, 52, 101, 58, GAL, PK[0]); railA(100, 64, 101, 97, GAL, PK[0]);
    railA(44, 98, 46, 99, GAL, PK[3]); railA(53, 98, 92, 99, GAL, PK[3]); upB[100][97] = upB[43][97] = 0;
    for (int z = 54; z < 98; z += 11) { K(43.7f, z, 44.0f, z + 0.3f, 0, GAL - 0.4f, PK[(z / 11) % 6]); K(100, z, 100.3f, z + 0.3f, 0, GAL - 0.4f, PK[(z / 11 + 2) % 6]); } for (int x = 46; x < 92; x += 11) K(x, 98.02f, x + 0.3f, 98.32f, 0, GAL - 0.4f, PK[(x / 11) % 6]);
    K(43.96f, 52, 44.04f, 98, GAL - 0.3f, GAL - 0.16f, RGB(255,60,170)); K(44, 97.96f, 100, 98.04f, GAL - 0.3f, GAL - 0.16f, RGB(50,200,255)); K(99.96f, 52, 100.04f, 98, GAL - 0.3f, GAL - 0.16f, RGB(255,170,30));
    slide(47, 49, PK[3]); slide(51, 53, RGB(40,170,226)); roofH[46][97] = 0;
    /* climbing wall: up to the gallery */
    solid(92, 98, 100, 99, GAL); roof(92, 98, 100, 99, 0); K(92, 97.95f, 100, 99, 0, GAL, RGB(36,40,66));
    model(0, 0, 0); for (int k = 0; k < 16; k++) { float x = 92 + k % 8, y = k / 8 * 2.45f, a[3] = {x, y, 97.93f}, b[3] = {x + 1, y, 97.93f}, c[3] = {x + 1, y + 2.45f, 97.93f}, d[3] = {x, y + 2.45f, 97.93f}; quad(a, b, k & 1 ? d : c, k & 1 ? d : c, shade(PK[(k * 3 + k / 8) % 6], 0.55f)); }
    for (int k = 0; k < 70; k++) O(92.3f + rand() % 740 * 0.01f, 0.4f + rand() % 440 * 0.01f, 97.9f, 0.07f + rand() % 5 * 0.018f, PK[rand() % 6]);
    K(92, 95.2f, 100, 97.9f, 0, 0.06f, PK[2]);
    for (int k = 0; k < 4; k++) { model(0, 0, 0); tube(93 + k * 2, 9, 98.4f, 0.014f, 93 + k * 2, 0.6f, 97.6f, 0.014f, 1, RGB(246,246,250)); }
    /* the way up: bounce, bounce, bounce */
    ledge(54, 78, 58, 82, 4.25f, 1, PK[1]); ledge(62, 78, 66, 82, 8.0f, 1, PK[5]); ledge(69, 78, 74, 82, 11.5f, 0, PK[2]);
    addHop(55, 76, 0, 55, 79, 1); addHop(57, 75, 0, 57, 78, 1); addHop(57, 80, 1, 62, 80, 1); addHop(65, 80, 1, 69, 80, 1); addHop(64, 81, 1, 64, 84, 0); addHop(72, 78, 1, 72, 75, 0); addHop(54, 80, 1, 52, 80, 0);
    addHop(44, 62, 0, 43, 62, 1); addHop(99, 61, 0, 100, 61, 1); addHop(97, 96, 0, 97, 98, 0);
    { float x = 71.5f, z = 79.2f; K(69.3f, 78.2f, 69.5f, 78.4f, 11.5f, 14.6f, GOLD); K(73.5f, 78.2f, 73.7f, 78.4f, 11.5f, 14.6f, GOLD); K(69.3f, 78.2f, 73.7f, 78.4f, 14.5f, 14.7f, GOLD); neonText(x, 14.05f, 78.3f, 1, 0.11f, "THE SUMMIT", RGB(255,214,40)); (void)z; }      /* read from the courts */
    /* signs */
    neonText(72, 10.2f, 103.9f, 1, 0.52f, "GRAVITY OFF", RGB(255,60,170)); neonText(48, 9.6f, 40.1f, 0, 0.2f, "JUMP HIGHER", RGB(60,220,255)); neonText(40.1f, 9.4f, 66, 2, 0.34f, "DODGEBALL", RGB(255,150,30)); neonText(103.9f, 9.4f, 66, 3, 0.34f, "SLAM DUNK", RGB(70,255,130));
    neonText(66, 6.9f, 103.9f, 1, 0.2f, "FOAM PITS", RGB(60,220,255)); neonText(84, 5.2f, 81.5f, 1, 0.13f, "NINJA RUN", RGB(70,255,130)); neonText(96, 7.2f, 103.9f, 1, 0.26f, "CLIMB", RGB(255,214,40)); neonText(72, 10.0f, 40.1f, 0, 0.44f, "BOUNCE", RGB(255,214,40));
    /* snack bar under the north gallery */
    neonText(72, 3.9f, 97.9f, 1, 0.17f, "SNACK BAR", RGB(255,60,120)); S(64, 99, 71, 100, 1.1f, PK[1]); S(73, 99, 80, 100, 1.1f, PK[3]); K(63.9f, 98.9f, 71.1f, 100.1f, 1.1f, 1.2f, RGB(238,240,246)); K(72.9f, 98.9f, 80.1f, 100.1f, 1.1f, 1.2f, RGB(238,240,246)); for (int k = 0; k < 7; k++) { K(64.1f + k, 98.97f, 64.9f + k, 99, 0.2f, 0.95f, k & 1 ? RGB(240,240,246) : PK[0]); K(73.1f + k, 98.97f, 73.9f + k, 99, 0.2f, 0.95f, k & 1 ? RGB(240,240,246) : PK[5]); }
    S(64, 103, 80, 104, 2.2f, RGB(52,50,84)); for (int k = 0; k < 4; k++) { float x = 64.4f + k * 4; K(x, 102.9f, x + 3.2f, 103, 2.5f, 3.9f, RGB(24,22,38)); K(x + 0.15f, 102.86f, x + 1.4f, 102.9f, 2.7f, 3.7f, PK[(k * 2) % 6]); for (int q = 0; q < 4; q++) K(x + 1.6f, 102.86f, x + 3.0f - q % 2 * 0.4f, 102.9f, 2.75f + q * 0.26f, 2.87f + q * 0.26f, RGB(255,244,190)); }
    for (int k = 0; k < 3; k++) { float x = 65 + k * 1.1f; K(x, 102.5f, x + 0.9f, 103, 1.0f, 2.1f, RGB(232,234,240)); K(x + 0.1f, 102.48f, x + 0.8f, 102.5f, 1.35f, 2.0f, k == 0 ? RGB(40,220,255) : k == 1 ? RGB(255,60,90) : RGB(90,255,60)); }      /* slush */
    K(70, 102.3f, 71.4f, 103, 1, 2.6f, RGB(206,34,44)); K(70.1f, 102.27f, 71.3f, 102.3f, 1.5f, 2.4f, RGB(250,236,190)); for (int k = 0; k < 24; k++) O(70.2f + rand() % 100 * 0.01f, 1.55f + rand() % 30 * 0.01f, 102.25f, 0.06f, RGB(250,240,206));      /* popcorn */
    for (int k = 0; k < 2; k++) { K(74 + k * 2, 102.4f, 75.6f + k * 2, 103, 0, 2.3f, RGB(226,230,238)); K(74.1f + k * 2, 102.37f, 75.5f + k * 2, 102.4f, 0.3f, 2.15f, RGB(150,210,236)); for (int q = 0; q < 12; q++) K(74.2f + k * 2 + q % 4 * 0.32f, 102.34f, 74.4f + k * 2 + q % 4 * 0.32f, 102.37f, 0.4f + q / 4 * 0.58f, 0.75f + q / 4 * 0.58f, PK[(q * 5 + k) % 6]); }
    model(0, 0, 0); for (int k = 0; k < 11; k++) { float x = 64.6f + k * 1.5f; if (x > 71 && x < 73) continue; tube(x, 0, 97.0f, 0.05f, x, 0.74f, 97.0f, 0.05f, 1, RGB(200,204,214)); blob(x, 0.80f, 97.0f, 0.28f, 0.1f, PK[k % 6]); }
    for (int k = 0; k < 4; k++) { float x = 46 + k * 4, z = 101.2f; model(0, 0, 0); tube(x, 0, z, 0.07f, x, 0.8f, z, 0.07f, 1, RGB(60,62,84)); tube(x, 0.78f, z, 0.68f, x, 0.84f, z, 0.68f, 1, RGB(238,240,246)); solid((int)x, (int)z, (int)x + 1, (int)z + 1, 0.85f); for (int s = -1; s <= 1; s += 2) { K(x + s * 1.3f - 0.32f, z - 0.45f, x + s * 1.3f + 0.32f, z + 0.45f, 0.1f, 0.5f, PK[(k + 1 + s) % 6]); K(x + s * 1.55f - 0.09f, z - 0.45f, x + s * 1.55f + 0.09f, z + 0.45f, 0.5f, 1.15f, PK[(k + 1 + s) % 6]); } tube(x + 0.2f, 0.84f, z, 0.07f, x + 0.2f, 1.04f, z, 0.09f, 1, PK[1]); }
    /* lobby: desk, shoe wall, sofas, a row of lockers */
    S(68, 42, 76, 43, 1.1f, RGB(44,42,74)); K(67.9f, 41.9f, 76.1f, 43.1f, 1.1f, 1.2f, RGB(236,238,246)); for (int k = 0; k < 8; k++) K(68.1f + k, 43, 68.9f + k, 43.05f, 0.25f, 0.95f, PK[k % 6]); K(67.9f, 43.04f, 76.1f, 43.08f, 0.06f, 0.14f, RGB(60,220,255));
    for (int k = 0; k < 12; k++) for (int r = 0; r < 4; r++) { float x = 51 + k * 0.9f; K(x, 40.05f, x + 0.84f, 40.7f, 0.15f + r * 0.58f, 0.19f + r * 0.58f, RGB(214,216,226)); K(x + 0.1f, 40.15f, x + 0.36f, 40.6f, 0.19f + r * 0.58f, 0.38f + r * 0.58f, PK[(k * 3 + r * 5) % 6]); K(x + 0.46f, 40.15f, x + 0.72f, 40.6f, 0.19f + r * 0.58f, 0.38f + r * 0.58f, PK[(k * 3 + r * 5) % 6]); } solid(51, 40, 62, 41, 2.4f); K(51, 40.02f, 61.8f, 40.06f, 0, 2.5f, RGB(58,56,92));
    for (int k = 0; k < 10; k++) { float x = 83 + k; K(x + 0.02f, 40.05f, x + 0.98f, 40.9f, 0.05f, 2.1f, shade(PK[k % 6], 0.9f)); K(x + 0.78f, 40.9f, x + 0.84f, 40.94f, 1.0f, 1.2f, RGB(236,238,246)); for (int q = 0; q < 3; q++) K(x + 0.25f, 40.9f, x + 0.7f, 40.92f, 1.6f + q * 0.1f, 1.64f + q * 0.1f, RGB(24,24,34)); } solid(83, 40, 93, 41, 2.1f);
    for (int k = 0; k < 2; k++) { float x = k ? 82 : 58; S(x, 46, x + 4, 48, 0.5f, PK[k ? 4 : 2]); S(x, 48, x + 4, 49, 1.1f, PK[k ? 4 : 2]); for (int q = 0; q < 2; q++) K(x + 0.1f + q * 1.95f, 46.05f, x + 1.95f + q * 1.95f, 47.95f, 0.5f, 0.62f, shade(PK[k ? 4 : 2], 1.12f)); }
    for (int k = 0; k < 6; k++) { float x = 70.2f + k % 3 * 2, z = 52.5f + k / 3 * 1.0f; flat(x - 0.5f, z - 0.05f, x, z + 0.3f, 0.02f, GOLD); flat(x, z - 0.05f, x + 0.5f, z + 0.3f, 0.02f, GOLD); }
    /* soft shapes to duck behind */
    static const float Q[7][3] = {{56.5f,96,0},{75.5f,79.8f,1},{88.5f,79.8f,0},{47,80,1},{91.5f,92,1},{92.5f,84,0},{76,92,1}};
    for (int i = 0; i < 7; i++) { int x = (int)Q[i][0], z = (int)Q[i][1]; model(0, 0, 0); if (Q[i][2] > 0) { tube(x + 0.5f, 0, z + 0.5f, 0.55f, x + 0.5f, 1.5f, z + 0.5f, 0.55f, 1, PK[i % 6]); tube(x + 0.5f, 0.6f, z + 0.5f, 0.56f, x + 0.5f, 0.9f, z + 0.5f, 0.56f, 1, PK[(i + 3) % 6]); solid(x, z, x + 1, z + 1, 1.5f); } else { S(x, z, x + 2, z + 1, 1.0f, PK[i % 6]); K(x - 0.01f, z - 0.01f, x + 2.01f, z + 1.01f, 0.42f, 0.58f, GOLD); } shadow(x + 0.7f, z + 0.5f, 1.4f); }
    addChest(42, GAL, 92); addChest(46, 0, 50); addChest(98, 0, 50); addChest(102, 0, 90); addChest(71.5f, 11.5f, 80.6f); addChest(62, 0, 102); addChest(102, GAL, 100);
    startAt(72, 46);
}
#undef LQ
#undef tube
