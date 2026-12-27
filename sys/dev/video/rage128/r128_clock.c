/*
 * Copyright 2000 ATI Technologies Inc., Markham, Ontario, and
 *                VA Linux Systems Inc., Fremont, California.
 *
 * All Rights Reserved.
 *
 * Permission is hereby granted, free of charge, to any person obtaining
 * a copy of this software and associated documentation files (the
 * "Software"), to deal in the Software without restriction, including
 * without limitation on the rights to use, copy, modify, merge,
 * publish, distribute, sublicense, and/or sell copies of the Software,
 * and to permit persons to whom the Software is furnished to do so,
 * subject to the following conditions:
 *
 * The above copyright notice and this permission notice (including the
 * next paragraph) shall be included in all copies or substantial
 * portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,
 * EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF
 * MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND
 * NON-INFRINGEMENT.  IN NO EVENT SHALL ATI, VA LINUX SYSTEMS AND/OR
 * THEIR SUPPLIERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY,
 * WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER
 * DEALINGS IN THE SOFTWARE.
 */

/* RAGE128_DRV_DESIGN §6, X.Org xf86-video-r128 r128_crtc.c.
 * Frequencies in 10 kHz after rounding the mode clock. */
#include "r128_clock.h"

const struct r128_mode r128_native = {
    154000, 1920, 1968, 2000, 2080, 1200, 1203, 1209, 1235, 0, 1, 0
};

static u32 rounded(u32 n, u32 d)
{
    return (n + d / 2) / d;
}

static u32 sync_width(u32 width, u32 limit)
{
    return !width ? 1 : width > limit ? limit : width;
}

/* Caller supplies GEN, EXT and the surface offset. Preserve cursor and blanking. */
int r128_clock(const struct r128_mode *m, unsigned bpp, u32 rd, u32 ref, u32 xclk,
               u32 mem, struct r128_regs *r)
{
    static const u8 post[] = {1, 2, 4, 8, 3, 0, 6, 12};
    static const struct timing {
        unsigned mb, trcd, trp, twr, cl, tr2w, loop;
    } ram[] = {
        {8,3,3,1,3,1,17}, {4,1,2,1,2,1,16}, {4,3,3,2,3,1,16}, {4,3,3,1,3,1,16}
    };
    const struct timing *t = &ram[mem == 4 ? 3 : (mem & 3) == 3 ? 0 : mem & 3];
    u32 pixel = rounded(m->khz, 10), code, pll = 0;
    if (!rd || !ref || !xclk || (bpp != 8 && bpp != 16 && bpp != 32)) return 0;
    for (code = 0; code < sizeof(post); code++) {
        pll = pixel * post[code];
        if (pll >= 12500 && pll <= 25000) break;
    }
    if (code == sizeof(post)) return 0;
    u32 fb = rounded(rd * pll, ref);
    if (!fb || fb > 0x7ff) return 0;
    u32 v = rounded(ref * fb, rd * post[code]);
    if (!v) return 0;
    u32 x = rounded(xclk * 128, v * bpp), p = 1;
    for (u32 n = x; n; n >>= 1) p++;
    if (p > 11) return 0;
    u32 shift = 11 - p;
    u32 precise = rounded((xclk * 128) << shift, v * bpp);
    u32 off = precise * 28;
    u32 on = (4*t->mb + 3*(t->trcd > 2 ? t->trcd-2 : 0) +
              2*t->trp + t->twr + t->cl + t->tr2w + x) << shift;
    if (on + t->loop >= off) return 0;
    r->div = fb | code << 16;
    r->dda = precise | p << 16 | t->loop << 20;
    r->on_off = on << 16 | off;
    u32 depth = bpp == 8 ? 2 : bpp == 16 ? 4 : 6;
    u32 adjust = bpp == 8 ? 0x12 : bpp == 16 ? 9 : 5;
    r->gen = (r->gen & (1u << 16)) | (3u << 24) | depth << 8 | m->double_scan;
    r->ext |= (1u << 3) | (1u << 6) | (1u << 15);
    r->htotal = (m->ht/8 - 1) | (m->width/8 - 1) << 16;
    r->hsync = (m->hs - 8 + adjust) | sync_width((m->he-m->hs)/8, 63) << 16 | m->hneg << 23;
    r->vtotal = (m->vt - 1) | (m->height - 1) << 16;
    r->vsync = (m->vs - 1) | sync_width(m->ve-m->vs, 31) << 16 | m->vneg << 23;
    return 1;
}

#include "r128.h"
#include "r128_reg.h"
#include "idle_work.h"

static void select_pll(volatile u8 *base, u8 index)
{
    u32 word = mmio_rd32_le(base + CLOCK_CNTL_INDEX);
    mmio_wr32_le(base + CLOCK_CNTL_INDEX, (word & ~255u) | index);
}

u32 r128_pll_read(volatile u8 *base, u8 index)
{
    select_pll(base, index);
    return mmio_rd32_le(base + CLOCK_CNTL_DATA);
}

void r128_pll_store(u8 index, u32 value)
{
    select_pll(r128->mmio, index | 0x80);
    reg_write(CLOCK_CNTL_DATA, value);
}

static void pll_update(u8 index, u32 mask, u32 value)
{
    u32 old = r128_pll_read(r128->mmio, index);
    r128_pll_store(index, (old & ~mask) | (value & mask));
}

static int wait_update(void)
{
    u32 start = r128->now_us();
    while (r128_pll_read(r128->mmio, 3) & 0x8000) {
        u32 elapsed = r128->now_us() - start;
        if (elapsed >= 10000) return OS32_ERR_IO;
        if (elapsed >= 200) idle_wait_step();
    }
    return 0;
}

void r128_ecp(u32 khz)
{
    pll_update(8, 0x300, khz < 125000 ? 0 : khz < 250000 ? 0x100 : 0x200);
}

int r128_pll_write(const struct r128_regs *r)
{
    pll_update(8, 3, 0);
    pll_update(2, 0x30001, 0x30001);
    reg_update(CLOCK_CNTL_INDEX, 0x300, 0x300);
    pll_update(3, 0x3ff, r128_rd);
    pll_update(7, 0x7ff, r->div);
    pll_update(7, 0x70000, r->div);
    if (wait_update()) return OS32_ERR_IO;
    pll_update(3, 0x8000, 0x8000);
    if (wait_update()) return OS32_ERR_IO;
    pll_update(9, ~0u, 0);
    pll_update(2, 0x30003, 0);
    u32 start = r128->now_us();
    while (r128->now_us() - start < 5000)
        if (r128->now_us() - start >= 200) idle_wait_step();
    pll_update(8, 3, 3);
    if ((mmio_rd32_le(r128->mmio + CLOCK_CNTL_INDEX) & 0x300) != 0x300 ||
        (r128_pll_read(r128->mmio, 8) & 3) != 3 ||
        (r128_pll_read(r128->mmio, 3) & 0x3ff) != r128_rd ||
        ((r128_pll_read(r128->mmio, 7) ^ r->div) & 0x707ff)) return OS32_ERR_IO;
    return 0;
}
