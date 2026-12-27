#ifndef GEFORCE_CONTRACT_H
#define GEFORCE_CONTRACT_H
/* PC-98 側が使う GeForce のバックエンド、前景 poll・実行要否判定、診断終了の口。
 * 部品から HAL への表示停止・失敗の通知は gfx_lifecycle.h で宣言する。 */
#include <stdbool.h>
struct GfxBackend;
extern struct GfxBackend gfx_backend_geforce __attribute__((weak));
#include "types.h"

/* Resident foreground adapter: reread the F5 slot on every dispatch, never
 * cache module ctx/ops. No IRQ calls. Consume pending heat stop at the common
 * exit while retaining reentry protection; backend stop owns active/routed. */
void geforce_foreground_poll(void);
/* Resident tick/pending query only; no module callback or MMIO. */
bool geforce_fg_due(u32 now_tick);
u32 geforce_display_key(void);
void gf_display_owner_exit(int id);

int geforce_module_load(void) __attribute__((weak));
#endif
