#define _start backing_fixture_entry
#include "gfx2_backing.c"
#undef _start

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

/* D5 §2.1. Keep the scan, B and the composed pixel independently observable. */
static struct layer_head layers[2];
static u8 base[2][PAGE_SIZE] __attribute__((aligned(PAGE_SIZE)));
static u8 rows[2][2];
static int fail_front;
static unsigned begins, finishes, paints;

int __real_layer_direct_begin(struct layer_direct *, u32);
int __real_layer_direct_finish(struct layer_direct *, int, u32, u32);
int __wrap_layer_direct_begin(struct layer_direct *d, u32 dl)
{
    ++begins;
    return __real_layer_direct_begin(d, dl);
}
int __wrap_layer_direct_finish(struct layer_direct *d, int rc, u32 f, u32 dl)
{
    ++finishes;
    return __real_layer_direct_finish(d, rc, f, dl);
}

static int front(void *ctx, int x, int y, u32 n, const void *data)
{
    ++paints;
    if (fail_front) return OS32_ERR_IO;
    kmemcpy((u8 *)ctx + x, data, n);
    return 0;
}

static struct gfx2_adapter *scans(unsigned count)
{
    static const struct native_ops ops = {.front_row = front};
    struct gfx2_adapter *a = setup();
    begins = finishes = paints = 0;
    a->heads = count;
    for (unsigned i = 0; i < count; ++i) {
        struct gfx2_binding *b = &a->head[i].binding;
        struct layer_head *h = &layers[i];
        a->head[i].scan_sid = i + 1;
        b->alias = &gfx2_surfs[i + 1];
        b->ops = &ops;
        b->layers = h;
        *h = (struct layer_head){.bind = b, .bind_ctx = &pixel[i], .head = i, .cpp = 1,
            .row = rows[i], .base_pitch = 1, .base = {.pfn = V2P(base[i]) / PAGE_SIZE, .n = 1}};
        h->current[0] = (struct layer_candidate){.visible = 1, .how = GFX2_HOW_HW,
                                                .box = {0, 0, 1, 1}};
        base[i][0] = 0x41 + i;
        pixel[i] = 0;
    }
    return a;
}

static int direct_batch(void)
{
    GFX2_Op ops[] = {fill, fill, fill};
    u32 done, f;
    struct gfx2_adapter *a = scans(1);
    ops[1].op = 0xff;
    if (gfx2_submit(0, ops, 2, 1, &done, &f) != OS32_ERR_INVAL || done ||
        begins || finishes || emits) return 10;
    gfx2_surfs[2].kva = gfx2_surfs[1].kva;
    layers[0].locked_surf = &gfx2_surfs[2];
    if (gfx2_submit(0, ops, 1, 1, &done, &f) != OS32_ERR_BUSY || done ||
        begins || finishes || emits) return 10;

    scans(1);
    fail_front = 1;
    if (gfx2_submit(0, ops, 1, 1, &done, &f) != OS32_ERR_IO || done ||
        begins != 1 || finishes != 1 || emits) return 11;
    fail_front = 0;
    ops[1] = fill;
    for (int fault = 0; fault < 4; ++fault) {
        a = scans(1);
        emit_error = fault == 1 ? OS32_ERR_IO : OS32_ERR_INVAL;
        if (fault == 2) kick_error = OS32_ERR_IO;
        if (fault == 3) wait_error = OS32_ERR_IO;
        int rc = gfx2_submit(0, ops, fault == 3 ? 1 : 3, 1, &done, &f);
        if (begins != 1 || finishes != 1 || done != 1 || f != 1 ||
            emits != (fault == 3 ? 1 : 2)) return 11;
        if (!fault) {
            if (rc != OS32_ERR_INVAL || base[0][0] != fill.fg.v || pixel[0] ||
                waits != 1 || paints != 2) return 12;
        } else if (rc != OS32_ERR_IO || a->state != GFX2_AD_LOST ||
                   gfx2_surfs[1].state != GFX2_ST_LOST || base[0][0] != 0x41 ||
                   paints != 1) return 13;
    }

    a = scans(2);
    static u32 image[2] __attribute__((aligned(PAGE_SIZE))) = {0xffffffff, 0x80808080};
    struct layer_head *dst = &layers[1];
    gfx2_surfs[2].bytes = gfx2_surfs[2].pitch = gfx2_surfs[2].w = dst->base_pitch = 2;
    dst->current[0].visible = 0;
    dst->current[1] = (struct layer_candidate){.visible = 1, .how = GFX2_HOW_SW,
        .box = {0, 0, 2, 1}, .w = 2, .h = 1, .cursor.pfn = V2P(image) / PAGE_SIZE};
    gfx2_pal[1] = 0xffffff;
    gfx2_pal[2] = 0x808080;
    base[1][1] = 0;
    GXRect full = {0, 0, 2, 1};
    if (layer_repaint(dst, &full) || pixel[1] != 1 || pixel[2] != 2) return 14;
    paints = 0;
    if (gfx2_submit(0, &copy, 1, 1, &done, &f) || base[1][0] != 0x41 ||
        pixel[0] || pixel[1] != 1 || pixel[2] != 2 || paints != 4 ||
        begins != 1 || finishes != 1) return 14;
    struct layer_direct d = {0};
    if (layer_direct_add(&d, &gfx2_surfs[2], NULL, GFX2_CPU_W) ||
        layer_direct_begin(&d, 1000) || pixel[1] != 0x41 || pixel[2] ||
        layer_direct_finish(&d, 0, 0, 1000)) return 14;
    dst->current[1].visible = 0;
    if (layer_repaint(dst, &full) || pixel[1] != 0x41 || pixel[2]) return 14;
    return 0;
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
