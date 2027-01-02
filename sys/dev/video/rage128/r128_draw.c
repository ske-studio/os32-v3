#include "r128.h"
#include "r128_reg.h"
#include "sys/hal/gfx/gfx_internal.h"
#include "sys/hal/gfx/v2/gfx2_sw.h"
#include "sys/hal/gfx/v2/draw_bind.h"
#include "kstring.h"

#include "r128_disp.h"
#include "r128_send.h"
#include "sys/kern/mm/kmalloc.h"

static struct gfx2_surf front, home, *mirror;
static int mirror_row;

static u32 scan_height(void)
{
    return mirror ? home.h : front.h;
}

static u8 *front_va(void)
{
    u8 *va;
    struct gfx2_surf view;
    kmemcpy(&view, &front, sizeof(view));
    view.gpu_off += mirror_row * front.pitch;
    view.bytes = scan_height() * front.pitch;
    return r128_surf_kva(&view, &va) ? NULL : va;
}

void r128_front_show(u32 wait)
{
    u32 cpp = pixel_bytes(front.fmt);
    u32 pitch = front.pitch / cpp / 8;
    if (pitch != mmio_rd32_le(r128->mmio + CRTC_PITCH)) {
        wait = 0;
        reg_write(CRTC_PITCH, pitch);
    }
    u32 offset = front.gpu_off + mirror_row * front.pitch;
    if (r128_flip_arm(offset, wait) == OS32_ERR_NOSYS)
        reg_write(CRTC_OFFSET, offset);
    *r128->scan_view = (struct r128_scan_view){
        .va = front_va(), .stride = front.pitch, .width = front.w,
        .height = scan_height(), .pixel_bytes = cpp, .offset = offset,
        .offset_reg = r128->mmio + CRTC_OFFSET, .overlay_reg = r128->mmio + 0x0420, .builtin = r128->vram};
}

void r128_front_set(const struct gfx2_surf *s, u32 wait)
{
    mirror_row = 0;
    kmemset(&front, 0, sizeof(front));
    front.pool = s->pool;
    front.w = s->w;
    front.h = s->h;
    front.fmt = s->fmt;
    front.pitch = s->pitch;
    front.bytes = s->bytes;
    front.gpu_off = s->gpu_off;
    r128_front_show(wait);
}

static void init_exec(struct gfx2_exec *ex, GFX2_Op *op, u32 code)
{
    kmemset(op, 0, sizeof(*op));
    kmemset(ex, 0, sizeof(*ex));
    ex->op = op;
    op->op = code;
}

static void show_front(struct gfx2_exec *ex)
{
    if (ex->dst == &front && r128->scan_view->va != front_va())
        r128_front_show(0);
}

static int emit_wait(struct gfx2_exec *ex)
{
    show_front(ex);
    if (ex->op->op == GFX2_OP_HOSTDATA) {
        if (ex->clip.w <= 0 || ex->clip.h <= 0) return 0;
        u8 *dst;
        int rc = r128_upload_begin(ex, &dst);
        if (!rc) rc = r128_upload_data(ex, dst);
        if (rc || dst) return rc;
        if (ex->dst == &front) return r128_kick();
    } else {
        int rc = r128_2d_emit(ex);
        if (rc) return rc;
    }
    return r128_idle(R128_WAIT_US);
}

static int write_rect(struct gfx2_surf *dst, struct gfx2_rect r, const u8 *p, u32 pitch)
{
    GFX2_Op op;
    struct gfx2_exec ex;
    init_exec(&ex, &op, GFX2_OP_HOSTDATA);
    op.dx = r.x;
    op.dy = r.y;
    op.dw = r.w;
    op.dh = r.h;
    ex.dst = dst;
    ex.clip = r;
    ex.cpu = p;
    ex.cpu_pitch = pitch;
    ex.planemask = ~0u;
    return emit_wait(&ex);
}

static int front_write(struct gfx2_rect r, const u8 *src, u32 pitch)
{
    int rc = write_rect(&front, r, src, pitch);
    if (rc || !mirror) return rc;
    r.y += home.h;
    return write_rect(&front, r, src, pitch);
}

int r128_table_old = 1;

static int boot_scan(void)
{
    return front.fmt != GFX_FMT_PACKED8 &&
           r128_mode_now() == r128_mode_scan(r128->backend->selected_mode);
}

static int index_write(struct gfx2_rect r, const u8 *src, u32 pitch)
{
    static u32 table[256], line[1920];
    int rgb565 = front.fmt == GFX_FMT_RGB565;
    if (r128_table_old) {
        for (u32 i = 0; i < 256; i++) {
            u32 c = r128_colors[i];
            if (rgb565) c = ((c >> 8) & 0xf800) | ((c >> 5) & 0x7e0) | ((c >> 3) & 31);
            else c |= 0xff000000u;
#if __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__
            c = __builtin_bswap32(c);
#endif
            table[i] = c;
        }
        r128_table_old = 0;
    }
    if (r.w <= 0 || r.h <= 0) return 0;
    GFX2_Op op;
    struct gfx2_exec ex;
    init_exec(&ex, &op, GFX2_OP_HOSTDATA);
    op.dx = r.x;
    op.dw = r.w;
    op.dh = 1;
    ex.dst = &front;
    ex.clip = (struct gfx2_rect){r.x, r.y, r.w, 1};
    ex.cpu = (const u8 *)line;
    ex.planemask = ~0u;
    show_front(&ex);
    u8 *base;
    int rc = r128_upload_begin(&ex, &base);
    if (rc) return rc;
    for (int y = 0; y < r.h; y++, src += pitch) {
        u32 *dst = line;
        for (int x = 0; x < r.w; x += 4) {
            u32 indices = 0;
            if (x + 4 <= r.w) __builtin_memcpy(&indices, src + x, sizeof(indices));
            else kmemcpy(&indices, src + x, r.w - x);
#if __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__
            indices = __builtin_bswap32(indices);
#endif
            u32 a = table[indices & 255], b = table[(indices >> 8) & 255];
            u32 c = table[(indices >> 16) & 255], d = table[indices >> 24];
            if (rgb565) {
                /* Each entry occupies the first half of a word in memory. */
                *dst++ = a | ((b << 16) | (b >> 16));
                *dst++ = c | ((d << 16) | (d >> 16));
            } else {
                *dst++ = a;
                *dst++ = b;
                *dst++ = c;
                *dst++ = d;
            }
        }
        for (int copy = 0; copy < (mirror ? 2 : 1); copy++) {
            op.dy = ex.clip.y = r.y + y + copy * home.h;
            rc = r128_upload_data(&ex, base);
            if (rc) return rc;
        }
    }
    return base ? 0 : r128_kick();
}

static int front_row(void *ctx, int x, int y, u32 n, const void *in)
{
    if (!ctx && boot_scan()) return index_write((struct gfx2_rect){x,y,n,1}, in, 0);
    return front_write((struct gfx2_rect){x,y,n,1}, in, 0);
}

void r128_scan(const u8 *src, u32 pitch)
{
    const GfxMode *m = r128_mode_now();
    u32 stride = scan_pixels(m) * pixel_bytes(m->format);
    mirror_row = 0;
    kmemset(&front, 0, sizeof(front));
    front.pool = GFX2_POOL_VRAM;
    front.fmt = m->format;
    front.w = m->width;
    front.h = m->height;
    front.pitch = stride;
    front.bytes = stride * m->height;
    struct gfx2_rect r = {0,0,front.w,front.h};
    if (boot_scan()) index_write(r, src, pitch);
    else write_rect(&front, r, src, pitch);
    r128_front_show(0);
}

int r128_front_clear(void)
{
    GFX2_Op op;
    struct gfx2_exec ex;
    init_exec(&ex, &op, GFX2_OP_FILL);
    op.rop = 0xf0;
    op.dw = front.w;
    op.dh = front.h;
    ex.dst = &front;
    ex.clip = (struct gfx2_rect){0,0,front.w,front.h};
    ex.planemask = ~0u;
    return emit_wait(&ex);
}

int r128_present(int x, int y, int w, int h)
{
    if (front.fmt != GFX_FMT_PACKED8 && !boot_scan()) return 0;
    if (!gfx_clip_screen(&x, &y, &w, &h, front.w, scan_height())) return 0;
    GfxBackend *be = r128->backend;
    const u8 *src = be->bb_base + y * be->bb_pitch + x;
    struct gfx2_rect r = {x,y,w,h};
    if (front.fmt != GFX_FMT_PACKED8) return index_write(r, src, be->bb_pitch);
    return front_write(r, src, be->bb_pitch);
}

struct r128_screen {
    struct gfx2_surf *surf;
    struct gfx2_surf ram;
};

static int native_mode(void *provider, u32 head, u32 fmt, u32 index, GFX2_ModeInfo *out)
{
    (void)provider; (void)head; (void)fmt; (void)index; (void)out;
    return OS32_ERR_INVAL;
}

static int screen_bind(void *provider, u32 head, const GFX2_ModeInfo *m, struct native_screen *out)
{
    (void)provider;
    (void)head;
    struct r128_screen *d = kmalloc(sizeof(*d));
    if (!d) return OS32_ERR_NOSPC;
    struct gfx2_surf *s = out->backing;
    if (!s) {
        u32 pitch = m->w * pixel_bytes(m->fmt);
        s = &d->ram;
        kmemset(s, 0, sizeof(*s));
        s->owner = LEDGER_OWNER_KERNEL;
        s->pool = GFX2_POOL_SYSMEM;
        s->w = m->w;
        s->h = m->h;
        s->fmt = m->fmt;
        s->pitch = pitch;
        s->bytes = pitch * m->h;
        int rc = gfx2_sysmem_alloc(s, s->owner);
        if (rc) {
            kfree(d);
            return rc;
        }
    }
    d->surf = s;
    out->ctx = d;
    out->display_fmt = out->transfer_fmt = m->fmt;
    out->draw = (struct gfx2_alias_desc){.w=s->w, .h=s->h, .fmt=s->fmt, .pool=s->pool, .pitch=s->pitch,
               .bytes=s->bytes, .gpu_off=s->gpu_off, .kva=s == &d->ram ? s->kva : NULL};
    return 0;
}

void r128_release(void *ctx)
{
    struct r128_screen *d = ctx;
    if (mirror) {
        gfx2_mirror_drop(mirror);
        mirror = NULL;
        mirror_row = 0;
    }
    if (d->surf == &d->ram) gfx2_sysmem_free(&d->ram);
    kfree(d);
}

static int check_native(void *ctx, const struct gfx2_exec *ex, u32 *how)
{
    (void)ctx; (void)ex;
    *how = GFX2_HOW_NOSUPPORT;
    return 0;
}

static int run_native(void *ctx, const struct gfx2_exec *ex, const struct native_changes *changed)
{
    (void)ctx; (void)ex; (void)changed;
    return OS32_ERR_NOSYS;
}

static int screen_rows(void *ctx, u32 write, const struct gfx2_rect *r, u8 *p, u32 pitch)
{
    struct r128_screen *d = ctx;
    struct gfx2_surf *s = d->surf;
    if (s->pool == GFX2_POOL_VRAM) {
        if (write) return write_rect(s, *r, p, pitch);
        GFX2_Op op;
        struct gfx2_exec ex;
        init_exec(&ex, &op, GFX2_OP_READBACK);
        op.sx = r->x;
        op.sy = r->y;
        op.sw = r->w;
        op.sh = r->h;
        op.pitch = pitch;
        ex.src = s;
        return r128_2d_readback(&ex, p);
    }
    u32 cpp = pixel_bytes(s->fmt);
    for (int y = 0; y < r->h; ++y) {
        u8 *row = s->kva + (r->y + y) * s->pitch + r->x * cpp;
        if (write) kmemcpy(row, p + y * pitch, r->w * cpp);
        else kmemcpy(p + y * pitch, row, r->w * cpp);
    }
    return 0;
}

static int copy_emit(struct gfx2_surf *dst, struct gfx2_surf *s,
                     const struct gfx2_rect *r, int dy)
{
    struct gfx2_rect clip = *r;
    clip.y += dy;
    GFX2_Op op;
    struct gfx2_exec ex;
    init_exec(&ex, &op, GFX2_OP_COPY);
    op.rop = 0xcc;
    op.dx = r->x;
    op.dy = clip.y;
    op.sx = r->x;
    op.sy = r->y;
    op.dw = r->w;
    op.dh = r->h;
    op.sw = r->w;
    op.sh = r->h;
    ex.dst = dst;
    ex.src = s;
    ex.clip = clip;
    ex.planemask = ~0u;
    show_front(&ex);
    return r128_2d_emit(&ex);
}

static int copy_to(struct gfx2_surf *dst, struct gfx2_surf *s,
                   const struct gfx2_rect *r, int dy)
{
    if (s->pool == GFX2_POOL_SYSMEM) {
        struct gfx2_rect clip = {r->x, r->y + dy, r->w, r->h};
        return write_rect(dst, clip, s->kva + r->y * s->pitch + r->x * pixel_bytes(s->fmt),
                          s->pitch);
    }
    int rc = copy_emit(dst, s, r, dy);
    return rc ? rc : r128_idle(R128_WAIT_US);
}

static int present(void *ctx, const struct gfx2_rect *r)
{
    struct r128_screen *d = ctx;
    int rc = copy_to(&front, d->surf, r, 0);
    if (rc || !mirror) return rc;
    return copy_to(&front, d->surf, r, home.h);
}

/* The ring keeps the order with drawing already queued. The mirror has no fence. */
static int present_emit(void *ctx, const struct gfx2_rect *r)
{
    struct r128_screen *d = ctx;
    if (mirror || d->surf->pool != GFX2_POOL_VRAM || r128_send_kind() != 3) return OS32_ERR_NOSYS;
    return copy_emit(&front, d->surf, r, 0);
}

static int origin(void *ctx, int row)
{
    struct r128_screen *d = ctx;
    struct gfx2_rect all = {0, 0, front.w, scan_height()};
    /* Only writes through &front may restore scanout in emit_wait. */
    if (row < 0) {
        int rc = copy_to(&home, d->surf, &all, 0);
        if (rc) return rc;
        kmemcpy(&front, &home, sizeof(front));
        mirror_row = 0;
        r128_front_show(0);
        gfx2_mirror_drop(mirror);
        mirror = NULL;
    } else {
        if (!mirror) {
            int rc = gfx2_mirror_new(front.w, front.h, front.fmt, &mirror);
            if (rc) return rc;
            kmemcpy(&home, &front, sizeof(home));
            rc = copy_to(mirror, d->surf, &all, 0);
            if (!rc) rc = copy_to(mirror, d->surf, &all, home.h);
            if (rc) {
                gfx2_mirror_drop(mirror);
                mirror = NULL;
                return rc;
            }
            kmemcpy(&front, mirror, sizeof(front));
        }
        mirror_row = row;
        r128_front_show(1);
    }
    return GFX2_HOW_HW;
}

const struct native_ops r128_draw = {
    .native_mode = native_mode, .bind_screen = screen_bind,
    .check_native = check_native, .run_native = run_native, .rows = screen_rows,
    .present = present, .front_row = front_row, .origin = origin,
    .present_emit = present_emit
};
