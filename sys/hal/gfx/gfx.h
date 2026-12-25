/* ======================================================================== */
/*  GFX.H — SDL風グラフィックAPI (640x400x16, CPU直接描画)                 */
/*                                                                          */
/*  GRCG/EGC不使用。全描画はシステムRAMバックバッファ上で行い、              */
/*  gfx_present() でVRAMに一括転送する方式。                                */
/* ======================================================================== */

#ifndef __GFX_H
#define __GFX_H

#include "../../kern/exec/surface_limits.h"
#include "types.h"  /* u8, u16, u32 */

/* ======== 標準 planar の収納定数 (現在の表示寸法は mode から得る) ======== */
#define GFX_WIDTH    640
#define GFX_HEIGHT   400
#define GFX_BPL      80     /* bytes per line (640/8) */
#define GFX_WPL      40     /* words (16bit) per line */
#define GFX_PLANE_SZ 32000  /* 80 * 400 = 32000 bytes/plane */

/* 200ラインモード用定数 */
#define GFX_HEIGHT_200   200
#define GFX_PLANE_SZ_200 16000  /* 80 * 200 = 16000 bytes/plane */

/* 16 色の planar の面の数 (B/R/G/I)。バックバッファの枚数。 */
#define GFX_BB_PLANES 4

/* ======== データ構造 ======== */

#include "os32_kapi_shared.h"

/* 上記のヘッダで GFX_Rect, GFX_Color, GFX_Surface, GFX_Sprite は定義される */  

/* ======== 初期化・終了 ======== */
/* 選択中 backend の台帳名 (LEDGER_SF_*)。通常文脈で source と照合する。 */
u32 gfx_sf_backend(void);
struct gfx_kernel_fb {
    u32 width, height, pitch, format;
    u8 *planes[SURFACE_QUERY_MAX];
};
int gfx_kernel_framebuffer(struct gfx_kernel_fb *out);
struct surface_query_source;
int gfx_surface_source(u32 role, struct surface_query_source *out);
int gfx_selected_selfcheck(void);
int gfx_is_started(void);
void gfx_init(void);       /* 選択モードで開始 (planar 400 / packed 480)、起動予約を使う */
/* KAPI スロット gfx_init の実体 (票 T8 D1 / D1a)。
 * 画面の所有者を確かめてから本体を呼ぶ「門」で、sdk/kapi.json の
 * "target" がここを指す。GUI 中に宣言 (OS32X_FLAG_GFX) の無い CPL=3 が
 * 呼んだときは **何もしない** (戻り型は void のまま。拒否の数は
 * カーネルシンボル gfx_init_reject_count)。カーネル内部から画面を
 * 立て直すときは従来どおり gfx_init() を直接呼ぶ。 */
void gfx_kapi_init(void);
/* 画面の所有者 (KAPI v48)。1 = シェル帯 (WM) / 2〜5 = アプリ。誰でも呼べる。 */
i32  gfx_screen_owner(void);
void gfx_shutdown(void);   /* テキスト復帰 */
int  gfx_get_height(void); /* 現在のGFX高さ (planar は 200/400、packed は選択モードの高さ)、終了後は後端・機種の復帰が書く */

/* ======== ハードウェアスクロール ======== */
void gfx_hardware_scroll(int lines);

/* ======== 画面更新 (SDL_RenderPresent相当) ======== */
/* バックバッファ → VRAM 一括転送 (rep movsw) */
void gfx_present(void);
/* ビューポート矩形転送 (X範囲も限定してVRAM転送量を削減) */
void gfx_present_rect(int rx, int ry, int rw, int rh);
/* ラスタパレット付きVRAM転送 (HBLANK同期でパレット書き換え) */
void gfx_present_raster(GFX_RasterPalTable *table);
/* VSYNC待ちなしVRAM転送 (自前フレームレート制御用) */
void gfx_present_nosync(void);
/* KAPI の実体 (gfx_core.c / gfx_vram.c)。kapi_generated.c の wrap_* が呼ぶ */
void __cdecl gfx_add_dirty_rect(int x, int y, int w, int h);
void __cdecl gfx_present_dirty(void);
void __cdecl gfx_screen_info(void *out);
/* GUI HAL カウンタとパレットリース (KAPI v41、契約 G7 / G8)。
 * gfx_stats は GFX_Stats を埋め、gfx_lease_palette は lease_mask の範囲内だけ
 * パレットを差し替える。K1 が kapi.json に載せる弱既定を強シンボルで上書きする。 */
int  __cdecl gfx_stats(void *out);
int  __cdecl gfx_lease_palette(int first, int count, const u8 *rgb);
void __cdecl gfx_set_palette_hal(int idx, u8 r, u8 g, u8 b);  /* KAPI gfx_set_palette の実体 (HAL 経由, レビュー ④) */

void gfx_reinit_tvram(void);
void gfx_v86_return(void);

#endif /* __GFX_H */
