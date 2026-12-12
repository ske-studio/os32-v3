/* D4 §5. Exercise the product planner with real SYSMEM surfaces. */
#define _start backing_fixture_entry
#include "gfx2_backing.c"
#undef _start
#include "video.h"

static u32 probes, limit = 0x31000, allocations, waits;
static const u32 addresses[] = {0x10001, 0x10009, 0x10011, 0x20002, 0x20007, 0x30ff7, 0x30ffe};

int check_caller_read_range(const struct caller_access *c, const void *src, u32 len)
{
    u32 va = (uptr)src, i = probes++;
    return c->origin == CALLER_USER && c->as == &app && c->owner == app.owner &&
           i < 7 && va == addresses[i] && len == (i < 3 ? 3 : 2) && va + len <= limit;
}

int __real_pgalloc_alloc_n_owner(u32, int, u32, u32, u32, u32 *);
int __wrap_pgalloc_alloc_n_owner(u32 owner, int n, u32 first, u32 end, u32 flags, u32 *pfn)
{
    allocations++;
    return __real_pgalloc_alloc_n_owner(owner, n, first, end, flags, pfn);
}

static int wait(void *ctx, u32 f, u32 dl)
{
    waits++;
    return OS32_ERR_IO;
}

static int plan(const struct video_request *req, struct video_plan *p)
{
    probes = 0;
    return video_plan(req, p);
}

static int cases(void)
{
    if (gfx2_adapter_register(display_provider_for(&v1), GFX2_AF_ACTIVE)) return 10;
    struct gfx2_adapter *a = gfx2_active();
    static GfxBackendV2 be;
    be = *a->be;
    be.fence_wait = wait;
    a->be = &be;
    fd = host_call(356, (uptr)"video-order", 0);
    if (fd < 0 || host_call(93, fd, PAGES * PAGE_SIZE) || map_pages(PHYS, PAGES * PAGE_SIZE, 0))
        return 10;
    struct video_request req = {
        .a = a->index, .ag = a->gen, .code = GFX2_EXT_VIDEO_UPLOAD,
        .caller = {.origin = CALLER_USER, .owner = app.owner, .as = &app},
        .cmd.upload = {.check = 1, .f = {.fmt = GFX2_VIDEO_FMT_I420, .w = 3, .h = 3},
                       .in = {{0x10000, 1, 8, 20}, {0x20000, 2, 5, 9}, {0x30ff4, 3, 7, 12}}}
    };
    GFX2_VideoFrame *f = &req.cmd.upload.f;
    struct gfx2_surf *s[3];
    struct video_plan p;
    for (u32 i = 0; i < 3; i++) {
        u32 sid, size = i ? 2 : 3;
        int rc;
        if (gfx2_surface_create(a->index, size, size, GFX2_FMT_INDEX8, GFX2_POOL_SYSMEM,
                                GFX2_USE_RENDER2D, &sid)) return 10;
        s[i] = gfx2_surf_get(sid, app.owner, &rc);
        if (!s[i]) return 10;
        f->p[i] = (GFX2_VideoRef){sid, s[i]->gen};
        kmemset(s[i]->kva, 0x5a, s[i]->bytes);
    }
    struct gfx2_surf *uv = s[2];
    allocations = 0;
    a->fence.issued = uv->last_write = 1;
    if (video_plan_input(req.a, req.ag, &req.caller, f, &p) || p.n != 3 ||
        p.plane[2].s != uv || p.plane[2].row_bytes != 2 || p.plane[2].rows != 2 ||
        p.plane[2].pitch != uv->pitch || p.plane[2].path != VIDEO_KVA) return 11;
    if (video_plan_input(req.a, req.ag + 1, &req.caller, f, &p) != OS32_ERR_STALE ||
        video_plan_input(GFX2_MAX_ADAPTERS, req.ag, &req.caller, f, &p) != OS32_ERR_INVAL) return 11;
    f->p[2].gen++;
    if (plan(&req, &p) != OS32_ERR_STALE) return 12;
    f->p[2].gen--;
    uv->owner++;
    if (plan(&req, &p) != OS32_ERR_BUSY) return 13;
    uv->owner--;
    uv->state = GFX2_ST_LOCKED_RO;
    if (video_plan_input(req.a, req.ag, &req.caller, f, &p) != OS32_ERR_BUSY) return 14;
    uv->state = GFX2_ST_LOCKED_RW;
    if (plan(&req, &p) != OS32_ERR_BUSY) return 14;
    uv->state = GFX2_ST_LOST;
    if (plan(&req, &p) != OS32_ERR_STALE) return 14;
    uv->state = GFX2_ST_IDLE;
    uv->flags = GFX2_SF_ALIAS;
    uv->role = 1;
    if (plan(&req, &p) != OS32_ERR_INVAL) return 15;
    uv->role = uv->flags = 0;
    f->p[2] = f->p[1];
    if (plan(&req, &p) != OS32_ERR_INVAL) return 15;
    f->p[2] = (GFX2_VideoRef){uv->sid, uv->gen};

    gfx2_scan_ref_get(uv);
    a->head[0].pend_sid = uv->sid;
    if (plan(&req, &p) != OS32_ERR_BUSY || a->head[0].scan_sid ||
        a->head[0].pend_sid != uv->sid || uv->scan_ref != 1) return 16;
    gfx2_scan_ref_swap(a, 0, uv);
    gfx2_scan_ref_put(uv);
    a->head[0].pend_sid = 0;
    if (plan(&req, &p) != OS32_ERR_BUSY || a->head[0].scan_sid != uv->sid ||
        uv->scan_ref != 1) return 16;
    gfx2_scan_ref_swap(a, 0, NULL);

    uv->map_as = &app;
    uv->map_npages = 1;
    uv->map_va = 0x10000;
    if (plan(&req, &p) != OS32_ERR_INVAL) return 17;
    uv->map_va = 0x31000; /* Adjacent to the final input byte. */
    u8 *kva = uv->kva;
    uv->kva = NULL;
    if (plan(&req, &p) || p.plane[2].path != VIDEO_AS_MAP || p.how != GFX2_HOW_SW) return 18;
    gfx2_map_detach(uv);
    if (plan(&req, &p) || p.how != GFX2_HOW_NOSUPPORT) return 18;
    uv->kva = kva;
    uv->flags = GFX2_SF_KEEP;
    if (plan(&req, &p) || p.how != GFX2_HOW_NOSUPPORT) return 18;
    uv->flags = 0;

    GFX2_VideoInput *in = &req.cmd.upload.in[2], saved = *in;
    in->bytes--;
    if (plan(&req, &p) != OS32_ERR_INVAL || probes) return 19;
    *in = saved;
    in->base = U32_MAX - 10;
    if (plan(&req, &p) != OS32_ERR_INVAL || probes) return 19;
    *in = saved;
    in->pitch = 1;
    if (plan(&req, &p) != OS32_ERR_INVAL || probes) return 19;
    *in = saved;
    limit--;
    if (plan(&req, &p) != OS32_ERR_INVAL || probes != 7) return 20;
    limit++;
    if (plan(&req, &p) || p.how != GFX2_HOW_SW || probes != 7) return 20;
    req.cmd.upload.check = 2;
    if (plan(&req, &p) != OS32_ERR_INVAL) return 21;
    req.cmd.upload.check = 0;
    f->fmt = GFX2_VIDEO_FMT_NV12;
    req.ag++;
    if (plan(&req, &p) != OS32_ERR_INVAL) return 21;
    *in = (GFX2_VideoInput){0};
    if (plan(&req, &p) != OS32_ERR_INVAL) return 21;
    if (allocations || waits || a->fence.issued != 1 || uv->last_write != 1) return 22;
    for (u32 i = 0; i < 3; i++) {
        if (s[i]->dirty.w || s[i]->dirty.h) return 22;
        for (u32 j = 0; j < s[i]->bytes; j++)
            if (s[i]->kva[j] != 0x5a) return 22;
    }
    return 0;
}

void _start(void)
{
    __asm__ volatile("int $0x80" :: "a"(1), "b"(cases()));
    __builtin_unreachable();
}
