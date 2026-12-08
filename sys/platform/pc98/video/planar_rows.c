#include "planar_native.h"
#include "pc98.h"

int pc98_native_rows(void *ptr, u32 write, const struct gfx2_rect *r, u8 *p, u32 pitch)
{
    struct pc98_planar_ctx *ctx = ptr;
    for (int j = 0; j < r->h; j++) {
        u8 *row = p + j * pitch;
        for (int i = 0; i < r->w; i++) {
            int x = r->x + i;
            int off = (r->y + j) * GFX_BPL + (x >> 3);
            u8 mask = 0x80u >> (x & 7);
            if (write) {
                u8 index = row[i];
                for (int b = 0; b < GVRAM_PLANES; b++) {
                    u8 *byte = &ctx->draw[b][off];
                    *byte = (*byte & ~mask) | ((index & (1u << b)) ? mask : 0);
                }
            } else {
                u8 index = 0;
                for (int b = 0; b < GVRAM_PLANES; b++)
                    index |= !!(ctx->draw[b][off] & mask) << b;
                row[i] = index;
            }
        }
    }
    return 0;
}
