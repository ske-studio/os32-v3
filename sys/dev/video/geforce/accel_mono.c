/*
 * Copyright 2009 Ben Skeggs
 * Copyright 2008 Stuart Bennett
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
/* GF_FEAT3_DESIGN section 6: nv04_fbcon.c:105-124 (MIT, v6.1).
 * OS32 adds checked spans, arbitrary RAM pitch and bounded scratch packing. */
#include "accel.h"
#include "endian_le.h"

/* nv04_fbcon.c:105-124,246-252: GDI mono methods, SRCCOPY and CGA6.
 * Field masks: xf86-video-nouveau/src/hwdefs/nv01_2d.xml.h:1278-1314. */
#define MONO_OPERATION 0x02fcU
#define MONO_COLOR_FORMAT 0x0300U
#define MONO_FORMAT 0x0304U
/* X.Org nv01_2d.xml.h, NV04_GDI_CLIP_C_POINT0 and MONOCHROME_COLOR1_C. */
#define MONO_SETUP_C 0x07ecU
#define MONO_DATA_C 0x0800U
#define MONO_SETUP 0x0be4U
#define MONO_DATA 0x0c00U
#define MONO_SRCCOPY 3U
#define MONO_CGA6 1U
#define MONO_BYTE_BITS 8U
#define MONO_FIELD_MAX 0xffffU

static int mono(struct gf3_ctx *c, const struct gf3_surface *s,
             struct gf3_rect r, const struct gf3_ram *bits, u32 fg, u32 bg, bool transparent,
             struct gf3_rect clip, u32 dl, bool wait)
{
    struct gf3_format fmt;
    struct gf3_span dst, ram;
    struct gf2_fence fence;
    u32 left, top, right, bottom, rowbytes, padded, words;
    u32 v[7], row = 0, byte = 0;
    int rc = GF3_EINVAL;

    if (!c) return rc;
    if (!c->ch || !s || !bits) goto done;
    rc = gf2_fault_check(c->ch);
    if (rc) goto done;
    if (!c->ready || c->epoch != c->ch->epoch || c->ch->state != GF2_RUN) {
        rc = GF3_ESTATE;
        goto done;
    }
    rc = GF3_OK;
    if (!r.w || !r.h) goto done;
    rc = gf3_surface_check(c, s, r, GF3_USE_GDI, &fmt, &dst);
    if (rc) goto done;

    /* Intersect without computing a possibly overflowing clip endpoint. */
    left = r.x > clip.x ? r.x : clip.x;
    top = r.y > clip.y ? r.y : clip.y;
    right = r.x + r.w;
    bottom = r.y + r.h;
    rc = GF3_OK;
    if (!clip.w || !clip.h || left >= right || top >= bottom) goto done;
    if (clip.w < right - clip.x) right = clip.x + clip.w;
    if (clip.h < bottom - clip.y) bottom = clip.y + clip.h;
    if (left >= right || top >= bottom) goto done;

    rowbytes = (r.w + MONO_BYTE_BITS - 1) / MONO_BYTE_BITS;
    padded = rowbytes * MONO_BYTE_BITS;
    if (padded > MONO_FIELD_MAX || right > MONO_FIELD_MAX ||
        bottom > MONO_FIELD_MAX) {
        rc = GF3_ERANGE;
        goto done;
    }
    rc = gf3_ram_check(bits, rowbytes, r.h, &ram);
    if (rc) goto done;
    rc = gf3_surface_set(c, s, s, true, dl);
    if (rc) goto done;
    if (transparent) {
        /* SRCCOPY writes 0 where a bit is clear. The ROP path drops those
         * pixels (xf86-video-nv nv_xaa.c, one-color expand). */
        rc = gf3_rop3_set(c, GF3_SUBC_GDI, 0xcc, NULL, s->fmt, dl);
    } else {
        v[0] = MONO_SRCCOPY;
        rc = gf2_emit(c->ch, GF3_SUBC_GDI, MONO_OPERATION, false, v, 1, dl);
    }
    if (rc) goto done;
    v[0] = fmt.gdi;
    rc = gf2_emit(c->ch, GF3_SUBC_GDI, MONO_COLOR_FORMAT, false, v, 1, dl);
    if (rc) goto done;
    v[0] = MONO_CGA6;
    rc = gf2_emit(c->ch, GF3_SUBC_GDI, MONO_FORMAT, false, v, 1, dl);
    if (rc) goto done;
    /* The engine drops a pixel whose bits above the color are zero. */
    u32 high = fmt.cpp == 1 ? 0xffffff00U : fmt.cpp == 2 ? 0xffff0000U :
               s->fmt == GF3_XRGB8888 ? 0xff000000U : 0;
    fg |= high;
    bg |= high;
    v[0] = (top << 16) | left;
    v[1] = (bottom << 16) | right;
    u32 n = 2;
    if (!transparent) v[n++] = bg;
    v[n++] = fg;
    v[n++] = (r.h << 16) | padded;
    if (!transparent) v[n++] = (r.h << 16) | r.w;
    v[n++] = (r.y << 16) | r.x;
    rc = gf2_emit(c->ch, GF3_SUBC_GDI, transparent ? MONO_SETUP_C : MONO_SETUP, false, v, n, dl);
    if (rc) goto done;

    /* surface_check bounds w/h to 16 bits, so this product fits u32.
     * Rows are byte-aligned, not dword-aligned (nv04_fbcon.c:114). */
    words = (rowbytes * r.h + sizeof(u32) - 1) / sizeof(u32);
    const u8 *line = bits->ptr;
    bool direct = __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__ && !(rowbytes & 3) &&
                  bits->pitch == rowbytes && !((uptr)line & 3);
    while (words) {
        u32 count = words > GF3_MONO_BATCH_WORDS ? GF3_MONO_BATCH_WORDS : words;
        const u32 *data = c->scratch;
        u32 i = 0;
        if (direct) {
            data = (const u32 *)line;
            line += count * sizeof(u32);
            i = count;
        }
        for (; i < count; ++i) {
            if (rowbytes - byte >= sizeof(u32)) {
                c->scratch[i] = le32_rd(line + byte);
                byte += sizeof(u32);
                if (byte == rowbytes) { byte = 0; if (++row < r.h) line += bits->pitch; }
                continue;
            }
            u32 word = 0;
            for (u32 b = 0; b < sizeof(u32) && row < r.h; ++b) {
                word |= (u32)line[byte] << (b * MONO_BYTE_BITS);
                if (++byte == rowbytes) { byte = 0; if (++row < r.h) line += bits->pitch; }
            }
            c->scratch[i] = word;
        }
        rc = gf2_emit(c->ch, GF3_SUBC_GDI, transparent ? MONO_DATA_C : MONO_DATA, false, data, count, dl);
        if (rc) goto done;
        words -= count;
    }
    if (!wait) goto done;
    rc = gf2_fence_emit(c->ch, &fence, dl);
    if (!rc) rc = gf2_fence_wait(c->ch, fence, dl);
done:
    c->last_rc = rc;
    return rc;
}

int gf3_mono_emit(struct gf3_ctx *c, const struct gf3_surface *s,
             struct gf3_rect r, const struct gf3_ram *bits, u32 fg, u32 bg, bool transparent,
             struct gf3_rect clip, u32 dl)
{
    return mono(c, s, r, bits, fg, bg, transparent, clip, dl, false);
}

int gf3_mono(struct gf3_ctx *c, const struct gf3_surface *s,
             struct gf3_rect r, const struct gf3_ram *bits, u32 fg, u32 bg, bool transparent,
             struct gf3_rect clip, u32 dl)
{
    return mono(c, s, r, bits, fg, bg, transparent, clip, dl, true);
}
