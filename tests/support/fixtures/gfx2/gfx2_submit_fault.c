#define _start backing_fixture_entry
#include "gfx2_backing.c"
#undef _start
#include "os32_gfx2_ext2d.h"

static u8 pixel[3], output;
static int software, emits, kicks, waits, emit_error, fence_error, kick_error, wait_error;
static u32 completed;
static GFX2_Op pending;
static const GFX2_Op fill = {.op = GFX2_OP_FILL, .dst = 1, .dw = 1, .dh = 1,
                             .fg.v = 0x72, .rop = GFX2_ROP_PATCOPY};
static const GFX2_Op copy = {.op = GFX2_OP_COPY, .src = 1, .dst = 2,
                             .sw = 1, .sh = 1, .dw = 1, .dh = 1, .rop = GFX2_ROP_SRCCOPY};

static int check(void *ctx, const struct gfx2_exec *ex)
{
    return ex->op->op == GFX2_OP_READBACK || (software && ex->op->dst != 3) ? OS32_ERR_NOSYS : 0;
}

static int emit(void *ctx, const struct gfx2_exec *ex, u32 f)
{
    emits++;
    if (emits == 2 && emit_error) {
        if (emit_error == OS32_ERR_IO) pixel[0] = 0xee; /* incomplete write */
        return emit_error;
    }
    pending = *ex->op;
    return 0;
}

static int fence_emit(void *ctx, u32 f, u32 dl) { return f == 2 ? fence_error : 0; }
static int kick(void *ctx) { kicks++; return kick_error; }
static int state(void *ctx, u32 *done, u32 *failed)
{
    *done = completed;
    *failed = 0;
    return 0;
}

static int wait(void *ctx, u32 f, u32 dl)
{
    waits++;
    if (wait_error) return wait_error;
    pixel[pending.dst - 1] = pending.op == GFX2_OP_COPY ? pixel[pending.src - 1] : pending.fg.v;
    completed = f;
    return 0;
}

static struct gfx2_adapter *setup(void)
{
    static const GfxBackendV2 backend = {.check = check, .emit = emit, .kick = kick,
        .fence_emit = fence_emit, .fence_state = state, .fence_wait = wait, .stop = stop};
    struct gfx2_adapter *a = &gfx2_adapters[0];
    *a = (struct gfx2_adapter){.flags = GFX2_AF_ACTIVE, .gen = 1, .be = &backend, .v1 = &v1};
    software = emits = kicks = waits = emit_error = fence_error = kick_error = wait_error = 0;
    completed = 0;
    for (u32 i = 1; i <= 3; i++) {
        pixel[i - 1] = 0x31;
        gfx2_surfs[i] = (struct gfx2_surf){.sid = i, .owner = app.owner, .state = GFX2_ST_IDLE,
            .w = 1, .h = 1, .pitch = 1, .bytes = 1, .fmt = GFX2_FMT_INDEX8,
            .pool = GFX2_POOL_SYSMEM, .kva = &pixel[i - 1]};
    }
    return a;
}

static int prefix(int error, int fence_rc, int tail)
{
    struct gfx2_adapter *a = setup();
    GFX2_Op ops[] = {fill, fill, fill};
    u32 done, f, c, failed;
    output = 0xac;
    ops[2] = (GFX2_Op){.op = GFX2_OP_READBACK, .src = 3, .sw = 1, .sh = 1,
                       .data = (uptr)&output, .pitch = 1};
    emit_error = error;
    fence_error = fence_rc;
    kick_error = tail;
    int rc = gfx2_submit(0, ops, 3, a->gen, &done, &f);
    if (done != 1 || f != 1 || emits != 2 || output != 0xac) return 1;
    if (gfx2_fence_query(0, &c, &failed) || c) return 2;
    if (error == OS32_ERR_NOSYS || error == OS32_ERR_INVAL) {
        if (!tail)
            return rc == error && !failed && kicks == 1 && a->state == GFX2_AD_OK &&
                   !a->fence.reserved ? 0 : 3;
        if (rc != OS32_ERR_IO || kicks != 1) return 4;
        if (failed != f || gfx2_fence_wait(0, f, 1) != OS32_ERR_STALE) return 5;
    } else if (rc != OS32_ERR_IO || kicks || failed != 2) return 2;
    return a->state == GFX2_AD_LOST ? 0 : 2;
}

static int dependency(int write, int fault)
{
    struct gfx2_adapter *a = setup();
    GFX2_Op ops[] = {fill, fill};
    u32 done, f;
    if (gfx2_submit(0, write ? &copy : &fill, 1, a->gen, &done, &f) ||
        done != 1 || f != 1 || emits != 1) return 6;
    software = 1;
    output = 0xac;
    if (!write) ops[0] = (GFX2_Op){.op = GFX2_OP_READBACK, .src = 1, .sw = 1, .sh = 1,
                                    .data = (uptr)&output, .pitch = 1};
    ops[1].dst = 3;
    wait_error = fault;
    int rc = gfx2_submit(0, ops, 2, a->gen, &done, &f);
    if (!fault) {
        if (write)
            return !rc && done == 2 && waits == 1 && pixel[1] == 0x31 &&
                   pixel[0] == fill.fg.v ? 0 : 7;
        return !rc && done == 2 && waits == 1 && output == fill.fg.v ? 0 : 6;
    }
    if (rc != OS32_ERR_IO || done || emits != 1 || waits != 1 || output != 0xac ||
        pixel[0] != 0x31 || a->state != GFX2_AD_LOST) return 8;
    /* Source of the failed HW copy still carries the failed read dependency. */
    if (write) {
        gfx2_adapter_recovered(a);
        u32 gen = a->gen;
        rc = gfx2_submit(0, ops, 2, gen, &done, &f);
        if (rc != OS32_ERR_STALE || done || emits != 1 || waits != 1 ||
            pixel[0] != 0x31 || a->state != GFX2_AD_OK || a->gen != gen) return 9;
    }
    return 0;
}

/* D5 §2.1. Observe front, pending DRAW and dirty bits independently. */
static int direct_batch(void)
{
    struct gfx2_adapter *a = setup();
    a->heads = 1;
    a->head[0].scan_sid = 1;
    struct gfx2_binding *b = &a->head[0].binding;
    b->alias = &gfx2_surfs[2];
    b->alias->role = GFX2_ROLE_DRAW;
    u8 dirty = 0x40, draw[3] = {0, 71, 0}, readback[3] = {0};
    b->dirty = &dirty;
    b->alias->kva = draw;
    for (int i = 1; i <= 2; ++i)
        gfx2_surfs[i].w = gfx2_surfs[i].pitch = gfx2_surfs[i].bytes = 3;
    GFX2_Op ops[] = {fill, fill, fill};
    ops[1].dst = 2;
    ops[1].dx = 1;
    ops[2].dx = 2;
    u32 done, f, how;
    if (gfx2_check_actual(0, 1, &ops[0], &how) != OS32_ERR_BUSY) return 10;
    if (gfx2_submit(0, ops, 3, 1, &done, &f) != OS32_ERR_BUSY || done || emits) return 10;
    GFX2_Op read = {.op=GFX2_OP_READBACK,.src=1,.sw=3,.sh=1,.pitch=3,.data=(uptr)readback};
    if (gfx2_submit(0, &read, 1, 1, &done, &f) != OS32_ERR_BUSY || done || emits ||
        gfx2_check_actual(0, 1, &read, &how) != OS32_ERR_BUSY) return 11;
    struct gfx2_caller caller = {.owner=app.owner};
    struct gfx2_ext_exec ex;
    for (int role=0; role<3; ++role) {
        GFX2_Composite c = {.h={GFX2_EXT_COMPOSITE,sizeof(c)}, .w=1, .hgt=1,
            .dst=role==0 ? 1 : 3, .src=role==1 ? 1 : 3,
            .mask_kind=GFX2_MASK_A8, .mask=role==2 ? 1 : 3};
        if (gfx2_plan_ext(a, &c.h, &caller, 0, &ex) != OS32_ERR_BUSY) return 11;
    }
    return readback[0] || readback[1] || readback[2] || dirty != 0x40 || draw[0] || draw[1] != 71 || draw[2] ||
           pixel[0] != 0x31 || pixel[1] != 0x31 || pixel[2] != 0x31 ? 12 : 0;
}

void _start(void)
{
    int rc = prefix(OS32_ERR_TIMEOUT, 0, 0);
    if (!rc) rc = prefix(OS32_ERR_NOSPC, 0, 0);
    if (!rc) rc = prefix(OS32_ERR_NOSYS, 0, 0);
    if (!rc) rc = prefix(OS32_ERR_INVAL, 0, 0);
    if (!rc) rc = prefix(OS32_ERR_NOSYS, 0, OS32_ERR_TIMEOUT);
    if (!rc) rc = prefix(0, OS32_ERR_NOSYS, 0);
    for (int write = 0; !rc && write <= 1; write++) {
        rc = dependency(write, 0);
        if (!rc) rc = dependency(write, OS32_ERR_STALE);
    }
    if (!rc) rc = direct_batch();
    __asm__ volatile("int $0x80" :: "a"(1), "b"(rc));
    __builtin_unreachable();
}
