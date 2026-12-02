/* Shared v2 operations for CPU-rendered displays with a v1 backend context. */
#ifndef GFX2_V1_DISPLAY_H
#define GFX2_V1_DISPLAY_H

#include "gfx2_int.h"

static inline int gfx2_display_heap_range(void *c, u32 *base, u32 *size, u32 *phys)
{
    (void)c;
    *base = *size = *phys = 0;
    return 0;
}

static inline int gfx2_display_fence_state(void *c, u32 *done, u32 *fail)
{
    (void)c;
    *done = 0;
    *fail = 0;
    return 0;
}

static inline int gfx2_display_enum_head(void *c, u32 head, GFX2_HeadInfo *out)
{
    const GfxBackend *v1 = c;
    return gfx2_v1_enum_head(v1, head, out);
}

static inline int gfx2_display_enum_conn(void *c, u32 conn, GFX2_ConnectorInfo *out)
{
    const GfxBackend *v1 = c;
    return gfx2_v1_enum_conn(v1, conn, out);
}

static inline int gfx2_display_enum_mode(void *c, u32 head, u32 fmt, u32 i, GFX2_ModeInfo *out)
{
    const GfxBackend *v1 = c;
    return gfx2_v1_enum_mode(v1, head, fmt, i, out);
}

static inline int gfx2_display_vblank_wait(void *c, u32 head, u32 after, u32 dl, u32 *seen)
{
    GfxBackend *v1 = c;
    return !v1->vsync ? OS32_ERR_NOSYS : v1->vsync(head, after, dl, seen);
}

static inline int gfx2_display_gamma(void *c, u32 head, const u16 *rgb)
{
    GfxBackend *v1 = c;
    return !v1->gamma ? OS32_ERR_NOSYS :
        v1->gamma(head, (const u16 (*)[256])rgb);
}

static inline int gfx2_display_cursor_image(void *c, u32 head, const struct gfx2_surf *s)
{
    GfxBackend *v1 = c;
    if (!v1->cursor_image || !s->kva) return OS32_ERR_NOSYS;
    const struct GfxCursorImage image = {
        .argb_pm = (const u32 *)s->kva, .bytes = s->bytes, .pitch = s->pitch,
        .width = s->w, .height = s->h, .hot_x = 0, .hot_y = 0,
    };
    return v1->cursor_image(head, &image);
}

static inline int gfx2_display_cursor_move(void *c, u32 head, i32 x, i32 y)
{
    GfxBackend *v1 = c;
    return !v1->cursor_move ? OS32_ERR_NOSYS : v1->cursor_move(head, x, y);
}

static inline int gfx2_display_cursor_show(void *c, u32 head, u32 show)
{
    GfxBackend *v1 = c;
    return !v1->cursor_show ? OS32_ERR_NOSYS : v1->cursor_show(head, show);
}

static inline int gfx2_display_dpms(void *c, u32 head, u32 state)
{
    GfxBackend *v1 = c;
    return !v1->dpms ? OS32_ERR_NOSYS : v1->dpms(head, state);
}

static inline int gfx2_display_check(void *c, const struct gfx2_exec *e)
{
    (void)c;
    (void)e;
    return OS32_ERR_NOSYS;
}

static inline int gfx2_display_release(void *c, struct gfx2_surf *s)
{
    (void)c;
    (void)s;
    return 0;
}

static inline int gfx2_display_gart_bind(void *c, const u32 *pfn, u32 n, u32 *off)
{
    (void)c;
    (void)pfn;
    (void)n;
    (void)off;
    return OS32_ERR_NOSYS;
}

static inline int gfx2_display_gart_unbind(void *c, u32 off, u32 n)
{
    (void)c;
    (void)off;
    (void)n;
    return 0;
}

static inline int gfx2_display_emit(void *c, const struct gfx2_exec *e, u32 fence)
{
    (void)c;
    (void)e;
    (void)fence;
    return OS32_ERR_NOSYS;
}

static inline int gfx2_display_readback(void *c, const struct gfx2_exec *e, u8 *buf)
{
    (void)c;
    (void)e;
    (void)buf;
    return OS32_ERR_NOSYS;
}

static inline int gfx2_display_kick(void *c)
{
    (void)c;
    return 0;
}

static inline int gfx2_display_edid(void *c, u32 conn, u32 block, u8 *out)
{
    (void)c;
    (void)conn;
    (void)block;
    (void)out;
    return OS32_ERR_NOSYS;
}

#endif
