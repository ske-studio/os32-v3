/* RAGE128_DRV_DESIGN §8.4, RAGE128_HW §10 (NetBSD r128fb 1.51 の位置補正)。 */
#include "r128_disp.h"
#include "r128_reg.h"
#include "sys/hal/gfx/v2/layer_private.h"
#include "paging.h"
#include "endian_le.h"

#define CUR_ENABLE (1u << 16)
#define CUR_LOCK   (1u << 31)
#define CUR_SIDE   64u
#define CUR_PLANE  (CUR_SIDE / 8)
#define CUR_ROW    (2 * CUR_PLANE)

/* 1 head の固定頁。中核は新しい画像を採用するまで前の頁を持つ。 */
static const u8 *uploaded;

static u32 cursor_y_scale(void)
{
    return r128_mode_timing(r128_mode_now())->double_scan ? 2 : 1;
}

static bool cursor_colors(const u8 *src, u32 count, u32 rgb[2])
{
    u32 n = 0;
    for (u32 i = 0; i < count; ++i, src += 4) {
        if (!src[3]) continue;
        if (src[3] != 255) return false;
        u32 color = le32_rd(src) & 0xffffff;
        if ((n && color == rgb[0]) || (n == 2 && color == rgb[1])) continue;
        if (n == 2) return false;
        rgb[n++] = color;
    }
    return true;
}

int r128_cursor_check(const struct layer_candidate *c, u32 *how)
{
    *how = GFX2_HOW_SW;
    if (!c->cursor.n || c->w > CUR_SIDE || c->h > CUR_SIDE) return 0;
    const u8 *src = P2V(c->cursor.pfn << 12);
    u32 rgb[2];
    if (src == uploaded || cursor_colors(src, c->w * c->h, rgb))
        *how = GFX2_HOW_HW;
    return 0;
}

int r128_cursor_stop(void)
{
    reg_update(CRTC_GEN_CNTL, CUR_ENABLE, 0);
    uploaded = NULL;
    return 0;
}

static void cursor_upload(const struct layer_candidate *c, const u8 *src)
{
    u32 rgb[2] = {0};
    /* check 済みの同じ画像。各 byte は左が上位 bit、絵の外は透明。 */
    cursor_colors(src, c->w * c->h, rgb);
    r128_cursor_stop();
    volatile u8 *row = r128->cursor;
    for (u32 y = 0; y < CUR_SIDE; ++y, row += CUR_ROW) {
        for (u32 b = 0; b < CUR_PLANE; ++b) {
            u8 mask = 0xff, bits = 0;
            for (u32 x = b * 8; y < c->h && x < c->w && x < b * 8 + 8; ++x) {
                const u8 *p = src + 4 * (y * c->w + x);
                if (!p[3]) continue;
                u8 bit = 0x80u >> (x & 7);
                mask &= ~bit;
                if ((le32_rd(p) & 0xffffff) != rgb[0]) bits |= bit;
            }
            row[b] = mask;
            row[b + CUR_PLANE] = bits;
        }
    }
    reg_write(CUR_CLR0, rgb[0]);
    reg_write(CUR_CLR1, rgb[1]);
    uploaded = src;
}

int r128_cursor_display(const struct layer_candidate *c)
{
    const u8 *src = P2V(c->cursor.pfn << 12);
    bool changed = src != uploaded;
    if (changed) cursor_upload(c, src);

    u32 left = c->x < 0 ? -c->x : 0;
    u32 top = c->y < 0 ? -c->y : 0;
    u32 x = left ? 0 : c->x;
    u32 y = top ? 0 : c->y * cursor_y_scale();
    u32 base = mmio_rd32_le(r128->mmio + CONFIG_MEMSIZE) - PAGE_SIZE;
    reg_write(CUR_HORZ_VERT_OFF, CUR_LOCK | (left << 16) | top);
    reg_write(CUR_HORZ_VERT_POSN, CUR_LOCK | (x << 16) | y);
    reg_write(CUR_OFFSET, base + CUR_ROW * top);
    if (changed) reg_update(CRTC_GEN_CNTL, 7u << 17, CUR_ENABLE);
    return 0;
}

#define CURSOR_RES ((void *)1)
#define OVERLAY_RES ((void *)2)

static void layer_bind(void *provider, u32 head, void *ctx, struct layer_head *h)
{
    (void)provider; (void)head; (void)ctx; (void)h;
}

static void layer_unbind(void *ctx)
{
    (void)ctx;
}

static int layer_check(void *ctx, const struct layer_candidate *c, u32 *how)
{
    (void)ctx;
    return c->kind == 1 ? r128_cursor_check(c, how) : r128_overlay_check(c, how);
}

static int layer_prepare(void *ctx, const struct layer_candidate *c, struct layer_res *r, u32 dl)
{
    (void)ctx;
    r->device_res = c->kind == 1 ? CURSOR_RES : OVERLAY_RES;
    return c->kind == 1 ? 0 : r128_overlay_prepare(c, r, dl);
}

static int layer_display(void *ctx, const struct layer_candidate *c, struct layer_res *r, u32 dl)
{
    (void)ctx;
    if (c->kind == 0) return r128_overlay_display(c, r, dl);
    r->issued = 1;
    return r128_cursor_display(c);
}

static int layer_stop(void *ctx, struct layer_res *r, u32 dl)
{
    (void)ctx;
    return r->device_res == CURSOR_RES ? r128_cursor_stop() : r128_overlay_stop(r, dl);
}

static void layer_release(void *ctx, struct layer_res *r)
{
    (void)ctx;
    if (r->device_res == OVERLAY_RES) r128_overlay_release(r);
}

const struct layer_io r128_layers = {
    .bind = layer_bind, .unbind = layer_unbind, .check = layer_check,
    .prepare = layer_prepare, .display = layer_display, .stop = layer_stop,
    .release = layer_release
};
