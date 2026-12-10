/* K1b GF transfer, module-local interfaces. */
#ifndef GF_DRAW_TRANSFER_H
#define GF_DRAW_TRANSFER_H
#include "gf_v2.h"

extern const struct native_ops gf_draw_ops;
void gf_draw_release(void *ctx);

struct gf_draw_copy {
    u32 in_dma, out_dma;
    struct gf3_span src, dst;
};
int gf_draw_plan(struct gf_v2 *g, const struct gfx2_exec *ex,
                 const struct gf3_surface *src, const struct gf3_surface *dst,
                 struct gf_draw_copy *copy);
int gf_draw_home(u32 front_bytes, const struct gf3_span *span, const struct gf3_ram *ram, u32 dl);
int gf_draw_rows(const struct gfx2_surf *draw, bool write, struct gf3_rect r, struct gf3_ram *band);
int gf_draw_present(u32 head, const struct gfx2_surf *draw, struct gf3_rect r);
#endif
