#include "gfx2_gf_flip.c"
#include "expected_red.h"

static u32 now;
static unsigned ticks, issues, recovery_calls;
static u32 issued_end, recovery_end;

int __real_gf4_flip(struct gf4_ctx *, u8, const struct gf3_surface *, bool, u32);
int __wrap_gf4_flip(struct gf4_ctx *c, u8 head, const struct gf3_surface *front,
                    bool sync, u32 dl)
{
    issues++;
    issued_end = dl;
    return __real_gf4_flip(c, head, front, sync, dl);
}

int __real_gf4_flip_complete(struct gf4_ctx *, u8, u32);
int __wrap_gf4_flip_complete(struct gf4_ctx *c, u8 head, u32 dl)
{
    recovery_calls++;
    recovery_end = dl;
    return __real_gf4_flip_complete(c, head, dl);
}

static int read_clock(void *unused, u32 *value)
{
    (void)unused;
    *value = now;
    return 0;
}

static int advance(void *unused, u32 delay)
{
    (void)unused;
    if (!delay || ++ticks > 2) return GF4_ESTATE;
    now += 4;
    vblank++;
    return 0;
}

struct gfx2_surf gfx2_surfs[GFX2_MAX_SURFACES];
static const GfxBackendV2 hal_ops = {.flip = gf_v2_flip};
static struct gfx2_adapter hal = {.be=&hal_ops, .ctx=&backend, .heads=1,
    .flags=GFX2_AF_ACTIVE, .head={{.scan_sid=1024}}};
static u32 budget;
struct gfx2_adapter *gfx2_adapter_get(u32 id) { return id ? NULL : &hal; }
int gfx2_caller_get(struct gfx2_caller *caller) { caller->app_id = 1; caller->owner = 1; return 0; }
i32 gfx_screen_owner(void) { return 1; }
int appslot_gui_present_ok(void) { return 1; }
struct gfx2_surf *gfx2_surf_get(u32 sid, u32 owner, int *rc)
{
    *rc = OS32_ERR_INVAL;
    return sid == target.sid && owner == 1 ? &target : NULL;
}
int gfx2_surf_quiesce(struct gfx2_surf *s, u32 dl) { budget = dl; return 0; }
void gfx2_scan_ref_get(struct gfx2_surf *s) { s->scan_ref++; }
void gfx2_scan_ref_put(struct gfx2_surf *s) { s->scan_ref--; }
void gfx2_scan_ref_swap(struct gfx2_adapter *a, u32 h, struct gfx2_surf *s) {}
void gfx_policy_scan_changed(void) {}

static int long_flip(void)
{
    foundation.running = true;
    foundation.wanted_heads = 1;
    foundation.io.read = read_base;
    foundation.io.write = write_base;
    foundation.io.timing.clock_us = read_clock;
    foundation.io.timing.wait_us = advance;
    state.head[0].enabled = true;
    backend.head[0].scan_sid = 1024;
    backend.node[0].value = (struct gf_vram_reservation){
        .owner = &target, .reservation_id = 2, .generation = 1
    };
    target.usage = GFX2_USE_SCANOUT;
    now = U32_MAX - 2;
    read_rc = GF2_EIO;
    if (gfx2_flip(0, 0, target.sid, 0, U32_MAX) != OS32_ERR_AGAIN ||
        writes != 1 || target.scan_ref != 1 || !ctx.hold[0].pending) return 1;
    if (budget != U32_MAX || issued_end != now + U32_MAX ||
        issues != 1 || ticks || recovery_calls) return 1;
    EXPECTED_RED("5f: GF flip budget exceeds signed clock half-period");

    u32 retired = 0;
    const u32 recovery_start = now;
    read_rc = 0;
    if (gf_v2_flip_done(&backend, 0, &retired) || recovery_calls != 1 ||
        recovery_end != recovery_start + GF3_TIMEOUT_US || recovery_end == issued_end ||
        retired != 1024 || ticks != 1 || now != 1 ||
        ctx.hold[0].pending || backend.head[0].pend_sid) return 2;
    EXPECTED_RED("5f: flip recovery regenerated the device deadline");

    /* Use a real issue and pass its observed deadline unchanged to the leaf
     * to isolate signed wrap comparison from HAL's deadline regeneration. */
    now = U32_MAX - 2;
    target.gpu_off += 4096;
    read_rc = GF2_EIO;
    if (gf_v2_flip(&backend, 0, &target, 0, 8) != OS32_ERR_AGAIN ||
        issues != 2 || issued_end != 5 || writes != 2) return 2;
    read_rc = 0;
    if (__real_gf4_flip_complete(&ctx, 0, issued_end) ||
        ticks != 2 || now != 1 || ctx.hold[0].pending ||
        state.head[0].front.off != target.gpu_off) return 2;
    if (gf_v2_flip_done(&backend, 0, &retired) || retired != target.sid) return 2;

    now = U32_MAX - 2;
    target.gpu_off += 4096;
    read_rc = GF2_EIO;
    if (gf_v2_flip(&backend, 0, &target, 0, 8) != OS32_ERR_AGAIN ||
        issues != 3 || issued_end != 5 || writes != 3) return 2;
    read_rc = 0;
    now = issued_end;
    if (__real_gf4_flip_complete(&ctx, 0, issued_end) != GF4_ETIME ||
        ticks != 2 || !ctx.hold[0].pending || state.head[0].front.off == target.gpu_off) return 2;
    return 0;
}

void deadline_start(void)
{
    __asm__ volatile("int $0x80" :: "a"(1), "b"(long_flip()));
    __builtin_unreachable();
}

struct gfx2_surf *gfx2_find_alias(u32 a, u32 h, u32 role) { return NULL; }
