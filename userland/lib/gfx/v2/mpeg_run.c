#include "mpeg_int.h"
#include "os32_gfx2_3d.h"
#include <string.h>

extern KernelAPI *kapi;

enum { RUN_BYTES = 1024 * 1024 };
static struct {
    u32 a, ag;
    GFX2_VideoRef ref;
    int submitted;
} cache;

static int prepare(GX *g)
{
    if (cache.ref.sid) {
        if (cache.a == g->a && cache.ag == g->ag) return 0;
        u32 gone;
        kapi->gfx2_surface_free_ref(cache.a, cache.ag, cache.ref.sid, cache.ref.gen, &gone);
        cache.ref = (GFX2_VideoRef){0};
    }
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
    cache.a = g->a;
    cache.ag = g->ag;
    cache.ref = (GFX2_VideoRef){sid, d.gen};
    return 0;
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
    if (count > RUN_BYTES / sizeof(*item)) return OS32_ERR_NOSYS;
    int rc = prepare(g);
    if (rc < 0) return rc;
    void *va;
    u32 pitch, offset = RUN_BYTES - count * sizeof(*item);
    rc = GX_CALL(g, lock, cache.ref.sid, GFX2_LOCK_DISCARD, &va, &pitch);
    if (rc < 0) return rc;
    memcpy((u8 *)va + offset, item, count * sizeof(*item));
    u32 words = mpeg_iq_picture(head, item, count, level, va, offset / 4);
    rc = GX_CALL(g, unlock, cache.ref.sid);
    if (rc < 0) return rc;
    if (words == ~0UL) return OS32_ERR_NOSYS;
    cmd.run.data = cache.ref;
    cmd.run.count = count;
    cmd.run.words = words;
    cmd.list.check = 0;
    // 提出では 0 が成功で、非対応は OS32_ERR_NOSYS で返る。
    rc = GX_CALL(g, extended, g->a, g->ag, &cmd.list.h);
    cache.submitted = !rc;
    return rc;
}
