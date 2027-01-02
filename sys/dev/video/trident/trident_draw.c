/* The prepared DRAW belongs to the requested mode, even before mode_set. */
#include "trident.h"
#include "kstring.h"
#include "kdebug_measure.h"
#include "trident_module.h"
#include "trident_draw.h"
#include "kmalloc.h"
#include "gfx_sync.h"
#include "lib/gfx2_pixel.h"
#include "sys/hal/gfx/v2/gfx2_sw.h"

static int native_mode(void *provider, u32 head, u32 fmt, u32 index, GFX2_ModeInfo *out)
{
    return OS32_ERR_INVAL;
}

static int bind_screen(void *provider, u32 head, const GFX2_ModeInfo *m, struct native_screen *out)
{
    u8 cpp, format;
    switch (m->fmt) {
    case GFX2_FMT_INDEX8: cpp = 1; format = TRI_FMT_INDEX8; break;
    case GFX2_FMT_RGB565: cpp = 2; format = TRI_FMT_RGB565; break;
    case GFX2_FMT_XRGB8888: cpp = 4; format = TRI_FMT_XRGB8888; break;
    default: return OS32_ERR_INVAL;
    }
    struct tri_draw *d;
    u32 size = sizeof(*d) + m->h * sizeof(d->stale[0]);
    d = kmalloc(size);
    if (!d) return OS32_ERR_NOSPC;
    u32 pitch = (u32)m->w * cpp;
    u32 bytes = pitch * m->h;
    kmemset(d, 0, size);
    d->device = provider;
    d->mode_id = m->id;
    d->surface = (struct tri_surface){.width=m->w, .height=m->h, .cpp=cpp,
        .format=format, .pitch=pitch, .bytes=bytes};
    d->ram.owner = LEDGER_OWNER_KERNEL;
    d->ram.bytes = bytes;
    int rc = gfx2_sysmem_alloc(&d->ram, d->ram.owner);
    if (rc) { kfree(d); return rc; }
    *out = (struct native_screen){.ctx=d, .display_fmt=m->fmt, .transfer_fmt=m->fmt,
        .draw={.w=m->w, .h=m->h, .fmt=m->fmt, .pool=GFX2_POOL_SYSMEM,
               .pitch=pitch, .bytes=bytes, .kva=NULL}};
    return 0;
}

/* While V is live, each row has at most one interval newer than RAM. */
static int v_pull(struct tri_draw *t, int y0, int y1)
{
    struct trident_device *d = t->device;
    const struct trident_resources *res = d->res;
    for (int y = y0; y < y1; ++y) {
        u32 l = t->stale[y].l * t->v.cpp, r = t->stale[y].r * t->v.cpp;
        if (!r) continue;
        u8 *row = t->ram.kva + y * t->surface.pitch;
        u32 off = t->v.off + y * t->v.pitch;
        const volatile u8 *lfb = NULL;
        if (d->io == &trident_mmio_io) {
            u32 end = (r + 3u) & ~3u;
            if (!res->lfb || (off & 3u) || off > res->mapped_bytes ||
                end > res->mapped_bytes - off || off > res->decode_bytes ||
                end > res->decode_bytes - off) return OS32_ERR_IO;
            lfb = res->lfb + off;
        }
        u32 x = l & ~3u;
        while (x < r) {
            /* Only the two partial words need byte clipping. */
            if (lfb && x >= l && r - x >= 4) {
                do {
                    u32 value = *(const volatile u32 *)(lfb + x);
                    __builtin_memcpy(row + x, &value, sizeof value);
                    x += 4;
                } while (x < (r & ~3u));
                continue;
            }
            u32 value;
            if (lfb) value = *(const volatile u32 *)(lfb + x);
            else if (trident_read32(d, TRI_SPACE_LFB, off + x, &value))
                return OS32_ERR_IO;
            if (x >= l && r - x >= 4) {
                if (__BYTE_ORDER__ == __ORDER_BIG_ENDIAN__) value = __builtin_bswap32(value);
                __builtin_memcpy(row + x, &value, sizeof value);
            } else {
                for (u32 i = 0; i < 4; ++i)
                    if (x + i >= l && x + i < r) row[x + i] = value >> (8 * i);
            }
            x += 4;
        }
        t->stale[y].l = t->stale[y].r = 0;
    }
    return 0;
}

static void v_mark(struct tri_draw *t, const struct gfx2_rect *r)
{
    for (int y = r->y; y < r->y + r->h; ++y) {
        if (!t->stale[y].r || r->x < t->stale[y].l) t->stale[y].l = r->x;
        if (r->x + r->w > t->stale[y].r) t->stale[y].r = r->x + r->w;
    }
}

static void v_drop(struct tri_draw *t, bool pull)
{
    if (pull) v_pull(t, 0, t->surface.height);
    gfxsync_unbind(t->vsync);
    t->vsync = NULL;
    tri_vram_free(t->device, &t->block);
    t->device->draw = NULL;
}

void trident_draw_drop(struct trident_device *d, bool pull)
{
    if (d->draw) v_drop(d->draw, pull);
}

static bool v_start(struct tri_draw *t)
{
    t->v = t->device->mode.display;
    t->v.off = t->block.off;
    if (tri_v_sync_bind(t->device, &t->v, &t->vsync) ||
        gfxsync_write_rows(t->vsync, 0, 0, t->v.width, t->v.height,
                           t->ram.kva, t->surface.pitch)) return false;
    t->device->draw = t;
    return true;
}

static bool v_get(struct tri_draw *t)
{
    struct trident_device *d = t->device;
    if (t->block.allocated) return true;
    if (!d->accel.initialized || d->draw || t->mode_id != d->mode.selected.id ||
        t->surface.cpp != d->mode.display.cpp ||
        d->mode.display.pitch != d->accel.pattern_location) return false;
    if (tri_vram_alloc(d, &t->block, TRI_VRAM_2D, d->mode.display.pitch * t->surface.height,
                       d->mode.display.pitch * 8)) return false;
    if (v_start(t)) return true;
    v_drop(t, false);
    return false;
}

static void mirror_drop(struct tri_draw *d)
{
    if (!d->mirror_block.allocated) return;
    gfxsync_unbind(d->mirror_sync);
    d->mirror_sync = NULL;
    tri_vram_free(d->device, &d->mirror_block);
}

void trident_draw_release(void *ctx)
{
    struct tri_draw *d = ctx;
    if (d->block.allocated) v_drop(d, false);
    mirror_drop(d);
    gfx2_sysmem_free(&d->ram);
    kfree(d);
}

static bool inside(i32 x, i32 y, const struct gfx2_rect *r)
{
    return x >= r->x && x < r->x + r->w && y >= r->y && y < r->y + r->h;
}

static int v_line(struct tri_draw *t, const GFX2_Op *op, struct gfx2_rect *r)
{
    struct gfx2_px_line l = gfx2_px_line_init(op->sx - op->dx, op->sy - op->dy);
    i32 x = op->dx, y = op->dy, left = l.major;
    while (left && !inside(x, y, r)) {
        gfx2_px_step(&l, &x, &y);
        --left;
    }
    i32 x0 = x, y0 = y, e0 = l.error, len = 0;
    i32 x1 = x, y1 = y;
    while (len < left && inside(x, y, r)) {
        x1 = x;
        y1 = y;
        ++len;
        gfx2_px_step(&l, &x, &y);
    }
    if (!len) { r->w = 0; return 0; }
    *r = (struct gfx2_rect){l.sx < 0 ? x1 : x0, l.sy < 0 ? y1 : y0,
                            (x1 - x0) * l.sx + 1, (y1 - y0) * l.sy + 1};
    int octant = (l.xmajor ? 0 : 1) | (l.sx < 0 ? 2 : 0) | (l.sy < 0 ? 4 : 0);
    int rc = tri_line_setup(t->device, op->fg.v, -1, tri_rop_index(op->rop, false), 0);
    if (rc) return rc;
    /* ge_dim subtracts one so the GE >= 0 test matches the SW > 0 test. */
    return tri_line(t->device, &t->v, x0, y0, l.major, l.minor,
                    e0 - l.minor, len, octant, 0, 0);
}

static int check_native(void *ctx, const struct gfx2_exec *ex, u32 *how)
{
    struct tri_draw *t = ctx;
    const GFX2_Op *op = ex->op;
    *how = GFX2_HOW_NOSUPPORT;
    if (!ex->dst || ex->dst->role != GFX2_ROLE_DRAW) return 0;
    u32 f = op->flags & ~GFX2_F_CLIP;
    u32 ones = t->surface.cpp == 1 ? 0xffu : 0xffffu;
    u32 need;
    if (op->op == GFX2_OP_FILL && !f) {
        if (op->rop == GFX2_ROP_PATCOPY && t->surface.cpp == 1 && op->fg.v >= 256) return 0;
        need = TRI_GE_FILL;
    } else if (op->op == GFX2_OP_FILL && f == GFX2_F_PAT && ex->pat->kind == 1 &&
               t->device->accel.pattern.allocated && ex->pat->fg.v <= ones &&
               ((ex->pat->bg.x & GFX2_CX_TRANSPARENT) || ex->pat->bg.v <= ones)) {
        need = TRI_GE_PATTERN;
    } else if (op->op == GFX2_OP_COPY && ex->src == ex->dst && !f && tri_rop_index(op->rop, true) >= 0) {
        need = TRI_GE_COPY;
    } else if (op->op == GFX2_OP_COPY && ex->src == ex->dst && f == GFX2_F_SRCKEY &&
               op->skey.v == op->skey.x && op->skey.v < ones) {
        need = TRI_GE_SRCKEY;
    } else if (op->op == GFX2_OP_LINE && !f &&
               gfx2_px_line_init(op->sx - op->dx, op->sy - op->dy).major <= 1023) {
        need = (op->sx == op->dx || op->sy == op->dy) ? TRI_GE_LINE_HV : TRI_GE_LINE_BRES;
    } else return 0;
    if ((t->device->settings.ge & need) && v_get(t)) *how = GFX2_HOW_HW;
    return 0;
}

static int run_native(void *ctx, const struct gfx2_exec *ex, const struct native_changes *changed)
{
    struct tri_draw *t = ctx;
    const GFX2_Op *op = ex->op;
    struct gfx2_rect r = ex->clip;
    int rc;
    if (op->op == GFX2_OP_COPY) {
        int key = op->flags & GFX2_F_SRCKEY;
        int sx = op->sx + r.x - op->dx, sy = op->sy + r.y - op->dy;
        rc = tri_copy_direction(t->device, (sx < r.x && sy == r.y) ? -1 : 1, sy < r.y ? -1 : 1);
        if (!rc) rc = tri_copy(t->device, &t->v, &t->v, sx, sy, r.x, r.y, r.w, r.h,
                               tri_rop_index(op->rop, true), key, op->skey.v);
        /* ClearSync leaves DST_ENABLE set. Restore OPERMODE before the next BLT. */
        if (!rc && key) rc = tri_sync(t->device);
    } else if (op->op == GFX2_OP_LINE) {
        rc = v_line(t, op, &r);
        if (!r.w) return 0;
    } else if (ex->pat) {
        const struct gfx2_pattern *p = ex->pat;
        u32 off;
        rc = tri_pattern_upload(t->device, p->mono, &off);
        if (!rc) rc = tri_pattern(t->device, &t->v, off, r.x, r.y, r.w, r.h, p->fg.v,
                                  (p->bg.x & GFX2_CX_TRANSPARENT) ? -1 : (i32)p->bg.v,
                                  tri_rop_index(op->rop, false));
    } else {
        rc = tri_fill(t->device, &t->v, r.x, r.y, r.w, r.h, op->fg.v, tri_rop_index(op->rop, false));
    }
    if (rc) return OS32_ERR_IO;
    /* A small solid background often precedes a transparent glyph. Keep
     * any older stale interval: it may extend outside this rectangle. */
    if (op->op == GFX2_OP_FILL && !ex->pat && op->rop == GFX2_ROP_PATCOPY &&
        (u32)r.w * r.h * t->surface.cpp <= GFX2_SW_ROW_BYTES) {
        u8 *row = t->ram.kva + r.y * t->surface.pitch + r.x * t->surface.cpp;
        u32 pixel = op->fg.v;
        if (t->surface.cpp == 2) pixel = (u16)pixel * 0x10001u;
        u32 bytes = r.w * t->surface.cpp;
        for (int y = 0; y < r.h; ++y, row += t->surface.pitch) {
            if (t->surface.cpp == 1) kmemset(row, op->fg.v, r.w);
            else {
                for (u32 x = 0; x < bytes / 4; ++x)
                    __builtin_memcpy(row + 4 * x, &pixel, 4);
                if (bytes & 2) __builtin_memcpy(row + bytes - 2, &pixel, 2);
            }
        }
    } else v_mark(t, &r);
    changed->rect(changed->ctx, &r);
    return 0;
}

static int rows(void *ctx, u32 write, const struct gfx2_rect *r, u8 *p, u32 pitch)
{
    struct tri_draw *d = ctx;
    const struct tri_surface *s = &d->surface;
    const u8 *input = p;
    if (!write && d->vsync && v_pull(d, r->y, r->y + r->h)) return OS32_ERR_IO;
    for (int i = 0; i < r->h; ++i) {
        u8 *row = d->ram.kva + (r->y + i) * s->pitch + r->x * s->cpp;
        u8 *dst = write ? row : p;
        const u8 *src = write ? p : row;
        kmemcpy(dst, src, r->w * s->cpp);
        p += pitch;
    }
    if (write && d->vsync)
        return gfxsync_write_rows(d->vsync, r->x, r->y, r->w, r->h, input, pitch);
    return 0;
}

static int mirror_rows(struct tri_draw *d, const struct gfx2_rect *r, const u8 *p, u32 pitch)
{
    if (tri_clear_sync(d->device)) return OS32_ERR_IO;
    for (int i = 0; i < 2; ++i) {
        int rc = gfxsync_write_rows(d->mirror_sync, r->x, r->y + i * d->surface.height,
                                    r->w, r->h, p, pitch);
        if (rc) return rc;
    }
    return gfxsync_flush(d->mirror_sync);
}

static int present(void *ctx, const struct gfx2_rect *r)
{
    struct tri_draw *d = ctx;
    int rc;
    if (d->vsync && (d->device->settings.ge & TRI_GE_COPY)) {
        struct tri_surface *dst = d->mirror_sync ? &d->mirror : &d->device->mode.display;
        if (tri_copy_direction(d->device, 1, 1)) return OS32_ERR_IO;
        for (int i = 0; i < (d->mirror_sync ? 2 : 1); ++i)
            if (tri_copy(d->device, &d->v, dst, r->x, r->y, r->x, r->y + i * d->surface.height,
                         r->w, r->h, 3, 0, 0)) return OS32_ERR_IO;
        rc = 0;
    } else {
        if (d->vsync && v_pull(d, r->y, r->y + r->h)) return OS32_ERR_IO;
        if (d->mirror_sync) {
            const u8 *p = d->ram.kva + r->y * d->surface.pitch + r->x * d->surface.cpp;
            rc = mirror_rows(d, r, p, d->surface.pitch);
        } else rc = tri_transfer(d->device, &d->surface, d->ram.kva, &d->device->mode.display, NULL, r);
    }
    KDEBUG_ACCOUNT(if (!rc) trident_context->counters->present_bytes += r->w * r->h * d->surface.cpp);
    return rc;
}

static int front_row(void *ctx, int x, int y, u32 n, const void *in)
{
    struct tri_draw *d = ctx;
    const struct gfx2_rect r = {x, y, n, 1};
    if (d->mirror_sync) return mirror_rows(d, &r, in, n * d->surface.cpp);
    return tri_front_rows(d->device, &r, in, n * d->surface.cpp);
}

static int mirror_new(struct tri_draw *d)
{
    struct tri_surface *m = &d->mirror;
    *m = d->device->mode.display;
    const struct gfx2_rect full = {0, 0, m->width, m->height};
    m->height *= 2;
    m->bytes = m->height * m->pitch;
    if (tri_vram_alloc(d->device, &d->mirror_block, TRI_VRAM_2D, m->bytes, m->pitch * 8))
        return OS32_ERR_NOSPC;
    m->off = d->mirror_block.off;
    if (m->off / m->pitch + m->height > TRI_GE_MAX_Y ||
        tri_v_sync_bind(d->device, m, &d->mirror_sync)) return OS32_ERR_NOSPC;
    return present(d, &full);
}

static int scan_at_vblank(struct trident_device *dev, u32 start)
{
    return trident_wait_vblank(dev) || tri_scan_start(dev, start) ? OS32_ERR_IO : 0;
}

static int origin(void *ctx, int row)
{
    struct tri_draw *d = ctx;
    if (row < 0) {
        const struct gfx2_rect full = {0, 0, d->surface.width, d->surface.height};
        struct GfxSyncCtx *sync = d->mirror_sync;
        d->mirror_sync = NULL; /* 元の面を最新にしてから見せる */
        int rc = present(d, &full);
        d->mirror_sync = sync;
        if (!rc) rc = scan_at_vblank(d->device, 0);
        if (rc) return rc;
        mirror_drop(d);
        return GFX2_HOW_HW;
    }
    bool first = !d->mirror_sync;
    int rc = first ? mirror_new(d) : 0;
    if (!rc) rc = scan_at_vblank(d->device, d->mirror.off + row * d->mirror.pitch);
    if (rc && first) mirror_drop(d);
    return rc ? rc : GFX2_HOW_HW;
}

const struct native_ops trident_draw_ops = {
    .native_mode=native_mode, .bind_screen=bind_screen, .check_native=check_native,
    .run_native=run_native, .rows=rows, .present = present,
    .origin = origin, .front_row = front_row, .palette=tri_hal_palette
};
