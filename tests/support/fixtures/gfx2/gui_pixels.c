/* Only raw upload/readback are supported. GX renders through its real band fallback. */
#include "userland/lib/gfx/v2/gx_internal.h"
#include <stdlib.h>
#include <string.h>
#include "os32api.h"
#include "tests/support/fixtures/fail.h"

/* 静的 client のために CRT の KAPI ポインタを用意する。 */
KernelAPI *kapi;

static u32 arena[65536], used;
void *calloc(size_t n, size_t size)
{
    u32 words = (n * size + 3) / 4;
    if (words > sizeof(arena) / 4 - used) return NULL;
    used += words;
    return arena + used - words;
}
void free(void *p) {}

static GFX2_SurfaceDesc desc[5];
static u8 pixels[5][80 * 60 * 4];
static u32 last, ops, monos;

static int identity(u32 *app, u32 *owner, u32 *gen)
{
    *app = *owner = *gen = 1;
    return 0;
}
static int release(u32 sid) { return 0; }
static int generation(u32 a, u32 *gen) { *gen = last >= 3 ? 10 : 9; return 0; }
static int create(u32 a, u16 w, u16 h, u8 fmt, u8 pool, u8 usage, u32 *sid)
{
    if (last >= 4 || w > 80 || h > 60) return OS32_ERR_INVAL;
    *sid = ++last;
    desc[last] = (GFX2_SurfaceDesc){.sid=last, .gen=1, .w=w, .h=h, .fmt=fmt, .pool=pool};
    return 0;
}
static int describe(u32 sid, GFX2_SurfaceDesc *out) { *out = desc[sid]; return 0; }
static int palette(u32 a, u32 first, u32 n, u32 *rgb)
{
    if (last != 3) return 0;
    if (!n) return 16;
    memset(rgb, 0, n * sizeof(*rgb));
    return 0;
}
static int check(u32 a, u32 gen, const GFX2_Op *o, u32 *how)
{
    *how = o->op == GFX2_OP_HOSTDATA || o->op == GFX2_OP_READBACK ? GFX2_HOW_SW : 0;
    return 0;
}
static int submit(u32 a, const GFX2_Op *list, u32 n, u32 gen, u32 *done, u32 *fence)
{
    *fence = 0;
    for (*done = 0; *done < n; ++*done) {
        const GFX2_Op *o = list + *done;
        ops++;
        if (o->op == GFX2_OP_MONO) monos++;
        int put = o->op == GFX2_OP_HOSTDATA;
        if (!put && o->op != GFX2_OP_READBACK) return OS32_ERR_NOSYS;
        u32 sid = put ? o->dst : o->src;
        int x = put ? o->dx : o->sx, y = put ? o->dy : o->sy;
        int w = put ? o->dw : o->sw, h = put ? o->dh : o->sh;
        if (!sid || sid > last || x < 0 || y < 0 || x+w > desc[sid].w || y+h > desc[sid].h)
            return OS32_ERR_INVAL;
        u32 cpp = desc[sid].fmt == GFX2_FMT_INDEX8 ? 1 : 4;
        for (int i = 0; i < h; i++) {
            u8 *p = pixels[sid] + ((y+i)*desc[sid].w+x)*cpp;
            u8 *q = (u8 *)o->data + i*o->pitch;
            if (put) memcpy(p, q, w*cpp);
            else memcpy(q, p, w*cpp);
        }
    }
    return 0;
}
u32 pixel(u32 sid, u32 x, u32 y)
{
    u32 i = y * desc[sid].w + x;
    if (desc[sid].fmt == GFX2_FMT_INDEX8) return pixels[sid][i];
    u8 *p = pixels[sid] + i*4;
    return p[0] | p[1]<<8 | p[2]<<16;
}
/* 半角 1 字は 1 命令。代役の装置では、断る MONO と代わりの HOSTDATA の 2 つになる。 */
void ops_begin(void) { ops = monos = 0; }
void ops_one_glyph(void) { FAIL_IF(ops != 2, "narrow glyph is one command"); }
void run_flush_failed(void) { FAIL("mixed text flush"); }
void check_run(int width, int left, int right, int top, int bottom)
{
    FAIL_IF(width != 32, "mixed text advance");
    FAIL_IF(monos != 1, "mixed text is one command");
    for (int y = 0; y < 16; y++) {
        for (int x = 0; x < 32; x++) {
            int inside = left <= x && x < right && top <= y && y < bottom;
            u32 expected = pixel(1, inside ? x + 40 : 39, 40 + y);
            FAIL_IF(pixel(1, x, 40 + y) != expected, "mixed text clipped pixels");
        }
    }
}
void install_gx(KernelAPI *api)
{
    api->caller_identity = identity;
    api->gfx2_adapter_gen = generation;
    api->gfx2_surface_create = create;
    api->gfx2_surface_free = release;
    api->gfx2_surface_desc = describe;
    api->gfx2_palette_get = palette;
    api->gfx2_check_actual = check;
    api->gfx2_submit = submit;
}
