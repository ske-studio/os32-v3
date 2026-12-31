/* RAGE128_DRV_DESIGN §8.8, RAGE128_HW2 §3 (X.Org R128DisplayVideo422/420). */
#include "r128_disp.h"
#include "sys/hal/gfx/v2/layer_private.h"

static bool showing, locked, marked;
static u32 mark;

/* 部品に 64 bit 除算の import は無い。商は最大 2048 << 16。 */
static u32 clipped_offset(u32 delta, u32 size, u32 span)
{
    u64 n = (u64)delta * size << 16;
    u32 q = 0;
    for (u32 bit = 2048u << 16; bit; bit >>= 1) {
        u64 d = (u64)span * bit;
        if (n >= d) {
            n -= d;
            q |= bit;
        }
    }
    return q;
}

static bool planar(u32 fmt)
{
    return fmt == GFX2_VIDEO_FMT_I420 || fmt == GFX2_VIDEO_FMT_YV12;
}

int r128_overlay_check(const struct layer_candidate *c, u32 *how)
{
    const struct layer_video_params *p = &c->params;
    bool uv = planar(p->fmt);
    *how = GFX2_HOW_SW;
    if (!uv && p->fmt != GFX2_VIDEO_FMT_YUY2 && p->fmt != GFX2_VIDEO_FMT_UYVY) return 0;
    if (c->w > 2048 || p->src.w > 2048 || p->src.h > 2048 ||
        (i64)p->target.w * 16 < p->src.w || (i64)p->target.h * 16 < p->src.h) return 0;
    if (c->frame[0]) {
        for (unsigned i = 0; i < (uv ? 3u : 1u); i++) {
            const struct gfx2_surf *s = c->frame[i];
            if (!s || s->pool != GFX2_POOL_VRAM || (s->gpu_off & 15) ||
                (s->pitch & (uv && !i ? 31 : 15))) return 0;
        }
        if (uv && c->frame[1]->pitch != c->frame[2]->pitch) return 0;
    }
    *how = GFX2_HOW_HW;
    return 0;
}

static int overlay_lock(void)
{
    if (locked) return 0;
    if (marked) {
        u32 seen;
        r128_vblank_wait(NULL, 0, mark, 20000, &seen);
        marked = false;
    }
    reg_write(0x0410, 1);
    u32 start = r128->now_us();
    while (!(mmio_rd32_le(r128->mmio + 0x0410) & 8)) {
        if (r128->now_us() - start >= 20000) {
            reg_write(0x0410, 0);
            return OS32_ERR_NOSYS;
        }
    }
    locked = true;
    return 0;
}

int r128_overlay_prepare(const struct layer_candidate *c, struct layer_res *r, u32 dl_us)
{
    (void)c;
    (void)r;
    (void)dl_us;
    if (locked) return 0;
    if (!showing) {
        reg_write(0x0420, 0x80000000);
        reg_write(0x0408, 0);
        reg_write(0x0470, 0);
        reg_write(0x04a0, 15);
        reg_write(0x04e0, 0x00101000);
        reg_write(0x04f8, 0);
    }
    return overlay_lock();
}

static void buffers(const struct layer_candidate *c, u32 l, u32 t)
{
    const struct gfx2_surf *y = c->frame[0];
    bool uv = planar(c->params.fmt);
    u32 x = uv ? l >> 16 : (l >> 16) * 2;
    reg_write(0x0440, y->gpu_off + (t >> 16) * y->pitch + (x & ~15u));
    if (uv) {
        unsigned u = c->params.fmt == GFX2_VIDEO_FMT_YV12 ? 2 : 1;
        u32 off = (t >> 17) * c->frame[u]->pitch + ((l >> 17) & ~15u);
        reg_write(0x0444, (c->frame[u]->gpu_off + off) | 1);
        reg_write(0x0448, (c->frame[3 - u]->gpu_off + off) | 1);
    }
}

static void setup(const struct layer_candidate *c, u32 l, u32 t)
{
    const GfxMode *m = r128_mode_now();
    const struct r128_mode *timing = r128_mode_timing(m);
    const struct layer_video_params *p = &c->params;
    GXRect b = c->box;
    bool uv = planar(p->fmt);
    u32 ecp = timing->khz < 125000 ? 0 : timing->khz < 250000 ? 1 : 2;
    u32 h = ((u32)p->src.w << (12 + ecp)) / p->target.w, step = 1;
    u32 v = ((u32)p->src.h << (20 - timing->double_scan)) / p->target.h;
    while (h >= 0x2000) {
        step++;
        h >>= 1;
    }
    r128_ecp(timing->khz);
    reg_write(0x0480, h | (h >> 1) << 16);
    reg_write(0x0484, step | step << 8);
    reg_write(0x0400, b.x | (u32)b.y << 16);
    reg_write(0x0404, (b.x + b.w) | (u32)(b.y + b.h) << 16);
    reg_write(0x0424, v);
    reg_write(0x0430, 0xfff | (u32)(p->src.h - 1) << 16);
    if (uv) reg_write(0x0434, 0x7ff | (u32)((p->src.h - 1) / 2) << 16);
    reg_write(0x0460, c->frame[0]->pitch);
    if (uv) reg_write(0x0464, c->frame[1]->pitch);
    u32 left = (l >> 16) & (uv ? 15 : 7);
    u32 chroma = (c->w / 2 - 1) | (uv ? (l >> 17) & 15 : left / 2) << 16;
    reg_write(0x0494, (c->w - 1) | left << 16);
    reg_write(0x0498, chroma);
    reg_write(0x049c, chroma);
    buffers(c, l, t);
    reg_write(0x0428, ((((t & 0xffff) + 0x18000) << 4) & 0x3ff8000) | 1);
    reg_write(0x042c, uv ? (((((t >> 1) & 0xffff) + 0x18000) << 4) & 0x1ff8000) | 1 : 0);
    u32 a = (l & 0x3ffff) + 0x28000 + (h << 3);
    reg_write(0x0488, ((a << 4) & 0xf8000) | ((a << 12) & 0xf0000000));
    a = ((l >> 1) & 0x1ffff) + 0x28000 + (h << 2);
    reg_write(0x048c, ((a << 4) & 0xf8000) | ((a << 12) & 0x70000000));
    /* 04f4 = 0 では映像が出ない (G4 で確認)。鍵なしは比べる bit を 0 にし、画面のどの色も鍵に当てる。 */
    reg_write(0x04ec, p->key_mode ? p->key : 0);
    reg_write(0x04f0, !p->key_mode ? 0 : m->format == GFX_FMT_PACKED8 ? 0xff :
              m->format == GFX_FMT_RGB565 ? 0xffff : 0xffffff);
    reg_write(0x04f4, 0x50);
    reg_write(0x0420, uv ? 0x41ff8a03 : p->fmt == GFX2_VIDEO_FMT_YUY2 ? 0x41ff8b03 : 0x41ff8c03);
}

int r128_overlay_display(const struct layer_candidate *c, struct layer_res *r, u32 dl_us)
{
    (void)dl_us;
    if (overlay_lock()) return 0;
    GXRect s = c->params.src, d = c->params.target;
    u32 l = ((u32)s.x << 16) + clipped_offset(c->box.x - d.x, s.w, d.w);
    u32 t = ((u32)s.y << 16) + clipped_offset(c->box.y - d.y, s.h, d.h);
    const u32 next[] = {
        s.x, s.y, s.w, s.h, d.x, d.y, d.w, d.h,
        c->params.filter, c->params.key_mode, c->params.key, c->params.fmt,
        c->box.x, c->box.y, c->box.w, c->box.h, c->w, c->h,
        c->frame[0]->pitch, planar(c->params.fmt) ? c->frame[1]->pitch : 0
    };
    static u32 last[sizeof(next) / sizeof(next[0])], shown[3];
    bool changed = !showing, moved = false;
    for (unsigned i = 0; i < sizeof(next) / sizeof(next[0]); i++) {
        if (next[i] != last[i]) changed = true;
        last[i] = next[i];
    }
    for (unsigned i = 0; i < (planar(c->params.fmt) ? 3u : 1u); i++) {
        if (shown[i] != c->frame[i]->gpu_off) moved = true;
        shown[i] = c->frame[i]->gpu_off;
    }
    if (changed) setup(c, l, t);
    else if (moved) buffers(c, l, t);
    r128_overlay_release(r);
    if (moved) {
        mark = r128_vblank_count();
        marked = true;
    }
    showing = true;
    r->issued = 1;
    return 0;
}

int r128_overlay_stop(struct layer_res *r, u32 dl_us)
{
    (void)dl_us;
    r128_overlay_release(r);
    reg_write(0x0420, 0);
    showing = false;
    return 0;
}

void r128_overlay_release(struct layer_res *r)
{
    (void)r;
    if (locked) reg_write(0x0410, 0);
    locked = false;
}
