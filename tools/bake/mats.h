/* Which material goes on which surface, judged by map, slope, size and paint; and cutting big surfaces so each piece fits on one 4 m tile of the sheet */
enum { M_PAINT, M_BRICK, M_CONCRETE, M_PLASTER, M_ASPHALT, M_SAND, M_GRASS, M_PLANKS, M_CORRUGATED, M_PLATE, M_SHINGLES, M_PAVING, M_FACADE, M_SNOW, M_ROCK, M_LEAVES, M_PLAIN = -1 };
static void hsv(V3 c, float *h, float *s, float *v) {
    float hi = max3(c), lo = fminf(c.x, fminf(c.y, c.z)), d = hi - lo; *v = hi; *s = hi > 0 ? d / hi : 0;
    if (d < 1e-5f) *h = 0; else if (hi == c.x) *h = fmodf((c.y - c.z) / d + 6, 6) * 60; else if (hi == c.y) *h = ((c.z - c.x) / d + 2) * 60; else *h = ((c.x - c.y) / d + 4) * 60;
}
static int pickMat(int m, const Quad *q, V3 al) {
    float h, s, v, up = fabsf(q->n.y), area = q->lu * q->lv, thin = fminf(q->lu, q->lv); hsv(al, &h, &s, &v);
    float cx = (q->v[0].x + q->v[2].x) / 2, cz = (q->v[0].z + q->v[2].z) / 2, cy = (q->v[0].y + q->v[2].y) / 2; int out = fmaxf(fabsf(cx - 72), fabsf(cz - 72)) > 100;
    int toy = m == 1 || m == 4 || m == 6 || m == 7 || m == 8 || m == 10, green = h > 62 && h < 175 && s > 0.22f, blue = h >= 175 && h < 260 && s > 0.35f;
    if (q->glow || area < 0.012f) return M_PLAIN;
    float tallest = 0; for (int k = 0; k < 4; k++) tallest = fmaxf(tallest, fabsf(q->v[k].y - q->v[0].y));
    if (up < 0.1f && tallest > 7 && thin > 5 && ((m == 15 && cy < 60 && (cy < -2 || out || fmaxf(fabsf(cx - 72), fabsf(cz - 72)) > 46)) || (m == 0 && (cx > 145 || cz < -1 || cz > 145)) || (m == 11 && out))) return M_FACADE;
    if (m == 19) {                                               /* the station has its own sheet: M_SAND ice, M_GRASS tread plate, M_BRICK torn blankets of frost, M_SHINGLES insulated panels, M_PAVING lab tiles, M_FACADE open grating */
        int grey_ = s < 0.13f; if (green) return q->lv == 0 || up > 0.18f ? M_LEAVES : M_PAINT;
        if (v > 0.80f && s < 0.14f) return area > 0.25f ? M_SNOW : M_PLAIN;
        if (q->lv == 0 && out) return v > 0.7f ? M_SNOW : M_ROCK;
        if (h > 185 && h < 222 && s > 0.15f && v > 0.78f) return M_SAND;
        if (up > 0.7f && h > 205 && h < 235 && v < 0.5f && area > 0.5f) return cy > 3.9f && cy < 4.1f ? M_FACADE : M_GRASS;
        if (up > 0.7f && v > 0.7f && v < 0.8f && grey_ && area > 1 && cy < 0.1f) return M_PAVING;
        if (up > 0.7f && v > 0.7f) return area > 1 ? M_SNOW : M_PAINT;
        if (up > 0.7f && area > 1) return h < 50 && s > 0.2f ? M_PLANKS : M_CONCRETE;
        if (area < 0.3f || thin < 0.2f) return M_PAINT;
        if (!out && up < 0.1f && fabsf(q->n.x) < 0.998f && fabsf(q->n.z) < 0.998f) return M_PAINT;
        if (h < 30 && s > 0.3f) return M_CORRUGATED;
        if (h > 195 && h < 230 && s >= 0.12f && v > 0.6f) return M_SHINGLES;
        if (h > 195 && h < 230 && s > 0.15f) return M_PLATE;
        if (grey_) return area > 0.8f ? M_CONCRETE : M_PAINT;
        return area > 1.2f && s < 0.35f ? M_PLATE : M_PAINT;
    }
    if (up > 0.7f) {                                             /* ground, floors, tops */
        if (q->layer == 2 && m == 5 && cy < -2 && blue) return M_PLAIN;
        if (m == 4 && v > 0.75f) return M_PLAIN;                   /* ice stays clean */
        if (green && !toy) return q->layer == 0 || area > 2 ? M_GRASS : M_LEAVES;
        if (blue && v > 0.5f) return m == 0 && !out ? M_PAVING : M_PLAIN;
        if (m == 14) return v > 0.7f && s < 0.22f ? M_SNOW : (s > 0.25f && h < 50 ? M_PLANKS : (area > 3 ? M_CONCRETE : M_PAINT));
        if (m == 5) return s > 0.2f && h < 50 ? M_PLANKS : M_PAINT;
        if (m == 3 || m == 7 || m == 8) return s > 0.25f && h < 50 ? M_PLANKS : M_PAINT;
        if (toy) return M_PAINT;
        if (m == 0 && cx < 0 && v > 0.6f) return area > 2 ? M_SAND : M_PAINT;
        if (h > 24 && h < 62 && s > 0.20f && v > 0.55f) return area > 0.6f ? M_SAND : M_PAINT;
        if (h < 50 && s > 0.28f) return q->layer == 0 ? M_SAND : M_PLANKS;
        if (v < 0.46f) return area > 0.8f ? M_ASPHALT : M_PAINT;
        if (q->layer == 0) return m == 0 || m == 17 || m == 2 ? M_PAVING : M_CONCRETE;
        return area > 1.5f ? M_CONCRETE : M_PAINT;
    }
    if (up > 0.18f) {                                            /* slopes: roofs, rocks, leaves */
        if (green) return M_LEAVES;
        if (toy) return M_PAINT;
        if ((m == 14 || (m == 11 && out)) && v > 0.72f && s < 0.25f) return M_SNOW;
        if ((m == 12 || m == 14 || m == 13 || m == 11) && (out || q->lv == 0)) return M_ROCK;
        if (area > 2 && (m == 0 || m == 2 || m == 14 || m == 17 || m == 16)) return M_SHINGLES;
        return area > 1 ? M_CORRUGATED : M_PAINT;
    }
    if (green) return thin < 0.5f ? M_PAINT : (v < 0.62f && !toy && m != 11 && m != 13 && m != 17 ? M_LEAVES : (area > 4 && !toy ? M_PLASTER : M_PAINT));
    if (thin < 0.22f || area < 0.35f) return s > 0.3f && h > 12 && h < 45 && v < 0.75f ? M_PLANKS : M_PAINT;
    if (toy || (!out && fabsf(q->n.x) < 0.998f && fabsf(q->n.z) < 0.998f)) return M_PAINT;      /* set at an angle: a vehicle, a pipe, a prop */
    if (m == 5) return cy < -0.3f && area > 1.5f ? M_PLATE : M_PAINT;
    if (m == 3) return h < 50 && s > 0.3f ? M_PLANKS : M_PLASTER;
    if ((h < 22 || h > 345) && s > 0.35f && v < 0.80f && area > 1) return m == 11 || m == 13 ? M_CORRUGATED : M_BRICK;
    if (h >= 18 && h < 44 && s > 0.38f && v < 0.68f) return M_PLANKS;
    if (m == 14) return v > 0.72f && s < 0.2f ? M_SNOW : (area > 3 ? M_PLANKS : M_PAINT);
    if (m == 13 || m == 11) return blue ? M_PAINT : s > 0.35f ? M_CORRUGATED : (area > 2 ? (v < 0.5f ? M_PLATE : M_CONCRETE) : M_PAINT);
    if (m == 18 || m == 16) return area > 2 ? (s > 0.3f ? M_BRICK : M_CONCRETE) : M_PAINT;
    if (s < 0.14f) return area > 1.5f ? M_CONCRETE : M_PAINT;
    return area > 1.2f ? M_PLASTER : M_PAINT;
}
typedef struct { V3 p[4]; float s[4][2], m[4][2]; } Piece;       /* s: where on the quad (for its light and colour), m: where on the tile, in metres */
static Piece piece_[4096];
static float fitTile(float a, float len) { float p = a - floorf(a / 4) * 4; if (p + len > 4) p -= ceilf((p + len - 4) / 0.5f) * 0.5f; return p < 0 ? 0 : p; }
/* returns how many pieces; 1 and nothing cut for most surfaces */
static int cutQuad(const Quad *q, int mat) {
    Piece *o = piece_; V3 P[4]; for (int k = 0; k < 4; k++) P[k] = pos(&q->v[k]);
    static const float cs[4][2] = {{0,0},{1,0},{1,1},{0,1}}; memset(o, 0, sizeof(*o)); memcpy(o->p, P, sizeof(P)); memcpy(o->s, cs, sizeof(cs));
    if (mat < 0) return 1;
    V3 e1 = sub3(P[1], P[0]), e2 = sub3(P[3], P[0]), d = sub3(sub3(P[2], P[1]), e2); float l1 = sqrtf(dot3(e1, e1)), l2 = sqrtf(dot3(e2, e2));
    int rect = q->lv > 0 && l1 > 1e-4f && l2 > 1e-4f && dot3(d, d) < 1e-6f && fabsf(dot3(e1, e2)) < 0.02f * l1 * l2;
    V3 U, V;                                                     /* across and along the tile: V runs down walls, planks follow the long side */
    if (fabsf(q->n.y) > 0.7f) { U = v3(1,0,0); V = v3(0,0,1); if (rect) { V3 a = mul3(e1, 1 / l1); if (fabsf(a.x) < 0.999f && fabsf(a.z) < 0.999f) { U = a; V = mul3(e2, 1 / l2); } else if (mat == M_PLANKS && (fabsf(a.x) > 0.5f ? l1 < l2 * 0.6f : l2 < l1 * 0.6f)) { U = v3(0,0,1); V = v3(1,0,0); } } }
    else { U = norm3(cross3(v3(0,1,0), q->n)); V = cross3(U, q->n); if (V.y > 0) V = mul3(V, -1); if (U.x + U.z * 0.9f < 0) U = mul3(U, -1); if ((mat == M_PLANKS) && rect) { float w = 0, t = 0; for (int k = 0; k < 4; k++) { w = fmaxf(w, fabsf(dot3(sub3(P[k], P[0]), U))); t = fmaxf(t, fabsf(dot3(sub3(P[k], P[0]), V))); } if (t > w * 1.6f) { V3 x = U; U = V; V = x; } } }
    float a[4], b[4], a0 = 1e9f, a1 = -1e9f, b0 = 1e9f, b1 = -1e9f; for (int k = 0; k < 4; k++) { a[k] = dot3(P[k], U); b[k] = dot3(P[k], V); a0 = fminf(a0, a[k]); a1 = fmaxf(a1, a[k]); b0 = fminf(b0, b[k]); b1 = fmaxf(b1, b[k]); }
    float far = fmaxf(fabsf(P[0].x - 72), fabsf(P[0].z - 72)), zoom = far > 110 ? 4 : (far > 88 ? 2 : 1);      /* scenery nobody can reach: bigger tiles, fewer pieces */
    if (mat == M_FACADE && mapId != 19) zoom = 4;                               /* 4 m a storey */
    float la = (a1 - a0) / zoom, lb = (b1 - b0) / zoom; if (la * lb > 16 * 1200) return -1;
    if (!rect) { float big_ = fmaxf(la, lb) / 4; if (big_ > 1) { la /= big_; lb /= big_; zoom *= big_; } }
    int na = 1, nb = 1; float oa = fitTile(a0 / zoom, la), ob = fitTile(b0 / zoom, lb);
    if (rect && la > 4.001f) { oa = a0 / zoom - floorf(a0 / zoom / 4) * 4; na = (int)ceilf((oa + la) / 4 - 1e-4f); }
    if (rect && lb > 4.001f) { ob = b0 / zoom - floorf(b0 / zoom / 4) * 4; nb = (int)ceilf((ob + lb) / 4 - 1e-4f); }
    if (na * nb == 1) { for (int k = 0; k < 4; k++) { o->m[k][0] = oa + (a[k] - a0) / zoom; o->m[k][1] = ob + (b[k] - b0) / zoom; } return 1; }
    if (na * nb > 4096) return -1;
    int n = 0, flipA = a[1] != a[0] ? fabsf(a[1] - a[0]) > fabsf(a[3] - a[0]) : 0;            /* does edge 0-1 run along U? */
    for (int j = 0; j < nb; j++) for (int i = 0; i < na; i++) {
        float x0 = fmaxf(0, i * 4 - oa), x1 = fminf(la, (i + 1) * 4 - oa), y0 = fmaxf(0, j * 4 - ob), y1 = fminf(lb, (j + 1) * 4 - ob); if (x1 - x0 < 1e-3f || y1 - y0 < 1e-3f) continue;
        o = &piece_[n++];
        for (int k = 0; k < 4; k++) {
            float s = cs[k][0], t = cs[k][1], fa = flipA ? s : t, fb = flipA ? t : s;       /* this corner, as a share of U and V travel in the quad's own winding */
            int ra = flipA ? a[1] < a[0] : a[3] < a[0], rb = flipA ? b[3] < b[0] : b[1] < b[0];
            float x = (ra ? 1 - fa : fa) ? x1 : x0, y = (rb ? 1 - fb : fb) ? y1 : y0; o->m[k][0] = oa + x - i * 4; o->m[k][1] = ob + y - j * 4;
            float ga = la > 0 ? x / la : 0, gb = lb > 0 ? y / lb : 0; if (ra) ga = 1 - ga; if (rb) gb = 1 - gb; s = flipA ? ga : gb; t = flipA ? gb : ga;
            o->s[k][0] = s; o->s[k][1] = t; o->p[k] = add3(P[0], add3(mul3(e1, s), mul3(e2, t)));
        }
    }
    return n;
}
