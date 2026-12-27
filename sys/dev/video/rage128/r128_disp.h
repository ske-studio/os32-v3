#ifndef R128_DISP_H
#define R128_DISP_H
#include "r128.h"

struct layer_candidate;
struct layer_res;
struct layer_io;

extern const struct layer_io r128_layers;   /* r128_cursor.c */

int r128_ddc_read(u8 out[128]);
int r128_edid_load(void);
void r128_edid_filter(GfxMode *rows, u32 n, u32 keep);
int r128_edid_block(u32 block, u8 out[128]);

int r128_cursor_check(const struct layer_candidate *c, u32 *how);
int r128_cursor_display(const struct layer_candidate *c);
int r128_cursor_stop(void);

int r128_irq_start(void);
bool r128_irq_active(void);
void r128_irq_stop(void);
int r128_flip_arm(u32 offset, u32 wait);
int r128_flip_done(void *ctx, u32 head, u32 *retired_sid);
int r128_vblank_wait(void *ctx, u32 head, u32 after, u32 dl_us, u32 *seen);

void r128_overlay_wait(void);
int r128_overlay_check(const struct layer_candidate *c, u32 *how);
int r128_overlay_prepare(const struct layer_candidate *c, struct layer_res *r, u32 dl_us);
int r128_overlay_display(const struct layer_candidate *c, struct layer_res *r, u32 dl_us);
int r128_overlay_stop(struct layer_res *r, u32 dl_us);
void r128_overlay_release(struct layer_res *r);

#endif
