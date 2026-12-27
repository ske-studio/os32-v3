#include "gfx_monitor.h"

/* The caller has checked the base header and checksum. */
void gfx_edid_range(const u8 block[128], struct gfx_monitor_range *out)
{
    *out = (struct gfx_monitor_range){0};
    for (const u8 *p = block + 54; p < block + 126; p += 18)
        if (!p[0] && !p[1] && !p[2] && p[3] == 0xfd)
            gfx_edid_descriptor(out, p, block[19]);
}

int gfx_range_ok(const struct gfx_monitor_range *r, u32 khz, u32 ht, u32 vt)
{
    if (!(r->h_min_khz | r->h_max_khz | r->v_min_hz | r->v_max_hz | r->pixclk_max_khz))
        return 1;
    u64 pixels = (u64)ht * vt, hz = (u64)khz * 1000;
    return khz >= (u64)r->h_min_khz * ht && khz <= (u64)r->h_max_khz * ht &&
           hz >= pixels * r->v_min_hz && hz <= pixels * r->v_max_hz &&
           (!r->pixclk_max_khz || khz <= r->pixclk_max_khz);
}

void gfx_edid_name(const u8 block[128], char out[16])
{
    out[0] = 0;
    for (const u8 *d = block + 54; d < block + 126; d += 18) {
        if (d[0] || d[1] || d[2] || d[3] != 0xfc) continue;
        u32 n = 0;
        while (n < 13 && d[5+n] >= ' ' && d[5+n] <= '~') {
            out[n] = d[5+n];
            n++;
        }
        while (n && out[n-1] == ' ') n--;
        out[n] = 0;
        break;
    }
}
