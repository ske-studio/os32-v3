#ifndef OS32_GX_INTERNAL_H
#define OS32_GX_INTERNAL_H
#include "os32gfx2u.h"
#include "sys/kern/exec/shell_service.h"
#include "sys/hal/gfx/v2/gfx2_fmt.h"

void *gx_alloc_zero(u32 bytes);
void gx_release(void *ptr);

enum gx_kind { GX_OWNER, GX_ATTACH, GX_BORROW };
struct GXSurface {
    GX *gx;
    GXSurface *next;
    GFX2_SurfaceDesc desc;
    int screen, locked;
};
struct gx_queue {
    GFX2_Op ops[GFX2_MAX_CMDS];
    u8 input[8192];
    u32 count, bytes, fence, completed;
};
struct GX {
    enum gx_kind kind;
    const WmGfx *wm;
    KernelAPI *api;
    GX *owner, *borrowers, *next;
    u32 app, ledger, generation, a, ag;
    GFX2_HeadInfo head;
    u32 flip_home, vbl[2], gamma_set, dpms_set;
    GXSurface *second;
    u32 second_sid;
    u8 vbl_ok[2];
    GFX2_SessionInfo session;
    GXSurface *surfaces, *screen;
    struct gx_queue *queue;
    u32 candidate, pending_candidate;
    int closed;
    struct pc98_state *pc98;
    u32 *index_rgb;
};
#define GX_CALL(g, name, ...) ((g)->wm ? (g)->wm->name(__VA_ARGS__) : (g)->api->gfx2_##name(__VA_ARGS__))
int gx_enter_wm(const WmGfx *ops,u32 mode,GX **out);
int gx_screen_refresh(GX *owner);
int gx_quiesce(GX *g);
int gx_screen_rebind(GX *g);
int gx_mode_key(GX *g, const char *key, GFX2_ModeWant want, GFX2_ModeInfo *out);
int gx_head_now(GX *g,GFX2_HeadInfo *out);
int gx_bound_identity(GXSurface *s,u32 *a,u32 *ag,u32 *sid,u32 *sg);
int gx_exclusive(const GX *g);
int gx_screen_busy(const GXSurface *s);
int gx_live(GX *g);
int gx_close(GX **handle);
int gx_surface_live(GXSurface *s);
int gx_flush_prior(GX *owner,u32 a,u32 ag,u32 *unreaped);
int gx_wait_saved(GX *g, struct gx_queue *q);
int gx_wait_prior(GX *owner,u32 a,u32 ag,u32 f);
struct gx_band {
    GXSurface *src, *aux, *dst;
    GFX2_SurfaceDesc desc[3];
    const GFX2_Op *op;
    const GFX2_ExtHeader *ext;
    GXRect sr, dr, mr, clip, band;
    int x2, y2;
    const u8 *input;
    u8 *output;
    u32 pitch;
    const u32 *palette;
    u32 colors;
};
int gx_draw_band(GX *g, struct gx_band b);
int gx_run_band(GX *g, const struct gx_band *b);
int gx_op_fallback(GX *g,const GFX2_Op *op);
int gx_ext_fallback(GX *g, const GFX2_ExtHeader *cmd);
int gx_save_fence(GX *g);
int gx_sync(GX *g);
int gx_enqueue(GX *g,GFX2_Op op,const void *input,u32 bytes);
int gx_rect_valid(GXRect r);
int gx_index_colors(GX *g, u32 first, u32 n, const u32 *rgb);
int gx_index_palette(GX *g, u32 dst_fmt, u32 *rgb, u32 *n);
static inline u32 gx_transfer_fmt(GXSurface *s)
{
    return s->screen ? s->gx->owner->session.transfer_fmt : s->desc.fmt;
}
int gx_palette_read(GX *g, u32 *rgb, u32 *count);
int gx_row_open(GX *g, int w, u32 fmt, GXSurface **surface, u8 **pixels);
int gx_row_close(GXSurface *s);
int gx_pack(GXSurface *s,GXColor c,u32 *out);
#endif
