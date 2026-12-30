#include "mpeg_int.h"
#include "os32_gfx2_3d.h"

extern KernelAPI *kapi;

enum { RUN_BYTES = 512 * 1024 };
static struct {
    u32 a, ag;
    GFX2_VideoRef ref;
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

static u32 mpeg_run_fill(GFX2_MpegRun *run, u8 *data, const GFX2_MpegHead *head,
                         const GFX2_MpegItem *item, u32 count, const u32 *level)
{
    u32 used = 0;
    run->bytes = run->count = 0;
    for (; run->count < count; ++run->count, ++item) {
        // 端数合わせで各 block に最大 1 語増える。
        u32 need = sizeof(*item);
        for (int b = 0; b < 6; ++b)
            if (item->n[b]) need += (item->n[b] + 1) * sizeof(u32);
        if (need > RUN_BYTES - run->bytes) break;

        GFX2_MpegItem *dst = (GFX2_MpegItem *)(data + run->bytes);
        *dst = *item;
        dst->scale = 0;
        run->bytes += sizeof(*dst);
        int intra = item->pred ? 0 : 8 >> head->dc_precision;
        for (int b = 0; b < 6; ++b) {
            if (!item->n[b]) continue;
            dst->n[b] = mpeg_iq_words(head->matrix[!intra], item->scale, intra,
                                      level + used, item->n[b], (u32 *)(data + run->bytes));
            used += item->n[b];
            run->bytes += dst->n[b] * sizeof(u32);
        }
    }
    return used;
}

int mpeg_run(GX *g, const GFX2_MpegHead *head, const GFX2_MpegItem *item,
             u32 count, const u32 *level, u32 *done, u32 *used)
{
    struct {
        GFX2_ExtList list;
        GFX2_MpegRun run;
    } cmd = {
        .list = {{GFX2_EXT_LIST, sizeof(cmd)}, 1},
        .run = {.h={GFX2_EXT_MPEG_BLOCK, sizeof(GFX2_MpegRun)}, .dst=head->dst,
                .src={head->src[0], head->src[1]}, .picture=head->picture}
    };
    *done = *used = 0;
    int rc = GX_CALL(g, extended, g->a, g->ag, &cmd.list.h);
    if (rc == GFX2_HOW_NOSUPPORT) return OS32_ERR_NOSYS;
    if (rc < 0) return rc;
    rc = prepare(g);
    if (rc < 0) return rc;
    cmd.list.check = 0;
    cmd.run.data = cache.ref;
    while (*done < count) {
        void *va;
        u32 pitch;
        rc = GX_CALL(g, lock, cache.ref.sid, GFX2_LOCK_DISCARD, &va, &pitch);
        if (rc < 0) return rc;
        u32 words = mpeg_run_fill(&cmd.run, va, head, item + *done, count - *done, level);
        rc = GX_CALL(g, unlock, cache.ref.sid);
        if (rc < 0) return rc;
        rc = GX_CALL(g, extended, g->a, g->ag, &cmd.list.h);
        if (rc < 0) return rc;
        *done += cmd.run.count;
        *used += words;
        if (words) level += words;
    }
    return 0;
}
