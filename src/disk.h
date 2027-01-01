/* ====================== Reading files, and how long things take ====================== */
#include <stdio.h>
#define PRE_ROOM 520000                          /* corners a map may use while its light file waits at the end of sbuf */
static struct { unsigned boot, load, make, read, unpack, send, bars; } tm;
#ifdef BAKE
static unsigned msNow(void) { return 0; }
#else
static unsigned msNow(void) { return (unsigned)(sceKernelGetProcessTimeWide() / 1000); }
#endif
#ifdef __vita__                                  /* straight from the card: stdio goes 1 KB at a time, which is very slow */
#include <psp2/io/fcntl.h>
#include <psp2/kernel/threadmgr.h>
typedef int Disk;
#define DOK(f) ((f) >= 0)
#define dopen(p) sceIoOpen(p, SCE_O_RDONLY, 0)
#define dclose(f) sceIoClose(f)
static int dread(Disk f, void *p, int n) { char *q = p; while (n > 0) { int g = sceIoRead(f, q, n); if (g <= 0) return 0; q += g; n -= g; } return 1; }
#else
typedef FILE *Disk;
#define DOK(f) ((f) != NULL)
#define dopen(p) fopen(p, "rb")
#define dclose(f) fclose(f)
static int dread(Disk f, void *p, int n) { return fread(p, 1, n, f) == (size_t)n; }
#endif
#ifndef BAKE
static volatile int preWant = -1, preHave = -1, preBusy, preOk; static BHead preHead; static unsigned char *preAt;
/* one map's light file, packed, read to the very end of work. Read ahead of time, it gives up as soon as another map is looked at */
static unsigned char *readMap(int m, BHead *h, unsigned char *work, int size) {
    char path[64]; snprintf(path, sizeof(path), BK_DIR "/m%02d.bin", m);
    Disk f = dopen(path); if (!DOK(f)) return NULL;
    int total = 0, ok = dread(f, h, sizeof(*h)) && h->magic == BK_MAGIC && h->chunks > 0 && h->chunks <= 700;
    for (int b = 0; ok && b < BK_BLOCKS; b++) { ok = h->packed[b] >= 0 && h->raw[b] >= 0 && h->packed[b] < size && h->raw[b] < size; total += h->packed[b]; }
    ok = ok && total < size - PRE_ROOM * (int)sizeof(Vert);
    for (int at = 0, n; ok && at < total; at += n) { n = total - at < 131072 ? total - at : 131072; ok = !(preBusy && preWant != m) && dread(f, work + size - total + at, n); }
    dclose(f); return ok ? work + size - total : NULL;
}
/* while the picker shows a picture, a quiet thread reads that map ready for when you press X */
#define PICW 1024
#define PICH 512
static unsigned char pic[PICW * PICH / 2]; static volatile int picWant = -1, picHave = -1, picBusy;      /* the picker's big picture comes the same way, and first */
static int picRead(int i) { char path[64]; snprintf(path, sizeof(path), BK_DIR "/p%02d.bin", i); Disk f = dopen(path); if (!DOK(f)) return 0; int ok = dread(f, pic, sizeof(pic)); dclose(f); return ok; }
#ifdef __vita__
static int preThread(SceSize n, void *a) {
    for (;;) {
        int m = preWant, w = picWant;
        if (w >= 0 && w != picHave) { picBusy = 1; if (picWant == w) { picHave = -1; if (picRead(w)) picHave = w; else if (picWant == w) picWant = -1; } picBusy = 0; if (picWant >= 0 && w != picWant) continue; }
        if (m >= 0 && m != preHave) { preBusy = 1; if (preWant == m) { preHave = -1; preAt = readMap(m, &preHead, (unsigned char *)sbuf, sizeof(sbuf)); if (preWant == m) preHave = m; } preBusy = 0; }
        sceKernelDelayThread(8000);
    }
    return 0;
}
static void picStop(void) { picWant = -1; while (preOk && picBusy) sceKernelDelayThread(1000); }
static void preStart(void) { SceUID t = sceKernelCreateThread("maps", preThread, 0x10000120, 0x4000, 0, 0, NULL); preOk = t >= 0 && sceKernelStartThread(t, 0, NULL) >= 0; }
static void preStop(void) { int m = preWant; if (!preOk) { preWant = -1; return; } for (int i = 0; i < 400 && m >= 0 && preHave != m; i++) sceKernelDelayThread(5000); preWant = -1; do sceKernelDelayThread(200); while (preBusy); }
#else
static void picStop(void) { picWant = -1; }
static void preStart(void) {}
static void preStop(void) { preWant = -1; }
#endif
static unsigned char *fetch(int m, BHead *h, unsigned char *work, int size) {
    unsigned char *p; if (preHave == m && preAt) { *h = preHead; p = preAt; } else p = readMap(m, h, work, size);
    preHave = -1; return p;                      /* unpacking writes over it */
}
#endif
