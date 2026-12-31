#ifndef GFX2_LAYER_PRIVATE_H
#define GFX2_LAYER_PRIVATE_H

#include "types.h"
#include "lib/serial_diag.h"
#include "os32_gfx2_draw.h"
#include "os32_gfx2_video.h"

/* Disposable Ra266 image. One foreground stop/repaint at a time. */
extern struct overlay_trace {
    int active, first_row, ge;
    const char *stage;
    int rc;
} overlay_trace;

static inline void overlay_mark(const char *stage)
{
    serial_puts_polled(stage);
    serial_puts_polled("\n");
}

static inline void overlay_error(const char *stage, int rc)
{
    serial_puts_polled(stage);
    serial_puts_polled(" rc=");
    serial_diag_i32(rc);
    serial_puts_polled("\n");
}

struct gfx2_surf; struct gfx2_rect; struct gfx2_adapter; struct gfx2_binding;
struct video_read_view; struct overlay_state;   /* 中身は詳細4 の V/video.h と 5c-1 の V/overlay.h */
struct layer_pages { u32 owner, pfn, n, bytes; };
struct layer_video_params { GXRect src, target; u32 filter, key_mode, key, fmt; }; /* SET 入力の値コピー */
struct layer_colors { u32 logical[256], dac[256], count; };
struct layer_res { void *device_res; u32 issued; }; /* issued: 最初の表示レジスタ書込みを済ませた */
struct layer_candidate { u32 mode, kind, how, blit, visible; GXRect box, clip; struct layer_video_params params;
    int x, y; u32 w, h; const struct layer_colors *colors; const struct video_read_view *video;
    struct gfx2_surf *frame[3]; /* 借りた面。SW に落ちても保持 */
    struct layer_pages cursor; }; /* video は状態交換まで借用。cursor はカーソルの画像のページ（n が 0 なら画像なし）、w・h はその寸法 */
struct layer_head;
struct layer_io { /* 内部表、部品所有（HW の層）。bind_screen の ctx を各欄に渡す。dl_us は装置の待ちの上限 */
    void (*bind)(void *provider, u32 head, void *bind_ctx, struct layer_head *h);
    void (*unbind)(void *bind_ctx);
    int (*check)(void *bind_ctx, const struct layer_candidate *, u32 *how);
    int (*prepare)(void *bind_ctx, const struct layer_candidate *, struct layer_res *, u32 dl_us);
    int (*display)(void *bind_ctx, const struct layer_candidate *, struct layer_res *, u32 dl_us); /* 候補の画像・位置・可視で出す */
    int (*stop)(void *bind_ctx, struct layer_res *, u32 dl_us);
    void (*release)(void *bind_ctx, struct layer_res *);
};  /* 行の読み書き（base_row・front_row）は native_ops の末尾（下の「呼出しの向き」） */
struct layer_head { u32 a, ag, head; struct gfx2_binding *bind; void *bind_ctx; const struct layer_io *io;
    struct overlay_trace *trace;
    u32 row_bytes, cpp; unsigned char *row; u32 done;
    struct layer_colors colors; struct layer_candidate current[2]; struct layer_res res[2]; /* [0] 動画、[1] カーソル */
    struct overlay_state *overlay; u32 cursor_owner;   /* cursor_owner: image を呼んだ owner */
};
int pages_alloc(struct layer_pages *p, u32 bytes);
void pages_free(struct layer_pages *p);
int cursor_layer_image(struct layer_head *h, u32 owner, u32 sid);
int cursor_layer_move(struct layer_head *h, i32 x, i32 y);
int cursor_layer_show(struct layer_head *h, u32 show);
int layer_head_new(struct gfx2_adapter *a, u32 head, struct gfx2_binding *next);
void layer_head_adopt(struct gfx2_binding *old, struct gfx2_binding *next);
#define GFX2_MODESET_DL 1000000u
int layer_head_stop(struct layer_head *h, u32 dl_us);
void layer_head_free(struct gfx2_binding *b);
int gfx2_layer_park(struct gfx2_adapter *a);
int gfx2_layer_unpark(struct gfx2_adapter *a);
void gfx2_layer_park_drop(void);
void gfx2_layer_lost(struct gfx2_adapter *a);
int layer_present(struct layer_head *h, const GXRect *r);
int layer_set(struct layer_head *h, u32 kind, const struct layer_candidate *next, u32 dl_us);
int layer_reeval(struct layer_head *h, u32 dl_us);
int gfx2_layer_recolor(struct gfx2_adapter *a, u32 first, u32 count, const u32 *effective);
GXRect layer_clip(const struct layer_head *h, GXRect b);
int layer_repaint_change(struct layer_head *h, const struct layer_candidate *layers, u32 kind);
int layer_repaint(struct layer_head *h, const GXRect *r);
int layer_rows_hit(const struct layer_head *h, int y0, int y1);        /* 合成が要る箱（SW の層・HW の動画の鍵）が行の範囲に当たるか */
void layer_compose_row(struct layer_head *h, int x, int y, u32 n, unsigned char *px); /* D の形式の n 画素に層を重ねて書き戻す */

int layer_scan_head(struct gfx2_adapter *a, const struct gfx2_surf *s, u32 except, u32 *head);
/* Call after resolving DRAW. SHADOW aliases use the RAM client. */
int layer_raw_busy(struct gfx2_adapter *a, const struct gfx2_surf *s);

struct video_plan;
int overlay_route(struct layer_head *, const GFX2_VideoOverlaySet *, const struct video_plan *, u32 *how, u32 *blit);
int overlay_blit_check(struct layer_head *, const GFX2_VideoOverlaySet *, const struct video_plan *);
int overlay_blit_emit(struct layer_head *, const struct layer_candidate *, const GXRect *r);

#endif
