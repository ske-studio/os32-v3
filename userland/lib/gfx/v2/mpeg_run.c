#include "mpeg_int.h"
#include "os32_gfx2_3d.h"
#include <string.h>

extern KernelAPI *kapi;

enum { RUN_BYTES = 1024 * 1024 };
static struct {
    u32 a, ag, words;
    GFX2_VideoRef ref[2];
    void *va; /* ref[i] を lock 中 */
    u8 i, submitted;
} cache;

void gfx2_mpeg_end(void)
{
    u32 gone;
    if (cache.va) kapi->gfx2_unlock(cache.ref[cache.i].sid);
    for (int i = 0; i < 2; ++i)
        if (cache.ref[i].sid) kapi->gfx2_surface_free_ref(cache.a, cache.ag, cache.ref[i].sid, cache.ref[i].gen, &gone);
    __builtin_memset(&cache, 0, sizeof(cache));
}

static int take(GX *g)
{
    if (cache.a != g->a || cache.ag != g->ag) { gfx2_mpeg_end(); cache.a = g->a; cache.ag = g->ag; }
    if (cache.va) return 0;
    GFX2_VideoRef *ref = &cache.ref[cache.i];
    if (!ref->sid) {
        GFX2_SurfaceSpec spec = {.shape=GFX2_SHAPE_BUFFER, .pool=GFX2_POOL_SYSMEM,
                                 .bytes=RUN_BYTES, .usage=GFX2_USE_BUFFER, .levels=1, .samples=1};
        GFX2_SurfaceLayout layout;
        GFX2_SurfaceDesc d;
        u32 sid;
        if (kapi->gfx2_surface_create_ex(g->a, &spec, &sid, &layout) < 0)
            return OS32_ERR_NOSYS;
        if (kapi->gfx2_surface_desc(sid, &d) < 0) {
            kapi->gfx2_surface_free(sid);
            return OS32_ERR_NOSYS;
        }
        *ref = (GFX2_VideoRef){sid, d.gen};
    }
    u32 pitch;
    return GX_CALL(g, lock, ref->sid, 0, &cache.va, &pitch);
}

GFX2_MpegItem *gfx2_mpeg_begin(GX *g, u32 count, u32 bytes)
{
    if (52*count + 32*bytes/3 + 4*6*65 > RUN_BYTES || take(g) < 0) return NULL;
    cache.words = 0;
    return (GFX2_MpegItem *)((u8 *)cache.va + RUN_BYTES) - count;
}

void gfx2_mpeg_add(const GFX2_MpegHead *head, GFX2_MpegItem *item, u32 count, const u32 *level)
{
    /* 量は begin が確かめた。 */
    cache.words += mpeg_iq_picture(head, item, count, level, (u32 *)cache.va + cache.words, ~0UL);
}

const u32 *mpeg_lent(GX *g, u32 count, const GFX2_MpegItem **item)   /* 断られた後は lock し直す */
{
    if (take(g) < 0) return NULL;
    *item = (const GFX2_MpegItem *)((u8 *)cache.va + RUN_BYTES) - count;
    return cache.va;
}

int mpeg_run(GX *g, const GFX2_MpegHead *head, const GFX2_MpegItem *item,
             u32 count, const u32 *level)
{
    struct {
        GFX2_ExtList list;
        GFX2_MpegRun run;
    } cmd = {
        .list = {{GFX2_EXT_LIST, sizeof(cmd)}, 1},
        .run = {.h={GFX2_EXT_MPEG_BLOCK, sizeof(GFX2_MpegRun)}, .dst=head->dst,
                .src={head->src[0], head->src[1]}, .picture=head->picture}
    };
    if (!cache.submitted || cache.a != g->a || cache.ag != g->ag) {
        int how = GX_CALL(g, extended, g->a, g->ag, &cmd.list.h);
        if (how == GFX2_HOW_NOSUPPORT) return OS32_ERR_NOSYS;
        if (how < 0) return how;
    }
    u32 words;
    int rc;
    if (head->flags & GFX2_MPEG_HEAD_LENT) {
        words = cache.words;
    } else {
        if (count > RUN_BYTES / sizeof(*item)) return OS32_ERR_NOSYS;
        rc = take(g);
        if (rc < 0) return rc;
        u32 offset = RUN_BYTES - count * sizeof(*item);
        GFX2_MpegItem *copy = (void *)((u8 *)cache.va + offset);
        memcpy(copy, item, count * sizeof(*item));
        words = mpeg_iq_picture(head, copy, count, level, cache.va, offset / 4);
    }
    rc = GX_CALL(g, unlock, cache.ref[cache.i].sid);
    cache.va = NULL;
    if (rc < 0) return rc;
    if (words == ~0UL) return OS32_ERR_NOSYS;
    cmd.run.data = cache.ref[cache.i];
    cmd.run.count = count;
    cmd.run.words = words;
    cmd.list.check = 0;
    // 提出では 0 が成功で、非対応は OS32_ERR_NOSYS で返る。
    rc = GX_CALL(g, extended, g->a, g->ag, &cmd.list.h);
    cache.submitted = !rc;
    if (!rc) cache.i ^= 1;
    return rc;
}
