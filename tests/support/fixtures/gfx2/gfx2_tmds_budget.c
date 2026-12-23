#include "../fail.h"
#include "sys/dev/video/geforce/display/api.h"
#include "sys/dev/video/geforce/foundation.h"
#include "sys/dev/video/geforce/internal.h"
#include "expected_red.h"
#include "kprintf.h"

enum { FP_TG = 0x680848, CR_INDEX = 0x6013d4, CR_OWNER = 0x44, SAVED_OWNER = 3 };
enum path { LEAF, ISSUE, RESTORE };
static struct gf4_state state;
static struct gf_display_context legacy;
static struct gf_foundation foundation;
static struct gf2_chan channel = {.f = &foundation};
static u32 end, now, script_dl, scripts, post_reads, late_mmio, late_owner, late_tail;
static u32 drain_emit_dl, drain_wait_dl;
static int inject, owner_data, encoder_done;

static int clock_us(void *p, u32 *out)
{
    if (scripts && inject == 1) now = end;
    *out = now;
    return 0;
}

static int wait_us(void *p, u32 us)
{
    now += us;
    return 0;
}

static i32 script(void *p, const struct gf4_route *r, u32 khz, u32 dl)
{
    ++scripts;
    script_dl = dl;
    now = end - (inject ? 1u : 100000u);
    return 0;
}

static void record_request(void)
{
    if (now >= end) {
        if (encoder_done) ++late_tail;
        else ++late_mmio;
    }
}

static int read_reg(void *p, u32 bar, u32 reg, u32 width, u32 *value)
{
    record_request();
    if (scripts && !encoder_done && reg == FP_TG) ++post_reads;
    *value = reg == CR_INDEX + 1 ? SAVED_OWNER : 0;
    return 0;
}

static int write_reg(void *p, u32 bar, u32 reg, u32 width, u32 value)
{
    record_request();
    if (scripts && reg == CR_INDEX && value == CR_OWNER) {
        owner_data = 1;
    } else if (owner_data && reg == CR_INDEX + 1) {
        if (value == SAVED_OWNER) {
            if (now >= end) ++late_owner;
            encoder_done = 1;
        }
        owner_data = 0;
    }
    if (scripts && !encoder_done && inject == 2 && reg == FP_TG) now = end;
    return 0;
}

/* Only the selected digital encoder and transaction are under test. The
 * unrelated mode arithmetic, common mode-register rows and DMA are ready. */
void __cdecl kprintf(u8 attr, const char *fmt, ...) {}
i32 gf4_route_check(struct gf4_ctx *c, const struct gf4_route *r) { return 0; }
i32 gf4_surface_check(struct gf4_ctx *c, const struct gf3_surface *s, const struct gf4_mode *m)
{
    return 0;
}
i32 gf4_timing_calc(const struct gf4_mode *m, struct gfinit_mode *image) { return 0; }
i32 gf4_format_calc(const struct gf4_mode *m, const struct gf3_surface *s, struct gfinit_mode *image)
{
    return 0;
}
void gf4_fifo_calc(struct gfinit_mode *image) {}
i32 gf4_pll_calc(const struct gf4_mode *m, const struct gf4_route *r,
                const struct gfinit_mode_saved *s, const struct gfinit_pll_limits *limits,
                struct gfinit_mode *image)
{
    return 0;
}
i32 gf4_pllsel_calc(const struct gf4_head_image h[GF4_HEADS], u32 *out) { *out = 0; return 0; }
int gf_load_state(const struct gfinit_mode *m, void *image, const struct gf_load_io *io) { return 0; }
const struct gf_mode_row gf_mode_rows[1];
int gf_load_row(struct gf_display_context *c, const struct gfinit_mode *m, u32 row)
{
    return GF4_ESTATE;
}
int gf_init_wait(struct gf_init_context *c, u32 us) { return GF4_ESTATE; }
i32 gf4_lut_load(struct gf4_ctx *c, u8 h) { return 0; }
i32 gf4_palette_set(struct gf4_ctx *c, u8 h, u32 first, u32 count, const u8 *rgb)
{ __builtin_trap(); }
i32 gf4_cursor_apply(struct gf4_ctx *c, u8 h, bool visible) { return 0; }
i32 gf4_heads_apply(struct gf4_ctx *c, u32 heads) { return 0; }
i32 gf4_flip_complete(struct gf4_ctx *c, u8 h, u32 dl) { return GF4_ESTATE; }
i32 gf4_analog_load(struct gf4_ctx *c, const struct gf4_route *r, const struct gfinit_mode *m, u32 dl)
{
    return GF4_ESTATE;
}
i32 gf4_tv_load(struct gf4_ctx *c, const struct gf4_route *r, const struct gfinit_mode *m, u32 dl)
{
    return GF4_ESTATE;
}
i32 gf4_analog_dpms(struct gf4_ctx *c, const struct gf4_route *r, enum gf4_dpms dpms, u32 dl)
{
    return GF4_ESTATE;
}
i32 gf4_tv_dpms(struct gf4_ctx *c, const struct gf4_route *r, enum gf4_dpms dpms, u32 dl)
{
    return GF4_ESTATE;
}
static i32 admission(void *owner, bool open) { return 0; }
static i32 failed_tx(void *owner, i32 rc, u32 dl) { return rc; }
int gf2_fence_emit(struct gf2_chan *ch, struct gf2_fence *out, u32 dl)
{
    drain_emit_dl = dl;
    *out = (struct gf2_fence){0};
    return 0;
}
int gf2_fence_wait(struct gf2_chan *ch, struct gf2_fence fence, u32 dl)
{
    drain_wait_dl = dl;
    return 0;
}
i32 gf_vram_views_close(struct gf2_chan *ch) { return 0; }
int gf_irq_enable(struct gf_foundation *f, bool fifo, bool graph, unsigned heads) { return 0; }
int gf_vram_match(struct gf2_chan *ch, const void *owner, u32 id, u32 gen,
                  u32 off, u32 bytes, struct gf_vram_reservation *out)
{
    return 0;
}

static int trial(enum path path, u32 deadline, int fault)
{
    static const struct gf4_exec_ops ops = {.tmds_script = script};
    static const struct gf4_links links = {.admission = admission, .failed = failed_tx};
    static const struct gf4_route route = {.type = GF4_TMDS, .or_mask = 1};
    static const struct gf4_mode mode = {.id = 5, .t = {1000, 10, 11, 12, 13, 10, 11, 12, 13}};
    static const struct gf3_surface front = {.reservation_id = 3, .generation = 2, .bytes = 4096};
    struct gf4_ctx ctx = {.state = &state, .ch = &channel, .ready = 1, .exec = &ops,
                         .deadline = deadline, .legacy = &legacy, .links = &links,
                         .accepting = 1, .reusable = 1, .limits_valid = {1}};
    state = (struct gf4_state){.nmodes = 1};
    state.modes[0] = mode;
    foundation.io.read = read_reg;
    foundation.io.write = write_reg;
    foundation.io.timing.clock_us = clock_us;
    foundation.io.timing.wait_us = wait_us;
    end = deadline;
    now = deadline - 150000;
    inject = fault;
    scripts = post_reads = late_mmio = late_owner = late_tail = drain_emit_dl = drain_wait_dl = 0;
    owner_data = encoder_done = 0;
    int rc;
    if (path == ISSUE) {
        rc = gf4_set_mode(&ctx, &route, mode.id, &front, NULL, deadline);
    } else if (path == RESTORE) {
        struct gf4_saved saved = {.version = GF4_SAVED_VERSION, .size = sizeof(saved)};
        saved.head[0] = (struct gf4_head_image){.enabled = 1, .route = route, .mode = mode,
                                               .front = front, .dpms = GF4_ON};
        rc = gf4_display_restore(&ctx, &saved, deadline);
    } else {
        state.head[0].mode = mode;
        struct gfinit_mode prepared = {0};
        rc = gf4_tmds_load(&ctx, &route, &prepared, deadline);
    }
    if (scripts != 1 || script_dl != deadline ||
        (path != LEAF && (drain_emit_dl != deadline || drain_wait_dl != deadline))) FAIL("original GF deadline");
    if (!fault) {
        if (rc || post_reads != 1 || late_mmio || late_tail) FAIL("probe exit 2");
        return 0;
    }
    if (rc == GF4_ETIME && ctx.deadline == end && !late_mmio && !late_tail) return 0;
    if (rc || ctx.deadline != (fault == 1 ? end : end - 1) + GF2_TIMEOUT_US ||
        post_reads != 1 || late_mmio != (fault == 1 ? 5u : 2u)) FAIL("late post-script MMIO");
    if (late_owner != 1 || (path != LEAF && !late_tail)) FAIL("late owner restore");
    if (path == LEAF) EXPECTED_RED("K1b TMDS leaf: renewed deadline and late MMIO/owner requests");
    if (path == ISSUE) EXPECTED_RED("K1b TMDS issue: original deadline reaches script but late MMIO/owner follows");
    if (path == RESTORE) EXPECTED_RED("K1b TMDS restore: original deadline reaches script but late MMIO/owner follows");
    return 0;
}

void _start(void)
{
    int rc = 0;
    for (enum path path = LEAF; !rc && path <= RESTORE; ++path)
        for (int fault = 0; !rc && fault < 3; ++fault)
            rc = trial(path, 250000 + path * 375000, fault);
    __asm__ volatile("int $0x80" :: "a"(1), "b"(rc));
    __builtin_unreachable();
}
