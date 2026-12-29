/* ======================================================================== */
/*  INST_HDD.H — インストーラの対象盤の検査と書き込みの手順 (cdinst / install) */
/*                                                                          */
/*  票 docs/archive/realhw_v21/TASK_HDD_INSTALL.md 段 2 / §1-v3 N4・N6・R3-1。     */
/*  順序 (R3-1、ユーザー決裁 B、ERASE の位置は 2026-09-25 の PM 決定):       */
/*                                                                          */
/*   検査 (1 セクタも書かない)                                               */
/*     inst_hdd_check        幾何 (BIOS / ATA)・計画・LBA 0/1 のモード・     */
/*                           マウント (起動盤 は断る)。表が使えない   */
/*                           (他の OS の区画など) ときは要約を出し、        */
/*                           置き換えを予定する (InstTarget.erase_needed)。 */
/*     inst_hdd_check_media  IPL / ローダ / vmkernel.lz4 の大きさ・容量      */
/*     inst_hdd_describe     確認画面 (作り直すと一時置き場のデータが消える、 */
/*                           消す必要があれば「y の後に ERASE」)            */
/*   呼び手が y/N を取る (inst_hdd_getkey)                                   */
/*     inst_hdd_ask_erase    erase_needed なら ERASE の打鍵を求める。ERASE  */
/*                           以外なら負 (まだ 1 セクタも書いていない)       */
/*   書く                                                                    */
/*     inst_hdd_release      対象盤のマウントを umount_checked で外す (N6)。   */
/*                           外れない・まだマウントが残るなら断る。         */
/*                           format はしないが、umount 自身が外す前に       */
/*                           ext2 を sync するので、umount を呼んだ後の断り */
/*                           は「何も書いていない」とは言わない。          */
/*     inst_hdd_prepare      ext2_format_at → 区画表 → 読み戻し比較 →        */
/*                           通常のマウント (/hd0)                           */
/*     inst_hdd_write_boot   ローダ (LBA 2〜) → IPL (LBA 0、BIOS 幾何) を     */
/*                           それぞれ読み戻して比較                          */
/*   この後で呼び手が展開 → sync。                                           */
/*                                                                          */
/*  ERASE は区画表の置き換えの承認。format の後で新しい表を書く。          */
/*                                                                          */
/*  鍵の読み方 (inst_hdd_getkey): kbd / serial の trygetchar は「入力なし」  */
/*  を -1、受けた NUL を 0 で返すので、0 以上はすべて入力として扱う (NUL を  */
/*  読み捨てると ERA<NUL>SE<CR> で消えてしまう)。CR の直後の LF は 1 つの    */
/*  行末の一部として捨て、次の問いに持ち越さない (CRLF)。                     */
/*                                                                          */
/*  書いた後の失敗は "INCOMPLETE" と出して負を返す。umount の前の失敗は     */
/*  "Nothing was written"、umount を呼んだ後の断りは "Nothing was erased or  */
/*  formatted" (umount の sync の書き出しはあり得る) と出す。                */
/*  format の失敗なら元の表が残る。表を書いた後は作り直しになる。           */
/* ======================================================================== */

#ifndef INST_HDD_H
#define INST_HDD_H

#include "sys/include/inst_hdd_contract.h"
#include "inst_disk.h"
#include "rt/pkg.h"

int inst_boot_pkg_locate(KernelAPI *api, const char *path, PkgInfo *info,
                         u32 *positions, u32 *sizes);

#define INST_DRIVE        0          /* hd0 = IDE 0 = DA 80h だけ */
#define INST_DEV          "hd0"
#define INST_MOUNT        "/hd0"

/* 消去の打鍵 (大文字 5 文字、完全一致。前後の空白も許さない) */
#define INST_ERASE_WORD   "ERASE"
#define INST_LINE_MAX     16

/* 続けてよいか。y・Y のほかは全部取り消し */
static inline int inst_hdd_yes(int key) { return key == 'y' || key == 'Y'; }

/* 1 鍵を待つ (kbd → serial)。0 以上 (NUL を含む) を返す。CR の直後の LF は捨てる */
int  inst_hdd_getkey(KernelAPI *api);
/* 1 字の答えの直後の問い用: 最初の 1 字が行末なら 1 回だけ捨てる (前の答えの
 * Enter)。2 つめの行末・NUL・ESC・字はそのまま返す */
int  inst_hdd_getkey_after_key(KernelAPI *api);

/* 書く前に断る (umount も呼んでいないので「何も書いていない」と言える) */
int inst_hdd_refused(KernelAPI *api, const char *reason, int code);

/* Keep one kprintf call in English. Translated multi-argument formats
 * use the numbered argument walker, with the same terminal attribute. */
typedef void (__cdecl *InstPrint)(u8, const char *, ...);
void inst_print_args(InstPrint out, u8 attr, const char *fmt, const char *en, ...);
#define inst_print(...) inst_print_impl(__VA_ARGS__)
#define inst_print_impl(out, attr, id, en, ...) do { \
    const char *original = (en); \
    const char *translated = os32_msg(id, original); \
    if (translated == original) (out)(attr, en, __VA_ARGS__); \
    else inst_print_args(out, attr, translated, en, __VA_ARGS__); \
} while (0)

int inst_hdd_identify(KernelAPI *api);
int  inst_hdd_check(KernelAPI *api, InstTarget *t);
int  inst_hdd_check_media(KernelAPI *api, const InstTarget *t,
                          const u32 *asset_sizes, u32 kernel_len,
                          const InstNeed *need);
/* y の後: erase_needed なら ERASE の打鍵を求める。0 = 受けた (か不要)。
 * それ以外の入力なら表示して負 (何も書いていない)。y の後の最初の行末 1 つは
 * y の行末として読み捨てる (もう届いていても後から届いても) */
int  inst_hdd_ask_erase(KernelAPI *api, const InstTarget *t);
/* ext2_format_at → 区画表 → 読み戻し → マウント。失敗は INCOMPLETE */
int  inst_hdd_prepare(KernelAPI *api, const InstTarget *t);

#endif /* INST_HDD_H */
