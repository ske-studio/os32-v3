/* RAGE128_DRV_DESIGN §§6.4, 8.2. IDs follow the timing table, even after filtering. */
#include "r128_send.h"
#include "r128.h"
#include "r128_disp.h"
#include "r128_reg.h"

enum { N = 8 };
static const struct r128_mode timings[N] = {
    {25175,640,656,752,800,480,490,492,525,1,1,0},
    {40000,800,840,968,1056,600,601,605,628,0,0,0},
    {65000,1024,1048,1184,1344,768,771,777,806,1,1,0},
    {108000,1280,1328,1440,1688,1024,1025,1028,1066,0,0,0},
    {162000,1600,1664,1856,2160,1200,1201,1204,1250,0,0,0},
    {154000,1920,1968,2000,2080,1200,1203,1209,1235,0,1,0},
    {77000,960,984,1000,1040,1200,1203,1209,1235,0,1,1},
    {25175,640,656,752,800,400,450,452,525,1,1,0}
};
static GfxMode modes[3*N];
static struct r128_regs regs[3*N];
static const GfxMode *current;
static u32 of_index;
static const GfxMode *boot8, *boot_deep;

static u32 scan_bytes(const GfxMode *m)
{
    return scan_pixels(m) * pixel_bytes(m->format) * m->height;
}

void r128_mode_boot(GfxBackend *out)
{
    for (u32 i = 0; i < out->mode_count; i++) {
        const GfxMode *m = modes + i;
        if (m->width != r128->boot_w || m->height != r128->boot_h || m->format == 0xff) continue;
        if (m->format == GFX_FMT_PACKED8) {
            boot8 = m;
            out->default_mode = i;
        } else if (boot8 && pixel_bytes(m->format) * 8 == r128->boot_bpp &&
                   scan_bytes(m) <= r128->window_bytes - 4096) boot_deep = m;
    }
}

const GfxMode *r128_mode_scan(const GfxMode *v1)
{
    return v1 == boot8 && boot_deep && boot_deep->format != 0xff ? boot_deep : v1;
}

u32 r128_work_base(void)
{
    u32 end = boot_deep ? (scan_bytes(boot_deep) + 0xffffu) & ~0xffffu : 0;
    return end > R128_WORK_BASE ? end : R128_WORK_BASE;
}

const GfxMode *r128_mode_now(void) { return current; }
const GfxMode *r128_mode_of(void) { return modes + of_index; }

const struct r128_mode *r128_mode_timing(const GfxMode *m)
{
    return timings + (m->hw_mode - 1) % N;
}

int r128_mode_find(u32 id, const GfxMode **out)
{
    for (unsigned i = 0; i < r128->backend->mode_count; i++) {
        if (modes[i].hw_mode == id && modes[i].format != 0xff) {
            *out = modes + i;
            return 0;
        }
    }
    return OS32_ERR_INVAL;
}

/* STUB(rage-cold): 今の行が無い時の始め方。pitch と上限を of_width から切り離す */
int r128_mode_build(GfxBackend *out)
{
    u32 n = 0;
    current = NULL;
    for (unsigned i = 0; i < N; i++) {
        const struct r128_mode *t = timings + i;
        u32 h = t->height >> t->double_scan;
        if (t->width > r128->of_width || h > r128->of_height) continue;
        if (!(i == 5 && r128_saved_regs(&regs[i])) &&
            !r128_calculate(t, 8, &regs[i])) continue;
        modes[n] = (GfxMode){.width = t->width, .height = h, .pitch = r128->of_width,
            .hw_mode = i + 1, .format = GFX_FMT_PACKED8, .dac_bits = 8,
            .pixclk_khz = t->khz, .htotal = t->ht, .vtotal = t->vt};
        if (t->width == r128->of_width && h == r128->of_height) {
            of_index = n;
            current = modes + n;
        }
        n++;
    }
    if (!current) return 1;
    out->modes = modes;
    out->mode_count = r128_mode_depths(modes, n, 3*N);
    out->default_mode = of_index;
    return 0;
}

u32 r128_mode_depths(GfxMode *rows, u32 n, u32 max)
{
    const u32 indexed = n;
    u32 base, size, phys;
    if (r128_heap_range(&base, &size, &phys)) return n;
    for (u32 depth = 1; depth <= 2; depth++) {
        u32 bytes = 1u << depth;
        for (u32 i = 0; i < indexed && n < max; i++) {
            const GfxMode *m = rows + i;
            u32 id = m->hw_mode + depth * N;
            if (scan_pixels(m) * bytes * m->height > size ||
                !r128_calculate(r128_mode_timing(m), bytes * 8, regs + id - 1)) continue;
            GfxMode *row = rows + n++;
            *row = *m;
            row->hw_mode = id;
            row->format = depth == 1 ? GFX_FMT_RGB565 : GFX_FMT_XRGB8888;
            row->pitch = row->width * bytes;
        }
    }
    return n;
}

void r128_mode_caps(GFX2_Caps *out)
{
    u32 mask = (1u << GFX2_FMT_RGB565) | (1u << GFX2_FMT_XRGB8888);
    out->fmt_surface |= mask;
    out->fmt_render2d |= mask;
    out->fmt_src_stretch |= mask;
    out->fmt_scanout |= mask;
}

static int program(const GfxMode *m)
{
    const struct r128_regs *r = regs + m->hw_mode - 1;
    reg_update(CONFIG_CNTL, 3, 0);
    reg_write(OVR_CLR, 0);
    reg_write(DDA_CONFIG, r->dda);
    reg_write(DDA_ON_OFF, r->on_off);
    reg_update(CRTC_GEN_CNTL, ~(1u << 16), r->gen);
    reg_update(CRTC_EXT_CNTL, 0, r->ext);
    reg_write(H_TOTAL_DISP, r->htotal);
    reg_write(H_SYNC, r->hsync);
    reg_write(V_TOTAL_DISP, r->vtotal);
    reg_write(V_SYNC, r->vsync);
    reg_write(CRTC_OFFSET_CNTL, 0);
    r128_ecp(r128_mode_timing(m)->khz);
    if (r128_pll_write(r)) return OS32_ERR_IO;
    current = m;
    if (m->format == GFX_FMT_PACKED8) r128_dac_reload();
    else r128_dac_ramp(pixel_bytes(m->format));
    return 0;
}

/* The caller copies the new scanout while blanked. */
void r128_mode_light(void)
{
    reg_update(CRTC_EXT_CNTL, 7u << 8, 0);
    r128_send_start();
    r128_irq_start();
    struct gfx2_adapter *a = gfx2_active();
    if (a && a->v1 == r128->backend) gfx2_caps_refresh(a);
}

int r128_mode_switch(const GfxMode *next)
{
    if (next == current) return 0;
    r128_send_stop();
    reg_update(CRTC_EXT_CNTL, 0, 1u << 10);
    if (!program(next)) return 0;
    /* Scanout bytes still belong to the previous mode. */
    program(current);
    r128_mode_light();
    if (next != r128_mode_of()) {
        modes[next - modes].format = 0xff;
        GfxBackend *be = r128->backend;
        if (next == modes + be->default_mode) be->default_mode = of_index;
    }
    return OS32_ERR_INVAL;
}
