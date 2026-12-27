#ifndef R128_CLOCK_H
#define R128_CLOCK_H
#include "types.h"

struct r128_mode {
    u32 khz, width, hs, he, ht, height, vs, ve, vt;
    unsigned hneg, vneg, double_scan;
};
struct r128_regs {
    u32 div, dda, on_off, htotal, hsync, vtotal, vsync, pitch, gen, ext, offset;
};
extern const struct r128_mode r128_native;
int r128_clock(const struct r128_mode *m, unsigned bpp, u32 rd, u32 ref, u32 xclk,
               u32 mem, struct r128_regs *r);
#endif
