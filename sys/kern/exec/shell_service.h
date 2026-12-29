/* ========================================================================
 *  shell_service.h — 常駐 shell (CUI / gshell) だけが使う内部入口の表 (T7b-b2)
 *
 *  設計: ~/os32-tmp/run/t7bb12/DESIGN.final.md §3 (票 docs/tasks/v3/
 *  TASK_T7_AND_FOLLOWUPS.md §2-1〜2-4)。
 *
 *  表 g_shell_service は kernel BSS (supervisor、USER なし) に 1 つだけ置き、
 *  KAPI / trampoline / import 表には載せない。常駐 shell には entry frame の
 *  4 語目 (CRT0 `_start_c` の第 4 引数 → `__os32_aux`) で番地を渡し、
 *  app には 0 を渡す (結線は S3b、sys/kern/exec/exec.c)。
 *
 *  入口 5 本は sys/kern/exec/shell_service.c の wrapper で、呼ぶたびに
 *    A 戻り番地が現行 shell text の範囲内 (かつ登録中)
 *    B 呼出し文脈 (open/close は shell の通常文脈だけ、read/validate/
 *      font_guard_run は通常文脈か登録済み WM 区間)
 *  を確かめてから sys/kern/console/font_source.c の shell 側実体 (段 C registry・
 *  段 D VFS) か sys/kern/console/font_guard.c の font_guard_run へ渡す。外れたら
 *  OS32_ERR_INVAL、kill はしない。
 *
 *  version 2 (T7b-b3 S2、設計 ~/os32-tmp/run/t7bb34/DESIGN.final.md §2-5):
 *  末尾に font_guard_run を追記。gshell は version < 2 の表なら font を
 *  開かず KCG だけで描く (KcgOnly(OldShell))。lease の open/close は guard の
 *  外 (段 B の open 文脈)、Face の読込みと miss の raster+commit は callback
 *  の中で行い、callback の中では read_at 以外の入口・KAPI を呼ばない。
 *
 *  定数 SHELL_SERVICE_MAGIC / VERSION / SIZE は gshell の build.rs が
 *  この header から読む ([C4]、userland/gshell/src/ffi.rs)。書式
 *  (`#define 名前 値` の 1 行) を変えないこと。
 * ======================================================================== */
#ifndef OS32_SHELL_SERVICE_H
#define OS32_SHELL_SERVICE_H

#include "types.h"   /* u32 / i32 / __cdecl / STATIC_ASSERT */

/* 表の印 ("SVS1" の little endian) と版。欄の追加・意味の変更で版を上げる。 */
#define SHELL_SERVICE_MAGIC 0x31535653u
#define SHELL_SERVICE_VERSION 5u
/* ILP32 の版5。u32 3語と関数番地8語。 */
#define SHELL_SERVICE_SIZE 44u

/* shell_service_reject_last の理由番号 (どの段で落ちたか)。 */
#define SHELL_SVC_REJ_INACTIVE  1   /* 段 A: 登録されていない (retire 後・publish 前) */
#define SHELL_SVC_REJ_TEXT      2   /* 段 A: 戻り番地が現行 shell text の外 */
#define SHELL_SVC_REJ_CTX_OPEN  3   /* 段 B: open/close の文脈でない (WM 中・app 由来など) */
#define SHELL_SVC_REJ_CTX_READ  4   /* 段 B: read/validate の文脈でない */
#define SHELL_SVC_REJ_CTX_GUARD 5   /* 段 B: font_guard_run の文脈でない (read と同じ条件) */

#include "os32_gfx2.h"
#include "os32_gfx2_draw.h"

typedef struct WmGfx {
    u32 version, size;
    int (*display_enter)(u32 mode, u32 *adapter, u32 *gen);
    int (*display_leave)(u32 adapter);
    int (*adapter_gen)(u32 a, u32 *gen);
    int (*caps)(u32 a, GFX2_Caps *o, u32 size);
    int (*session_info)(u32 a, GFX2_SessionInfo *out);
    int (*mode_count)(u32 a, u32 head, u32 fmt);
    int (*mode_get)(u32 a, u32 head, u32 fmt, u32 i, GFX2_ModeInfo *o);
    int (*mode_set)(u32 a, u32 head, u32 conn_mask, u32 mode_id, u32 sid);
    int (*screen_surface)(u32 a, u32 head, u32 role, u32 *sid);
    int (*surface_create)(u32 a, u16 w, u16 h, u8 fmt, u8 pool, u8 usage, u32 *sid);
    int (*surface_desc)(u32 sid, GFX2_SurfaceDesc *o);
    int (*surface_free)(u32 sid);
    int (*lock)(u32 sid, u32 flags, void **va, u32 *pitch);
    int (*unlock)(u32 sid);
    int (*check_op)(u32 a, const GFX2_Op *shape, u32 sfmt, u32 dfmt, u32 spool, u32 dpool, u32 *how);
    int (*check_actual)(u32 a, u32 gen, const GFX2_Op *op, u32 *how);
    int (*submit)(u32 a, const GFX2_Op *ops, u32 n, u32 gen, u32 *done, u32 *fence);
    int (*fence_wait)(u32 a, u32 fence, u32 deadline_ms);
    int (*fence_query)(u32 a, u32 *completed, u32 *failed_upto);
    int (*palette_get)(u32 a, u32 first, u32 count, u32 *rgb);
    int (*palette)(u32 a, u32 first, u32 count, const u32 *xrgb);
    int (*present)(u32 a, u32 head, i16 x, i16 y, u16 w, u16 h);
    int (*present_draw)(u32 a, u32 head, i16 x, i16 y, u16 w, u16 h);
    int (*extended)(u32 a, u32 gen, const GFX2_ExtHeader *cmd);
    int (*ext_caps)(u32 a, u32 gen, u32 code, GFX2_ExtCaps *out);
    int (*cursor_image)(u32 a, u32 head, u32 sid);
    int (*cursor_move)(u32 a, u32 head, i32 x, i32 y);
    int (*cursor_show)(u32 a, u32 head, u32 show);
    int (*bind_window)(u32 window, u32 a, u32 ag, u32 sid, u32 sg, u32 w, u32 h);
    int (*copy_window)(u32 window, GXRect src, int dx, int dy);
    int (*unbind_window)(u32 window);
    int (*palette_replace)(u32 a, u32 count, const u32 *rgb);
    int (*handoff_arm)(u32 a, u32 enable);
    int (*head_info)(u32 a, u32 head, GFX2_HeadInfo *out);
} WmGfx;

typedef struct {
    u32 magic, version;            /* SHELL_SERVICE_MAGIC / SHELL_SERVICE_VERSION */
    u32 generation;                /* shell 登録世代 (単調増加、0 = 未登録) */
    i32 (__cdecl *font_source_open)(const char *path, u32 *out_id, u32 *out_size);
    i32 (__cdecl *font_source_read_at)(u32 id, u32 offset, void *dst, u32 len);
    i32 (__cdecl *font_source_validate)(u32 id);
    i32 (__cdecl *font_source_close)(u32 id);
    /* version 2: guard 区間 (sys/kern/console/font_guard.h) の中で call(ctx) を 1 回呼び、
     * その戻り値を返す。x87 の保存・復元と FPU 無しの NOSYS は TASK_FONTPERF F6
     * で撤去 (ラスタは整数だけ)、欄・版はそのまま。再入・IRQ/例外文脈は
     * OS32_ERR_BUSY (この呼出しだけ KCG)。 */
    i32 (__cdecl *font_guard_run)(int (*call)(void *), void *ctx);
    int (*gfx_table_get)(u32 version, u32 required, const WmGfx **out);
    void (*boot_settled)(void);
    int (*boot_rescue)(void);      /* 救済で再起動する。戻るのは失敗の時だけ */
} ShellService;

#if defined(__i386__) || (defined(__powerpc__) && __SIZEOF_POINTER__ == 4)
STATIC_ASSERT(sizeof(ShellService) == SHELL_SERVICE_SIZE, shell_service_size);
#endif

/* 表の実体。番地は entry frame の 4 語目で常駐 shell へ渡す (S3b)。 */
extern ShellService g_shell_service;

/* WM 区間の世代付きの印。ring3_wm_enter で深さが 1 になったとき登録中なら
 * 現 generation、深さが 0 に戻る・ring3_context_clear・dispatch 入口で 0
 * (結線は S3b)。カーネルシンボル (emu_read_mem で読む)。 */
extern volatile u32 ring3_wm_shell_gen;

/* 入口 wrapper が断った数と最後の理由 (SHELL_SVC_REJ_*)。カーネルシンボル。 */
extern volatile u32 shell_service_reject_count;
extern volatile u32 shell_service_reject_last;

/* 常駐 shell の画像を確定した直後 (appslot_shell_commit の後) に呼ぶ。
 * generation を進め、text 範囲 [load_addr, load_addr + text_size) を控え、
 * 関数 5 本を埋めて登録中にする。範囲が空か桁あふれなら登録しない。 */
void shell_service_publish(u32 load_addr, u32 text_size);

/* 常駐 shell の終了 (exec_finish の shell 分岐、exec_reclaim_owned の後)。
 * shell の lease を全部閉じ、登録を外し、text 範囲を 0 にする。
 * generation は進めない (次の publish で進む)。 */
void shell_service_retire(void);

/* ring3_wm_enter で深さが 1 になった直後に呼ぶ (S3b)。登録中なら
 * ring3_wm_shell_gen に現 generation を書く。 */
void shell_service_wm_mark(void);

#endif /* OS32_SHELL_SERVICE_H */
