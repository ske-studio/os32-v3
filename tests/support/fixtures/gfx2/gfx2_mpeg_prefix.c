#include "gfx2_backing.c"
#include "extended.h"

/* Script the SDK call sequence until L0 supplies the real owning/borrowed GX.
 * The device changes the reference byte only on retirement of the issued work. */
static u32 emitted, completed, marked, waits, kicks, copies;
static bool reject_second;
static u8 *reference;
static GFX2_ExtHeader command;

/* L0 will supply this state on the owning GX. Both test callers reference
 * the same registration, including after a full or partially rejected batch. */
struct pending_batch {
    struct gfx2_adapter *adapter;
    GFX2_Op ops[64];
    u32 count, done, fence, submits;
};

static int flush(struct pending_batch *batch)
{
    if (!batch->count) return 0;
    batch->submits++;
    struct gfx2_adapter *a = batch->adapter;
    int rc = gfx2_submit(a->index, batch->ops, batch->count, a->gen,
                         &batch->done, &batch->fence);
    batch->count = 0;
    return rc;
}

static int emit(void *ctx, const struct gfx2_exec *ex, u32 f)
{
    emitted++;
    if (reject_second && emitted == 2) return OS32_ERR_INVAL;
    reference = ex->dst->kva;
    return 0;
}
static int mark(void *ctx, u32 f, u32 dl) { marked = f; return 0; }
static int kick(void *ctx) { kicks++; return 0; }
static int state(void *ctx, u32 *done, u32 *failed)
{
    *done = completed;
    *failed = 0;
    return 0;
}
static int wait(void *ctx, u32 f, u32 dl)
{
    if (!reference || f != marked || !dl) return OS32_ERR_INVAL;
    *reference = 93;
    completed = f;
    waits++;
    return 0;
}
int copy_caller_bytes(const struct caller_access *caller, const void *src, void *dst, u32 len)
{
    if (src != &command || len != sizeof(command)) return 0;
    copies++;
    *(GFX2_ExtHeader *)dst = command;
    return 1;
}

static int sequence(struct gfx2_adapter *a, u32 sid, u32 origin, bool partial)
{
    struct pending_batch owner = {.adapter = a, .count = partial ? 2 : 64};
    struct pending_batch *borrowed = &owner;
    for (unsigned i = 0; i < 64; i++)
        owner.ops[i] = (GFX2_Op){.op=GFX2_OP_FILL, .dst=sid, .dw=1, .dh=1,
                           .rop=GFX2_ROP_PATCOPY, .fg.v=93};
    int lookup;
    struct gfx2_surf *plane = gfx2_surf_get(sid, app.owner, &lookup);
    if (!plane || !plane->kva) return 3;
    plane->kva[0] = 17;
    emitted = waits = kicks = copies = 0;
    reject_second = partial;
    u32 first = a->fence.issued + 1;
    int rc = flush(&owner);
    if (rc != (partial ? OS32_ERR_INVAL : 0) || owner.done != (partial ? 1u : 64u) ||
        owner.fence != first + owner.done - 1 || emitted != (partial ? 2u : 64u) ||
        waits || kicks != 1 || copies || plane->kva[0] != 17) return 1;

    if (flush(borrowed) || owner.submits != 1) return 3;
    u32 saved = borrowed->fence;
    if (gfx2_fence_wait(a->index, saved, 100) || waits != 1 || *reference != 93) return 3;
    struct gfx2_ext_caller caller = {.access = {.origin=origin, .owner=app.owner, .as=&app}};
    command = (GFX2_ExtHeader){.code=GFX2_EXT_MPEG_BLOCK, .bytes=412};
    if (gfx2_extended_for(&caller, a->index, a->gen, &command) != OS32_ERR_INVAL ||
        copies != 1) return 2;
    command.bytes = 8;
    if (gfx2_extended_for(&caller, a->index, a->gen, &command) != OS32_ERR_NOSYS ||
        copies != 2) return 2;
    return 0;
}

static int setup_device(struct gfx2_adapter **out, u32 *sid)
{
    if (gfx2_adapter_register(display_provider_for(&trident), GFX2_AF_ACTIVE)) return 3;
    struct gfx2_adapter *a = gfx2_active();
    fd = host_call(356, (uptr)"mpeg-frame", 0);
    if (fd < 0 || host_call(93, fd, PAGES * PAGE_SIZE) || map_pages(PHYS, PAGES * PAGE_SIZE, 0))
        return 3;
    if (gfx2_surface_create(a->index, 8, 8, GFX2_FMT_INDEX8, GFX2_POOL_SYSMEM,
                            GFX2_USE_RENDER2D, sid)) return 3;
    static GfxBackendV2 device;
    device = *a->be;
    device.check = hw_check;
    device.emit = emit;
    device.fence_emit = mark;
    device.fence_wait = wait;
    device.fence_state = state;
    device.kick = kick;
    a->be = &device;
    *out = a;
    return 0;
}

static int mpeg_prefix(void)
{
    struct gfx2_adapter *a;
    u32 sid;
    if (setup_device(&a, &sid)) return 3;
    const u32 origins[] = {CALLER_USER, CALLER_TRUSTED};
    for (unsigned i = 0; i < 2; i++) {
        int rc = sequence(a, sid, origins[i], false);
        if (!rc) rc = sequence(a, sid, origins[i], true);
        if (rc) return rc;
    }
    static const char msg[] = "XFAIL 6a: 412-byte MPEG rejected, queue owner and export 125 unimplemented\n";
    __asm__ volatile("int $0x80" :: "a"(4), "b"(1), "c"(msg), "d"(sizeof(msg)-1) : "memory");
    return 0;
}
void mpeg_start(void)
{
    __asm__ volatile("int $0x80" :: "a"(1), "b"(mpeg_prefix()));
    __builtin_unreachable();
}
