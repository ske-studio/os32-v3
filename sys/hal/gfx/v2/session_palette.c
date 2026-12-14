#include "gfx2_int.h"
#include "layer_private.h"
#include "display_provider.h"
#include "palette.h"
#include "lib/gfx2_pixel.h"

int gfx2_session_colors(struct gfx2_adapter *a, const u32 **pal, u32 *colors)
{
    static u32 defaults[256];
    static bool initialized;
    GFX2_SessionInfo info;
    int rc = gfx2_session_info(a->index, &info);
    if (rc) return rc;
    if (info.colors) {
        *pal = gfx2_pal;
        *colors = info.colors;
    } else {
        if (!initialized) {
            for (u32 i = 0; i < 256; ++i) defaults[i] = gfx2_px_default_color(i);
            initialized = true;
        }
        *pal = defaults;
        *colors = 256;
    }
    return 0;
}

static u32 effective(u32 component)
{
    return (((component & 255) + 8) / 17) * 17;
}

int gfx2_palette_update(struct gfx2_adapter *a, u32 first, u32 count, const u32 *colors)
{
    if (!a->provider || !a->provider->apply_palette) {
        int rc = a->be->palette(a->ctx, first, count, colors);
        if (!rc && gfx2_layer_recolor(a, first, count, colors)) return OS32_ERR_IO;
        if (!rc) gfx2_pal_set(first, count, colors);
        else if (rc < 0 && rc != OS32_ERR_INVAL && rc != OS32_ERR_NOSYS &&
                 rc != OS32_ERR_BUSY && rc != OS32_ERR_NOSPC)
            gfx2_adapter_lost(a, 0);
        return rc;
    }
    GFX2_SessionInfo info;
    gfx2_session_info(a->index, &info);
    bool planar = info.colors == 16;
    u32 rounded[256];
    const GfxMode *mode = gfx_backend_mode(a->v1);
    if (planar) {
        for (u32 i = 0; i < count; ++i) {
            u32 v = colors[i];
            rounded[i] = first + i < 16 ?
                (effective(v >> 16) << 16) | (effective(v >> 8) << 8) | effective(v) :
                v & 0xffffff;
        }
        colors = rounded;
    } else if (mode && mode->dac_bits > 0 && mode->dac_bits < 8) {
        u32 max = (1u << mode->dac_bits) - 1;
        for (u32 i = 0; i < count; ++i) {
            u32 rgb = 0;
            for (unsigned shift = 0; shift < 24; shift += 8) {
                u32 component = (colors[i] >> shift) & 255;
                u32 q = (component * max + 127) / 255;
                rgb |= ((q * 255 + max / 2) / max) << shift;
            }
            rounded[i] = rgb;
        }
        colors = rounded;
    }
    int rc = a->provider->apply_palette(a->v1->native_provider, first, count, colors);
    if (rc) {
        if (rc != OS32_ERR_INVAL && rc != OS32_ERR_NOSYS &&
            rc != OS32_ERR_BUSY && rc != OS32_ERR_NOSPC)
            gfx2_adapter_lost(a, 0);
        return rc;
    }
    rc = gfx2_layer_recolor(a, first, count, colors);
    if (rc) return rc;
    gfx2_pal_set(first, count, colors);
    for (u32 i = 0; i < count && first + i < 16; ++i) {
        u32 c = colors[i];
        palette_shadow_set(first + i, ((c >> 16 & 255) + 8) / 17,
                           ((c >> 8 & 255) + 8) / 17, ((c & 255) + 8) / 17);
    }
    return 0;
}

int gfx2_palette_update_v1(struct gfx2_adapter *a, int first, int count, const u8 *rgb)
{
    if (a->state != GFX2_AD_OK) return OS32_ERR_IO;
    if (first < 0 || first >= 256 || count <= 0 || count > 256 - first)
        return OS32_ERR_INVAL;
    u32 colors[256];
    for (int i = 0; i < count; ++i)
        colors[i] = ((rgb[3*i] & 15) * 17u << 16) | ((rgb[3*i+1] & 15) * 17u << 8) |
                    ((rgb[3*i+2] & 15) * 17u);
    return gfx2_palette_update(a, first, count, colors);
}
