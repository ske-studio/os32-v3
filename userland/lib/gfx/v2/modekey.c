#include "gx_internal.h"
#include "lib/bootjson.h"

/* Provide the same C11 inline parser to gshell via the USER archive. */
extern int bootjson_mode(const char *, unsigned, unsigned *, unsigned *, unsigned *, unsigned *);

int gx_mode_key(GX *g, const char *key, GFX2_ModeWant want, GFX2_ModeInfo *out)
{
    unsigned n = 0, w, h, bpp, hz;
    while (key[n]) ++n;
    if (!bootjson_mode(key, n, &w, &h, &bpp, &hz)) return OS32_ERR_NOSYS;
    want.w = w;
    want.h = h;
    want.bpp = bpp;
    want.hz = hz;
    return gfx2_draw_mode_pick(g, &want, out);
}

int gfx2_draw_mode_pick(GX *g, const GFX2_ModeWant *want, GFX2_ModeInfo *out)
{
    if (!want || !out) return OS32_ERR_INVAL;
    if (want->w < 640 || want->w > 1920 || want->h < 400 || want->h > 1200 ||
        (want->hz && (want->hz < 40 || want->hz > 200))) return OS32_ERR_NOSYS;
    u32 fmt;
    switch (want->bpp) {
    case 8: fmt = GFX2_FMT_INDEX8; break;
    case 16: fmt = GFX2_FMT_RGB565; break;
    case 32: fmt = GFX2_FMT_XRGB8888; break;
    default: return OS32_ERR_NOSYS;
    }
    GFX2_HeadInfo head;
    if (want->conn > 32) return OS32_ERR_INVAL;
    int rc;
    if (want->head) {
        rc = gx_live(g);
        if (!rc) rc = GX_CALL(g,head_info,g->a,want->head-1,&head);
    } else rc = gx_head_now(g,&head);
    if (rc) return rc;
    u32 mask = want->conn ? 1u << (want->conn-1) : head.connector_mask;
    if (!(head.fmt_scanout & (1u << fmt))) return OS32_ERR_NOSYS;
    int count = GX_CALL(g,mode_count,g->a,head.head,fmt);
    if (count < 0) return count;
    u32 nearest = ~0u;
    for (int i = 0; i < count; i++) {
        GFX2_ModeInfo m;
        rc = GX_CALL(g,mode_get,g->a,head.head,fmt,i,&m);
        if (rc) return rc;
        if (m.w != want->w || m.h != want->h || m.fmt != fmt ||
            (m.flags & (GFX2_MODE_INTERLACE | GFX2_MODE_DBLSCAN)) ||
            (m.conn_mask && !(m.conn_mask & mask))) continue;
        u32 hz = (m.refresh_mhz + 500) / 1000;
        if (m.refresh_mhz && (hz < 40 || hz > 200)) continue;
        if (want->hz && hz != want->hz) continue;
        u32 delta = hz > 60 ? hz-60 : 60-hz;
        if (delta > nearest) continue;
        if (delta == nearest) {
            u32 best = (out->refresh_mhz + 500) / 1000;
            if (hz > best || (hz == best && m.pixclk_khz <= out->pixclk_khz)) continue;
        }
        *out = m;
        nearest = delta;
    }
    return nearest == ~0u ? OS32_ERR_NOSYS : 0;
}
