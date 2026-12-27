#ifndef RAGE128_MODULE_H
#define RAGE128_MODULE_H
#include "gfx_hal.h"

#define RAGE128_MODULE_OPS_VERSION 1u
#define R128_WINDOW_BYTES (8u << 20)
struct r128_scan_view {
    volatile u8 *va, *offset_reg, *builtin;
    u32 stride, width, height, pixel_bytes;
};
extern struct r128_scan_view pm_scan_view;
u32 pm_rage128_window(void) __attribute__((weak));

struct rage128_context {
    bool output_match;
    volatile u8 *vram, *cursor;
    u32 window_bytes;
    struct r128_scan_view *scan_view;
    GfxBackend *backend;
    volatile u8 *mmio;
    u32 pci_command, bar0, bar2, ref_khz;
    u8 edid[128];
    unsigned edid_bytes;
    u32 of_width, of_height, of_stride;
    const u8 (*clut)[3];
    u32 (*now_us)(void);
    void (*udelay)(u32 us);
};
extern GfxBackend gfx_backend_rage128 __attribute__((weak));
int rage128_module_load(const struct rage128_context *ctx);
void r128_snapshot(const struct rage128_context *ctx);
#endif
