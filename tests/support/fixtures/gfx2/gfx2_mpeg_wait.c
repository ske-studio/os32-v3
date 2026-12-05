#include <stdbool.h>
#include "gfx2_fence.c"

/* Pending 4b consumer registration. Drive its stop callback from the real HAL
 * stop edge, keeping the identities acquired before the generation changed. */
struct held_frame {
    u32 adapter_id, generation;
    struct gfx2_surf *backing;
};
static struct held_frame held[2];
static unsigned stop_notifications, put_count, puts[3];
static bool stopped;

static void put(unsigned index)
{
    if (put_count < 3) puts[put_count] = index;
    put_count++;
}

static int consumer_stop(void *ctx)
{
    if (adapter.state != GFX2_AD_LOST || held[0].generation + 1 != adapter.gen ||
        held[0].adapter_id != adapter.index || held[0].backing->state != GFX2_ST_LOST)
        return OS32_ERR_IO;
    stop_notifications++;
    stopped = true;
    put(1); /* src */
    put(0); /* dst */
    return stop(ctx);
}

/* Shared field backing requires both dependencies. A writer fault must stop the
 * real CPU-begin path before it asks the device about the reader. */
static int mpeg_wait(void)
{
    struct gfx2_surf *plane = &gfx2_surfs[0];
    u8 fields[2] = {17, 93};
    reset();
    plane->kva = fields;
    plane->last_write = 3;
    plane->last_read = 5;
    if (gfx2_cpu_begin(plane, GFX2_CPU_R | GFX2_CPU_W, 70) ||
        wait_count != 2 || waits[0] != 3 || waits[1] != 5 ||
        plane->kva[1] != 93 || plane->last_write || plane->last_read) return 1;
    reset();
    plane->kva = fields;
    plane->last_write = 3;
    plane->last_read = 5;
    adapter.fence.issued = 5;
    held[0] = (struct held_frame){adapter.index, adapter.gen, plane};
    held[1] = (struct held_frame){adapter.index, adapter.gen, &gfx2_surfs[1]};
    GfxBackendV2 device = be;
    device.stop = consumer_stop;
    adapter.be = &device;
    wait_rc = OS32_ERR_IO;
    if (gfx2_cpu_begin(plane, GFX2_CPU_R | GFX2_CPU_W, 70) != OS32_ERR_IO ||
        wait_count != 1 || waits[0] != 3 || plane->state != GFX2_ST_LOST ||
        adapter.gen != 8 || stops != 1 || policies != 1 ||
        plane->last_read != 5 || fields[0] != 17 || fields[1] != 93) return 2;
    if (!stopped || stop_notifications != 1 || put_count != 2 ||
        puts[0] != 1 || puts[1] != 0) return 3;
    return 0;
}

void mpeg_wait_start(void)
{
    __asm__ volatile("int $0x80" :: "a"(1), "b"(mpeg_wait()));
    __builtin_unreachable();
}
