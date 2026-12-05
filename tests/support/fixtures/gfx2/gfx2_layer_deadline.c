#include "gfx2_gf_flip.c"

static u32 now;
static unsigned ticks, recovery_calls;
static u32 issued_end, recovery_end;

/* Observe the deadline on the product flip-to-completion edge. On the base
 * only, substitute the original end to exercise the future recovery path. */
int __real_gf4_flip_complete(struct gf4_ctx *, u8, u32);
int __wrap_gf4_flip_complete(struct gf4_ctx *c, u8 head, u32 dl)
{
    recovery_calls++;
    recovery_end = dl;
    if (dl == now + GF3_TIMEOUT_US && dl != issued_end) {
        static const char msg[] = "XFAIL 5f: flip recovery regenerated the device deadline\n";
        __asm__ volatile("int $0x80" :: "a"(4), "b"(1), "c"(msg), "d"(sizeof(msg)-1) : "memory");
        dl = issued_end;
    }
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
    if (budget == U32_MAX) {
        static const char msg[] = "XFAIL 5f: GF flip budget exceeds signed clock half-period\n";
        __asm__ volatile("int $0x80" :: "a"(4), "b"(1), "c"(msg), "d"(sizeof(msg)-1) : "memory");
    } else if (budget != 0x7fffffff) return 1;
    /* Recover immediately with a positive, signed-clock-safe remaining interval. */
    u32 retired = 0;
    issued_end = now + 0x7fffffffu;
    read_rc = 0;
    if (gf_v2_flip_done(&backend, 0, &retired) || recovery_calls != 1 ||
        (recovery_end != issued_end && recovery_end != U32_MAX - 2 + GF3_TIMEOUT_US) ||
        retired != 1024 || ticks != 1 || now != 1) return 2;

    /* A distinct flip has eight microseconds from issue. Recover at its
     * original end across wrap; no extra tick or retirement is allowed. */
    now = U32_MAX - 2;
    issued_end = now + 8;
    target.gpu_off += 4096;
    read_rc = GF2_EIO;
    if (gf_v2_flip(&backend, 0, &target, 0, 8) != OS32_ERR_AGAIN) return 2;
    read_rc = 0;
    now = issued_end;
    retired = 99;
    if (gf_v2_flip_done(&backend, 0, &retired) != OS32_ERR_BUSY ||
        recovery_calls != 2 || ticks != 1 || retired != 99 ||
        (recovery_end != issued_end && recovery_end != now + GF3_TIMEOUT_US)) return 2;
    return 0;
}

void deadline_start(void)
{
    __asm__ volatile("int $0x80" :: "a"(1), "b"(long_flip()));
    __builtin_unreachable();
}
