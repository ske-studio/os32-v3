/*
 * Copyright 1993-2003 NVIDIA, Corporation
 * Copyright 2006 Dave Airlie
 * Copyright 2007 Maarten Maathuis
 *
 * Permission is hereby granted, free of charge, to any person obtaining a
 * copy of this software and associated documentation files (the "Software"),
 * to deal in the Software without restriction, including without limitation
 * the rights to use, copy, modify, merge, publish, distribute, sublicense,
 * and/or sell copies of the Software, and to permit persons to whom the
 * Software is furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice (including the next
 * paragraph) shall be included in all copies or substantial portions of the
 * Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT.  IN NO EVENT SHALL
 * THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING
 * FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER
 * DEALINGS IN THE SOFTWARE.
 */
/* Module-only HAL adapter, GF_FEAT3_DESIGN section 10. Drawing targets the
 * borrowed scanout, while the existing CPU backbuffer/present path persists.
 * Clipping follows backend_cirrus.c:403-406,492-505 (G5); hardware operations
 * remain in B3/B4 (nv04_exa.c:118-157,170-200,255-258). */
#include "kdebug_measure.h"
#include "gfx_hal.h"
#include "../../../hal/gfx/gfx_internal.h"
#include "sys/dev/video/geforce/accel.h"
#include "sys/dev/video/geforce/feature5.h"
#ifdef OS32_GEFORCE_MODULE
#include "geforce_module.h"
#define gfx_counters (*geforce_context->counters)
#endif

/* GXcopy from X11 GX, nv04_exa.c:46-84; all INDEX8 planes are selected. */
#define GF_HOOK_GXCOPY 3U
#define GF_HOOK_GXXOR 6U
#define GF_HOOK_FULL_MASK 0xffU

static struct gf3_ctx *hook_ctx;
static struct gf3_surface hook_scan;
static bool hook_active;
/* GF_FEAT5_DESIGN C2: borrowed production owner, foreground entry only.
 * therm/base.c:361-370 (nouveau c03c1a1) schedules work; OS32 polls here. */
static struct gf5 *hook_feature5;
void gf_hook_feature5_bind(struct gf5 *g) { hook_feature5 = g; }

static int hook_feature5_poll(void)
{
    return hook_feature5 ? gf5_service_poll(hook_feature5) : 0;
}

void gf_hook_ctx_bind(struct gf3_ctx *ctx)
{
    hook_ctx = ctx;
}

void gf_hook_scan_bind(bool active, const struct gf3_surface *scan)
{
    if (scan) hook_scan = *scan;
    /* The HAL color is a palette index. A truecolor scan must not receive
     * this INDEX8 adapter, even if an older service rebinds it directly.
     * Display cpp/depth: nouveau c03c1a1 dispnv04/crtc.c:869-883. */
    hook_active = active && scan && scan->fmt == GF3_INDEX8;
}

static int hook_deadline(u32 *dl)
{
    struct gf_io *io = &hook_ctx->ch->f->io;
    u32 now;
    if (io->timing.clock_us(io->opaque, &now)) {
        hook_ctx->last_rc = GF2_EIO;
        return OS32_ERR_IO;
    }
    *dl = now + GF3_TIMEOUT_US;
    return 0;
}

int geforce_fill_rop(int x, int y, int w, int h, u8 color, u8 rop)
{
    u32 dl;
    if (!hook_active || !hook_ctx) return OS32_ERR_NOSYS;
    if (rop != GFX_ROP_COPY && rop != GFX_ROP_XOR) return OS32_ERR_INVAL;
    int poll = hook_feature5_poll();
    if (poll) return poll;
    if (!gfx_clip_screen(&x, &y, &w, &h, hook_scan.width, hook_scan.height))
        return 0;
    if (hook_deadline(&dl)) return OS32_ERR_IO;
    struct gf3_rect r = {(u32)x, (u32)y, (u32)w, (u32)h};
    int rc = gf3_fill(hook_ctx, &hook_scan, r, color,
                      rop == GFX_ROP_COPY ? GF_HOOK_GXCOPY : GF_HOOK_GXXOR,
                      GF_HOOK_FULL_MASK, dl);
    KDEBUG_ACCOUNT(gfx_counters.hw_ops++);
    hook_ctx->last_rc = rc;
    return rc ? OS32_ERR_IO : 0;
}

int geforce_fill_rect(int x, int y, int w, int h, u8 color)
{
    return geforce_fill_rop(x, y, w, h, color, GFX_ROP_COPY);
}

int geforce_blit(int dx, int dy, int sx, int sy, int w, int h)
{
    u32 dl;
    if (!hook_active || !hook_ctx) return OS32_ERR_NOSYS;
    int poll = hook_feature5_poll();
    if (poll) return poll;
    if (dx < 0 || dy < 0 || sx < 0 || sy < 0) return OS32_ERR_INVAL;
    if ((u32)dx >= hook_scan.width || (u32)sx >= hook_scan.width ||
        (u32)dy >= hook_scan.height || (u32)sy >= hook_scan.height) return 0;
    if (w <= 0 || h <= 0) return 0;
    if ((u32)w > hook_scan.width - (u32)dx) w = hook_scan.width - (u32)dx;
    if ((u32)w > hook_scan.width - (u32)sx) w = hook_scan.width - (u32)sx;
    if ((u32)h > hook_scan.height - (u32)dy) h = hook_scan.height - (u32)dy;
    if ((u32)h > hook_scan.height - (u32)sy) h = hook_scan.height - (u32)sy;
    if (hook_deadline(&dl)) return OS32_ERR_IO;
    struct gf3_rect sr = {(u32)sx, (u32)sy, (u32)w, (u32)h};
    int rc = gf3_copy(hook_ctx, &hook_scan, &hook_scan, sr, (u32)dx, (u32)dy,
                      GF_HOOK_GXCOPY, GF_HOOK_FULL_MASK, dl);
    KDEBUG_ACCOUNT(gfx_counters.hw_ops++);
    hook_ctx->last_rc = rc;
    return rc ? OS32_ERR_IO : 0;
}

/* Submit has checked the whole strided source. Keep each borrowed span
 * inside it, including the short final row. */
int geforce_mono(int x, int y, int w, int h, const u8 *bits, u32 pitch,
                 u8 fg, int bg, int cx, int cy, int cw, int ch)
{
    u8 packed[256];
    if (!hook_active || !hook_ctx) return OS32_ERR_NOSYS;
    if (cw <= 0 || ch <= 0) return 0;
    u32 dx = (u32)cx - (u32)x, dy = (u32)cy - (u32)y;
    u32 rowbytes = ((u32)cw + 7) / 8;
    u32 srcbytes = ((u32)w + 7) / 8;
    if (!bits || w <= 0 || h <= 0 || bg < 0 || bg > 255 ||
        cx < 0 || cy < 0 || cw > w || ch > h ||
        dx > (u32)(w - cw) || dy > (u32)(h - ch) ||
        pitch < srcbytes || (u32)(h - 1) > (U32_MAX - srcbytes) / pitch ||
        rowbytes > sizeof(packed)) return OS32_ERR_INVAL;

    while (ch > 0) {
        const u8 *src = bits + dy * pitch + dx / 8;
        struct gf3_ram ram;
        u32 rows = (u32)ch;
        if (dx % 8) {
            if (rows > sizeof(packed) / rowbytes) rows = sizeof(packed) / rowbytes;
            for (u32 i = 0; i < rows; i++) {
                const u8 *line = src + i * pitch;
                u8 *out = packed + i * rowbytes;
                u32 shift = dx % 8;
                u32 j = 0;
                /* Four output bytes share one unaligned source window. */
                for (; j + 4 < rowbytes; j += 4) {
                    u32 word;
                    __builtin_memcpy(&word, line + j, sizeof(word));
                    if (__BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__) word = __builtin_bswap32(word);
                    word <<= shift;
                    word |= line[j + 4] >> (8 - shift);
                    if (__BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__) word = __builtin_bswap32(word);
                    __builtin_memcpy(out + j, &word, sizeof(word));
                }
                for (; j + 1 < rowbytes; ++j)
                    out[j] = (line[j] << shift) | (line[j + 1] >> (8 - shift));
                /* The last pixel can end in the last available source byte. */
                u32 tail = line[j] << shift;
                if (shift + (u32)cw > rowbytes * 8)
                    tail |= line[j + 1] >> (8 - shift);
                out[j] = tail & (0xffU << ((0u - (u32)cw) & 7));
            }
            ram = (struct gf3_ram){packed, rows * rowbytes, rowbytes};
        } else {
            ram = (struct gf3_ram){(void *)src, (rows - 1) * pitch + rowbytes, pitch};
        }
        struct gf3_rect r = {(u32)cx, (u32)cy, (u32)cw, rows};
        u32 dl;
        int rc = hook_feature5_poll();
        if (rc) return rc;
        if (hook_deadline(&dl)) return OS32_ERR_IO;
        rc = gf3_mono(hook_ctx, &hook_scan, r, &ram, fg, (u32)bg, false, r, dl);
        KDEBUG_ACCOUNT(gfx_counters.hw_ops++);
        hook_ctx->last_rc = rc;
        if (rc) return OS32_ERR_IO;
        dy += rows;
        cy += (int)rows;
        ch -= (int)rows;
    }
    return 0;
}
