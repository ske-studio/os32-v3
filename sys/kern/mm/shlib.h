/* T2c: high shared text aliases, per-AS private data; original pool frames
 * remain supervisor in master. Outer format/generations are checked before
 * publication. GUI_PROTO_VERSION is additionally checked by the app stub. */
#ifndef __SHLIB_H
#define __SHLIB_H

#include "types.h"
#include "paging.h"

/* 起動時に 1 回だけ呼ぶ (VFS 初期化後・シェル起動前、memory_boot_init 済み)。
 * 戻り値: 0=ロード成功, -1=未ロード (ファイルが無い / 形式不正)。
 * -1 でも起動は続行してよい (GUI を使わないプログラムには影響しない)。 */
int shlib_init(void);
struct shlib {
    struct shlib *next;
    char name[24];
    u32 base, version, text_pages, data_pages, users;
    int resident;
    u32 pages[];
};

int shlib_acquire(const char *name, u32 version, int (*cancelled)(void),
                  struct shlib **lib, const char **why);
void shlib_release_unused(void);

/* shlib_init がライブラリを載せずに断った理由。GUI を CUI へ落とす案内を
 * 分けるのに使う (直し方が逆向きなので混ぜない)。
 *   SHLIB_REJECT_LAYOUT  … 世代 / KAPI 配置違い (OS32X ヘッダ v4、票
 *                          TASK_KAPI_DATA_FIELDS)。/sys を作り直して配備する
 *   SHLIB_REJECT_MIN_API … このカーネルより新しい KAPI を要求している。
 *                          カーネルを先に更新する (要求版は shlib_reject_min_api)
 * ファイルが無い・形式不正は NONE のまま (従来どおり静かに未ロード)。 */
#define SHLIB_REJECT_NONE     0
#define SHLIB_REJECT_LAYOUT   1
#define SHLIB_REJECT_MIN_API  2
int shlib_reject_reason(void);
u32 shlib_reject_min_api(void);

/* B1: exact registered RO backing, not merely the shlib owner. */
int shlib_read_page(u32 va, u32 frame);

/* Partial mappings count from the first text page. Detach even on failure. */
int shlib_attach(struct addrspace *as, struct shlib *image);

/* attach で複製した .data/.bss ページを解放する。
 * paging_addrspace_destroy の **前** に呼ぶこと。未 attach なら何もしない。 */
void shlib_addrspace_detach(struct addrspace *as);

#endif /* __SHLIB_H */
