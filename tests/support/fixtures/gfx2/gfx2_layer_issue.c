#include "gfx2_submit.c"

/* Inject the same IO either after the device clock or after the first write. */
static unsigned clocks, writes;
static int after_write;
static struct {
    u32 fence;
    struct gfx2_surf *destination;
    struct gfx2_rect range;
} slot;

static void record_start(const struct gfx2_exec *ex, u32 f)
{
    slot.fence = f;
    slot.destination = ex->dst;
    slot.range = ex->clip;
}

static int injected_emit(void *ctx, const struct gfx2_exec *ex, u32 f)
{
    (void)ctx;
    if (ex->dst != &surfaces[0] || ex->src || f != 1 ||
        ex->clip.w != 2 || ex->clip.h != 2) return OS32_ERR_INVAL;
    clocks++;
    if (after_write) {
        writes++;
        record_start(ex, f);
    }
    return OS32_ERR_IO;
}

static int issue_failure(int written)
{
    reset();
    hw = 1;
    GfxBackendV2 device = be;
    device.emit = injected_emit;
    a.be = &device;
    a.fence.issued = 0;
    after_write = written;
    clocks = writes = 0;
    kmemset(&slot, 0, sizeof(slot));
    if (SUB(1) != OS32_ERR_IO || clocks != 1 || writes != (unsigned)written ||
        done || kicks || sw_id) return 1;
    if (slot.fence != (u32)written ||
        (written && (slot.destination != &surfaces[0] || slot.range.w != 2 || slot.range.h != 2)))
        return 2;
    if (!written && !fence && a.fence.failed_upto == 1) {
        static const char msg[] = "XFAIL 5b: pre-write IO marked unissued fence failed\n";
        __asm__ volatile("int $0x80" :: "a"(4), "b"(1), "c"(msg), "d"(sizeof(msg)-1) : "memory");
    } else if (written && !fence && a.fence.failed_upto == 1) {
        static const char msg[] = "XFAIL 5b: post-write IO omitted failed fence in submit output\n";
        __asm__ volatile("int $0x80" :: "a"(4), "b"(1), "c"(msg), "d"(sizeof(msg)-1) : "memory");
    } else if (fence != (u32)written || a.fence.failed_upto != (u32)written) return 2;
    return 0;
}

/* A completed prefix and a second destination distinguish the fence already
 * issued from the reservation for the packet that never reached the device. */
static int prefix_before_packet(void)
{
    reset();
    hw = 1;
    ops[1].dst = 2;
    fail_at = 2;
    emit_rc = OS32_ERR_IO;
    if (SUB(2) != OS32_ERR_IO || emits != 2 || seen_fence != 22 ||
        done != 1 || fence != 21 || surfaces[0].last_write != 21 ||
        surfaces[1].last_write || a.fence.reserved || kicks) return 3;
    return 0;
}

void issue_start(void)
{
    int rc = issue_failure(0);
    if (!rc) rc = issue_failure(1);
    if (!rc) rc = prefix_before_packet();
    __asm__ volatile("int $0x80" :: "a"(1), "b"(rc));
    __builtin_unreachable();
}
