/* Reuse the physical four-plane rows and batch observations. */
#define _start pc98_pixels_entry
#include "gfx2_pc98_pixels.c"
#undef _start
#include "gfx2_sw.h"

static u32 adapter, generation, first_fence, emits, kicks, waits;
static int check_rc, emit_rc;
static GFX2_Op first;

static int model_check(void *ctx, const struct gfx2_exec *ex)
{
    return ex->op->fg.v == first.fg.v ? 0 : check_rc;
}

static int model_emit(void *ctx, const struct gfx2_exec *ex, u32 f)
{
    ++emits;
    return emit_rc;
}

static int model_kick(void *ctx) { ++kicks; return 0; }
static int model_wait(void *ctx, u32 f, u32 dl) { ++waits; return 0; }

static void query(const GFX2_Op *op, int expected_rc, u32 expected_how)
{
    u32 how = ~0u, allocs = page_allocs, before = emits, flushed = kicks, waited = waits;
    u32 heap_before = heap_allocs;
    struct gfx2_binding *b = &gfx2_active()->head[0].binding;
    static u8 dirty[GFX_PLANE_SZ];
    kmemcpy(dirty, b->dirty, sizeof(dirty));
    if (gfx2_check_actual(adapter, generation, op, &how) != expected_rc ||
        how != (expected_rc ? ~0u : expected_how) || emits != before || kicks != flushed ||
        waits != waited || allocs != page_allocs || heap_allocs != heap_before ||
        memcmp(dirty, b->dirty, sizeof(dirty)))
        pc98_host_exit(30);
}

static void reject(GFX2_Op last, int rc, int query_rc)
{
    GFX2_Op ops[] = {first, last};
    u32 done = 99, fence = 99;
    struct gfx2_adapter *a = gfx2_active();
    int lookup;
    struct gfx2_surf *s = gfx2_surf_get(first.dst, spaces[owner].owner, &lookup);
    if (!s) pc98_host_exit(31);
    struct gfx2_surf saved = *s;
    struct gfx2_fence_st prior = a->fence;
    query(&last, query_rc, GFX2_HOW_NOSUPPORT);
    if (gfx2_submit(adapter, ops, 2, generation, &done, &fence) != rc || done ||
        fence != first_fence || emits != 1 || kicks != 1 || a->state != GFX2_AD_OK ||
        a->gen != generation || memcmp(s, &saved, sizeof(saved)) ||
        memcmp(&prior, &a->fence, sizeof(prior))) pc98_host_exit(31);
}

static u32 surface_id(void)
{
    u32 sid;
    if (gfx2_surface_create(adapter, 2, 2, GFX2_FMT_INDEX8, GFX2_POOL_SYSMEM,
                            GFX2_USE_RENDER2D, &sid)) pc98_host_exit(32);
    return sid;
}

static void patterns(u32 dst)
{
    u32 done, fence;
    u8 mono[8] = {0xff}, pixels[2] = {0};
    GFX2_Op set = {.op=GFX2_OP_SET_PATTERN, .data=(u32)mono, .fg.v=7};
    GFX2_Op fill = {.op=GFX2_OP_FILL, .dst=dst, .dw=1, .dh=1, .flags=GFX2_F_PAT,
                    .rop=GFX2_ROP_PATCOPY};
    GFX2_Op ops[] = {set, fill, set, fill};
    ops[2].fg.v = 9; ops[3].dx = 1;
    query(&set, 0, GFX2_HOW_SW);
    if (gfx2_submit(adapter, &set, 1, generation, &done, &fence) || done != 1)
        pc98_host_exit(33);
    query(&fill, OS32_ERR_INVAL, 0);
    if (gfx2_submit(adapter, ops, 4, generation, &done, &fence) || done != 4)
        pc98_host_exit(33);
    GFX2_Op get = {.op=GFX2_OP_READBACK, .src=dst, .sw=2, .sh=1, .pitch=2, .data=(u32)pixels};
    if (gfx2_submit(adapter, &get, 1, generation, &done, &fence) ||
        pixels[0] != 7 || pixels[1] != 9) pc98_host_exit(33);
    query(&set, 0, GFX2_HOW_SW);
    if (gfx2_submit(adapter, &fill, 1, generation, &done, &fence) != OS32_ERR_INVAL ||
        done || fence != first_fence) pc98_host_exit(33);
    GFX2_Op *user_get = (GFX2_Op *)user_ok;
    *user_get = get;
    user_get->sh = 2;
    user_get->data = (u32)(user_ok + sizeof(user_ok) - 2);
    u32 *outputs = (u32 *)(user_ok + sizeof(get));
    ring3_in_syscall = 1;
    query(user_get, OS32_ERR_INVAL, 0);
    if (gfx2_submit(adapter, user_get, 1, generation, outputs, outputs+1) != OS32_ERR_INVAL ||
        outputs[0] || outputs[1] != first_fence) pc98_host_exit(33);
    ring3_in_syscall = 0;
}

void _start(void)
{
    u32 draw, done, fence;
    pc98_base_init();
    if (gfx_enter_for(owner, 1, &adapter, &generation) ||
        gfx2_screen_surface(adapter, 0, GFX2_ROLE_DRAW, &draw)) pc98_host_exit(32);
    check_batch(adapter, generation, draw);
    struct gfx2_adapter *a = gfx2_active();
    GfxBackendV2 backend = *a->be;
    backend.check = model_check; backend.emit = model_emit;
    backend.kick = model_kick; backend.fence_wait = model_wait;
    a->be = &backend;
    first = (GFX2_Op){.op=GFX2_OP_FILL, .dst=surface_id(), .dw=1, .dh=1,
                      .fg.v=1, .rop=GFX2_ROP_PATCOPY};
    query(&first, 0, GFX2_HOW_HW);
    if (gfx2_submit(adapter, &first, 1, generation, &done, &first_fence) ||
        done != 1 || !first_fence) pc98_host_exit(32);

    GFX2_Op last = first;
    last.src = first.dst;
    reject(last, OS32_ERR_INVAL, OS32_ERR_INVAL);
    last.src = 0;
    res_owner_set(APP_ID_MIN);
    last.dst = surface_id();
    res_owner_set(APP_ID_SHELL);
    reject(last, OS32_ERR_BUSY, OS32_ERR_BUSY);
    last.dst = surface_id();
    if (gfx2_surface_free(last.dst)) pc98_host_exit(32);
    reject(last, OS32_ERR_STALE, OS32_ERR_STALE);
    last.dst = first.dst; last.fg.v = 17;
    int errors[] = {OS32_ERR_INVAL, OS32_ERR_NOSPC, OS32_ERR_IO};
    for (unsigned i = 0; i < sizeof(errors) / sizeof(errors[0]); ++i) {
        check_rc = errors[i];
        reject(last, check_rc, check_rc);
    }
    check_rc = OS32_ERR_NOSYS;
    struct gfx2_alias_desc desc = {.adapter=adapter, .role=GFX2_ROLE_CLIENT, .w=2, .h=2,
        .pool=GFX2_POOL_VRAM, .fmt=GFX2_FMT_INDEX8, .pitch=2, .bytes=4};
    struct gfx2_surf *hidden;
    if (gfx2_surf_alias(a, &desc, &hidden)) pc98_host_exit(32);
    last.dst = hidden->sid;
    reject(last, OS32_ERR_NOSYS, 0);
    last.dst = first.dst;
    query(&last, 0, GFX2_HOW_SW);
    if (gfx2_submit(adapter, &last, 1, generation, &done, &fence) ||
        done != 1 || fence != first_fence || emits != 1) pc98_host_exit(31);
    patterns(first.dst);

    emit_rc = OS32_ERR_IO;
    if (gfx2_submit(adapter, &first, 1, generation, &done, &fence) != OS32_ERR_IO ||
        a->state == GFX2_AD_OK) pc98_host_exit(34);
    generation = a->gen;
    query(&first, OS32_ERR_IO, 0);
    if (gfx2_submit(adapter, NULL, 0, generation, &done, &fence) ||
        done || fence != first_fence) pc98_host_exit(34);
    pc98_host_exit(0);
}
