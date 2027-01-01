/* Scenery and trim that only the baker builds: it goes into the map files, so the Vita never spends time making it.
 * Nothing here can be bumped into or stood on, so it stays out of the way: on walls, in corners, or beyond the edge. */
static unsigned dh(int a, int b) { unsigned h = (unsigned)a * 374761393u + (unsigned)b * 668265263u; h = (h ^ h >> 13) * 1274126177u; return h ^ h >> 16; }
static float df(int a, int b) { return (dh(a, b) & 65535) / 65535.0f; }
static unsigned grey(float v) { return RGB(v * 255, v * 252, v * 246); }
static void slope4(float ax, float ay, float az, float bx, float by, float bz, float cx, float cy, float cz, float dx, float dy, float dz, unsigned c) {
    float a[3] = {ax, ay, az}, b[3] = {bx, by, bz}, e[3] = {cx, cy, cz}, d[3] = {dx, dy, dz}; model(0, 0, 0); quad(a, b, e, d, c);
}
/* an office block; the baker gives walls this tall a window material */
static void tower_(float x, float z, float y0, float y1, float w, float d, unsigned c, int seed) {
    float h = y1 - y0; model(0, 0, 0);
    if (h > 26 && seed % 3) { float k = y0 + h * 0.72f; box(x, (y0 + k) / 2, z, w, (k - y0) / 2, d, c); box(x, (k + y1) / 2, z, w * 0.72f, (y1 - k) / 2, d * 0.72f, c); box(x, k + 0.3f, z, w + 0.3f, 0.3f, d + 0.3f, shade(c, 0.8f)); w *= 0.72f; d *= 0.72f; }
    else box(x, (y0 + y1) / 2, z, w, h / 2, d, c);
    box(x, y1 + 0.35f, z, w + 0.3f, 0.35f, d + 0.3f, shade(c, 0.75f));
    box(x - w * 0.3f, y1 + 1.5f, z + d * 0.2f, w * 0.3f, 1.0f, d * 0.3f, shade(c, 0.6f)); box(x + w * 0.45f, y1 + 1.1f, z - d * 0.4f, w * 0.18f, 0.5f, d * 0.18f, grey(0.55f));
    if (seed % 4 == 1) tube(x, y1, z, 0.18f, x, y1 + 9, z, 0.05f, 1, grey(0.35f));
}
static void lattice(float x, float z, float y0, float y1, float r, float step, unsigned c) {          /* a square steel mast */
    model(0, 0, 0);
    for (int k = 0; k < 4; k++) box(x + (k & 1 ? r : -r), (y0 + y1) / 2, z + (k & 2 ? r : -r), 0.14f, (y1 - y0) / 2, 0.14f, c);
    for (float y = y0; y + step <= y1; y += step) for (int s = -1; s <= 1; s += 2) {
        slope4(x - r, y, z + s * r, x - r, y + 0.25f, z + s * r, x + r, y + step + 0.25f, z + s * r, x + r, y + step, z + s * r, c);
        slope4(x + s * r, y + step, z - r, x + s * r, y + step + 0.25f, z - r, x + s * r, y + 0.25f, z + r, x + s * r, y, z + r, c); }
}
static void craneAt(float x, float z, float y0, float y1, float yaw, unsigned c) {
    lattice(x, z, y0, y1, 0.9f, 3, c); model(x, z, yaw);
    for (int k = 0; k < 2; k++) box(0, y1 + 0.3f + k * 1.5f, 14, 0.14f, 0.14f, 22, c);
    for (int k = 0; k < 20; k++) { float p[3] = {0, y1 + 0.3f, -7 + k * 2.1f}, q[3] = {0, y1 + 0.55f, -7 + k * 2.1f}, r[3] = {0, y1 + 1.95f, -4.9f + k * 2.1f}, s[3] = {0, y1 + 1.7f, -4.9f + k * 2.1f}; quad(p, q, r, s, c); }
    box(0, y1 - 0.6f, -7, 1.1f, 1.3f, 1.6f, grey(0.45f)); box(0.9f, y1 - 0.9f, 1.4f, 0.8f, 1.0f, 0.9f, shade(c, 0.8f)); box(0, y1 - 8, 27, 0.05f, 8, 0.05f, grey(0.2f)); box(0, y1 - 16.5f, 27, 1.2f, 0.5f, 1.2f, grey(0.4f));
    tube(0, y1, 0, 0.5f, 0, y1 + 6, 0, 0.12f, 1, c);
}
/* a tower still going up: floors and columns, no walls */
static void frameTower(float x, float z, float y0, float y1, float w, int bare, unsigned c) {
    tower_(x, z, y0, y1 - bare * 3.2f, w, w, c, 3); model(0, 0, 0);
    for (int k = 0; k < bare; k++) { float y = y1 - (bare - k) * 3.2f; box(x, y + 3.05f, z, w, 0.15f, w, grey(0.5f));
        for (int i = 0; i < 16; i++) { int a = i % 4, b = i / 4; if (a % 3 && b % 3) continue; box(x - w * 0.94f + a * w * 0.627f, y + 1.45f, z - w * 0.94f + b * w * 0.627f, 0.28f, 1.45f, 0.28f, grey(0.42f)); } }
    for (int i = 0; i < 12; i++) box(x - w * 0.9f + i * w * 0.163f, y1 + 0.7f, z - w * 0.94f, 0.05f, 0.8f, 0.05f, RGB(120,70,50));
}
/* rugged snowy or bare peaks along an arc round the map */
static float ridge(float u, float v) { float s = 0, a = 1, w = 1; for (int o = 0; o < 5; o++) { float n = 1 - fabsf(vnoise(u, v) * 2 - 1); n *= n * w; s += n * a; w = fminf(1, n * 1.6f); a *= 0.5f; u = u * 2.03f + 5.3f; v = v * 2.03f + 1.7f; } return s; }
static void range_(float a0, float a1, float r0, float r1, float top, int na, int nr, int snow) {
    static float H[200][24]; if (na > 199) na = 199; if (nr > 23) nr = 23;
    for (int i = 0; i <= na; i++) for (int j = 0; j <= nr; j++) { float a = a0 + (a1 - a0) * i / na, t = (float)j / nr, r = r0 + (r1 - r0) * t, x = cosf(a) * r, z = sinf(a) * r;
        float k = sinf(fminf(1, t * 1.25f) * PI / 2), e = fminf(1, fminf(i, na - i) / 6.0f); H[i][j] = -3 + top * k * e * (0.10f + 0.62f * ridge(x * 0.019f + 9, z * 0.019f + 4)); }
    for (int i = 0; i < na; i++) for (int j = 0; j < nr; j++) {
        float p[4][3]; for (int k = 0; k < 4; k++) { int u = i + (k == 1 || k == 2), v = j + (k >= 2); float a = a0 + (a1 - a0) * u / na, r = r0 + (r1 - r0) * v / nr; p[k][0] = 72 + cosf(a) * r; p[k][1] = H[u][v]; p[k][2] = 72 + sinf(a) * r; }
        for (int t = 0; t < 2; t++) { const float *q[3] = {p[0], p[t ? 2 : 1], p[t ? 3 : 2]}; V3 n = norm3(cross3(v3(q[1][0] - q[0][0], q[1][1] - q[0][1], q[1][2] - q[0][2]), v3(q[2][0] - q[0][0], q[2][1] - q[0][1], q[2][2] - q[0][2])));
            float hh = (q[0][1] + q[1][1] + q[2][1]) / 3 / top; int white = snow && fabsf(n.y) > 0.62f - hh * 0.25f; unsigned c = snow ? (white ? RGB(236,242,252) : RGB(104,108,122)) : shade(RGB(176,124,92), 0.86f + 0.2f * df(i * 2 + t, j)); model(0, 0, 0); quad(q[0], q[1], q[2], q[2], c); } }
}
/* model() is already at the foot of the tree, turned at random */
static void palmD(float x, float z, float lean) {
    const int N = 5; float top = 6.4f + 1.6f * df((int)(x * 7), (int)(z * 7)); int id = (int)(x * 13 + z * 5);
    for (int i = 0; i < N; i++) { float a = (float)i / N, b = (i + 1.0f) / N, xa = lean * 16 * a * a, xb = lean * 16 * b * b, ra = 0.19f - 0.07f * a + (i ? 0.02f : 0.07f), rb = 0.17f - 0.07f * b;
        for (int k = 0; k < 5; k++) { float u = k * PI / 2.5f, v = u + PI / 2.5f; float p[3] = {xa + cosf(u) * ra, top * a, sinf(u) * ra}, q[3] = {xa + cosf(v) * ra, top * a, sinf(v) * ra}, r[3] = {xb + cosf(v) * rb, top * b, sinf(v) * rb}, s[3] = {xb + cosf(u) * rb, top * b, sinf(u) * rb}; quad(p, q, r, s, shade(RGB(134,112,88), 0.82f + 0.3f * df(id + i, k))); } }
    float tx = lean * 16;
    for (int f = 0; f < 11; f++) {                                                         /* fronds: a rib with two rows of leaflets hanging off it */
        float yaw = f * 2.39996f, droop = 0.35f + 0.9f * f / 11, len = 2.9f + 0.6f * df(id, f), c = cosf(yaw), s = sinf(yaw); unsigned g = f > 8 ? RGB(128,108,64) : shade(RGB(72,112,52), 0.72f + 0.45f * df(id + 3, f));
        for (int k = 0; k < 4; k++) { float a = k / 4.0f, b = (k + 1) / 4.0f, ha = top + 0.75f * sinf(a * 2.1f) - droop * a * a * 2.6f, hb = top + 0.75f * sinf(b * 2.1f) - droop * b * b * 2.6f, wa = 0.16f + 0.5f * sinf(fminf(1, a * 1.5f + 0.12f) * PI * 0.55f) * (1 - a * 0.75f), wb = k == 3 ? 0.02f : 0.16f + 0.5f * sinf(fminf(1, b * 1.5f + 0.12f) * PI * 0.55f) * (1 - b * 0.75f);
            for (int e = -1; e <= 1; e += 2) { float p[3] = {tx + c * len * a, ha, s * len * a}, q[3] = {tx + c * len * b, hb, s * len * b}, r[3] = {q[0] - s * e * wb + c * 0.12f, hb - wb * 0.55f, q[2] + c * e * wb + s * 0.12f}, t[3] = {p[0] - s * e * wa + c * 0.12f, ha - wa * 0.55f, p[2] + c * e * wa + s * 0.12f}; quad(p, q, r, t, shade(g, e > 0 ? 1 : 0.86f)); } } }
    for (int k = 0; k < 3; k++) box(tx + cosf(k * 2.1f) * 0.2f, top - 0.18f, sinf(k * 2.1f) * 0.2f, 0.1f, 0.12f, 0.1f, RGB(104,76,48));
}
/* ---- street furniture ---- */
static void poleWire(float x, float z, float x1, float z1, float h) {                         /* telegraph pole, and the cables on to the next one */
    model(0, 0, 0); tube(x, 0, z, 0.16f, x, h, z, 0.11f, 1, RGB(92,72,56)); float dx = x1 - x, dz = z1 - z, l = sqrtf(dx * dx + dz * dz); if (l < 1) return; dx /= l; dz /= l;
    slope4(x - dz * 1.1f, h - 0.7f, z + dx * 1.1f, x - dz * 1.1f, h - 0.5f, z + dx * 1.1f, x + dz * 1.1f, h - 0.5f, z - dx * 1.1f, x + dz * 1.1f, h - 0.7f, z - dx * 1.1f, RGB(86,66,52)); box(x + dx * 0.3f, h - 1.7f, z + dz * 0.3f, 0.22f, 0.45f, 0.22f, grey(0.5f));
    for (int s = -1; s <= 1; s++) for (int k = 0; k < 6; k++) { float a = k / 6.0f, b = (k + 1) / 6.0f, sa = a * (1 - a) * 4 * 0.9f, sb = b * (1 - b) * 4 * 0.9f, ox_ = -dz * s * 0.95f, oz_ = dx * s * 0.95f;
        slope4(x + dx * l * a + ox_, h - 0.5f - sa, z + dz * l * a + oz_, x + dx * l * b + ox_, h - 0.5f - sb, z + dz * l * b + oz_, x + dx * l * b + ox_, h - 0.45f - sb, z + dz * l * b + oz_, x + dx * l * a + ox_, h - 0.45f - sa, z + dz * l * a + oz_, grey(0.12f)); }
}
static void rubbleD(float x, float z, float y, float r, int n, int seed, unsigned c) {
    for (int k = 0; k < n; k++) { float a = df(seed, k) * 6.28f, d = sqrtf(df(seed + 1, k)) * r, s = 0.05f + 0.12f * df(seed + 2, k) * df(seed + 3, k); model(x + cosf(a) * d, z + sinf(a) * d, df(seed + 4, k) * 3); box(0, y + s * 0.5f, 0, s * 1.3f, s * 0.6f, s, shade(c, 0.7f + 0.5f * df(seed + 5, k))); } model(0, 0, 0);
}
static void bags(float x, float z, float y, int seed) { for (int k = 0; k < 4; k++) blob(x + df(seed, k) * 0.9f - 0.45f, y + 0.18f, z + df(seed + 9, k) * 0.9f - 0.45f, 0.24f + 0.1f * df(seed + 5, k), 0.24f, k & 1 ? RGB(34,36,40) : RGB(48,54,50)); }
static void papers(float x0, float z0, float x1, float z1, float y, int n, int seed) {        /* litter */
    for (int k = 0; k < n; k++) { float x = x0 + (x1 - x0) * df(seed, k), z = z0 + (z1 - z0) * df(seed + 1, k); int i = (int)x, j = (int)z; if (i < 0 || j < 0 || i >= GR_ || j >= GR_ || fabsf(height[i][j] - y) > 0.06f) continue; model(x, z, df(seed + 2, k) * 6.28f); float w = 0.07f + 0.10f * df(seed + 3, k); flat(-w, -w * 1.4f, w, w * 1.4f, y + 0.024f + 0.0007f * (k % 9), k % 3 ? grey(0.55f + 0.3f * df(seed + 4, k)) : RGB(122,96,70)); }
    model(0, 0, 0);
}
static void tuftsD(float x0, float z0, float x1, float z1, int n, int seed, unsigned c, float tall) {      /* long grass: crossed blades on open green ground */
    for (int k = 0; k < n; k++) { float x = x0 + (x1 - x0) * df(seed, k), z = z0 + (z1 - z0) * df(seed + 1, k); int i = (int)x, j = (int)z; if (i < 0 || j < 0 || i >= GR_ || j >= GR_ || height[i][j] > 0.06f) continue; model(x, z, df(seed + 2, k) * 6.28f);
        for (int b = 0; b < 3; b++) { float h = tall * (0.5f + 0.6f * df(seed + 3, k * 3 + b)), a = b * 2.1f; float p[3] = {cosf(a) * 0.05f - 0.05f, 0, sinf(a) * 0.05f}, q[3] = {cosf(a) * 0.05f + 0.05f, 0, sinf(a) * 0.05f}, r[3] = {cosf(a) * 0.24f, h, sinf(a) * 0.24f}; quad(p, q, r, r, shade(c, 0.75f + 0.4f * df(seed + 4, k * 3 + b))); } }
    model(0, 0, 0);
}
/* pipes, boxes, cables, ledges and grime lines along plain walls, read off the collision grid.  faces shorter than len or already busy are skipped */
static void wallsD(int x0, int z0, int x1, int z1, float minH, float maxH, int every, int seed, unsigned trim) {
    for (int s = 0; s < 4; s++) for (int a = s < 2 ? z0 : x0; a < (s < 2 ? z1 : x1); a++) {
        int run = 0; float hh = 0;
        for (int b = s < 2 ? x0 : z0; b <= (s < 2 ? x1 : z1); b++) {
            int i = s < 2 ? b : a, j = s < 2 ? a : b, u = i + (s == 2) - (s == 3), v = j + (s == 0) - (s == 1); float h = 0, o = 0; int in = i > 0 && j > 0 && i < GR_ - 1 && j < GR_ - 1 && b < (s < 2 ? x1 : z1); if (in) { h = height[i][j]; o = height[u][v]; }
            int wall = in && h >= minH && h <= maxH && o < 0.3f;
            if (wall && (!run || h == hh)) { run++; hh = h; continue; }
            if (run >= 4) {
                float at = a + (s == 0 || s == 2 ? 1 : 0), from = b - run, to = b, dir = s == 0 || s == 2 ? 1 : -1;
#define W_(u0, u1, d, y0, y1, c) do { float p_ = at, q_ = at + dir * (d), lo_ = fminf(p_, q_), hi_ = fmaxf(p_, q_); if (s < 2) deco(u0, lo_, u1, hi_, y0, y1, c); else deco(lo_, u0, hi_, u1, y0, y1, c); } while (0)
                W_(from, to, 0.05f, 0, 0.28f, shade(trim, 0.62f));                                          /* plinth */
                for (float q = from + 0.35f + 0.9f * df(seed + a, b + s * 7); q < to - 0.5f; q += every * (0.7f + 0.6f * df(seed + b, (int)q + s))) { int k = dh(seed + a * 3 + s, (int)(q * 4)) % 6;
                    if (k == 0) { W_(q, q + 0.11f, 0.12f, 0.1f, hh - 0.1f, grey(0.34f)); W_(q - 0.04f, q + 0.15f, 0.14f, hh * 0.35f, hh * 0.35f + 0.1f, grey(0.26f)); W_(q - 0.04f, q + 0.15f, 0.14f, hh * 0.75f, hh * 0.75f + 0.1f, grey(0.26f)); }
                    else if (k == 1) { W_(q, q + 0.5f, 0.16f, 1.05f, 1.75f, grey(0.46f)); W_(q + 0.05f, q + 0.45f, 0.175f, 1.1f, 1.7f, grey(0.38f)); W_(q + 0.2f, q + 0.25f, 0.05f, 1.75f, hh - 0.05f, grey(0.2f)); }
                    else if (k == 2 && hh > 3) { float y = fminf(hh - 1, 2.5f); W_(q, q + 0.95f, 0.5f, y, y + 0.62f, grey(0.66f)); W_(q + 0.08f, q + 0.58f, 0.52f, y + 0.07f, y + 0.55f, grey(0.24f)); W_(q + 0.1f, q + 0.14f, 0.05f, 0.3f, y, grey(0.3f)); }
                    else if (k == 3) { W_(q, q + 0.62f, 0.05f, 0.45f, 0.85f, grey(0.2f)); for (int r = 0; r < 4; r++) W_(q + 0.03f, q + 0.59f, 0.07f, 0.5f + r * 0.09f, 0.54f + r * 0.09f, grey(0.45f)); }
                    else if (k == 4) for (int r = 0; r < 2; r++) W_(q + r * 0.55f, q + 0.45f + r * 0.55f, 0.02f, 1.25f, 1.9f, r ? RGB(196,170,120) : RGB(178,182,184)); }      /* posters */
#undef W_
            }
            run = wall; hh = h;
        }
    }
}
static void carWreck(float x, float z, float yaw, unsigned c, int police) {                    /* a proper saloon, for where a plain one stood */
    model(x, z, yaw);
    static const float P[8][2] = {{-2.15f,0.62f},{-2.1f,0.95f},{-1.45f,1.02f},{-0.95f,1.48f},{0.55f,1.5f},{1.15f,1.0f},{2.1f,0.88f},{2.2f,0.55f}};
    for (int k = 0; k < 7; k++) { float w = 0.9f, t0 = P[k][1] > 1.2f ? 0.68f : w, t1 = P[k + 1][1] > 1.2f ? 0.68f : w; int glass = k == 2 || k == 4; unsigned q = glass ? RGB(38,48,58) : c;
        float a[3] = {-t0, P[k][1], P[k][0]}, b[3] = {t0, P[k][1], P[k][0]}, d[3] = {t1, P[k + 1][1], P[k + 1][0]}, e[3] = {-t1, P[k + 1][1], P[k + 1][0]}; quad(a, b, d, e, q);
        for (int s = -1; s <= 1; s += 2) { float f[3] = {s * 0.92f, 0.62f, P[k][0]}, g[3] = {s * 0.92f, 0.62f, P[k + 1][0]}, h[3] = {s * t1, P[k + 1][1], P[k + 1][0]}, i[3] = {s * t0, P[k][1], P[k][0]}; quad(f, g, h, i, k > 1 && k < 5 ? (k == 3 ? RGB(44,54,64) : shade(c, 0.9f)) : c); } }
    box(0, 0.5f, 0, 0.94f, 0.2f, 2.18f, shade(c, 0.85f)); box(0, 0.45f, 2.2f, 0.9f, 0.13f, 0.08f, grey(0.2f)); box(0, 0.45f, -2.18f, 0.9f, 0.13f, 0.08f, grey(0.2f)); box(0, 0.76f, 2.17f, 0.5f, 0.08f, 0.03f, grey(0.12f));
    for (int s = -1; s <= 1; s += 2) { box(s * 0.68f, 0.76f, 2.17f, 0.17f, 0.09f, 0.04f, RGB(226,224,206)); box(s * 0.7f, 0.8f, -2.13f, 0.17f, 0.08f, 0.04f, RGB(130,24,22)); box(s * 0.94f, 1.08f, 0.75f, 0.1f, 0.07f, 0.08f, shade(c, 0.8f)); box(s * 0.925f, 0.86f, 0, 0.012f, 0.02f, 0.9f, shade(c, 0.5f));
        for (int w = -1; w <= 1; w += 2) { tube(s * 0.95f, 0.34f, w * 1.35f, 0.34f, s * 0.72f, 0.34f, w * 1.35f, 0.34f, 1, grey(0.10f)); tube(s * 0.96f, 0.34f, w * 1.35f, 0.18f, s * 0.9f, 0.34f, w * 1.35f, 0.2f, 1, grey(0.5f)); } }
    if (police) { for (int s = -1; s <= 1; s += 2) { box(s * 0.935f, 0.8f, 0, 0.012f, 0.14f, 1.0f, RGB(236,238,240)); box(s * 0.36f, 1.58f, -0.15f, 0.28f, 0.08f, 0.14f, s < 0 ? RGB(255,40,40) : RGB(40,90,255)); } box(0, 1.56f, -0.15f, 0.09f, 0.06f, 0.13f, grey(0.15f)); }
    model(0, 0, 0);
}

/* ---- each map ---- */
static void dressMiami(void) {
    /* a real skyline behind the blocks */
    for (int k = 0; k < 46; k++) { float a = -1.15f + 2.3f * k / 45, r = 205 + 60 * df(3, k); float x = 72 + cosf(a) * r, z = 72 + sinf(a) * r, h = 24 + 62 * df(4, k) * df(5, k) + 10 * df(6, k); tower_(x, z, 0, h, 7 + 6 * df(7, k), 7 + 6 * df(8, k), k % 3 ? RGB(206,190,176) : RGB(168,178,190), k); }
    wallsD(1, 1, 143, 143, 3, 30, 5, 21, RGB(190,176,164)); papers(1, 1, 143, 143, 0, 420, 5);
    for (int k = 0; k < 24; k++) { int bx = dh(9, k) % 6, bz = dh(10, k) % 6; rubbleD(bx * 24 + 9 + df(11, k) * 14, bz * 24 + 8.6f, 0.02f, 0.8f, 8, k * 13, grey(0.55f)); }
    for (int k = 0; k < 9; k++) bags((dh(31, k) % 6) * 24 + 9.3f, (dh(32, k) % 6) * 24 + 12 + k % 5, 0.02f, k * 7);
    /* surf, shells and sea rocks on the beach */
    for (int k = 0; k < 70; k++) { float z = -60 + k * 4.2f, w = 0.8f * sinf(k * 1.3f) + 0.5f * sinf(k * 2.9f); model(0, 0, 0); flat(-15.4f + w, z, -14.2f + w, z + 4.3f, 0.012f, RGB(226,234,236)); flat(-17.9f + w * 1.5f, z, -17.1f + w * 1.5f, z + 4.3f, 0.0f, RGB(120,168,178)); flat(-13.9f + w, z, -12.9f + w, z + 4.3f, 0.006f, RGB(158,122,92)); }
    for (int k = 0; k < 26; k++) blob(-15 - df(41, k) * 3, 0, (k < 13 ? -4 : 138) + df(42, k) * 12, 0.5f + df(43, k) * 1.1f, 0.5f + 0.6f * df(44, k), RGB(112,100,92));
}
static void dressSplash(void) {
    for (int k = 0; k < 5; k++) { poleWire(63.2f, 38 + k * 17, 63.2f, 38 + (k + 1) * 17, 7.5f); }
    for (int k = 0; k < 3; k++) { model(0, 0, 0); float z = 57.4f + k * 14; deco(66.4f, z, 66.5f, z + 1.3f, 0.8f, 1.05f, k & 1 ? RGB(214,96,40) : RGB(226,226,220)); deco(66.4f, z + 0.1f, 66.5f, z + 0.18f, 0, 0.9f, grey(0.3f)); deco(66.4f, z + 1.1f, 66.5f, z + 1.18f, 0, 0.9f, grey(0.3f)); }
    papers(41, 56, 104, 89, 0, 260, 3); tuftsD(41, 56, 62.5f, 89, 900, 6, RGB(84,112,62), 0.32f); tuftsD(81.5f, 56, 104, 89, 900, 7, RGB(84,112,62), 0.32f);
    for (int k = 0; k < 14; k++) rubbleD(64 + 16 * df(51, k), 56 + 33 * df(52, k), 0, 0.9f, 9, k * 11, grey(0.4f));
    bags(81.6f, 69, 0, 3); bags(62.4f, 75, 0, 4); bags(81.8f, 73.5f, 0, 8);
    wallsD(40, 55, 105, 90, 2.2f, 8.5f, 6, 9, RGB(150,150,148));
    /* houses and bare trees up and down the street */
    for (int k = 0; k < 16; k++) { float x = 8 + (k % 8) * 18, z = k < 8 ? 34 : 111, h = 5 + 1.5f * df(61, k); if (fabsf(x - 72) < 9) continue; unsigned c = k % 3 == 0 ? RGB(150,146,138) : (k % 3 == 1 ? RGB(126,112,98) : RGB(134,142,146)); model(0, 0, 0); box(x, h / 2, z, 5.5f, h / 2, 4.5f, c);
        slope4(x - 6.3f, h - 0.3f, z - 5.2f, x + 6.3f, h - 0.3f, z - 5.2f, x + 6.3f, h + 3, z, x - 6.3f, h + 3, z, RGB(70,68,70)); slope4(x - 6.3f, h + 3, z, x + 6.3f, h + 3, z, x + 6.3f, h - 0.3f, z + 5.2f, x - 6.3f, h - 0.3f, z + 5.2f, RGB(62,60,62));
        for (int s = -1; s <= 1; s += 2) { slope4(x + s * 5.5f, h, z - 4.5f, x + s * 5.5f, h + 2.9f, z, x + s * 5.5f, h, z + 4.5f, x + s * 5.5f, h, z + 4.5f, c); for (int f = 0; f < 2; f++) for (int w = -1; w <= 1; w++) { box(x + w * 3.3f, 1.6f + f * 2.7f, z + s * 4.52f, 0.72f, 0.8f, 0.04f, grey(0.72f)); box(x + w * 3.3f, 1.6f + f * 2.7f, z + s * 4.55f, 0.6f, 0.68f, 0.04f, (k * 5 + w + f) % 7 ? RGB(34,40,48) : RGB(214,170,96)); } }
        box(x + 3, h + 2.9f, z + 1, 0.5f, 1.3f, 0.5f, RGB(120,76,62)); }
    for (int k = 0; k < 44; k++) { float a = k * 0.1428f, r = 62 + 26 * df(63, k), x = 72 + cosf(a) * r, z = 72 + sinf(a) * r, h = 7 + 5 * df(64, k); model(0, 0, 0); tube(x, 0, z, 0.35f, x + df(65, k) - 0.5f, h * 0.5f, z, 0.2f, 1, RGB(74,62,52)); for (int b = 0; b < 4; b++) blob(x + 2.4f * (df(66, k * 4 + b) - 0.5f) * 1.5f, h * (0.55f + 0.13f * b), z + 2.4f * (df(67, k * 4 + b) - 0.5f) * 1.5f, 1.7f + df(68, k * 4 + b), 1.4f, shade(RGB(70,88,58), 0.7f + 0.5f * df(69, k * 4 + b))); }
}
static void dressFrost(void) {
    range_(0.25f, 2.9f, 122, 260, 118, 110, 16, 1); range_(2.9f, 6.5f, 150, 250, 64, 90, 10, 1);
    for (int k = 0; k < 90; k++) { float x = 22 + 100 * df(71, k), z = 42 + 90 * df(72, k); int i = (int)x, j = (int)z; if (fabsf(height[i][j] - frostH(z)) > 0.5f) continue; if (k % 3 == 0) blob(x, frostH(z) - 0.1f, z, 0.25f + 0.3f * df(73, k), 0.2f, RGB(104,106,116)); else { model(x, z, k); oy = frostH(z); for (int b = 0; b < 5; b++) { float a = b * 1.26f, p[3] = {-0.015f, 0, 0}, q[3] = {0.015f, 0, 0}, r[3] = {cosf(a) * 0.28f, 0.35f + 0.3f * df(k, b), sinf(a) * 0.28f}; quad(p, q, r, r, RGB(108,92,72)); } } }
    model(0, 0, 0); for (int k = 0; k < 40; k++) { float u = 20.5f + 103 * df(74, k), v = k & 1 ? 20.6f + df(75, k) : 122 + df(75, k) * 1.5f; blob(k & 2 ? v : u, 0, k & 2 ? fmaxf(16, u) * 0.3f + 15 : 15.2f + df(76, k), 1 + df(77, k), 0.8f, RGB(232,240,252)); }
    wallsD(28, 15, 62, 36, 2.5f, 3.5f, 6, 13, RGB(112,76,52));
}
static void dressSkyline(void) {
    int n = 0; for (int k = 0; k < 150 && n < 84; k++) { float a = df(81, k) * 6.2832f, t = df(82, k), r = 66 + 150 * t, x = 72 + cosf(a) * r * 1.05f, z = 72 + sinf(a) * r, w = 6 + 7 * df(83, k); if (fabsf(x - 72) < 46 + w && fabsf(z - 72) < 46 + w) continue;
        float h = -14 + 52 * df(84, k) * df(85, k) + 26 * t * df(86, k); n++; static const unsigned C[5] = {RGB(150,146,146), RGB(176,150,128), RGB(120,134,150), RGB(136,104,88), RGB(104,112,126)}; tower_(x, z, -45, h, w, 6 + 7 * df(87, k), C[k % 5], k); }
    frameTower(140, 128, -45, 44, 12, 7, RGB(140,146,156)); craneAt(140, 128, 44, 62, 2.4f, RGB(206,140,40)); frameTower(6, 132, -45, 25, 10, 5, RGB(150,138,126)); craneAt(20, 148, -45, 47, 0.7f, RGB(206,140,40)); craneAt(150, 10, -45, 40, -1.1f, RGB(196,120,44));
    wallsD(31, 31, 113, 113, 1.2f, 8, 5, 17, RGB(150,150,152)); papers(31, 31, 113, 113, 0, 200, 8);
    /* roof felt, drains, duct runs, aerials, satellite dishes */
    model(0, 0, 0); for (int k = 0; k < 5; k++) { float x = 62.3f + k * 0.0f, z = 40.5f + k * 4; (void)x; box(63.3f, 0.07f, z + 20, 0.12f, 0.06f, 1.95f, grey(0.55f)); }
    for (int k = 0; k < 9; k++) { float x = 112.9f, z = 36 + k * 8.3f; tube(x, 0, z, 0.06f, x, 3.2f, z, 0.03f, 1, grey(0.35f)); for (int b = 0; b < 3; b++) box(x, 2.1f + b * 0.4f, z, 0.03f, 0.03f, 0.55f - b * 0.12f, grey(0.45f)); }
    for (int k = 0; k < 40; k++) rubbleD(32 + 80 * df(91, k), 32 + 80 * df(92, k), 0, 0.7f, 5, k * 9, grey(0.5f));
}
static void dressRink(void) {
    /* the hall opens out into stands on all four sides */
    for (int s = 0; s < 4; s++) { for (int r = 0; r < 13; r++) { float y = 2.2f + r * 0.62f, d = 32.2f + r * 1.05f, w = d; model(72, 72, s * PI / 2);
            float a[3] = {-w, y - 0.62f, d}, b[3] = {w, y - 0.62f, d}, c[3] = {w, y, d}, e[3] = {-w, y, d}, f[3] = {w + 1.05f, y, d + 1.05f}, g[3] = {-w - 1.05f, y, d + 1.05f}; quad(a, b, c, e, grey(0.36f)); quad(e, c, f, g, grey(0.30f));
            for (float u = -w + 1.2f; u < w - 3.4f; u += 3.9f) { unsigned k = df(r * 7 + s, (int)(u * 3)) > 0.12f ? RGB(34,72,128) : RGB(150,40,44); box(u + 1.7f, y + 0.24f, d + 0.62f, 1.6f, 0.05f, 0.2f, k); box(u + 1.7f, y + 0.5f, d + 0.84f, 1.6f, 0.24f, 0.04f, k); } }
        model(72, 72, s * PI / 2); float d = 46, a[3] = {-d, 9.6f, d}, b[3] = {d, 9.6f, d}, c[3] = {d, 17, d}, e[3] = {-d, 17, d}; quad(a, b, c, e, RGB(52,58,72)); box(0, 1.05f, 32.15f, 32, 1.1f, 0.1f, RGB(40,62,98));
        for (int k = 0; k < 5; k++) box(-28 + k * 14, 1.25f, 32.0f, 4.6f, 0.55f, 0.06f, k & 1 ? RGB(190,196,204) : RGB(150,40,44));
        for (int k = 0; k < 4; k++) { box(-30 + k * 20, 15.6f, 30, 2.6f, 0.5f, 0.35f, grey(0.18f)); for (int q = 0; q < 4; q++) box(-31.8f + k * 20 + q * 1.2f, 15.45f, 29.62f, 0.45f, 0.3f, 0.04f, RGB(255,252,240)); } }
    model(0, 0, 0); { float a[3] = {24, 17, 24}, b[3] = {120, 17, 24}, c[3] = {120, 17, 120}, d[3] = {24, 17, 120}; quad(a, b, c, d, RGB(44,50,62)); }
    for (int k = 0; k < 8; k++) { float x = 30 + k * 12; box(x, 16.3f, 72, 0.16f, 0.16f, 46, grey(0.42f)); box(x, 14.7f, 72, 0.12f, 0.12f, 46, grey(0.42f)); for (int q = 0; q < 23; q++) slope4(x, 14.7f, 26 + q * 4, x, 14.95f, 26 + q * 4, x, 16.3f, 30 + q * 4, x, 16.05f, 30 + q * 4, grey(0.38f)); }
    /* four-sided scoreboard over centre ice */
    box(72, 11, 72, 3.2f, 1.7f, 3.2f, grey(0.13f)); box(72, 12.9f, 72, 3.5f, 0.2f, 3.5f, RGB(60,90,140)); for (int s = 0; s < 4; s++) { model(72, 72, s * PI / 2); box(0, 11.6f, 3.22f, 2.6f, 0.55f, 0.03f, RGB(30,90,170)); for (int q = 0; q < 4; q++) box(-1.6f + q * 1.06f + (q > 1 ? 0.3f : 0), 10.4f, 3.22f, 0.3f, 0.5f, 0.03f, RGB(255,70,30)); } model(0, 0, 0); for (int q = 0; q < 4; q++) box(72 + (q & 1 ? 2.5f : -2.5f), 15, 72 + (q & 2 ? 2.5f : -2.5f), 0.04f, 2, 0.04f, grey(0.3f));
    for (int k = 0; k < 60; k++) { float x = 45 + 54 * df(95, k), z = 45 + 54 * df(96, k); model(x, z, df(97, k) * 3); flat(-0.5f - df(98, k), -0.012f, 0.5f, 0.012f, 0.016f, RGB(236,246,255)); } model(0, 0, 0);
}
static void dressYacht(void) { papers(20, 20, 124, 124, 0, 60, 4); }
static void dressMap(int m) {
    model(0, 0, 0); oy = 0; int keepN = lampN;
    if (m == 0) dressMiami(); else if (m == 17) dressSplash(); else if (m == 14) dressFrost(); else if (m == 19) { range_(0.12f, 3.02f, 64, 250, 104, 130, 18, 1); range_(3.02f, 6.40f, 100, 260, 62, 110, 12, 1); } else if (m == 15) dressSkyline(); else if (m == 4) dressRink(); else if (m == 5) dressYacht();
    else if (m == 2 || m == 11 || m == 12 || m == 13 || m == 16 || m == 18) {
        wallsD(20, 20, 124, 124, 2.2f, 12, 5, m * 31, m == 12 ? RGB(168,140,112) : RGB(140,136,130)); papers(20, 20, 124, 124, 0, m == 12 ? 120 : 300, m);
        for (int k = 0; k < 40; k++) { float x = 26 + 92 * df(m, k), z = 26 + 92 * df(m + 50, k); if (height[(int)x][(int)z] < 0.1f) rubbleD(x, z, 0, 0.9f, 7, k * 7 + m, m == 12 || m == 2 ? RGB(150,120,92) : grey(0.48f)); }
        if (m == 12) { tuftsD(20, 20, 124, 124, 900, 5, RGB(168,142,84), 0.34f); range_(0, 6.2832f, 150, 260, 52, 150, 8, 0); }
        if (m == 2) range_(0, 6.2832f, 160, 270, 66, 140, 8, 0);
        if (m == 11) { range_(0.24f, 2.90f, 74, 210, 62, 90, 9, 1); range_(3.38f, 6.04f, 74, 210, 62, 90, 9, 1); tuftsD(20, 20, 124, 124, 500, 5, RGB(112,118,70), 0.3f); for (int k = 0; k < 30; k++) { float a = k * 0.209f; tower_(72 + cosf(a) * (130 + 40 * df(1, k)), 72 + sinf(a) * (130 + 40 * df(2, k)), 0, 12 + 20 * df(3, k), 8 + 5 * df(4, k), 8, RGB(140,138,136), k); } }
        if (m == 16) tuftsD(20, 20, 124, 124, 1400, 5, RGB(74,92,58), 0.4f);
    } else if (m == 9) { papers(22, 22, 122, 122, 0, 500, 9); tuftsD(22, 22, 122, 122, 1400, 5, RGB(86,104,58), 0.26f); }
    lampN = keepN; model(0, 0, 0); oy = 0;
}
