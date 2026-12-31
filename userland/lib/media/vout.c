#include "media_int.h"
#include "os32_gfx2_ext2d.h"

static int lum[256], red[256], gu[256], gv[256], blue[256];
static u8 ri[307], gi[307], bi[307];
static const u8 dither[4][4] = {
    {1,27,7,33}, {39,14,46,20}, {11,36,4,30}, {49,24,43,17}
};

static void tables(void)
{
    for (int i = 0; i < 256; i++) {
        lum[i] = 74 * (i - 16) + 32;
        red[i] = 102 * (i - 128);
        gu[i] = -25 * (i - 128);
        gv[i] = -52 * (i - 128);
        blue[i] = 129 * (i - 128);
    }
    for (int i = 0; i < 306; i++) {
        ri[i] = 16 + i / 51 * 36;
        gi[i] = i / 51 * 6;
        bi[i] = i / 51;
    }
}

#define CLIP(c) ((c) < 0 ? 0 : (c) > 16383 ? 255 : (c) >> 6)
static inline void put_word(u8 *dst, uint32_t word)
{
#if __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__
    word = __builtin_bswap32(word);
#endif
    __builtin_memcpy(dst, &word, 4);
}

#if defined(__i386__) || defined(__x86_64__)
#include <mmintrin.h>
__attribute__((target("mmx")))
#endif
static __attribute__((noinline)) void vout_yuv_row(u8 *dst, const u8 *y,
    const u8 *cb, const u8 *cr, u32 w, u32 fmt, u32 sy)
{
    const u8 *phase = dither[sy & 3];
    u32 x = 0;
#if defined(__i386__) || defined(__x86_64__)
    /* media_open checked MMX. Duplicate each chroma sample horizontally. */
    const __m64 zero = _mm_setzero_si64();
    const __m64 d = _mm_set_pi16(phase[3], phase[2], phase[1], phase[0]);
    for (; x + 8 <= w; x += 8) {
        __m64 yy = *(const __m64 *)(y + x), u, v, red8[2], green8[2], blue8[2];
        int a, b;
        __builtin_memcpy(&a, cb + x/2, 4);
        __builtin_memcpy(&b, cr + x/2, 4);
        u = _mm_sub_pi16(_mm_unpacklo_pi8(_mm_cvtsi32_si64(a), zero), _mm_set1_pi16(128));
        v = _mm_sub_pi16(_mm_unpacklo_pi8(_mm_cvtsi32_si64(b), zero), _mm_set1_pi16(128));
        for (int j = 0; j < 2; j++) {
            __m64 l = j ? _mm_unpackhi_pi8(yy, zero) : _mm_unpacklo_pi8(yy, zero);
            __m64 p = j ? _mm_unpackhi_pi16(u,u) : _mm_unpacklo_pi16(u,u);
            __m64 q = j ? _mm_unpackhi_pi16(v,v) : _mm_unpacklo_pi16(v,v);
#define MUL(t,k) _mm_mullo_pi16(t, _mm_set1_pi16(k))
#define CHANNEL(t) _mm_srai_pi16(_mm_adds_pi16(l, t), 6)
            l = _mm_add_pi16(MUL(l,74), _mm_set1_pi16(32 - 16*74));
            red8[j] = CHANNEL(MUL(q,102));
            green8[j] = CHANNEL(_mm_add_pi16(MUL(p,-25), MUL(q,-52)));
            blue8[j] = CHANNEL(MUL(p,129));
#undef CHANNEL
#undef MUL
        }
        __m64 r = _mm_packs_pu16(red8[0], red8[1]);
        __m64 g = _mm_packs_pu16(green8[0], green8[1]);
        __m64 b8 = _mm_packs_pu16(blue8[0], blue8[1]);
        if (fmt == GFX2_FMT_XRGB8888) {
            __m64 bg = _mm_unpacklo_pi8(b8,g), rz = _mm_unpacklo_pi8(r,zero);
            __m64 hi = _mm_unpackhi_pi8(b8,g), rh = _mm_unpackhi_pi8(r,zero);
            __m64 *out = (__m64 *)(dst + 4*x);
            out[0] = _mm_unpacklo_pi16(bg,rz);
            out[1] = _mm_unpackhi_pi16(bg,rz);
            out[2] = _mm_unpacklo_pi16(hi,rh);
            out[3] = _mm_unpackhi_pi16(hi,rh);
        } else if (fmt == GFX2_FMT_RGB565) {
            r = _mm_and_si64(r, _mm_set1_pi8(-8));
            g = _mm_and_si64(g, _mm_set1_pi8(-4));
            b8 = _mm_srli_pi16(_mm_and_si64(b8, _mm_set1_pi8(-8)), 3);
            __m64 *out = (__m64 *)(dst + 2*x);
            out[0] = _mm_or_si64(_mm_unpacklo_pi8(b8,r), _mm_slli_pi16(_mm_unpacklo_pi8(g,zero),3));
            out[1] = _mm_or_si64(_mm_unpackhi_pi8(b8,r), _mm_slli_pi16(_mm_unpackhi_pi8(g,zero),3));
        } else {
            __m64 n[2];
            for (int j = 0; j < 2; j++) {
                /* 0〜304 では、1286 を掛けた上の 16 bit が 51 で割った商と同じ */
#define LEVEL(c) _mm_mulhi_pi16(_mm_add_pi16(j ? _mm_unpackhi_pi8(c,zero) : _mm_unpacklo_pi8(c,zero), d), _mm_set1_pi16(1286))
                n[j] = _mm_add_pi16(
                    _mm_add_pi16(_mm_mullo_pi16(LEVEL(r), _mm_set1_pi16(36)), _mm_set1_pi16(16)),
                    _mm_add_pi16(_mm_mullo_pi16(LEVEL(g), _mm_set1_pi16(6)), LEVEL(b8)));
#undef LEVEL
            }
            *(__m64 *)(dst + x) = _mm_packs_pu16(n[0], n[1]);
        }
    }
    _mm_empty();
#endif
    /* 幅は偶数。末尾だけ 2 画素になる。 */
    for (; x < w; x += 4) {
        uint32_t yy = 0, packed = 0;
        u16 cb2 = 0, cr2 = 0;
        int count = w - x >= 4 ? 4 : 2;
        if (count == 4) {
            __builtin_memcpy(&yy, y + x, 4);
            __builtin_memcpy(&cb2, cb + x/2, 2);
            __builtin_memcpy(&cr2, cr + x/2, 2);
        } else {
            __builtin_memcpy(&yy, y + x, 2);
            __builtin_memcpy(&cb2, cb + x/2, 1);
            __builtin_memcpy(&cr2, cr + x/2, 1);
        }
#if __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__
        yy = __builtin_bswap32(yy);
        cb2 = __builtin_bswap16(cb2);
        cr2 = __builtin_bswap16(cr2);
#endif
        for (int i = 0; i < count; i++) {
            int l = lum[(yy >> (8*i)) & 255];
            int u = (cb2 >> (8*(i/2))) & 255, v = (cr2 >> (8*(i/2))) & 255;
            int r = CLIP(l + red[v]), g = CLIP(l + gu[u] + gv[v]), b = CLIP(l + blue[u]);
            if (fmt == GFX2_FMT_INDEX8) {
                int d = phase[i];
                packed |= (uint32_t)(ri[r+d] + gi[g+d] + bi[b+d]) << (8*i);
            } else if (fmt == GFX2_FMT_RGB565) {
                uint32_t c = ((r & 248) << 8) | ((g & 252) << 3) | (b >> 3);
                packed |= c << (16*(i & 1));
                if (i & 1) {
                    put_word(dst + 2*(x+i-1), packed);
                    packed = 0;
                }
            } else {
                put_word(dst + 4*(x+i), (r << 16) | (g << 8) | b);
            }
        }
        if (fmt == GFX2_FMT_INDEX8) {
            if (count == 4) put_word(dst + x, packed);
            else {
                dst[x] = packed;
                dst[x+1] = packed >> 8;
            }
        }
    }
}

#if defined(__i386__) || defined(__x86_64__)
__attribute__((target("mmx")))
#endif
static __attribute__((noinline)) void vout_uv_row(u8 *dst, const u8 *cb, const u8 *cr, u32 n)
{
    u32 x = 0;
#if defined(__i386__) || defined(__x86_64__)
    for (; x + 8 <= n; x += 8) {
        __m64 u = *(const __m64 *)(cb + x), v = *(const __m64 *)(cr + x);
        __m64 *out = (__m64 *)(dst + 2*x);
        out[0] = _mm_unpacklo_pi8(u, v);
        out[1] = _mm_unpackhi_pi8(u, v);
    }
    _mm_empty();
#endif
    for (; x + 2 <= n; x += 2) {
        u16 u, v;
        __builtin_memcpy(&u, cb + x, 2);
        __builtin_memcpy(&v, cr + x, 2);
#if __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__
        uint32_t pair = ((uint32_t)(u & 0xff00) << 16) | ((v & 0xff00) << 8) |
                        ((u & 255) << 8) | (v & 255);
#else
        uint32_t pair = (u & 255) | ((v & 255) << 8) |
                        ((u & 0xff00) << 8) | ((uint32_t)(v & 0xff00) << 16);
#endif
        __builtin_memcpy(dst + 2*x, &pair, 4);
    }
    if (x < n) {
        dst[2*x] = cb[x];
        dst[2*x+1] = cr[x];
    }
}

#if defined(__i386__) || defined(__x86_64__)
__attribute__((target("mmx")))
#endif
static __attribute__((noinline)) void vout_yuy2_row(u8 *dst, const u8 *y,
    const u8 *cb, const u8 *cr, u32 w)
{
    u32 x = 0;
#if defined(__i386__) || defined(__x86_64__)
    for (; x + 8 <= w; x += 8) {
        int a, b;
        __builtin_memcpy(&a, cb + x/2, 4);
        __builtin_memcpy(&b, cr + x/2, 4);
        __m64 uv = _mm_unpacklo_pi8(_mm_cvtsi32_si64(a), _mm_cvtsi32_si64(b));
        __m64 yy = *(const __m64 *)(y + x);
        __m64 *out = (__m64 *)(dst + 2*x);
        out[0] = _mm_unpacklo_pi8(yy, uv);
        out[1] = _mm_unpackhi_pi8(yy, uv);
    }
    _mm_empty();
#endif
    for (; x + 4 <= w; x += 4) {
        uint32_t l;
        u16 u, v;
        __builtin_memcpy(&l, y + x, 4);
        __builtin_memcpy(&u, cb + x/2, 2);
        __builtin_memcpy(&v, cr + x/2, 2);
#if __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__
        l = __builtin_bswap32(l);
        u = __builtin_bswap16(u);
        v = __builtin_bswap16(v);
#endif
        put_word(dst + 2*x, (l & 255) | ((u & 255) << 8) | ((l & 0xff00) << 8) |
                 ((uint32_t)v << 24));
        put_word(dst + 2*x + 4, ((l >> 16) & 255) | (u & 0xff00) |
                 ((l >> 8) & 0xff0000) | ((uint32_t)(v & 0xff00) << 16));
    }
    if (x < w)
        put_word(dst + 2*x, y[x] | (cb[x/2] << 8) | (y[x+1] << 16) |
                 ((uint32_t)cr[x/2] << 24));
}

static int overlay_set(MVout *v, int i, u32 check)
{
    GFX2_VideoOverlaySet set = {
        .h = {.code = GFX2_EXT_OVERLAY_SET, .bytes = sizeof(set)}, .check = check,
        .f = v->up[i].frame, .src = {0,0,v->w,v->h}, .target = v->target,
        .filter = v->filter
    };
    return gfx2_draw_extended(v->g, NULL, NULL, NULL, &set.h);
}

static int overlay_open(MVout *v, u32 fmt, u32 pool, u32 filter)
{
    v->filter = filter;
    int n = 0;
    while (n < 2 && !gfx2_video_create(v->a, v->ag, fmt, v->w, v->h,
                                       pool, &v->up[n])) n++;
    if (n == 2 && overlay_set(v, 0, 1) == GFX2_HOW_HW) return 1;
    while (n) gfx2_video_free(v->a, v->ag, &v->up[--n]);
    return 0;
}

static int overlay_black(MVout *v)
{
    void *va;
    u32 pitch, sid = v->up[0].frame.p[0].sid;
    int rc = kapi->gfx2_lock(sid, 0, &va, &pitch);
    if (rc) return rc;
    for (u32 y = 0; y < v->h; y++)
        for (u32 x = 0; x < v->w; x += 2)
            put_word((u8 *)va + y*pitch + 2*x, 0x80108010u);
    rc = kapi->gfx2_unlock(sid);
    return rc ? rc : overlay_set(v, 0, 0);
}

static int overlay_show(MVout *v, const MFrame *f)
{
    int i = v->up_i ^ 1;
    const GFX2_VideoFrame *frame = &v->up[i].frame;
    int nv12 = frame->fmt == GFX2_VIDEO_FMT_NV12;
    int yuy2 = frame->fmt == GFX2_VIDEO_FMT_YUY2;
    int planes = yuy2 ? 1 : nv12 ? 2 : 3;
    for (int p = 0; p < planes; p++) {
        void *va;
        u32 pitch, sid = frame->p[p].sid;
        int rc = kapi->gfx2_lock(sid, 0, &va, &pitch);
        if (rc) return rc;
        for (u32 y = 0; y < (p ? v->h/2 : v->h); y++) {
            u8 *row = (u8 *)va + y * pitch;
            const u8 *src = f->pl[p] + y * f->pitch[p];
            if (yuy2)
                vout_yuy2_row(row, src, f->pl[1] + y/2 * f->pitch[1],
                              f->pl[2] + y/2 * f->pitch[2], v->w);
            else if (p && nv12)
                vout_uv_row(row, src, f->pl[2] + y * f->pitch[2], v->w/2);
            else memcpy(row, src, p ? v->w/2 : v->w);
        }
        rc = kapi->gfx2_unlock(sid);
        if (rc) return rc;
        if (!p && v->pump && sndl_pump()) return OS32_ERR_IO;
    }
    int rc = overlay_set(v, i, 0);
    if (!rc) v->up_i = i;
    return rc;
}

void vout_close(MVout *v)
{
    if (v->dec)
        for (int i = 0; i < 3; i++) gfx2_video_free(v->a, v->ag, &v->fa[i]);
    if (v->hw) {
        GFX2_VideoOverlayOff off = {.h = {.code = GFX2_EXT_OVERLAY_OFF, .bytes = sizeof(off)}};
        gfx2_draw_extended(v->g, NULL, NULL, NULL, &off.h);
        for (int i = 0; i < 2; i++) gfx2_video_free(v->a, v->ag, &v->up[i]);
        return;                         /* 裏の面は vout_open の黒のまま */
    }
    /* mplay keeps GX open across files, including subsequent audio. */
    GXSurface *screen;
    GXColor black = v->cpp == 1 ? (GXColor){GX_COLOR_INDEX,0} : (GXColor){GX_COLOR_ARGB,0xff000000};
    if (!gfx2_draw_screen(v->g, &screen) &&
        !gfx2_draw_fill(screen, (GXRect){0,0,v->sw,v->sh}, black))
        gfx2_draw_present(v->g, NULL);
    free(v->line);
    free(v->out);
    free(v->xmap);
}

static int decode_frames(MVout *v, u32 fw, u32 fh, int hw)
{
    u32 fmt = hw ? GFX2_VIDEO_FMT_NV12 : GFX2_VIDEO_FMT_I420;
    u32 pool = hw ? GFX2_POOL_VRAM : GFX2_POOL_SYSMEM;
    int n = 0;
    while (n < 3 && !gfx2_video_create(v->a, v->ag, fmt, fw, fh, pool, &v->fa[n])) n++;
    if (n == 3) {
        if (!hw) return 1;
        v->blit = (GFX2_VideoBlitArgs){
            .check = 1, .f = v->fa[0].frame, .src = {0,0,v->w,v->h}, .target = v->target,
            .op = GFX2_VIDEO_OP_BLIT, .filter = GFX2_VIDEO_FILTER_BILINEAR
        };
        if (gfx2_video_blit(v->g, v->screen, &v->blit) == GFX2_HOW_HW) return 1;
    }
    while (n) gfx2_video_free(v->a, v->ag, &v->fa[--n]);
    return 0;
}

static int band_rows(u32 pitch)
{
    int rows = 32768 / pitch;
    return rows < 8 ? 8 : rows;
}

int vout_open(MVout *v, GX *g, const MStream *s)
{
    GXSurface *screen;
    GFX2_SessionInfo si;
    int sw, sh, rc;
    u32 colors;
    *v = (MVout){.g = g, .w = s->w & ~1u, .h = s->h & ~1u};
    if ((rc = gfx2_draw_screen(g, &screen)) ||
        (rc = gfx2_draw_ident(g, screen, &v->a, &v->ag, &v->sid, &v->sgen)) ||
        (rc = kapi->gfx2_session_info(v->a, &si)) ||
        (rc = gfx2_draw_screen_info(g, &sw, &sh, &colors))) return rc;
    if (si.colors == 16) return OS32_ERR_NOSYS;
    v->sw = sw;
    v->sh = sh;
    v->fmt = si.transfer_fmt;
    v->cpp = v->fmt == GFX2_FMT_INDEX8 ? 1 : v->fmt == GFX2_FMT_RGB565 ? 2 : 4;
    int dw = v->w * s->par_n / s->par_d, dh = v->h;
    int w = sw, h = sh;
    if (dw * sh <= sw * dh) w = dw * sh / dh;
    else h = dh * sw / dw;
    w &= ~1;
    h &= ~1;
    if (!w || !h) return OS32_ERR_INVAL;
    v->target = (GXRect){(sw-w)/2, (sh-h)/2, w, h};
    GXColor black = v->cpp == 1 ? (GXColor){GX_COLOR_INDEX,0} : (GXColor){GX_COLOR_ARGB,0xff000000};
    if ((rc = gfx2_draw_fill(screen, (GXRect){0,0,sw,sh}, black)) ||
        (rc = gfx2_draw_present(g, NULL))) return rc;
    if (s->codec == MC_MPEG2) {
        u32 fw = (s->w + 15) & ~15u;
        u32 fh = s->ilace ? (s->h + 31) & ~31u : (s->h + 15) & ~15u;
        GFX2_ExtCaps caps;
        v->screen = screen;
        if (!kapi->gfx2_ext_caps(v->a, v->ag, GFX2_EXT_MPEG_BLOCK, &caps) &&
            caps.now_hw && decode_frames(v, fw, fh, 1)) {
            v->dec = 1;
            return 0;
        }
        if (!decode_frames(v, fw, fh, 0)) return OS32_ERR_NOSPC;
        v->dec = 2;
    }
    v->hw = overlay_open(v, GFX2_VIDEO_FMT_NV12, GFX2_POOL_VRAM, GFX2_VIDEO_FILTER_BILINEAR) ||
            overlay_open(v, GFX2_VIDEO_FMT_I420, GFX2_POOL_VRAM, GFX2_VIDEO_FILTER_BILINEAR) ||
            overlay_open(v, GFX2_VIDEO_FMT_YUY2, GFX2_POOL_SYSMEM, GFX2_VIDEO_FILTER_BILINEAR) ||
            overlay_open(v, GFX2_VIDEO_FMT_YUY2, GFX2_POOL_SYSMEM, GFX2_VIDEO_FILTER_NEAREST);
    if (v->hw) {
        if (v->up[0].frame.fmt == GFX2_VIDEO_FMT_YUY2 && (rc = overlay_black(v)))
            vout_close(v);
        return rc;
    }
    v->line = malloc(v->w * v->cpp);
    v->xmap = malloc(w * sizeof(u16));
    v->out = malloc(w * band_rows(w * v->cpp) * v->cpp);
    if (!v->line || !v->xmap || !v->out) rc = OS32_ERR_NOSPC;
    if (!rc && v->cpp == 1) {
        u32 rgb[216];
        for (int i = 0; i < 216; i++)
            rgb[i] = (i/36 * 65536 + i/6%6 * 256 + i%6) * 51;
        rc = gfx2_draw_palette(g, 16, 216, rgb);
    }
    if (rc) {
        vout_close(v);
        return rc;
    }
    tables();
    for (int x = 0; x < w; x++) v->xmap[x] = x * v->w / w;
    return 0;
}

static void scale_row(const MVout *v, u8 *row)
{
    const u16 *map = v->xmap;
    int w = v->target.w, x = 0;
    if (v->cpp == 1) {
        const u8 *src = v->line;
        for (; x + 4 <= w; x += 4) {
            u8 pixels[4] = {src[map[x]], src[map[x+1]], src[map[x+2]], src[map[x+3]]};
            __builtin_memcpy(row + x, pixels, 4);
        }
        for (; x < w; x++) row[x] = src[map[x]];
    } else if (v->cpp == 2) {
        const u16 *src = (const u16 *)v->line;
        for (; x < w; x += 2) {
            u16 pixels[2] = {src[map[x]], src[map[x+1]]};
            __builtin_memcpy(row + 2*x, pixels, 4);
        }
    } else {
        const uint32_t *src = (const uint32_t *)v->line;
        for (; x < w; x++) __builtin_memcpy(row + 4*x, src + map[x], 4);
    }
}

static int show_planes(MVout *v, const MFrame *f)
{
    if (v->hw) return overlay_show(v, f);
    GXRect t = v->target;
    u32 pitch = t.w * v->cpp;
    int rows = band_rows(pitch), prev = -1;
    for (int top = 0; top < t.h; top += rows) {
        GXRect band = {t.x, t.y + top, t.w, t.h - top < rows ? t.h - top : rows};
        for (int y = 0; y < band.h; y++) {
            int sy = (top + y) * v->h / t.h;
            u8 *row = v->out + y * pitch;
            if (sy == prev && y) {
                memcpy(row, row - pitch, pitch);
                continue;
            }
            if (sy != prev) {
                vout_yuv_row(v->line, f->pl[0] + sy * f->pitch[0],
                             f->pl[1] + sy/2 * f->pitch[1], f->pl[2] + sy/2 * f->pitch[2],
                             v->w, v->fmt, sy);
                prev = sy;
            }
            scale_row(v, row);
        }
        GFX2_Op op = {.op = GFX2_OP_HOSTDATA, .dst = v->sid, .dx = band.x, .dy = band.y,
                      .dw = band.w, .dh = band.h, .pitch = pitch, .data = (u32)v->out};
        u32 done, fence;
        int rc = kapi->gfx2_submit(v->a, &op, 1, v->ag, &done, &fence);
        if (rc) return rc;
        if ((rc = gfx2_draw_present(v->g, &band))) return rc;
        if (v->pump && sndl_pump()) return OS32_ERR_IO;
    }
    return 0;
}

int vout_show(MVout *v, const MFrame *f)
{
    if (v->dec == 1) {
        v->blit.f = *f->vf;
        v->blit.check = 0;
        int rc = gfx2_video_blit(v->g, v->screen, &v->blit);
        return rc < 0 ? rc : gfx2_draw_present(v->g, &v->target);
    }
    if (!f->vf) return show_planes(v, f);
    MFrame locked = *f;
    int rc = 0, n = 0;
    for (; n < 3; n++) {
        void *va;
        rc = kapi->gfx2_lock(f->vf->p[n].sid, GFX2_LOCK_READONLY, &va, &locked.pitch[n]);
        if (rc) break;
        locked.pl[n] = va;
    }
    if (!rc) rc = show_planes(v, &locked);
    while (n) {
        int err = kapi->gfx2_unlock(f->vf->p[--n].sid);
        if (!rc) rc = err;
    }
    return rc;
}
