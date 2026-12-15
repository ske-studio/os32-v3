#include "gfx2_gf_flip.c"


static u32 now;
static unsigned ticks, issues;
static u32 issued_end, last_delay;

int __real_gf4_flip(struct gf4_ctx *, u8, const struct gf3_surface *, bool, u32);
int __wrap_gf4_flip(struct gf4_ctx *c, u8 head, const struct gf3_surface *front,
                    bool sync, u32 dl)
{
    issues++;
    issued_end = dl;
    return __real_gf4_flip(c, head, front, sync, dl);
}

static int read_scan(void *p, u32 bar, u32 off, u32 width, u32 *v)
{
    if (width != 1) return read_base(p, bar, off, width, v);
    *v = 8; /* retrace */
    return 0;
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
    last_delay = delay;
    now = issued_end - (ticks == 1 ? 2 : 1);
    vblank++;
    return 0;
}

struct gfx2_surf gfx2_surfs[GFX2_MAX_SURFACES];
static const GfxBackendV2 hal_ops = {.flip = gf_v2_flip, .flip_done = gf_v2_flip_done};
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
    foundation.io.read = read_scan;
    foundation.io.write = write_base;
    foundation.io.timing.clock_us = read_clock;
    foundation.io.timing.wait_us = advance;
    state.head[0].enabled = true;
    backend.head[0].scan_sid = 1024;
    backend.node[0].value = (struct gf_vram_reservation){
        .owner = &target, .reservation_id = 2, .generation = 1
    };
    target.usage = GFX2_USE_SCANOUT;
    const u32 ms[] = {2147483, 2147484, 4294968, U32_MAX, 1};
    const u32 us[] = {2147483000, 2147483647, 2147483647, 2147483647, 1000};
    for (unsigned i = 0; i < 5; ++i) {
        now = i == 4 ? 0xffffff00u : 0;
        u32 expected = now + us[i];
        ticks = 0;
        target.gpu_off += 4096;
        int rc = gfx2_flip(0, 0, target.sid, GFX2_FLIP_VBLANK, ms[i]);
        if (budget != us[i] || issued_end != expected || issues != i + 1) return 1;
        /* Final wait starts two microseconds before the original end. */
        if (rc || ticks != 2 || last_delay != 2 || writes != i + 1 ||
            ctx.hold[0].pending || state.head[0].front.off != target.gpu_off) return 2;
    }
    u32 seen;
    if (issued_end != 744 || now != 743 ||
        gf4_vblank_wait(&ctx, 0, vblank - 1, issued_end, &seen)) return 2;
    now = 744;
    if (gf4_vblank_wait(&ctx, 0, vblank - 1, issued_end, &seen) != GF4_ETIME) return 2;
    return 0;
}

void deadline_start(void)
{
    __asm__ volatile("int $0x80" :: "a"(1), "b"(long_flip()));
    __builtin_unreachable();
}

struct gfx2_surf *gfx2_find_alias(u32 a, u32 h, u32 role) { return NULL; }
