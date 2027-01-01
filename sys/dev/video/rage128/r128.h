#ifndef R128_H
#define R128_H
#include "rage128_module.h"
#include "sys/hal/gfx/v2/gfx2_int.h"
#include "endian_dma.h"
#include "r128_clock.h"

extern const struct rage128_context *r128;
extern const GfxBackend r128_v1;
extern const GfxBackendV2 r128_v2;
extern const struct native_ops r128_draw;
void r128_release(void *ctx);
void r128_front_show(u32 wait);
void r128_front_set(const struct gfx2_surf *s, u32 wait);
int r128_front_clear(void);
void r128_scan(const u8 *src, u32 pitch);
int r128_present(int x, int y, int w, int h);
void r128_enter(void);
void r128_leave(void);
int r128_palette(void *ctx, u32 first, u32 count, const u32 *rgb);

static inline void reg_write(u32 reg, u32 value)
{
    mmio_wr32_le(r128->mmio + reg, value);
}

static inline void reg_update(u32 reg, u32 clear, u32 set)
{
    reg_write(reg, (mmio_rd32_le(r128->mmio + reg) & ~clear) | set);
}

int r128_mode_build(GfxBackend *out);
extern u32 r128_colors[256];
extern int r128_table_old;
void r128_mode_boot(GfxBackend *out);
const GfxMode *r128_mode_scan(const GfxMode *v1);
int r128_mode_switch(const GfxMode *next);
void r128_mode_light(void);
const GfxMode *r128_mode_now(void);
const GfxMode *r128_mode_of(void);
const struct r128_mode *r128_mode_timing(const GfxMode *m);
int r128_mode_find(u32 id, const GfxMode **out);
int r128_saved_regs(struct r128_regs *out);
int r128_calculate(const struct r128_mode *m, u32 bpp, struct r128_regs *out);
void r128_ecp(u32 khz);
int r128_pll_write(const struct r128_regs *r);
void r128_pll_store(u8 index, u32 value);
u32 r128_pll_read(volatile u8 *base, u8 index);
extern u32 r128_rd;
void r128_dac_reload(void);

static inline u32 scan_pixels(const GfxMode *m)
{
    return (m->width + 63u) & ~63u;
}

static inline u32 pixel_bytes(u32 fmt)
{
    u32 bytes = 0;
    gfx_format_row(fmt, 1, &bytes);
    return bytes;
}
void r128_dac_ramp(u32 bytes);
void r128_mode_caps(GFX2_Caps *out);
u32 r128_mode_depths(GfxMode *rows, u32 n, u32 max);
#endif
