/*	$NetBSD: r128fb.c,v 1.51 2026/11/30 10:43:11 macallan Exp $	*/

/*
 * Copyright (c) 2007, 2012 Michael Lorenz
 * All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 * 1. Redistributions of source code must retain the above copyright
 *    notice, this list of conditions and the following disclaimer.
 * 2. Redistributions in binary form must reproduce the above copyright
 *    notice, this list of conditions and the following disclaimer in the
 *    documentation and/or other materials provided with the distribution.
 *
 * THIS SOFTWARE IS PROVIDED BY THE AUTHOR ``AS IS'' AND ANY EXPRESS OR
 * IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED WARRANTIES
 * OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE DISCLAIMED.
 * IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR ANY DIRECT, INDIRECT,
 * INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT
 * NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
 * DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
 * THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF
 * THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */
/* NetBSD r128fb_putpalreg, RAGE128_DRV_DESIGN §8.1. */
#include "r128.h"
#include "sys/hal/gfx/palette.h"
#include "r128_reg.h"

u32 r128_colors[256];

static void write_colors(u32 first, u32 count)
{
    if (r128_mode_now()->format != GFX_FMT_PACKED8) return;
    reg_update(DAC_CNTL, 1u << 5, 1u << 8);
    for (u32 i = first; i < first + count; i++) {
        reg_write(PALETTE_INDEX, i);
        reg_write(PALETTE_DATA, r128_colors[i]);
    }
}

void r128_leave(void)
{
    for (u32 i = 0; i < 256; i++) {
        const u8 *rgb = r128->clut[i];
        r128_colors[i] = (u32)rgb[0] << 16 | (u32)rgb[1] << 8 | rgb[2];
    }
    r128_table_old = 1;
    write_colors(0, 256);
}

void r128_enter(void)
{
    for (u32 i = 0; i < 256; i++) r128_colors[i] = gfx_palette_default256(i);
    r128_table_old = 1;
    write_colors(0, 256);
    gfx2_pal_set(0, 256, r128_colors);
    for (u32 i = 0; i < 16; i++) palette_shadow_rgb(i, r128_colors[i]);
}

int r128_palette(void *ctx, u32 first, u32 count, const u32 *rgb)
{
    (void)ctx;
    if (!rgb || first >= 256 || !count || count > 256 - first) return OS32_ERR_INVAL;
    for (u32 i = 0; i < count; i++) r128_colors[first + i] = rgb[i] & 0xffffff;
    r128_table_old = 1;
    write_colors(first, count);
    return 0;
}

void r128_dac_reload(void)
{
    write_colors(0, 256);
}

void r128_dac_ramp(u32 bytes)
{
    r128_table_old = 1;
    reg_update(DAC_CNTL, 1u << 5, 1u << 8);
    for (u32 i = 0; i < 256; i++) {
        u32 rb = bytes == 2 ? ((i >> 3) * 255 + 15) / 31 : i;
        u32 g = bytes == 2 ? ((i >> 2) * 255 + 31) / 63 : i;
        reg_write(PALETTE_INDEX, i);
        reg_write(PALETTE_DATA, rb << 16 | g << 8 | rb);
    }
}
