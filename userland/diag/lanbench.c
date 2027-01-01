/* THROWAWAY: let the Rage 128 fetch one 720x480 4:2:0 picture from main memory. */
#include "os32api.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { FRAMES = 20, WORK = 65536 };
static KernelAPI *k;
static u32 now(void)
{
    u32 lo, hi;
    while (k->sys_time_now(&lo, &hi)) {}
    return lo;
}
static unsigned char pat(u32 row, u32 x, u32 f) { return (unsigned char)(row * 7 + x * 3 + (x >> 8) * 11 + f * 29); }
static u32 at(u32 row) { return row < 480 ? row * 752 + 32 : 480 * 752 + (row - 480) * 400 + 32; }

static u32 check(u32 dst, u32 f)
{
    void *va;
    u32 pitch, bad = 0;
    int rc = k->gfx2_lock(dst, GFX2_LOCK_READONLY, &va, &pitch);
    if (rc) { printf("lock dst %d\n", rc); return ~0u; }
    for (u32 row = 0; row < 960; row++) {
        u32 w = row < 480 ? 720 : 360, x0 = row >= 720 ? 360 : 0, y = row >= 720 ? row - 240 : row;
        const unsigned char *p = (const unsigned char *)va + y * pitch + x0;
        for (u32 x = 0; x < w; x++)
            if (p[x] != pat(row, x, f)) {
                if (bad++ < 4) printf("bad row %lu x %lu got %02x want %02x\n", (unsigned long)row, (unsigned long)x, p[x], pat(row, x, f));
            }
    }
    k->gfx2_unlock(dst);
    return bad;
}

int main(int argc, char **argv, KernelAPI *api)
{
    u32 a, gen = 0, src = 0, dst = 0, pitch, bad = 0;
    void *va;
    int rc = -1;
    k = api;
    for (a = 0; a < 4; a++) if (!(rc = k->gfx2_adapter_gen(a, &gen)) && gen) break;
    printf("PULL adapter %lu gen %lu rc %d\n", (unsigned long)a, (unsigned long)gen, rc);
    if (rc) return 1;
    rc = k->gfx2_surface_create(a, 1024, 540, GFX2_FMT_INDEX8, GFX2_POOL_GART, GFX2_USE_RENDER2D, &src);
    printf("PULL gart surface rc %d\n", rc);
    if (rc) return 1;
    rc = k->gfx2_surface_create(a, 720, 720, GFX2_FMT_INDEX8, GFX2_POOL_VRAM, GFX2_USE_RENDER2D, &dst);
    printf("PULL vram surface rc %d\n", rc);
    if (rc) { k->gfx2_surface_free(src); return 1; }
    unsigned char *m = malloc(1 << 20);
    u32 t = now();
    for (u32 i = 0; i < 64; i++) memcpy(m + (i & 7) * WORK, m + 8 * WORK + (i & 7) * WORK, WORK);
    printf("PULL copy alone 4MB %lu us\n", (unsigned long)(now() - t));
    for (int busy = 0; busy < 2; busy++) {
        u32 sum[5] = {0}, top[5] = {0}, blocks = 0;
        for (u32 f = 0; f < FRAMES; f++) {
            u32 v[5], done, fence;
            t = now();
            rc = k->gfx2_lock(src, 0, &va, &pitch);
            v[0] = now() - t;
            if (rc || pitch != 1024) { printf("lock src %d pitch %lu\n", rc, (unsigned long)pitch); goto out; }
            for (u32 row = 0; row < 960; row++) {
                unsigned char *p = (unsigned char *)va + at(row);
                for (u32 x = 0; x < (row < 480 ? 720u : 360u); x++) p[x] = pat(row, x, f);
            }
            t = now();
            rc = k->gfx2_unlock(src);
            v[1] = now() - t;
            GFX2_Op op = {.op = GFX2_OP_COPY, .src = src, .dst = dst, .rop = 0xcc,
                          .sw = 720, .sh = 480, .dw = 720, .dh = 480};
            t = now();
            if (!rc) rc = k->gfx2_submit(a, &op, 1, gen, &done, &fence);
            v[2] = now() - t;
            if (rc) { printf("submit %d\n", rc); goto out; }
            u32 n = 0;
            for (;;) {      /* query only: a wait that expires marks the card lost */
                u32 finished = 0, failed = 0;
                rc = k->gfx2_fence_query(a, &finished, &failed);
                v[3] = now() - t;
                if (rc || (signed long)(finished - fence) >= 0) break;
                if (v[3] > 500000) { rc = -1; break; }
                if (busy) {
                    memcpy(m + (n & 7) * WORK, m + 8 * WORK + (n & 7) * WORK, WORK);
                    n++;
                }
            }
            if (rc) { printf("fence %d after %lu us\n", rc, (unsigned long)v[3]); goto out; }
            v[4] = n ? v[3] / n : 0;
            blocks += n;
            for (int i = 0; i < 5; i++) { sum[i] += v[i]; if (v[i] > top[i]) top[i] = v[i]; }
            if (!f || f == FRAMES - 1) {
                u32 b = check(dst, f);
                printf("PULL busy %d frame %lu bad %lu\n", busy, (unsigned long)f, (unsigned long)b);
                bad += b;
                if (b) goto out;
            }
        }
        printf("PULL busy %d us avg/max: lock %lu/%lu sync %lu/%lu submit %lu/%lu device %lu/%lu copy64K %lu/%lu blocks %lu\n", busy,
               (unsigned long)(sum[0] / FRAMES), (unsigned long)top[0], (unsigned long)(sum[1] / FRAMES), (unsigned long)top[1],
               (unsigned long)(sum[2] / FRAMES), (unsigned long)top[2], (unsigned long)(sum[3] / FRAMES), (unsigned long)top[3],
               (unsigned long)(sum[4] / FRAMES), (unsigned long)top[4], (unsigned long)blocks);
    }
    printf("PULL %s\n", bad ? "FAIL" : "OK");
out:
    printf("free %d %d\n", k->gfx2_surface_free(src), k->gfx2_surface_free(dst));
    free(m);
    return rc || bad;
}
