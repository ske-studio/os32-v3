#ifdef GFX2_VIDEO_ALLOC_OF
#include "gfx2_of_session.c"
#else
#define GFX2_PIXEL_POOL_FIXTURE
#include "pixel_surface.h"
#include "tests/support/fixtures/fm_control/check.h"
extern int pixel_gf_caps(void *, GFX2_Caps *);
#endif
#include "os32_kapi_shared.h"
#include "os32_gfx2_video.h"

/* Forward the SDK calls to C4. Only the selected failing call is intercepted. */
static struct {
    unsigned queries, creates, descs, frees, plain, fail_create, fail_desc;
    u32 made[3], returned[3];
} logbook;

static int query_gen(u32 index, u32 *gen)
{
    ++logbook.queries;
    return gfx2_adapter_gen(index, gen);
}

static int create_plane(u32 index, u16 w, u16 h, u8 fmt, u8 pool, u8 usage, u32 *out)
{
    unsigned n = ++logbook.creates;
    if (n == logbook.fail_create) return OS32_ERR_NOSPC;
    int rc = gfx2_surface_create(index, w, h, fmt, pool, usage, out);
    if (!rc && n <= 3) logbook.made[n-1] = *out;
    return rc;
}

static int describe(u32 id, GFX2_SurfaceDesc *out)
{
    if (++logbook.descs == logbook.fail_desc) return OS32_ERR_IO;
    return gfx2_surface_desc(id, out);
}

static int free_sid(u32 id)
{
    ++logbook.plain;
    logbook.returned[logbook.frees++] = id;
    return gfx2_surface_free(id);
}

static int free_ref(u32 index, u32 ag, u32 id, u32 sg, u32 *gone)
{
    logbook.returned[logbook.frees++] = id;
    return gfx2_surface_free_ref(index, ag, id, sg, gone);
}

static KernelAPI api = {
    .gfx2_adapter_gen=query_gen, .gfx2_surface_create=create_plane,
    .gfx2_surface_desc=describe, .gfx2_surface_free=free_sid, .gfx2_surface_free_ref=free_ref,
};
KernelAPI *kapi = &api;

static void reset_log(void) { kmemset(&logbook, 0, sizeof(logbook)); }

static void released(unsigned n)
{
    GFX2_SurfaceDesc d;
    check(logbook.frees == n, "release count");
    for (unsigned i = 0; i < n; ++i)
        check(logbook.made[i] && logbook.returned[n-1-i] == logbook.made[i] &&
              gfx2_surface_desc(logbook.made[i], &d) == OS32_ERR_STALE, "reverse release");
}

static void formats(struct gfx2_adapter *dev)
{
    const u32 index = dev->index, ag = dev->gen;
    GFX2_VideoAllocation alloc;
    for (unsigned f = 1; f <= 5; ++f) {
        unsigned n = f < 3 ? 1 : f == 5 ? 2 : 3;
        reset_log();
        check(!gfx2_video_create(index, ag, f, 5, 3, GFX2_POOL_SYSMEM, &alloc) && logbook.queries == 1 &&
              logbook.creates == n && logbook.descs == n && alloc.a == index && alloc.ag == ag &&
              alloc.frame.fmt == f && alloc.frame.w == 5 && alloc.frame.h == 3, "create");
        for (unsigned i = 0; i < 3; ++i) {
            GFX2_VideoRef ref = alloc.frame.p[i];
            if (i >= n) {
                check(!ref.sid && !ref.gen, "unused plane");
                continue;
            }
            unsigned w = f < 3 || i ? 3 : 5, h = i ? 2 : 3;
            unsigned fmt = f < 3 ? GFX2_FMT_XRGB8888 :
                           f == 5 && i ? GFX2_FMT_RGB565 : GFX2_FMT_INDEX8;
            unsigned row = f < 3 ? 12 : f == 5 && i ? 6 : w;
            GFX2_SurfaceDesc d;
            check(ref.sid == logbook.made[i] && !gfx2_surface_desc(ref.sid, &d) &&
                  d.gen == ref.gen && d.w == w && d.h == h && d.fmt == fmt &&
                  d.pool == GFX2_POOL_SYSMEM && d.usage == GFX2_USE_STAGING &&
                  d.pitch >= row && (h-1)*d.pitch + row <= d.bytes &&
                  !(d.pitch % dev->caps.pitch_align), "plane layout");
        }
        check(!gfx2_video_free(index, ag, &alloc) && !logbook.plain, "free");
        released(n);
        for (unsigned i = 0; i < n; ++i)
            check(!alloc.frame.p[i].sid && !alloc.frame.p[i].gen, "clear ref");
    }

    reset_log();
    check(!gfx2_video_create(index, ag, 3, 5, 3, GFX2_POOL_SYSMEM, &alloc), "partial free setup");
    GFX2_VideoRef *refs = alloc.frame.p;
    u32 gen = refs[2].gen;
    ++refs[2].gen;
    check(gfx2_video_free(index, ag, &alloc) == OS32_ERR_STALE && logbook.frees == 3 &&
          refs[2].sid == logbook.made[2] && refs[2].gen == gen+1 &&
          !refs[1].sid && !refs[0].sid, "retain only rejected ref");
    refs[2].gen = gen;
    reset_log();
    check(!gfx2_video_free(index, ag, &alloc) && logbook.frees == 1, "retry retained ref");

    GFX2_VideoAllocation saved = alloc;
    reset_log();
    check(gfx2_video_create(index, ag, 3, 65537, 3, GFX2_POOL_SYSMEM, &alloc) == OS32_ERR_INVAL &&
          gfx2_video_create(index, ag, 3, 5, 65537, GFX2_POOL_SYSMEM, &alloc) == OS32_ERR_INVAL &&
          gfx2_video_create(index, ag, 0, 5, 3, GFX2_POOL_SYSMEM, &alloc) == OS32_ERR_INVAL &&
          !logbook.queries && !logbook.creates, "validate before narrowing");
    check(gfx2_video_create(index, ag-1, 3, 5, 3, GFX2_POOL_SYSMEM, &alloc) == OS32_ERR_STALE &&
          logbook.queries == 1 && !logbook.creates, "stale adapter");
    for (unsigned desc = 0; desc <= 1; ++desc) {
        reset_log();
        if (desc) logbook.fail_desc = 3;
        else logbook.fail_create = 3;
        check(gfx2_video_create(index, ag, 3, 5, 3, GFX2_POOL_SYSMEM, &alloc) ==
              (desc ? OS32_ERR_IO : OS32_ERR_NOSPC) &&
              logbook.plain == desc, "rollback");
        for (unsigned i = 0; i < sizeof(saved); ++i)
            check(((u8 *)&saved)[i] == ((u8 *)&alloc)[i], "unchanged allocation");
        released(2 + desc);
    }
}

#ifndef GFX2_VIDEO_ALLOC_OF
static void identity(struct gfx2_adapter *first)
{
    GFX2_VideoAllocation old, other;
    GFX2_SurfaceDesc d;
    u32 index = first->index, ag = first->gen;
    reset_log();
    check(!gfx2_video_create(index, ag, 1, 5, 3, GFX2_POOL_SYSMEM, &old), "old allocation");
    GFX2_VideoRef ref = old.frame.p[0];
    check(gfx2_video_free(index+1, ag, &old) == OS32_ERR_INVAL &&
          gfx2_video_free(index, ag+1, &old) == OS32_ERR_INVAL && !logbook.frees &&
          old.frame.p[0].sid == ref.sid && old.frame.p[0].gen == ref.gen, "wrong arguments");

    ++app.owner;
    check(!gfx2_video_create(index, ag, 1, 5, 3, GFX2_POOL_SYSMEM, &other), "other owner");
    --app.owner;
    old.frame.p[0] = other.frame.p[0];
    check(gfx2_video_free(index, ag, &old) == OS32_ERR_BUSY &&
          old.frame.p[0].sid == other.frame.p[0].sid && !gfx2_surface_desc(ref.sid, &d),
          "owner rejection");
    ++app.owner;
    check(!gfx2_surface_desc(old.frame.p[0].sid, &d) &&
          !gfx2_video_free(index, ag, &other), "other owner survives");
    --app.owner;

    check(!gfx2_adapter_register(display_provider_for(&trident), GFX2_AF_ACTIVE),
          "switch adapter");
    struct gfx2_adapter *second = gfx2_active();
    reset_log();
    check(second != first && second->gen == ag && first->gen != ag &&
          !gfx2_video_create(second->index, ag, 1, 5, 3, GFX2_POOL_SYSMEM, &other), "same allocation generation");
    old.frame.p[0] = other.frame.p[0];
    check(gfx2_video_free(index, ag, &old) == OS32_ERR_STALE &&
          old.frame.p[0].sid == other.frame.p[0].sid &&
          !gfx2_surface_desc(ref.sid, &d) && !gfx2_surface_desc(old.frame.p[0].sid, &d),
          "adapter rejection");
    old.frame.p[0] = ref;
    check(!gfx2_video_free(index, ag, &old) && gfx2_surface_desc(ref.sid, &d) == OS32_ERR_STALE &&
          !gfx2_surface_desc(other.frame.p[0].sid, &d), "old generation release");
    old.frame.p[0] = ref;
    check(gfx2_video_free(index, ag, &old) == OS32_ERR_STALE &&
          !old.frame.p[0].sid && !old.frame.p[0].gen, "already gone");
    reset_log();
    check(!gfx2_video_free(second->index, ag, &other), "second release");
}

int probe(void)
{
    v1.bb_format = GFX_BB_PLANAR4;
    check(!gfx2_adapter_register(display_provider_for(&v1), GFX2_AF_ACTIVE), "planar");
    struct gfx2_adapter *dev = gfx2_active();
    check(dev && dev->caps.palette_entries == 16, "shim caps");
    formats(dev);
    identity(dev);
    dev = gfx2_active();
    GfxBackendV2 provider = *dev->be;
    provider.caps = pixel_gf_caps;
    dev->be = &provider;
    gfx2_caps_refresh(dev);
    check(dev->caps.pitch_align == 64, "GeForce caps");
    formats(dev);
    return 0;
}
#else
int probe(void)
{
    struct of_fb_desc fb = {.width=W, .height=H, .pitch=P, .bytes=sizeof(physical),
        .shadow_pitch=S, .shadow_bytes=sizeof(draw), .protected_rows=2, .display=physical,
        .shadow=draw, .clut=clut, .palette_allowed=display_provider_present_ok};
    gfx_backend_of_fb.v2 = &of_fb_v2;
    fixture_firmware(&fb);
    setup(S*H);
    check(a->caps.fmt_surface == (1u << GFX2_FMT_INDEX8), "of_fb caps");
    formats(a);
    GFX2_ModeInfo mode;
    check(!gfx2_mode_get(0, 0, GFX2_FMT_INDEX8, 0, &mode), "fixed mode");
    for (unsigned i = 0; i < 2; ++i) {
        u32 id;
        check(!gfx2_surface_create(0, W, H, i ? GFX2_FMT_RGB565 : GFX2_FMT_INDEX8,
                                   GFX2_POOL_SYSMEM, GFX2_USE_SCANOUT, &id), "scanout");
        int rc;
        struct gfx2_surf *scan = gfx2_surf_get(id, owner, &rc);
        check(scan && of_fb_v2.mode_set(a->ctx, 0, 1, &mode, scan) ==
              (i ? OS32_ERR_INVAL : 0), "of_fb scanout format");
        check(!gfx2_surface_free(id), "free scanout");
    }
    return 0;
}
#endif

void _start(void)
{
    check(!probe(), "video allocation");
    passed();
}
