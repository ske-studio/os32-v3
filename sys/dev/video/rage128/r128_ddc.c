/* GPIO wiring per X.Org xf86-video-r128 524f48c4, r128_output.c. */
#include "r128_disp.h"
#include "r128_reg.h"
#include "gfx_monitor.h"
#include "kstring.h"
#include "kprintf.h"

static u8 edid[128];
static const char *source;

static bool valid(const u8 *p)
{
    u8 sum = 0;
    for (u32 i = 0; i < 128; i++) sum += p[i];
    if (sum || p[0] || p[7]) return false;
    for (u32 i = 1; i < 7; i++)
        if (p[i] != 0xff) return false;
    return true;
}

struct lines { u32 data, clk, start; };

static bool edge(const struct lines *l, bool clk, bool data)
{
    u32 low = (clk ? 0 : l->clk) | (data ? 0 : l->data);
    reg_update(GPIO_MONID, (l->clk | l->data) << 16, low << 16);
    u32 start = r128->now_us();
    while (clk && !(mmio_rd32_le(r128->mmio + GPIO_MONID) & (l->clk << 8))) {
        if (r128->now_us() - start >= 1000 || r128->now_us() - l->start >= 100000)
            return false;
    }
    r128->udelay(10);
    return r128->now_us() - l->start < 100000;
}

static bool begin(const struct lines *l)
{
    return edge(l, true, true) && edge(l, true, false) && edge(l, false, false);
}

static int bit(const struct lines *l, bool data)
{
    if (!edge(l, false, data) || !edge(l, true, data)) return -1;
    int y = !!(mmio_rd32_le(r128->mmio + GPIO_MONID) & (l->data << 8));
    return edge(l, false, data) ? y : -1;
}

static bool put(const struct lines *l, u8 byte)
{
    for (u32 mask = 128; mask; mask >>= 1)
        if (bit(l, byte & mask) < 0) return false;
    return bit(l, true) == 0;
}

static bool read_base(const struct lines *l, u8 *out)
{
    if (!begin(l) || !put(l, 0xa0) || !put(l, 0) ||
        !edge(l, false, true) || !begin(l) || !put(l, 0xa1)) return false;
    for (u32 i = 0; i < 128; i++) {
        u8 byte = 0;
        for (u32 j = 0; j < 8; j++) {
            int b = bit(l, true);
            if (b < 0) return false;
            byte = (byte << 1) | b;
        }
        out[i] = byte;
        if (bit(l, i == 127) < 0) return false;
    }
    return true;
}

int r128_ddc_read(u8 out[128])
{
    u32 start = r128->now_us();
    const struct lines pairs[] = {{2, 4, start}, {1, 8, start}};
    for (u32 i = 0; i < 2 && r128->now_us() - start < 100000; i++) {
        const struct lines *l = &pairs[i];
        u32 both = l->data | l->clk;
        u32 v = mmio_rd32_le(r128->mmio + GPIO_MONID) | (both << 24);
        reg_write(GPIO_MONID, v);
        reg_write(GPIO_MONID, v & ~both);
        bool ok = read_base(l, out);
        bool stop = edge(l, false, false) && edge(l, true, false) && edge(l, true, true);
        reg_update(GPIO_MONID, both << 16, 0);
        if (ok && stop && valid(out)) {
            source = i ? "ddc b" : "ddc a";
            return 0;
        }
    }
    return OS32_ERR_NOSYS;
}

int r128_edid_load(void)
{
    source = NULL;
    if (r128->edid_bytes >= 128 && valid(r128->edid)) {
        kmemcpy(edid, r128->edid, 128);
        source = "of";
    } else if (r128_ddc_read(edid)) {
        kprintf(KLOG_ATTR, "[rage128] edid none removed=0\n");
        return OS32_ERR_NOSYS;
    }
    return 0;
}

void r128_edid_filter(GfxMode *rows, u32 n, u32 keep)
{
    struct gfx_monitor_range r;
    gfx_edid_range(edid, &r);
    const struct r128_mode *of = r128_mode_timing(rows + keep);
    u32 removed = 0;
    for (u32 i = 0; r.h_min_khz && i < n; i++) {
        if (rows[i].format == 0xff) continue;
        const struct r128_mode *t = r128_mode_timing(rows + i);
        /* The monitor already shows OF's rates, whatever the size or depth. */
        int shown = t == of || (of && t->vt == of->vt && t->khz * of->ht == of->khz * t->ht);
        if (!shown && !gfx_range_ok(&r, t->khz, t->ht, t->vt)) {
            rows[i].format = 0xff;
            removed++;
        }
    }
    kprintf(KLOG_ATTR, "[rage128] edid %s removed=%u\n", source, removed);
}

int r128_edid_block(u32 block, u8 out[128])
{
    if (!source) return OS32_ERR_NOSYS;
    if (block) return OS32_ERR_INVAL;
    kmemcpy(out, edid, 128);
    return 0;
}
