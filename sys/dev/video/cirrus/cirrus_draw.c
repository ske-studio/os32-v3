/* The fixed head has one private VRAM slot beyond CLIENT and the fill pattern. */
#include "cirrus_draw.h"
#include "wab_cirrus.h"
#include "sys/hal/gfx/v2/gfx2_sw.h"
#include "kstring.h"

STATIC_ASSERT(CIRRUS_DRAW_OFF + CIRRUS_SURFACE_SIZE <= 1024 * 1024, cirrus_draw_fits);
struct cirrus_display cirrus_display;
static u8 *private_vram;
static bool mirror;

static int native_mode(void *provider, u32 head, u32 fmt, u32 index, GFX2_ModeInfo *out)
{
    return OS32_ERR_INVAL;
}

static int bind_screen(void *provider, u32 head, const GFX2_ModeInfo *m, struct native_screen *out)
{
    struct cirrus_display *d = provider;
    if (private_vram || !d->front || !d->glue ||
        d->glue->lin_size < CIRRUS_DRAW_OFF + CIRRUS_SURFACE_SIZE)
        return OS32_ERR_NOSPC;
    private_vram = d->front + CIRRUS_DRAW_OFF;
    kmemset(private_vram, 0, CIRRUS_SURFACE_SIZE);
    *out = (struct native_screen){
        .draw = {.w = m->w, .h = m->h, .fmt = m->fmt, .pool = GFX2_POOL_VRAM, .gpu_off = CIRRUS_DRAW_OFF,
                 .pitch = CIRRUS_PITCH, .bytes = CIRRUS_SURFACE_SIZE, .kva = private_vram},
        .display_fmt = m->fmt, .transfer_fmt = m->fmt, .ctx = private_vram
    };
    return 0;
}

void cirrus_draw_release(void *pixels)
{
    mirror = false;
    private_vram = NULL;
}

static int check_native(void *ctx, const struct gfx2_exec *ex, u32 *how)
{
    const GFX2_Op *op = ex->op;
    *how = GFX2_HOW_NOSUPPORT;
    if (ctx != private_vram || !ex->dst || ex->dst->role != GFX2_ROLE_DRAW ||
        ex->pat || (op->flags & ~GFX2_F_CLIP)) return 0;
    if (op->op == GFX2_OP_FILL && op->rop == GFX2_ROP_PATCOPY) {
        if (op->fg.v >= 256) return OS32_ERR_INVAL;
        *how = GFX2_HOW_HW;
    } else if (op->op == GFX2_OP_COPY && op->rop == GFX2_ROP_SRCCOPY &&
               ex->src == ex->dst && op->sw == op->dw && op->sh == op->dh)
        *how = GFX2_HOW_HW;
    return 0;
}

static int run_native(void *ctx, const struct gfx2_exec *ex, const struct native_changes *changed)
{
    const struct gfx2_rect *r = &ex->clip;
    const GFX2_Op *op = ex->op;
    if (r->w <= 0 || r->h <= 0) return 0;
    u32 dst = CIRRUS_DRAW_OFF + r->y * CIRRUS_PITCH + r->x;
    int rc;
    if (op->op == GFX2_OP_FILL)
        rc = wab_cirrus_fill(cirrus_display.glue, dst, CIRRUS_PITCH, r->w, r->h, op->fg.v);
    else {
        u32 src = CIRRUS_DRAW_OFF + (op->sy + r->y - op->dy) * CIRRUS_PITCH +
                  op->sx + r->x - op->dx;
        rc = wab_cirrus_copy(cirrus_display.glue, dst, src, CIRRUS_PITCH, CIRRUS_PITCH, r->w, r->h);
    }
    if (!rc) changed->rect(changed->ctx, r);
    return rc;
}

static int rows(void *ctx, u32 write, const struct gfx2_rect *r, u8 *p, u32 pitch)
{
    u8 *line = (u8 *)ctx + r->y * CIRRUS_PITCH + r->x;
    for (int j = 0; j < r->h; ++j) {
        if (write) kmemcpy(line + j * CIRRUS_PITCH, p + j * pitch, r->w);
        else kmemcpy(p + j * pitch, line + j * CIRRUS_PITCH, r->w);
    }
    return 0;
}

static int origin(void *ctx, int row)
{
    WabGlue *g = cirrus_display.glue;
    if (row < 0) {
        wab_cirrus_start(g, CIRRUS_PITCH, 0);
        mirror = false;
        return GFX2_HOW_HW;
    }
    if (!mirror) {
        int rc = wab_cirrus_copy(g, CIRRUS_CLIENT_OFF, CIRRUS_VIS_OFF,
                                 CIRRUS_PITCH, CIRRUS_PITCH, CIRRUS_WIDTH, CIRRUS_HEIGHT);
        if (rc) return rc;
        mirror = true;
    }
    wab_cirrus_start(g, CIRRUS_PITCH, row * CIRRUS_PITCH);
    return GFX2_HOW_HW;
}

static int present(void *ctx, const struct gfx2_rect *r)
{
    u32 dst = r->y * CIRRUS_PITCH + r->x;
    int rc = wab_cirrus_copy(cirrus_display.glue, dst, CIRRUS_DRAW_OFF + dst,
                             CIRRUS_PITCH, CIRRUS_PITCH, r->w, r->h);
    if (rc || !mirror) return rc;
    return wab_cirrus_copy(cirrus_display.glue, CIRRUS_CLIENT_OFF + dst, CIRRUS_DRAW_OFF + dst,
                           CIRRUS_PITCH, CIRRUS_PITCH, r->w, r->h);
}

static int front_row(void *ctx, int x, int y, u32 n, const void *in)
{
    int rc = wab_cirrus_wait_idle(cirrus_display.glue);
    if (rc) return rc;
    u8 *dst = cirrus_display.front + y * CIRRUS_PITCH + x;
    kmemcpy(dst, in, n);
    if (mirror) kmemcpy(dst + CIRRUS_CLIENT_OFF, in, n);
    return 0;
}

const struct native_ops cirrus_native_ops = {
    .native_mode = native_mode, .bind_screen = bind_screen, .check_native = check_native,
    .run_native = run_native, .rows = rows, .present = present,
    .origin = origin, .front_row = front_row, .palette = cirrus_apply_palette
};
