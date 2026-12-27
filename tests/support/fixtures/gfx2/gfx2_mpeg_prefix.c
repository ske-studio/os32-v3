#define GFX2_FIXTURE_REAL_DISPLAY
#define GFX2_OVERLAP_FIXTURE
#define PAGES 56u
#include "gfx2_backing.c"
#include "extended.h"
#include "expected_red.h"
#include "mpeg_block_input.h"
#include "wm_endpoint.h"

/* The host fixture has no physical console. */
int gfx2_surf_quarantine(struct gfx2_surf *s) { __builtin_trap(); }
int gfx_fullscreen_owner(void) { return 0; }
struct ledger_surface ledger_surfaces[LEDGER_MAX_SURFACES];
int vram_scroll_y, gfx_flip_enabled, gfx_scroll_page;
int gfx_reinit_surface_roles(int finish, int display_only) { __builtin_trap(); }
#include "layer_private.h"
static struct layer_head layer;
static u8 layer_row[64 * 64 * 4];
static u8 dirty_storage[20];
void *kzalloc(u32 bytes)
{
    if (bytes == sizeof(layer)) return kmemset(&layer, 0, bytes);
    if (bytes == sizeof(layer_row)) return kmemset(layer_row, 0, bytes);
    if (bytes != sizeof(dirty_storage)) __builtin_trap();
    return kmemset(dirty_storage, 0, bytes);
}
/* A window COPY holds source and DRAW tiles at the same time. */
static u8 tiles[2][640];
static unsigned live_tiles;
void *kmalloc(u32 size)
{
    return live_tiles < 2 && size <= sizeof(tiles[0]) ? tiles[live_tiles++] : NULL;
}
void kfree(void *p)
{
    if (!live_tiles || p != tiles[--live_tiles]) __builtin_trap();
}
void gfxsync_profile(const GfxSyncCtx *ctx, char out[16]) { __builtin_trap(); }

enum { FULL_BATCH = 64 };
static u32 emitted, marked, waits, kicks, copies, bad_copy;
static int second_rc;
static u8 *reference;
static struct mpeg_block_input command;
static u32 expected_origin;

static int emit(void *ctx, const struct gfx2_exec *ex, u32 f)
{
    emitted++;
    if (second_rc && emitted == 2) return second_rc;
    reference = ex->dst->kva;
    return 0;
}
static int mark(void *ctx, u32 f, u32 dl) { marked = f; return 0; }
static int kick(void *ctx) { kicks++; return 0; }
static int wait(void *ctx, u32 f, u32 dl) { waits++; return OS32_ERR_IO; }

int __real_caller_access_get_user(struct caller_access *out);
int __wrap_caller_access_get_user(struct caller_access *out)
{
    int ok = __real_caller_access_get_user(out);
    out->origin = CALLER_USER;
    return ok;
}

int copy_caller_bytes(const struct caller_access *caller, const void *src, void *dst, u32 len)
{
    if (src != &command.header || len != sizeof(command.header) ||
        caller->origin != expected_origin ||
        (expected_origin == CALLER_USER ? caller->as != &app || caller->owner != app.owner :
         !wm_identity(caller))) {
        bad_copy++;
        return 0;
    }
    copies++;
    *(GFX2_ExtHeader *)dst = command.header;
    return 1;
}

int copy_to_caller(const struct caller_access *c, void *dst, const void *src, u32 n)
{
    return wm_table_copy(c, dst, src, n);
}

static int sequence(struct gfx2_adapter *a, const u32 dst[3], const u32 src[3], bool partial)
{
    GFX2_Op ops[FULL_BATCH];
    for (u32 i = 0; i < FULL_BATCH; i++)
        ops[i] = (GFX2_Op){.op = GFX2_OP_FILL, .dst = src[0], .dw = 1, .dh = 1,
                            .rop = GFX2_ROP_PATCOPY, .fg.v = 93};
    int lookup;
    struct gfx2_surf *plane = gfx2_surf_get(src[0], app.owner, &lookup);
    if (!plane || !plane->kva) return 3;
    plane->kva[0] = 17;
    emitted = waits = kicks = copies = bad_copy = 0;
    second_rc = partial ? OS32_ERR_INVAL : 0;
    u32 first = a->fence.issued + 1;
    u32 done = 99, f = 99;
    const u32 count = partial ? 2 : FULL_BATCH;
    int rc = gfx2_submit(a->index, ops, count, a->gen, &done, &f);
    if (rc != (partial ? OS32_ERR_INVAL : 0) || done != (partial ? 1u : count) ||
        f != first + done - 1 || emitted != count || marked != f ||
        a->fence.issued != f || plane->last_write != f || reference != plane->kva ||
        waits || kicks != 1 || copies || plane->kva[0] != 17) return 1;

    const u32 origins[] = {CALLER_USER, CALLER_TRUSTED};
    for (unsigned i = 0; i < 2; i++) {
        expected_origin = origins[i];
        command = mpeg_zero(dst, src, 16, 16);
        const u32 lengths[] = {8, 339, 340, 341};
        for (u32 j = 0; j < 4; j++) {
            command.header.bytes = lengths[j];
            int want = OS32_ERR_INVAL;
            copies = 0;
            if (extension_call(expected_origin, a->index, a->gen, &command.header) != want ||
                copies != 1 || bad_copy || emitted != count || waits || kicks != 1 ||
                a->fence.issued != f || plane->last_write != f || plane->kva[0] != 17) return 2;
        }
    }
    u32 wm_done = 99, wm_f = 99, completed = 99, failed = 99;
    ring3_wm_depth = 1;
    int submit_rc = fixture_wm->submit(a->index, ops, count, a->gen, &wm_done, &wm_f);
    int wait_rc = fixture_wm->fence_wait(a->index, f, 100);
    int query_rc = fixture_wm->fence_query(a->index, &completed, &failed);
    ring3_wm_depth = 0;
    if (submit_rc != OS32_ERR_BUSY || wm_done || wm_f != f || wait_rc || query_rc ||
        completed != f || failed || plane->last_write || a->fence.issued != f ||
        emitted != count || kicks != 1 || waits || copies != 1 || bad_copy) return 3;
    return 0;
}

static int setup_device(struct gfx2_adapter **out, u32 dst[3], u32 src[3])
{
    static const GfxMode mode = {.width=640, .height=480, .format=GFX2_FMT_INDEX8, .pitch=640};
    trident.modes = &mode;
    trident.mode_count = 1;
    if (gfx2_adapter_register(display_provider_for(&trident), GFX2_AF_ACTIVE)) return 3;
    struct gfx2_adapter *a = gfx2_active();
    fd = host_call(356, (uptr)"mpeg-frame", 0);
    if (fd < 0 || host_call(93, fd, PAGES * PAGE_SIZE) || map_pages(PHYS, PAGES * PAGE_SIZE, 0))
        return 3;
    for (u32 i = 0; i < 3; i++) {
        const u32 size = i ? 8 : 16;
        if (gfx2_surface_create(a->index, size, size, GFX2_FMT_INDEX8, GFX2_POOL_SYSMEM,
                                GFX2_USE_RENDER2D, &dst[i]) ||
            gfx2_surface_create(a->index, size, size, GFX2_FMT_INDEX8, GFX2_POOL_SYSMEM,
                                GFX2_USE_RENDER2D, &src[i])) return 3;
    }
    static GfxBackendV2 device;
    device = *a->be;
    a->caps.fmt_surface |= (1u << GFX2_FMT_XRGB8888) | (1u << GFX2_FMT_ARGB8888);
    device.check = hw_check;
    device.emit = emit;
    device.fence_emit = mark;
    device.fence_wait = wait;
    device.kick = kick;
    a->be = &device;
    *out = a;
    return 0;
}

#include "gx_mpeg.inc"
#include "planar_submission.inc"

static int mpeg_prefix(void)
{
    struct gfx2_adapter *a;
    u32 dst[3], src[3];
    if (open_wm() || setup_device(&a, dst, src)) return 3;
    int rc = sequence(a, dst, src, false);
    if (!rc) rc = sequence(a, dst, src, true);
    if (!rc) rc = sdk_prefix(a,src,dst);
    /* The raster and rotation probes use a 2x2 DRAW. */
    if (!rc) rc = gfx2_surface_free(dst[0]);
    if (!rc) rc = gfx2_surface_create(a->index, 2, 2, GFX2_FMT_INDEX8, GFX2_POOL_SYSMEM,
                                      GFX2_USE_RENDER2D, &dst[0]);
    if (!rc) rc = sdk_drawing(a,dst[0]);
    if (!rc) rc = sdk_errors(a,dst[0]);
    if (!rc) rc = planar_submission();
    return rc;
}

void mpeg_start(void)
{
    __asm__ volatile("int $0x80" :: "a"(1), "b"(mpeg_prefix()));
    __builtin_unreachable();
}
