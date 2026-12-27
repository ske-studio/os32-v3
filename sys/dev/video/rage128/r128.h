#ifndef R128_H
#define R128_H
#include "rage128_module.h"
#include "sys/hal/gfx/v2/gfx2_int.h"
#include "endian_dma.h"

extern const struct rage128_context *r128;
extern const GfxBackend r128_v1;
extern const GfxBackendV2 r128_v2;
extern const struct native_ops r128_draw;
void r128_release(void *ctx);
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
#endif
