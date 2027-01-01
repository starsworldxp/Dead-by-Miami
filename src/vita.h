/* ====================== What only a Vita has: tilt aiming, the back touchpad, tapping the screen. And the save file ====================== */
#ifdef __vita__
#include <psp2/touch.h>
#include <psp2/motion.h>
#include <psp2/io/stat.h>
#include <psp2/io/fcntl.h>
#endif
/* ---------- saved between games ---------- */
#define SAVE_MAGIC 0x31564E44
static struct { int magic, size, best[24], score[24], kills, skin, blocky, fov, tilt, steady, round, loaded, pinball, mirror, sum; } sav;
#ifdef __vita__
#define SAVE_DIR "ux0:data/DeadNite"
#else
#define SAVE_DIR "."
#endif
static int saveSum(void) { const int *p = (const int *)&sav; unsigned s = 77; for (int i = 0; i < (int)(sizeof(sav) / 4) - 1; i++) s = s * 31 + p[i]; return (int)s; }
static void saveRead(void) {
    Disk f = dopen(SAVE_DIR "/save.bin"); int ok = 0;
    if (DOK(f)) { ok = dread(f, &sav, sizeof(sav)) && sav.magic == SAVE_MAGIC && sav.size == (int)sizeof(sav) && sav.sum == saveSum(); dclose(f); }
    if (!ok) { memset(&sav, 0, sizeof(sav)); sav.fov = 68; sav.tilt = 1; sav.mirror = 1; }
    sav.skin = (unsigned)sav.skin % 3; sav.tilt = (unsigned)sav.tilt % 3; if (sav.fov < 56 || sav.fov > 96) sav.fov = 68;
    for (int i = 0; i < 24; i++) if (sav.best[i] < 0) sav.best[i] = 0;
}
/* written beside the old one and then swapped in, so a flat battery cannot spoil it */
static void saveWrite(void) {
    sav.magic = SAVE_MAGIC; sav.size = sizeof(sav); sav.sum = saveSum();
#ifdef __vita__
    sceIoMkdir("ux0:data", 0777); sceIoMkdir(SAVE_DIR, 0777);
    int f = sceIoOpen(SAVE_DIR "/save.new", SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0777); if (f < 0) return;
    int n = sceIoWrite(f, &sav, sizeof(sav)); sceIoClose(f); if (n != (int)sizeof(sav)) return;
    sceIoRemove(SAVE_DIR "/save.bin"); sceIoRename(SAVE_DIR "/save.new", SAVE_DIR "/save.bin");
#else
    FILE *f = fopen(SAVE_DIR "/save.bin", "wb"); if (f) { fwrite(&sav, sizeof(sav), 1, f); fclose(f); }
#endif
}
/* stamps on a map's postcard: round 5, 10, 15 */
static int stamps(int m) { int b = sav.best[m]; return b >= 15 ? 3 : (b >= 10 ? 2 : (b >= 5 ? 1 : 0)); }

/* ---------- touch and tilt ---------- */
static int tapX, tapY, tapped, backTwice;                   /* this frame: a fresh tap on the screen; a quick double tap on the back */
static void vitaStart(void) {
#ifdef __vita__
    sceTouchSetSamplingState(SCE_TOUCH_PORT_FRONT, SCE_TOUCH_SAMPLING_STATE_START); sceTouchSetSamplingState(SCE_TOUCH_PORT_BACK, SCE_TOUCH_SAMPLING_STATE_START);
    sceMotionStartSampling();
#endif
}
static void vitaTouch(float t) {
    tapped = backTwice = 0;
#ifdef __vita__
    static int front, back; static float lastBack = -9; SceTouchData d;
    if (sceTouchPeek(SCE_TOUCH_PORT_FRONT, &d, 1) > 0) { int n = d.reportNum; if (n > front) { tapX = d.report[n - 1].x / 2; tapY = d.report[n - 1].y / 2; tapped = 1; } front = n; }
    /* only a clean tap counts: fingers resting on the back never lift, so they never trigger it */
    static float down; static int lone;
    if (sceTouchPeek(SCE_TOUCH_PORT_BACK, &d, 1) > 0) { int n = d.reportNum;
        if (n > back) { down = t; lone = 1; }
        if (n < back && lone && t - down < 0.18f) { if (t - lastBack < 0.38f) { backTwice = 1; lastBack = -9; } else lastBack = t; lone = 0; }
        back = n; }
#else
    (void)t;
#endif
}
/* turning the console while aiming: fine corrections the stick is too coarse for */
static void tiltAim(float *yaw, float *pitch, float dt) {
#ifdef __vita__
    SceMotionState m; if (!sav.tilt || sceMotionGetState(&m) < 0) return;
    float y = m.angularVelocity.y, x = m.angularVelocity.x, k = sav.tilt == 2 ? -1 : 1;
    if (fabsf(y) < 0.02f) y = 0;
    if (fabsf(x) < 0.02f) x = 0;
    *yaw += y * dt * 1.1f * k; *pitch += x * dt * 1.1f * k;
#else
    (void)yaw; (void)pitch; (void)dt;
#endif
}
/* taps in play: gun name swaps, MED heals, NADE throws */
static unsigned tapButtons(void) {
    if (!tapped || tapY < 430) return 0;
    if (tapX > 770) return SCE_CTRL_TRIANGLE;
    if (tapX < 112 && tapY < 480) return SCE_CTRL_UP;
    return tapX < 236 && tapY < 480 ? SCE_CTRL_DOWN : 0;
}

/* ---------- even motion ----------
 * The screen changes on fixed ticks, but the clock read between frames wobbles around them. Moving by whole
 * ticks instead of the raw reading stops things juddering; the remainder is carried so no time is lost. */
static float evenStep(float ms) {
    static float owe; const float tick = 16.6834f;
    if (ms > 200) { owe = 0; return 0.05f; }
    owe += ms; int n = (int)(owe / tick + 0.5f); if (n < 1) n = 1;
    owe -= n * tick; if (fabsf(owe) > tick) owe = 0;
    return fminf(0.05f, n * tick / 1000);
}
static void frameLock(int steady) { eglSwapInterval(0, steady ? 2 : 1); }      /* 2: always every second tick, a steady 30 */
