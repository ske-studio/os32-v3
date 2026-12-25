#ifndef EXT2_MEDIUM_CONTRACT_H
#define EXT2_MEDIUM_CONTRACT_H

#include "types.h"

struct _Device;
struct ext2_medium_ops {                 /* 引数 drv は KAPI から来た値そのまま (切り出さない) */
    int  (*present)(int drv);                           /* 1/0。今の platform_ide_drive_present の位置で呼ぶ */
    int  (*total_sectors)(int drv, u32 *out);           /* 0=成功。format_at だけが、今の geometry 取得の位置で呼ぶ */
    /* later (optional) is set for a numbered HD partition after the first OS32 entry. */
    int  (*find_part)(int drv, u32 *start, u32 *len, int *later);   /* EXT2_OK / EXT2_ERR_*。format だけが呼ぶ。BIOS の幾何の検査と kprintf を含む */
    int  (*range_ok)(int drv, u32 lba, u32 count);      /* 1/0。今の 2 か所 (:176, :261) で呼ぶ */
    struct _Device *(*dev)(int drv);                    /* ext2 の I/O が使う装置 */
    void (*after_write)(void);                          /* 0 可。書込 1 回ごとの mount 側の後始末 (HD: 読みのキャッシュの破棄) */
    u32  min_lba;                                       /* format_at の開始の下限 (HD = EXT2_FMT_MIN_LBA) */
    int (*claims)(int drv);  /* LOOP・USB は番号のみ照合。HD は 0 可、選択時に呼ばない。 */
};
struct install_access;
int ext2_format_range(const struct ext2_medium_ops *ops, int drv, u32 base, u32 length,
                      u32 sectors, const struct install_access *access);

/* USB 番号は未登録・対象外なら NULL。ほかは LOOP が引き受けなければ
 * HD の登録値 (未登録なら NULL) を使う。 */
#define EXT2_MEDIUM_HD   0
#define EXT2_MEDIUM_LOOP 1
#define EXT2_MEDIUM_USB  2
int ext2_medium_register(int kind, const struct ext2_medium_ops *ops);   /* 0 / -1 (範囲外・NULL・二重・LOOP・USB の claims 欠落) */
extern const struct ext2_medium_ops ext2_medium_ide_ops;                 /* sys/platform/pc98/storage/ext2_medium_ide.c */

const struct ext2_medium_ops *ext2_loop_medium(int drv);
extern const struct ext2_medium_ops ext2_medium_loop_ops;
extern const struct ext2_medium_ops ext2_medium_usb_ops;

#endif
