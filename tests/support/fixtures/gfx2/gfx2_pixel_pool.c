/* Exercise ordinary surfaces through the public create, submit and caps calls. */
#define GFX2_PIXEL_POOL_FIXTURE
#include "pixel_surface.h"

#ifdef __PPC__
void *memcpy(void *d, const void *s, u32 n) __attribute__((alias("kmemcpy")));
void *memset(void *d, int v, u32 n) __attribute__((alias("kmemset")));
#endif

void gfxsync_profile(const GfxSyncCtx *ctx, char out[16]) { __builtin_trap(); }

static unsigned heap_calls;
int __real_gfx2_heap_alloc(struct gfx2_heap *, u32, u32, u32 *);
int __wrap_gfx2_heap_alloc(struct gfx2_heap *heap, u32 bytes, u32 align, u32 *off)
{
    ++heap_calls;
    return __real_gfx2_heap_alloc(heap, bytes, align, off);
}

static int create(u8 fmt, u8 pool, u32 *sid)
{
    return gfx2_surface_create(device->index, 2, 1, fmt, pool, GFX2_USE_RENDER2D, sid);
}

static int roundtrip(void)
{
    static const u8 cpp[] = {0, 1, 2, 4, 4, 2, 2, 1, 1};
    u8 pixels[8] = {0xb9, 0x87, 0x36, 0x21, 0xef, 0x92, 0xfa, 0x50};
    for (u8 fmt = GFX2_FMT_INDEX8; fmt <= GFX2_FMT_L8; fmt++) {
        u32 sid, bytes = 2 * cpp[fmt];
        u8 result[8] = {0};
        if (create(fmt, GFX2_POOL_SYSMEM, &sid)) return 10;
        GFX2_Op ops[] = {
            {.op=GFX2_OP_HOSTDATA, .dst=sid, .dw=2, .dh=1, .pitch=bytes, .data=(uptr)pixels},
            {.op=GFX2_OP_READBACK, .src=sid, .sw=2, .sh=1, .pitch=bytes, .data=(uptr)result},
        };
        if (submit(ops, 2)) return 11;
        for (unsigned i = 0; i < bytes; i++)
            if (result[i] != pixels[i]) return 11;
        if (gfx2_surface_free(sid)) return 11;
    }
    return 0;
}

int probe(void)
{
    if (start_provider()) return 1;
#ifdef __i386__
    extern int pixel_gf_caps(void *, GFX2_Caps *);
    GfxBackendV2 provider = *device->be;
    provider.caps = pixel_gf_caps;
    device->be = &provider;
    gfx2_caps_refresh(device);
    const u32 yuv = (1u << GFX2_FMT_YUY2) | (1u << GFX2_FMT_UYVY);   /* 拡大の元として VRAM・GART に置ける */
#else
    const u32 yuv = 0;
#endif
    GFX2_Caps caps;
    if (gfx2_caps(device->index, &caps, sizeof(caps)) || caps.fmt_surface != (0x1fe | yuv) ||
        caps.fmt_render2d != 0x1fe || caps.fmt_src_stretch != (0x1fe | yuv)) return 12;
    int rc = roundtrip();
    if (rc) return rc;
    u32 sid;
    for (u8 pool = GFX2_POOL_VRAM; pool <= GFX2_POOL_SYSMEM; pool++) {
        if (create(0, pool, &sid) != OS32_ERR_INVAL ||
            create(GFX2_FMT_UYVY + 1, pool, &sid) != OS32_ERR_INVAL) return 13;
        u8 first = pool == GFX2_POOL_SYSMEM ? GFX2_FMT_YUY2 : GFX2_FMT_XRGB1555;
        for (u8 fmt = first; fmt <= GFX2_FMT_UYVY; fmt++)
            if (!(pool != GFX2_POOL_SYSMEM && (yuv & (1u << fmt))) &&
                (create(fmt, pool, &sid) != OS32_ERR_NOSYS || heap_calls)) return 14;
    }
    /* The model exposes an empty VRAM heap. A supported format reaches it. */
    if (create(GFX2_FMT_INDEX8, GFX2_POOL_VRAM, &sid) != OS32_ERR_NOSPC ||
        !heap_calls) return 15;
    return 0;
}
