#ifndef GFX2_DRAW_BIND_H
#define GFX2_DRAW_BIND_H

#include "gfx_hal2.h"
#include "layer_private.h"

struct gfx2_rect { i32 x, y, w, h; };
struct gfx2_surf;

struct gfx2_alias_desc {                 /* C14 が v1 の今の値から作り、C4 に渡す */
    u32 adapter;                         /* ACTIVE の adapter (gfx2_active() の index) */
    u16 w, h; u8 fmt, pool, head, role; u32 pitch, bytes, gpu_off;
    u8 *kva;                             /* 借りる。C4 は解放しない */
};

struct native_changes {
    void *ctx;
    void (*rect)(void *ctx, const struct gfx2_rect *r);
};

struct native_screen {
    struct gfx2_alias_desc draw;
    u32 display_fmt, transfer_fmt;
    void *ctx;
    struct gfx2_surf *backing;   /* HAL input, borrowed by the provider */
};

struct native_ops {
    int (*native_mode)(void *provider, u32 head, u32 fmt, u32 index, GFX2_ModeInfo *out);
    int (*bind_screen)(void *provider, u32 head, const GFX2_ModeInfo *mode,
                       struct native_screen *out);
    int (*check_native)(void *ctx, const struct gfx2_exec *ex, u32 *how);
    int (*run_native)(void *ctx, const struct gfx2_exec *ex, const struct native_changes *changed);
    int (*rows)(void *ctx, u32 write, const struct gfx2_rect *r, u8 *p, u32 pitch);
    int (*present)(void *ctx, const struct gfx2_rect *r);
    int (*palette)(void *provider, u32 first, u32 count, const u32 *effective_rgb);
    int (*base_row)(void *ctx, int x, int y, u32 n, void *out);
    int (*front_row)(void *ctx, int x, int y, u32 n, const void *in);
    int (*origin)(void *ctx, int row);  /* -1 restores up-to-date normal scanout */
    /* Optional. Queue the DRAW-to-scan copy without waiting; NOSYS means use present.
     * A device with this hook also runs rows, front_row and present in command order. */
    int (*present_emit)(void *ctx, const struct gfx2_rect *r);
};

struct gfx2_binding {
    const struct native_ops *ops;
    struct native_screen screen;
    struct gfx2_surf *alias;
    u32 generation, mode_id;
    u8 *dirty;
    struct gfx2_rect dirty_full; /* every dirty bit inside is set; w == 0: unknown */
    struct layer_pages dirty_pages;
    struct gfx2_surf *backing;   /* owned by HAL */
    struct layer_head *layers;
    int top;
    u8 top_how;   /* zero when scrolling is off */
    u8 top_copy;  /* rotate rows in layer_present */
};

void gfx2_mirror_drop(struct gfx2_surf *s);
int gfx2_mirror_new(u32 w, u32 h, u32 fmt, struct gfx2_surf **out);
int gfx2_draw_wait(struct gfx2_binding *b);

#endif
