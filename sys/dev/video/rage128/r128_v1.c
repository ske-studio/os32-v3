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
/* NetBSD r128fb_init, RAGE128_DRV_DESIGN §§8.1, 8.5. */
#include "r128_send.h"
#include "r128.h"
#include "r128_disp.h"
#include "r128_reg.h"
#include "kprintf.h"
#include "kstring.h"

static int failed;
static int probe(void) { return !failed; }
static void shutdown(void) { }

static void fail(const char *step, int rc)
{
    failed = 1;
    kprintf(KLOG_ATTR, "[rage128] init step=%s rc=%d\n", step, rc);
}

/* 影と走査の両方を黒にする。前の持ち主の絵を残さない (of_fb_reset_frame と同じ)。 */
static void clear(void)
{
    kmemset(r128->backend->bb_base, 0, r128->of_width * r128->of_height);
    r128_scan(r128->backend->bb_base, 0);
}

/* STUB(rage-cold): 冷えたカードでは、選んだ行が今の行でも必ず書く */
static void init(void)
{
    GfxBackend *be = r128->backend;
    if (!be->bb_base || be->bb_pitch != r128->of_width ||
        be->bb_size < be->bb_pitch * r128->of_height) {
        fail("shadow", OS32_ERR_INVAL);
        return;
    }
    r128_send_stop();
    reg_update(CRTC_EXT_CNTL, 0, 1u << 10);
    if (r128_flush(r128->now_us(), R128_WAIT_US)) {
        fail("flush", OS32_ERR_IO);
        return;
    }
    reg_update(CONFIG_CNTL, 3, 0);
    reg_write(CRTC_OFFSET_CNTL, 0);
    if (r128_mode_switch(r128_mode_scan(be->selected_mode))) {
        be->selected_mode = r128_mode_of();
        if (r128_mode_switch(be->selected_mode)) {
            fail("mode", OS32_ERR_IO);
            return;
        }
    }
    *r128->height = be->selected_mode->height;
    r128_enter();
    clear();
    r128_mode_light();
}

static int dpms(u8 head, u32 state)
{
    if (head || state > GFX2_DPMS_OFF) return OS32_ERR_INVAL;
    reg_update(CRTC_EXT_CNTL, 7u << 8, (state ? state | 4u : 0) << 8);
    return 0;
}

static int query(GFX_ScreenInfo *out)
{
    if (!out) return OS32_ERR_INVAL;
    *out = (GFX_ScreenInfo){.width = r128->backend->selected_mode->width,
        .height = r128->backend->selected_mode->height,
        .lease_first = 16, .lease_count = 240,
        .bpp = pixel_bytes(r128_mode_scan(r128->backend->selected_mode)->format) * 8, .format = GFX_FMT_PACKED8};
    return 0;
}

static int child_defaults(void)
{
    kmemset(r128->backend->bb_base, 0, r128->of_width * r128->of_height);
    int rc = r128_front_clear();
    if (rc) return rc;
    r128_enter();
    return 0;
}

static void palette(int first, int count, const u8 *rgb)
{
    struct gfx2_adapter *a = gfx2_active();
    if (a) (void)gfx2_palette_update_v1(a, first, count, rgb);
}

static int set_mode(u32 id)
{
    const GfxMode *m;
    return !r128_mode_find(id, &m) && m->format == GFX_FMT_PACKED8 ? 0 : OS32_ERR_NOSYS;
}

const GfxBackend r128_v1 = {
    .name = "rage128", .probe = probe, .init = init, .shutdown = shutdown,
    .query = query, .child_defaults = child_defaults, .present_rect = r128_present,
    .set_palette = palette, .enter = r128_enter, .leave = r128_leave,
    .set_mode = set_mode, .bb_format = GFX_BB_PACKED8,
    .layers = &r128_layers,
    .dpms = dpms, .v2 = &r128_v2, .native_ops = &r128_draw, .native_release = r128_release
};
