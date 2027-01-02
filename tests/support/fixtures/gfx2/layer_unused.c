/* Layer probes link only part of the HAL. Fail if they enter an omitted path. */
#include "gfx2_int.h"
#include "extended.h"
#include "session.h"
#include "draw_bind.h"

#define UNUSED_PATH __attribute__((weak))

UNUSED_PATH int gfx2_ext_single(struct gfx2_adapter *a, const GFX2_ExtHeader *rec,
                                const struct gfx2_ext_ref *ref, u32 nref,
                                const struct gfx2_rect *clip, int check, u32 *how)
{
    __builtin_trap();
}

UNUSED_PATH void gfx2_probe_surf(const struct gfx2_adapter *a, u32 fmt, u32 w, u32 h,
                                struct gfx2_surf *out)
{
    __builtin_trap();
}

UNUSED_PATH int gfx2_cpu_begin(struct gfx2_surf *s, u32 access, u32 dl_us)
{
    __builtin_trap();
}

UNUSED_PATH void gfx2_cpu_end(struct gfx2_surf *s, u32 access, const struct gfx2_rect *r)
{
    __builtin_trap();
}

UNUSED_PATH int gfx2_sync_get(const struct gfx2_adapter *a, u32 head, GfxSyncCtx **ctx, u32 *mode)
{
    __builtin_trap();
}

UNUSED_PATH int gfxsync_flush(GfxSyncCtx *ctx)
{
    __builtin_trap();
}

UNUSED_PATH u32 pgalloc_limit_pfn(void)
{
    __builtin_trap();
}

UNUSED_PATH int pgalloc_alloc_n_owner(u32 owner, int n, u32 first, u32 end, u32 flags,
                                      u32 *pfn)
{
    __builtin_trap();
}

UNUSED_PATH int pgalloc_free_n_owner(u32 owner, u32 pfn, int n)
{
    __builtin_trap();
}

/* Only a back end with present_emit queues a copy to the front. */
UNUSED_PATH u32 gfx2_fence_reserve(struct gfx2_adapter *a)
{
    __builtin_trap();
}

UNUSED_PATH int gfx2_fence_commit(struct gfx2_adapter *a, u32 f, struct gfx2_surf *dst, struct gfx2_surf *src)
{
    __builtin_trap();
}

UNUSED_PATH void gfx2_fence_commit_fail(struct gfx2_adapter *a, u32 f, struct gfx2_surf *dst, struct gfx2_surf *src, int rc)
{
    __builtin_trap();
}

UNUSED_PATH void gfx2_fence_abandon(struct gfx2_adapter *a, u32 f)
{
    __builtin_trap();
}

/* The cursor probe has no surface table. Other probes supply their own. */
UNUSED_PATH struct gfx2_surf gfx2_surfs[GFX2_MAX_SURFACES];

UNUSED_PATH struct gfx2_surf *gfx2_find_alias(u32 adapter, u32 head, u32 role)
{
    __builtin_trap();
}

UNUSED_PATH int gfx2_draw_wait(struct gfx2_binding *b)
{
    __builtin_trap();
}

UNUSED_PATH int gfx2_commit_bound(struct gfx2_binding *b, GXRect dst)
{
    __builtin_trap();
}

/* Mode changes always end scrolling; these probes never start it. */
UNUSED_PATH void gfx2_scroll_end(struct gfx2_binding *b)
{
    if (b->top_how) __builtin_trap();
}

/* No probe here owns a device property. */
UNUSED_PATH void gfx2_prop_owner_exit(u32 owner)
{
    __builtin_trap();
}
