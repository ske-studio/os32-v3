#include "gfx2_fence.c"
#include "extended.h"

/* This video-only fixture traps a misrouted 2D dispatch. */
int gfx2_ext_2d(const struct gfx2_ext_caller *c, struct gfx2_adapter *a, const GFX2_ExtHeader *cmd)
{ __builtin_trap(); }
#include "expected_red.h"
#include "mpeg_block_input.h"
#include "wm_endpoint.h"

static struct mpeg_block_input request;
static u32 copy_origin, header_reads, other_reads;
static u8 fields[2], chroma[2];
static u32 lost_gen, lost_backing, observed_reader;

struct gfx2_adapter *gfx2_active(void) { __builtin_trap(); }
int ring3_call_from_user(void) { return 0; }

int caller_access_get_user(struct caller_access *out)
{
    *out = (struct caller_access){.origin = CALLER_USER, .owner = 11, .app_id = 1};
    return 1;
}

int copy_caller_bytes(const struct caller_access *c, const void *src, void *dst, u32 size)
{
    if (c->origin != copy_origin || (copy_origin == CALLER_TRUSTED ? !wm_identity(c) :
        c->owner != 11) || src != &request.header || size != sizeof(request.header)) {
        other_reads++;
        return 0;
    }
    header_reads++;
    *(GFX2_ExtHeader *)dst = request.header;
    return 1;
}

int copy_to_caller(const struct caller_access *c, void *dst, const void *src, u32 size)
{
    return wm_table_copy(c, dst, src, size);
}

static int observe_stop(void *ctx)
{
    lost_gen = adapter.gen;
    lost_backing = gfx2_surfs[0].state;
    observed_reader = gfx2_surfs[0].last_read;
    return stop(ctx);
}

static struct gfx2_surf *shared_plane(void)
{
    reset();
    struct gfx2_surf *plane = &gfx2_surfs[0];
    fields[0] = 17;
    fields[1] = 93;
    chroma[0] = 61;
    chroma[1] = 71;
    *plane = (struct gfx2_surf){.sid = 1024, .gen = 1, .kva = fields, .w = 1, .h = 2,
        .pitch = 1, .bytes = 2, .fmt = GFX2_FMT_INDEX8, .pool = GFX2_POOL_SYSMEM,
        .state = GFX2_ST_IDLE, .last_write = 3, .last_read = 5};
    for (u32 i = 1; i < 3; i++)
        gfx2_surfs[i] = (struct gfx2_surf){.sid = 1024 + i, .gen = 1, .kva = &chroma[i-1],
            .w = 1, .h = 1, .pitch = 1, .bytes = 1, .fmt = GFX2_FMT_INDEX8,
            .pool = GFX2_POOL_SYSMEM, .state = GFX2_ST_IDLE};
    adapter.fence.issued = 5;
    adapter.flags = GFX2_AF_ACTIVE;
    return plane;
}

static int mpeg_wait(void)
{
    if (open_wm()) return 3;
    const u32 origins[] = {CALLER_USER, CALLER_TRUSTED};
    for (u32 i = 0; i < 2; i++) {
        struct gfx2_surf *s = shared_plane();
        const u32 frame[] = {s->sid, gfx2_surfs[1].sid, gfx2_surfs[2].sid};
        for (u32 p = 0; p < 3; p++)
            gfx2_surfs[p].owner = origins[i] == CALLER_USER ? 11 : LEDGER_OWNER_GSHELL;
        request = mpeg_zero(frame, frame, 1, 2);
        request.picture = 1; /* Top destination field, bottom reference field. */
        request.dct = 1;
        request.pred = 2;
        request.tap[0][0].parity = 1;
        copy_origin = origins[i];
        header_reads = other_reads = 0;
        wait_rc = OS32_ERR_IO;
        /* 4b: register the consumer and observe resolver R/W for this single
         * shared backing, then stop_lost with the original a/ag/backing and
         * puts of the acquired src then dst on IO. No consumer exists today. */
        if (extension_call(copy_origin, adapter.index, adapter.gen, &request.header) != OS32_ERR_INVAL ||
            header_reads != 1 || other_reads || wait_count || state_calls || stops ||
            s->last_write != 3 || s->last_read != 5 || adapter.gen != 7 ||
            fields[0] != 17 || fields[1] != 93 || chroma[0] != 61 || chroma[1] != 71) return 3;
    }
    EXPECTED_RED("4b: USER and WM reject shared backing request before resolver or stop notification");

    struct gfx2_surf *plane = shared_plane();
    if (gfx2_cpu_begin(plane, GFX2_CPU_R | GFX2_CPU_W, 70) ||
        wait_count != 2 || waits[0] != 3 || waits[1] != 5 || wait_dl != 70 ||
        fields[1] != 93 || plane->last_write || plane->last_read) return 1;

    plane = shared_plane();
    GfxBackendV2 device = be;
    device.stop = observe_stop;
    adapter.be = &device;
    wait_rc = OS32_ERR_IO;
    if (gfx2_cpu_begin(plane, GFX2_CPU_R | GFX2_CPU_W, 70) != OS32_ERR_IO ||
        wait_count != 1 || waits[0] != 3 || wait_dl != 70 ||
        plane->state != GFX2_ST_LOST || adapter.gen != 8 || stops != 1 || policies != 1 ||
        lost_gen != 8 || lost_backing != GFX2_ST_LOST || observed_reader != 5 ||
        plane->last_read != 5 || fields[0] != 17 || fields[1] != 93 || chroma[0] != 61 || chroma[1] != 71) return 2;
    return 0;
}

void mpeg_wait_start(void)
{
    __asm__ volatile("int $0x80" :: "a"(1), "b"(mpeg_wait()));
    __builtin_unreachable();
}
