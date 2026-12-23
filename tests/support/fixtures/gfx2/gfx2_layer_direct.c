#include "../fail.h"
#include "gfx2_sync_lock.c"
#include "gfx2_sw.h"
#include "layer_private.h"

struct gfx2_adapter gfx2_adapters[GFX2_MAX_ADAPTERS];
static struct layer_head head;
static u8 base[8192] __attribute__((aligned(PAGE_SIZE)));
static u8 row[64];
struct gfx2_surf *gfx2_find_alias(u32 a, u32 h, u32 role) { return &surf; }
void *kmemcpy(void *dst, const void *src, u32 n)
{
    for (u32 i = 0; i < n; ++i) ((u8 *)dst)[i] = ((const u8 *)src)[i];
    return dst;
}
int gfx2_surf_quiesce(struct gfx2_surf *s, u32 dl) { __builtin_trap(); }
int gfx2_fence_wait_k(struct gfx2_adapter *a, u32 f, u32 dl) { __builtin_trap(); }
void gfx2_adapter_lost(struct gfx2_adapter *a, int held) { __builtin_trap(); }
void cursor_blend(struct layer_head *h, const struct layer_candidate *c, int x, int y, u32 n, u8 *p)
{ __builtin_trap(); }
int gfx2_transfer_rows(struct gfx2_adapter *a, const struct gfx2_ext_exec *e, unsigned role,
                       unsigned write, const struct gfx2_rect *r, u8 *buf, u32 pitch,
                       struct gfx2_work *work) { __builtin_trap(); }

static int front(void *ctx, int x, int y, u32 n, const void *data)
{
    ++writes;
    if (pages[0]) return OS32_ERR_BUSY;
    kmemcpy(display + y * surf.pitch + x, data, n);
    return 0;
}

static int check(void)
{
    static const struct native_ops ops = {.front_row = front};
    void *va;
    u32 pitch, addr;
    reset();
    direct();
    surf.role = GFX2_ROLE_DISPLAY;
    surf.w = 60;
    adapter.heads = 1;
    head.bind = &adapter.head[0].binding;
    head.bind->layers = &head;
    head.bind->alias = &surf;
    head.bind->ops = &ops;
    head.row = row;
    head.cpp = 1;
    head.base_pitch = surf.w;
    head.base.pfn = (uptr)base / PAGE_SIZE;
    head.base.n = 2;
    head.current[0] = (struct layer_candidate){.how = GFX2_HOW_HW, .visible = 1, .box = {0,0,1,1}};
    base[0] = 37;
    base[60] = 51;
    struct gfx2_surf *scan = &gfx2_surfs[2];
    *scan = surf;
    scan->sid = 2;
    scan->flags = 0;
    scan->role = 0;
    struct layer_direct d = {0};
    if (layer_direct_add(&d, scan, NULL, GFX2_CPU_R) || d.nheads != 1 ||
        d.heads[0].take.w != surf.w || d.heads[0].take.h != surf.h) FAIL("base read (dimensions)");
    if (gfx2_lock(1, GFX2_LOCK_READONLY, &va, &pitch) || staging_pages[0] != 37 ||
        staging_pages[60] || staging_pages[64] != 51 || reads) FAIL("base read");
    if (gfx2_lock(2, 0, &va, &pitch) != OS32_ERR_BUSY || allocated != 2) FAIL("same scan busy");
    if (gfx2_unlock(1) || writes || allocated || head.locked_surf) FAIL("base read (unlock)");
    if (gfx2_map(scan, current, &addr)) FAIL("replace scan mapping (map)");
    adapter.head[0].scan_sid = 2;
    unmap_fail = 1;
    if (gfx2_lock(2, 0, &va, &pitch) != OS32_ERR_IO || scan->map_va != addr ||
        pages[0] != 0x100 * PAGE_SIZE || allocated || head.locked_surf ||
        !(scan->flags & GFX2_SF_KEEP) || scan->state != GFX2_ST_IDLE) FAIL("replace scan mapping");
    scan->flags = 0; /* independent successful replacement of the same mapping */
    unmap_fail = 0;
    if (gfx2_lock(2, 0, &va, &pitch) || pages[0] != (uptr)staging_pages ||
        staging_pages[0] != 37 || head.locked_surf != scan) FAIL("replace scan mapping (lock)");
    staging_pages[0] = 42;
    staging_pages[1] = 53;
    if (gfx2_unlock(2) || base[0] != 42 || display[0] || display[1] != 53 ||
        writes != surf.h || allocated || head.locked_surf) FAIL("composed write");
    writes = 0;
    map_fail = map_calls + 1;
    if (gfx2_lock(2, 0, &va, &pitch) != OS32_ERR_NOSPC || allocated || writes ||
        head.locked_surf || scan->state != GFX2_ST_IDLE) FAIL("map failure");
    if (gfx2_lock(2, GFX2_LOCK_READONLY, &va, &pitch)) FAIL("unmap transfer (scan lock)");
    unmap_fail = 1;
    if (gfx2_unlock(2) != OS32_ERR_IO || writes || head.locked_surf ||
        head.locked.nheads || !(scan->flags & GFX2_SF_KEEP)) FAIL("unmap transfer (scan flags)");
    if (allocated != 2 || !scan->staging || scan->map_as != current ||
        scan->map_va != (uptr)va || !pages[0] || scan->sid != 2) FAIL("retained staging");

    reset();
    direct();
    surf.role = GFX2_ROLE_DISPLAY;
    surf.w = 60;
    if (gfx2_lock(1, 0, &va, &pitch)) FAIL("unmap transfer (surface lock)");
    unmap_fail = 1;
    if (gfx2_unlock(1) != OS32_ERR_IO || writes || head.locked_surf ||
        head.locked.nheads || surf.role || !(surf.flags & GFX2_SF_KEEP)) FAIL("unmap transfer");
    if (allocated != 2 || !surf.staging || surf.map_as != current ||
        surf.map_va != (uptr)va || !pages[0] || surf.sid != 1) FAIL("retained staging (surface)");
    return 0;
}

void direct_start(void)
{
    __asm__ volatile("int $0x80" :: "a"(1), "b"(check()));
    __builtin_unreachable();
}
