/* ---------- bouncing ---------- */
#ifndef BAKE
static float dip, dipV, kickX, kickZ, leanCool, dunkCool; static int combo, summitDone, parkPay; static float note, pressAge = 9; static const char *noteT; static unsigned noteC;
static void parkReset(void) { dip = dipV = kickX = kickZ = leanCool = dunkCool = note = 0; combo = summitDone = 0; }
static void say_(const char *t, unsigned c, float secs) { noteT = t; noteC = c; note = secs; }
static void puff(float x, float y, float z, int n, const int *pal, float up) { for (int i = 0; i < n; i++) emit(x + frand(0.5f), y + 0.05f, z + frand(0.5f), 1, up, PK[pal ? pal[i % 3] : rand() % 6], 9, 0.55f, 0.06f); }
static int onMat(float x, float z, float y) { if (x < 1 || z < 1 || x > 142 || z > 142) return 0; int k = tramp[(int)x][(int)z]; return layerAt(x, z, y) ? k & T_UPMAT : (k & T_MAT) != 0; }
/* called each frame after gravity and before the floor stops you */
static void parkMove(float *x, float *z, float *y, float *v, float fell, float dt, int held, int press, float wx, float wz) {
    int cx = *x, cz = *z; if (cx < 1 || cz < 1 || cx > 142 || cz > 142) return; if (*y < -1.5f) *y = -1;
    probe = *y; float f = under(*x, *z); int up = layerAt(*x, *z, *y), kind = tramp[cx][cz], air = *y > f + 0.02f;
    pressAge = press ? 0 : pressAge + dt; leanCool -= dt; dunkCool -= dt; note -= dt;
    dipV += (-dip * 260 - dipV * 17) * dt; dip += dipV * dt;
    if (kickX != 0 || kickZ != 0) { walk(x, z, *y, kickX * dt, kickZ * dt); float k = fmaxf(0, 1 - dt * 1.5f); kickX *= k; kickZ *= k; if (!air || fabsf(kickX) + fabsf(kickZ) < 0.6f) kickX = kickZ = 0; }
    if (*y > 13.05f) { *y = 13.05f; if (*v > 0) *v = 0; }                     /* the lighting rig */
    float r = roofH[cx][cz]; if (!up && r > 0 && *v > 0 && *y + 1.9f > r - 0.45f && *y < r - 1) { *y = fmaxf(f, r - 2.35f); *v = 0; }      /* the underside of a deck */
    /* foam: soft catch, slow sink, easy way out */
    if ((kind & T_FOAM) && !up) {
        static int was; if (*y > 0.3f) was = 0;
        if (*y < 0.05f) { if (!was && fell < -3) { playl(L_FOAM, fminf(1, 0.35f - fell * 0.05f)); puff(*x, 0.1f, *z, 16, 0, 3.4f); dipV = 2; } was = 1; combo = 0;
            if (*v < -2.2f) *v += (-2.2f - *v) * fminf(1, dt * 16);
            if (held && *y < f + 0.03f) { *v = 6.6f; *y = f + 0.04f; playl(L_FOAM, 0.35f); puff(*x, 0.1f, *z, 6, 0, 2.5f); } }
    }
    /* slides */
    if (((kind | tramp[cx][(int)(*z + 0.31f)]) & T_SLIDE) && *y < f + 0.12f && *v <= 0) { walk(x, z, *y, 0, -7.5f * dt); probe = *y; *y = fmaxf(under(*x, *z), *y - 5 * dt); }
    /* climbing wall: walk into it */
    if (*x > 92.2f && *x < 99.8f && *z > 97.2f && *z < 98 && *y < 5 && wz > 0.25f) { *v = 3.3f; *y = fmaxf(*y, f + 0.011f); if ((int)(*y * 1.6f) != (int)((*y - 3.3f * dt) * 1.6f)) play(S_CLICK); }
    /* leaning mats throw you back */
    if (leanCool <= 0 && air && wz < -0.2f) for (int i = 0; i < wallMatN; i++) if (*x > wallMat[i].x0 && *x < wallMat[i].x1 && *z > wallMat[i].z - 0.1f && *z < wallMat[i].z + 0.55f && *y < 3.2f) {
        *v = fmaxf(*v, 9.5f); kickZ = 10; kickX = wx * 4; leanCool = 0.5f; playl(L_BOING, 0.8f); puff(*x, *y + 1, *z - 0.3f, 10, 0, 2.5f); dipV = 1.5f; }
    /* mats: about 3 times your height, and up to 6 if you press X just as you land */
    int mat = up ? kind & T_UPMAT : (kind & T_MAT) && f < 0.05f && f > -0.05f;
    if (mat && *y <= f) {
        if (fell < -1.5f || held) {
            int timed = pressAge < 0.24f && fell < -6; if (timed) { if (combo < 4) combo++; } else if (held || fell < -6) combo = held ? combo > 0 ? combo - 1 : 0 : 0;
            float h = held || pressAge < 0.24f ? 5.5f * (1 + combo * 0.25f) : 0, back = -fell * 0.62f, go = h > 0 ? sqrtf(26 * h) : (back > 2.2f ? back : 0);
            if (go > 0) { *y = f + 0.011f; *v = go; playl(L_BOING, fminf(1, 0.25f + go * 0.05f)); dipV = fminf(5, go * 0.32f); puff(*x, f, *z, 4 + (int)go, 0, go * 0.22f);
                if (timed) { static const char *const W[5] = {"", "NICE", "HIGHER", "SKY HIGH", "MAX AIR"}; static const unsigned C[5] = {0, RGB(90,240,130), RGB(60,220,255), RGB(255,190,50), RGB(255,80,180)}; say_(W[combo], C[combo], 0.9f); } }
        }
    } else if (!mat && *y <= f && fell < -7) dipV = fminf(4, -fell * 0.25f);
    if (!mat && *y <= f) combo = 0;
    for (int k = 0; k < 2; k++) { float hx_ = k ? 98.5f : 93.5f, dx = *x - hx_, dz = *z - 75.5f; if (dunkCool <= 0 && dx * dx + dz * dz < 1.5f && *y > 2.7f && *y < 5) { dunkCool = 12; say_("SLAM DUNK", RGB(255,150,40), 1.6f); parkPay += pay(100); play(S_DING); puff(hx_, 4.2f, 75.6f, 30, 0, 4); } }
    if (!summitDone && *y > 11.4f && *y <= f + 0.02f) { summitDone = 1; say_("THE SUMMIT", RGB(255,214,40), 3); parkPay += pay(1500); play(S_DING); playl(L_CRATE, 0.8f); puff(*x, 12, *z + 1, 60, 0, 6); }
}
static void parkHud(void) { if (note > 0) { float s = 7 + 3 * fminf(1, note); text(480 - (strlen(noteT) * 4 - 1) * s / 2, 150, s, noteT, noteC); } }
#endif
