/* K1b GF transfer, module-local interfaces. */
#ifndef GF_DRAW_TRANSFER_H
#define GF_DRAW_TRANSFER_H
#include "gf_v2.h"

struct gf_mirror {
    struct gfx2_surf *surf;
    struct gf3_surface home;
};
extern struct gf_mirror gf_mirror[];
int gf_draw_restore(struct gf4_ctx *c, u32 head, const struct gfx2_surf *draw);

struct gf_draw {
    u32 head;
    struct gf4_ctx *display;
    struct gfx2_surf *surf;
    struct gfx2_surf ram;
};

extern const struct layer_io gf_cursor_layers;
extern const struct native_ops gf_draw_ops;
void gf_draw_release(void *ctx);

struct gf_draw_copy {
    struct gf3_surface source, target;
    bool staging;
    u8 alu;
    u32 in_dma, out_dma;
    struct gf3_span src, dst;
};
int surface_for_gf3(struct gf_v2 *, const struct gfx2_surf *, struct gf3_surface *);
int gf_v2_plan(struct gf_v2 *, const struct gfx2_exec *, struct gf_draw_copy *);
int gf_v2_scale_geom(struct gf_v2 *, const struct gfx2_exec *,
                     const struct gf3_surface *, const struct gf3_surface *);
bool gf_v2_scale_registered(u32 fmt);
bool gf_v2_mask_registered(u32 fmt, u32 op, u8 alu);
u32 gf_v2_fullmask(u32 fmt);
int gf_draw_plan(struct gf_v2 *g, const struct gfx2_exec *ex,
                 const struct gf3_surface *src, const struct gf3_surface *dst,
                 struct gf_draw_copy *copy);
int gf_draw_home(u32 front_bytes, const struct gf3_span *span, const struct gf3_ram *ram, u32 dl);
int gf_draw_rows(const struct gfx2_surf *draw, bool write, struct gf3_rect r, struct gf3_ram *band);
int gf_draw_front(u32 head, struct gf3_rect r, const void *in);
int gf_draw_present(u32 head, const struct gfx2_surf *draw, struct gf3_rect r);
int gf_draw_present_emit(u32 head, const struct gfx2_surf *draw, struct gf3_rect r);
#endif
