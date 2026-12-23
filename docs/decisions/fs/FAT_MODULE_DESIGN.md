# FAT の部品 fatx.mod — 長い名前・CP932・USB と loop の FAT (TASK_USB_CLASSES の段 X1)

> 状態: **現行 (2026-12-24)** — 設計は確定、X1a〜X1c は実装済み。ユーザーの返事待ちは無い。段の状態は票 TASK_USB_CLASSES が持つ。
> 出所: fable が起草し、Opus と sol がレビューした。確定 2026-12-24。

略号: `FF` = FatFs R0.15 の ff.c (木の写し sys/fs/fat/fatfs、行番号はこの版の物)、`網` = 2026-12-24 に elm-chan.org を小さいモデルの要約で見た物 (一次の中身は未照合)。「境目 N」は票 TASK_USB_CLASSES の「設計どうしの境目」の N 番。usb-stor は [USB_STORAGE_DESIGN](../usb/USB_STORAGE_DESIGN.md)、fs-replace は [SAFE_REPLACE_DESIGN](SAFE_REPLACE_DESIGN.md)。節の番号の「§4」「§9」のうち §0 の表の「計画・票」の列にある物は、確定の前の計画の節を指す。

## 0. 実物の確認と、計画・票との食い違い
| # | 計画・票 | 実物 | 扱い |
|---|---|---|---|
| 1 | §4「`mount ud0 /u fat`」 | シェルは `mount PREFIX DEV FS` (userland/shell/cmd_mnt.c の `mnt_cmds`) | 受入は `mount /u ud0 fat` |
| 2 | §4「合った FS が断ったら次へ回す直し」だけ | 登録の側が同じ名前を断る (sys/fs/vfs.c の `vfs_register_fs`) | 登録と mount の 2 か所 (§2) |
| 3 | §4「R0.15 の対の ffunicode.c」 | FF:2 は「R0.15 w/patch1」、ff.h:2 は「R0.15」、THIRD_PARTY.md の FatFs の行は「ff15.zip と照合・無改変」 | 対は ff15.zip の物 (§9)。記録の直しは PM |
| 4 | §4・§9「CP932 の表 約 48 KB」 | 応用ノートは「932: +62k」(網)。表だけで約 59 KB の見込み (実物は手元に無い) | 部品は約 82〜90 KB。上限 131,072 で足りる |
| 5 | X1「loop の像で 2048 B」 | loop の FLAT は 512 B 固定 (sys/dev/block/loop_dev_format.inc の `attach_flat`) | 2048 B は host の試験と S4 の実機 |
| 6 | §4「loop の像が使う」 | 今は loop に FAT を mount できない (fatfs_vfs.c の `fatfs_vfs_mount`)。loop の Device に書く口が無い (loop_dev.c の `loop_dev_init`・`loop_dev_attach_fd`・`loop_dev_detach`) | 読みは Device、書きは `loop_dev_write_lba` (sys/include/loop_contract.h) |
| 7 | §4「OHCI が在る機械で起動の時に読む」 | 起動の後の `module_load` は口として在る (sys/kern/module/module_runtime.h の `module_load`)。前例は無い | **最初の mount で読む (PM 決定)**。計画からの変更 |
| 8 | 許諾 | FatFs の行は LICENSES/pc98-drivers.txt だけ | PowerMac にも要る (§9) |
| 9 | X1 = 1 日 | 3 段 | 約 2.5 日 (§12) |
- 計画どおり: FS の種類の枠 8 (sys/fs/vfs.h の `VFS_MAX_FS`) に PC-98 は 5〜6 個、足して収まる。部品の行は今 23。`vfs_open` は大きさを `get_file_size` で取る (sys/fs/vfs_fd.c の `vfs_open_probe`)。

## 1. 全体の形
| 物 | 置き場 | 中身 |
|---|---|---|
| 常駐の FatFs (不変) | FF + sys/dev/block/fat_diskio.c + fatfs_vfs.c | 8.3・CP437・FD と HD。ff.o・fatfs_vfs.o・fat_diskio.o が直しの前と同じ |
| fatx.mod (新設) | 同じ FF を別の設定で + ffunicode.c + fatx_vfs.c + fatx_diskio.c | 長い名前・CP932・(旗で exFAT)。loop (`loN`) と USB (`udN`) |
| 常駐の代理 (新設、両機種) | sys/fs/fat/fatx_module.c | 名前 `fat` の VfsOps 1 つ。最初の mount で部品を読む。約 1 KB |
- 常駐は HD・FD だけ (fatfs_vfs.c の `fatfs_vfs_mount`)、fatx は LOOP・USB だけ。装置の型で分かれるので登録の順に依らず、断る側は I/O をしない。

## 2. VFS の直し (常駐、sys/fs/vfs.c・vfs.h。約 15 行)
```c
#define VFS_DEV_USB 7                                   /* vfs.h の VFS_DEV_* の続き。新設 */
int vfs_register_fs(VfsOps *ops)        /* vfs.c。同じ名前は通し、同じ ops だけ EXIST */
    if (fs_registry[i] == ops) return VFS_ERR_EXIST;
/* vfs_register_mount: 名前の探し・二重の検査・FS の mount を 1 つの輪に */
for (i = 0; i < num_fs; i++) {
    VfsOps *c = fs_registry[i];
    if (kstrcmp(fstype, c->name)) continue;
    named = 1;
    if (この c と (dev_type, dev_id) の mount が在る) return VFS_ERR_EXIST;   /* 今と同じ検査 */
    fs_ctx = c->mount(VFS_MOUNT_DEV_ENCODE(dev_type, dev_id));
    if (fs_ctx) { ops = c; break; }
}
if (!named) return VFS_ERR_INVAL;                      /* 今と同じ値 */
if (!fs_ctx) return VFS_ERR_IO;                        /* 今と同じ値 */
```
- prefix の重なりと世代の検査は輪の前のまま (名前の有無だけ先に数える)。読み込みの口は VFS に置かない。
- 名前の行: `{"ud", VFS_NAME_DIGIT_EXACT, VFS_DEV_USB, 0, 2}` を sys/platform/pc98/boot_names.c の `pc98_device_names` と sys/platform/powermac/root_boot.c の `pm_root_boot` に (境目 1。usb-stor §4 と同じ文面。先に入る方が足す)。
- usb-stor は同じ関数に MOUNTED・UNMOUNTED の知らせを足す。**X1a を先に入れる** (境目 10)。

## 3. 同じ FF を別の設定で組む
- ff.h は `#include "ffconf.h"` を自分の置き場から引くので `-I` では替えられない。ffconf.h の頭に `#ifdef OS32_FATX` → `#include "ffconf_fatx.h"` / `#else` → 今の中身そのまま。部品のオブジェクトは部品の置き場に出る (build/module.mk の `mod_objs`)。

| ffconf_fatx.h (新設) | 値 | 理由 |
|---|---|---|
| FF_USE_LFN / FF_MAX_LFN | 2 / 255 | 緩衝はスタック。1 (静的) は、USB メモリの上の像を loop で mount した時の入れ子で壊れる |
| FF_LFN_UNICODE / FF_CODE_PAGE | 2 / 932 | 名前は UTF-8。932 は長い名前を持たない 8.3 の日本語名を直すのに要る (FF:2699-2703) |
| FF_LFN_BUF / FF_SFN_BUF | 255 / **34** | 12 のままだと半角カナの 8.3 (11 字 × 3 B + '.') が `?` になる (FF:2706-2708・:2718-2719) |
| FF_FS_EXFAT | `OS32_FATX_EXFAT` (既定 0) | §8 |
| FF_VOLUMES | 4 | 同時の mount の数。`ud` 2 台 + loop の像 2 つ (MO から USB メモリへ写しながら像も開ける)。計画の 2 からの変更 (境目 1) |
| FF_MIN_SS / FF_MAX_SS | 512 / 2048 | MO の 640 MB・1.3 GB、1024 B の FD の像 |
| FF_FS_TINY / FF_FS_LOCK / FF_FS_REENTRANT | 1 / 0 / 0 | 常駐と同じ |
| FF_USE_MKFS / FF_FS_READONLY / FF_LBA64 / FF_MULTI_PARTITION / FF_FS_NOFSINFO | 0 / 0 / 0 / 0 / 0 | 初期化は外す (`#ifndef FF_USE_MKFS` / `#define FF_USE_MKFS 0` / `#endif` の形。旗 1 の host の組みだけ `-DFF_USE_MKFS=1`、§11)。書きは入れる。FAT32 の空きは FSInfo (大きい媒体で FAT を全部読まない) |

## 4. VFS の橋の共有
- fatfs_vfs.c の `ff_to_vfs` 〜 `fatfs_vfs_block_size` を **sys/fs/fat/fatfs_vfs_ops.inc** に、`get_fattime` (とその定数) を **fatfs_fattime.inc** に移し、fatfs_vfs.c は元の位置で include する (木に同じやり方: fatfs_vfs_read_cache.inc)。
- include する側が先に決めるマクロ (新設 4 つ):

| マクロ | 常駐 (fatfs_vfs.c) | fatx |
|---|---|---|
| `FAT_VFS_NAME_RULE` (fatfs_vfs.c の `ff_make_path`) | `VFS_NAME_RULE_FAT` | `VFS_NAME_RULE_WIN32` |
| `FAT_VFS_SIZE32(x)` (fatfs_vfs.c の `fatfs_vfs_list`・`fatfs_vfs_stat`) | `(x)` | exFAT の時だけ 4 GB−1 で頭打ち |
| `FAT_VFS_OPEN_SIZE_OK(x)` (fatfs_vfs.c の `fatfs_vfs_get_size` の前) | `1` | `(x) <= 0x7FFFFFFF` |
| `FAT_VFS_WRITE_RECOVER(fc)` (`ff_write_result` の 3 行) | 今の 3 行 (FIL を捨てる → `f_mount(0)` → `f_mount(…, 1)`) | `fatx_write_recover(fc)` (§7) |
- `FatFsCtx` は両方が同じ名前で自分の版を持つ (inc が使う欄は `fatfs`・`vol`・`read_cache`・`dev_id`)。fatx の版は `media_gen`・`stale`・`pdrv` を足す。mount・umount・`name_fold`・区画探しと `#error` は常駐だけ。
- **fs-replace との境目**: fatx の表は末尾を指定初期化子で書くので、VfsOps に足された口は 0。FAT に置き換えの口を足すなら ops.inc に書けば両方に入る。どちらが先でも成り立つ。

## 5. diskio と mount
```c
/* sys/fs/fat/fatx_diskio.c 新設 (部品の中)。Device* は覚えず、毎回名前で引く */
typedef struct { char name[8]; u8 type, unit, used, ready, prot; } FatxVol;   /* 添字 = pdrv */
int  fatx_vol_take(int dev_type, int unit);    /* 空きの pdrv。4 つ使用中なら -1。ready = prot = 0 */
void fatx_vol_drop(int pdrv);                  /* used = ready = 0 */
```
| 口 | 中身 | 戻り |
|---|---|---|
| disk_initialize | `dev_find`。無い・`total_sects` 0・`sect_size` が 512〜2048 の 2 の冪でない → `ready = 0`。在れば `ready = 1` と、`prot` を決め直す: **loop は `!loop_dev_lba_writable(unit)`** (loop_dev.c。読みだけで付けた像・`.iso`・D88)、**USB だけ**「`blk_write_u32` も `blk_write` も NULL」 | STA_NOINIT / STA_PROTECT / 0 |
| disk_status (FatFs が毎回呼ぶ、FF:3415・:3633) | `ready` で無ければ STA_NOINIT、`prot` なら STA_PROTECT、ほかは 0。装置には触らない | — |
| disk_read | `dev_find` が無ければ `ready = 0`。`dev_blk_read_lba` (sys/hal/block/dev.h)。数は FatFs の出すまま (16 KB ごとの分けは usb-stor の中、境目 6) | RES_NOTRDY / RES_ERROR |
| disk_write | `prot` なら出さない。loop: `loop_dev_write_lba` (−3 で `prot = 1`)。USB: `dev_blk_write_lba` (`DEV_BLOCK_WRITE_PROTECTED` dev.h で `prot = 1`) | RES_WRPRT / RES_ERROR |
| disk_ioctl | **CTRL_SYNC は何もしない** (境目 4)。数と大きさは `total_sects`・`sect_size`、GET_BLOCK_SIZE は 1 | — |
- `prot` が立っていれば FatFs は書きの入口で断り (FF:3417-3419)、装置に出さない。下ろすのは次の disk_initialize だけ。
- **mount の順 (境目 2)**: 型が LOOP・USB でなければ 0 → `dev_find` (無ければ 0) → `dev_media_check(d, &gen)` (負なら 0。usb-stor はここで媒体を確かめ、大きさを決める) → loop は `DEV_BLOCK_BACKING_STALE` が正なら 0 → `fatx_vol_take` → `kzalloc(FatFsCtx)` (約 3.6 KB。失敗は枠を返して 0) → `f_mount(…, 1)` (disk_initialize はここで初めて大きさを見る。失敗は `f_mount(0)`・`kfree`・枠を返して 0) → `media_gen = gen` → `[fatx] mounted: ud0 FAT32 ss=512` を 1 行。
- umount: 保持の FIL を閉じる (I/O 無し) → `f_mount(0)` → 枠を返す → `kfree`。装置が無くても、失効の後でも通る。
- 受ける像: loop の FLAT (512 B)・RAW (FD の大きさ、512・1024 B)。**D88 は読める・書きは禁止** (Device に `d88_blk_read` が在る、loop_dev_format.inc の `attach_d88`・`attach_nfd`)。HDI・NHD の 98 形式の区画は見つからず mount が失敗する。

## 6. 名前の規則
| 点 | 決まり | 根拠 |
|---|---|---|
| 入口の検査 | HostDrv と同じ `VFS_NAME_RULE_WIN32` (sys/fs/vfs_name_rules.inc・`vfs_name_rule_check`)。断る: `\`、0x20 未満、要素の末尾の空白と `.`、`: * ? " < > \|`、最短形でない UTF-8、4 バイト列。途中の空白は通す | FatFs は末尾の空白と点を落とし (FF:2893-2897)、冗長な 3 バイト列を受ける (FF:773) |
| BMP の外の字 | 一覧には出る。開く・作るは INVAL (HostDrv と同じ) | — |
| 大文字小文字 | 区別しない・綴りは保つ。`name_fold` は ASCII だけ (sys/dev/hostdrv/hostdrvfs.c の `hdrv_name_fold` と同じ形) | — |
| 8.3 だけの項目 | CP932 → UTF-8 で出る。小文字の印は反映 (FF:2721-2726) | FF:2699-2712 |
| 作る時 | 上流のまま。ASCII だけで、本体と拡張子がそれぞれ大文字だけか小文字だけの 8.3 は短い名前だけ (小文字は印で残す)。ASCII の外の字・大文字小文字の混ざり・8.3 に収まらない名前は長い名前も付ける (綴りを保つ)。番号の付いた別名 (`~1`) は 8.3 に直すと字が欠ける時だけで、`日本.TXT` や `ReadMe.TXT` の別名には付かない | ff.c の `create_name`・`dir_register` |
| 255 B を超える名前 | 8.3 の別名で出て、その名で開ける。exFAT では `?` | FF:2680-2683・:2717-2727・:2660 |
| **同じ実体か (`same_file`、vfs.h の `VfsOps`)** | fatx に置く (約 25 行)。両方を読みで開き `dir_sect`・`dir_ptr` (ff.h:211-212) を比べる。exFAT は `c_scl`・`c_ofs` (ff.h:190-192、この比べは `#if FF_FS_EXFAT` で囲む)。ディレクトリは `f_opendir` の `sclust`。片方だけディレクトリなら 0。1 = 同じ、0 = 違う・片方が無い、負 = エラー。`vfs_same_file` が呼ぶ (vfs.c) ので、別名での `cp`・`mv` が原本を空にしない | — |
| **残る制限 (仕様)** | 8.3 の別名と ASCII の外の大文字小文字で指した時、VFS の BUSY・pinned の比べ (使用中の loop の像・開いている SQLite の DB の `rm`・`mv`) は同じ実体と分からない。docs/06_filesystem.md §6-1 の HostDrv の行に並べて 1 行 | FatFs の探しは別名でも合う |

## 7. 抜去・入れ替え・大きいファイル・書き込み
**失効の手順** `fatx_expire(fc)` (新設。この順): (1) `vfs_fd_stale_mount(fc)` (開いている FD を失効) → (2) `rc_invalidate_all` (保持の FIL 4 本を閉じる。読みだけなので I/O 無し) → (3) `f_mount(0, vol, 0)` (FatFs の登録を外す) → (4) `ready = 0` → (5) `stale = 1`。戻す道は umount だけ。

| 口 | 中身 |
|---|---|
| `resource_check(ctx, &gen)` | この順に見る: `dev_find` が無い → IO。`dev_media_check` が負 → FIL 4 本を捨てて**その値を返す** (印は立てない)。`stale` → STALE。世代が `media_gen` と違う、または loop で `DEV_BLOCK_BACKING_STALE` が正 (loop_dev.c の `loop_ioctl`) → `fatx_expire` → STALE |
| `resource_refresh` | **持たない** (0)。自動の復帰は作らない (境目 3) |
| `is_mounted` | ctx が在る間は 1 (失効していても。失効は resource_check が言う) |
| `fatx_write_recover(fc)` (書きの失敗の後) | FIL を捨てる → 装置が無い・media_check が負・世代違い・像の元が失効 → `fatx_expire`。どれでもない時だけ今の付け直し (`f_mount(0)` → `f_mount(…, 1)`) |
| `sync` | 0 を返す (FatFs は呼び出しをまたいで溜めない) |

**利用者に見える物** (usb-stor §4 と同じ文。両機種で同じ)
| 時 | 見える物 |
|---|---|
| mount したまま抜く | `[usb] ud0 removed while mounted`。`lsblk` に `ud0` が残る。`ls`・`cat`・書きは I/O エラー (fatx は控えから読ませない) |
| `umount /u` | 通る。`ud0` が消える。開いたままのファイルが在れば `busy` (今と同じ、vfs.c の `vfs_umount_checked_internal`) |
| umount の前に挿し直す | 新しい機器は `ud1`。`/u` は I/O エラーのまま |
| 媒体を入れ替える (MO) | `/u` は umount まで STALE |
| umount の後に mount | 1 回目で通る |
| USB の上の像を loop で mount したまま USB を抜く | 外側の FD が失効した後は、内側の mount も次の操作で STALE。**抜いただけで外側に触っていない間の伝わり方は usb-stor の S2 の宿題** (USB_STORAGE_DESIGN の S2)。fatx の側は上の口の表のとおりで、直しは無い。内側・外側の順に `umount` |
| 書いた後 | **コマンドが戻れば抜いてよい**。装置の flush は「書いた FD を閉じる時に 1 回・`vfs_sync`・umount」(境目 4)。write ごとには出さない |
| 書きの途中で抜く | I/O エラー。媒体の FAT は崩れ得る (手当てなし) |
- **flush の置き場**: 閉じる時の口は usb-stor §5 の `vfs_ctx_flush` で、vfs.c から装置へ直に出す (FS に依らない)。fatx の直しは無い。
- **usb-stor に頼る決まり**: `media_check` の世代は抜き挿し・入れ替えで必ず変わる。mount 中は `udN` を残す。大きさは `media_check` の後に入る。fatx は usb-stor の記号を import しない。

**2 GB 以上**: 一覧と stat には出す (FAT32 は実寸、exFAT は 4 GB−1 で頭打ち)。`get_file_size` が `OS32_ERR_NOSYS` を返し `vfs_open` が開かない。
**書き込み** (口は今、段は S3): loop は今から書ける。USB は usb-stor が S3 で `blk_write_u32` を入れた時から (それまでは `prot`)。fatx は S3 で変えない。書き込み禁止は FD と同じ `VFS_ERR_IO` (fatfs_vfs.c の `ff_to_vfs`)。

## 8. exFAT の旗
| 物 | 中身 |
|---|---|
| 旗 | `FEATURE_EXFAT ?= 0` を build/select.mk に (新設。ほかの旗と同じ形で 0/1 のほかは `$(error)`)。`DEFAULT_FEATURE_VALUE` に結ばない |
| 伝え方 | `MOD_fatx_CFLAGS := -DOS32_FATX -DOS32_FATX_EXFAT=$(FEATURE_EXFAT)` → ffconf_fatx.h |
| 1 の時だけ | lib/divdi3.c を部品に足す。+ 約 5〜6 KB (未測定)。mount の行に `exFAT` |
| 紛れない事 | 検査 `fatx_dist_no_exfat`。配布の fatx.mod に 8 バイト `EXFAT   ` が無い (FF:3304 は `#if FF_FS_EXFAT` の中だけ) |

## 9. ffunicode.c の入手元と許諾
- 入手元: elm-chan.org の **ff15.zip (R0.15、2022-11-06)** の source/ffunicode.c (網)。対かどうかは ff.h:23 の `FF_DEFINED 80286` と ffunicode.c の頭の検査で組む時に落ちる (取り込みの時に実物で確かめる)。
- 許諾: FatFs License (1 条項、ソースの再配布で表示を残す。バイナリの条件は無い)。FF:4-19 と同じ文。GPL でない。長い名前の特許は切れている、exFAT は製品に入れるなら許諾が要る、と作者の応用ノートに在る (網)。
- 取り込み: 無改変 (改行だけ LF)、SHA-256 を THIRD_PARTY.md の FatFs の行に。LICENSES/pc98-drivers.txt の FatFs の表示に ffunicode.c の行、LICENSES/powermac-bsd.txt に FatFs の 3 本。
- **版 (PM 決定)**: R0.15 のまま。X1b で、上流の R0.15 向けの直しに長い名前の物が在るかだけ見る (常駐は長い名前の道を通っていない)。R0.16 向けの CVE の直しと表の小さい差し替え (網。未照合) は今回入れない。

## 10. 部品を読む時・番号・PowerMac
```c
/* sys/fs/fat/fatx_module.h 新設 */
#define FATX_MODULE_OPS_VERSION 1u
typedef struct { VfsOps *ops; } FatxModuleApi;          /* 部品の init が埋める。int fatx_module_init(FatxModuleApi *out) */
int fatx_resident_init(void);    /* 起動で 1 回: vfs_register_fs(&fatx_ops)。PC-98: pc98/boot.c の fatfs_init の並び。PowerMac: 下の 1 か所 */

/* sys/fs/fat/fatx_module.c (常駐、両機種) */
static VfsOps fatx_ops = { .name = "fat", .mount = fatx_first_mount };   /* ほかは 0。mount が通るまで呼ばれない */
static void *fatx_first_mount(int dev_id)
{
    int t = VFS_MOUNT_DEV_TYPE(dev_id);
    if (t != VFS_DEV_LOOP && t != VFS_DEV_USB) return 0;      /* 部品を読まない */
    rc = module_load(&request, &h); if (!rc) rc = module_start(h);   /* h は局所。頭で世代を見ない */
    kprintf(KLOG_ATTR, "[fatx] module rc=%d\n", rc);
    if (rc) return 0;                 /* 記録は ABSENT に戻っている (module_runtime.c の module_load)。次の mount でまた試す */
    fatx_ops = *candidate.ops; fatx_ops.name = "fat";         /* 「読めた」の印はこれ。以後この関数は呼ばれない */
    return fatx_ops.mount(dev_id);
}
```
- PowerMac の登録は root_boot.c の枝の後の `if (rc) return rc;` の直後に 1 か所、`#if OS32_FEATURE_LOOP` で囲んで `rc = fatx_resident_init(); if (rc) return rc;` (HDD の枝にも像の枝にも効く)。
- 読むのは「型の名前が `fat`、装置が LOOP か USB」の最初の mount の 1 回。OHCI の有無に依らない。使わない機械は 0 ページ。
- 失敗 (部品が無い = 起動 FD、ページが取れない、対が違う) は**両機種とも** mount が IO。`module_load` は失敗でも `*out` に世代を入れる (module_runtime.c) ので、atapi_module.c の `atapi_module_load` の `if (handle.generation) return BUSY` は写さない。
- 登録は起動の時に済む。失敗は PC-98 の今の集計 (pc98/boot.c の `pc98_boot_dev_fs`) に入る。部品を読んだ後に失敗し得る段は無い。
- 部品の行 (tools/module_schema.py): FATX、`/boot/fatx.mod`、**番号 30** (境目 8)、依存なし、image_max・mem_max 131,072、load_span_max 147,456、reloc_max 4,096 (FEP の行と同じ組)。行は 23 → 並列の 5 本が入って 28/32。
- sys/conf/modules.mk: `MOD_fatx_ON := pc98 powermac`、**`MOD_fatx_NEED := LOOP`** (`loop_dev_write_lba` を import する。LOOP は EXEC を要る、build/select.mk)、SRCS = FF・ffunicode.c・fatx_vfs.c・fatx_diskio.c、RESIDENT = fatx_module.c、OWNER は共通実装。import は約 22 記号 (kprintf・kzalloc・kfree・kstr*・mem*・strchr・dev_find・dev_blk_read_lba・dev_blk_write_lba・dev_media_check・loop_dev_write_lba・loop_dev_lba_writable・vfs_fd_stale_mount・wall_time_date・dos_time_to_epoch)。
- 配布 (PC-98): build/core.yaml に `tags: [programs]` (ほかの部品と同じ)。起動 FD には載せない。
- **PowerMac の荷物**: awacs.mod と同じ道に乗せる — build/targets/ppc-powermac.mk の awacs の並びに `KB_ROOT_FATX := $(if $(KB_EXEC),$(KB_OUT)/fatx.mod)`、root の表に `/boot/fatx.mod`、そこから tools/ppc/install_packages.py (build/ppc-install-boot.mk) へ流れる。`required` (install_packages.py) には足さない。FD の root (build/ppc-fd-root.json) には入れない。FF は 1 バイトずつ読むので端の向きに依らない (FF:618-624)。常駐の FAT は足さない。

## 触るファイルと大きさ
| 所 | ファイル |
|---|---|
| 常駐 | sys/fs/vfs.c (+約 15)、vfs.h (+1)、boot_names.c・root_boot.c (各 +1)、boot.c・root_boot.c (init の呼び出し 各 +1)、fatfs_vfs.c (−450、+7)、fatfs_vfs_ops.inc・fatfs_fattime.inc (移すだけ)、ffconf.h (+4)、fatx_module.c・.h (新設 約 75)、config.h (`SYS_FATX_MOD`) |
| 部品 | ffconf_fatx.h (新設 約 45)、fatx_vfs.c (新設 約 220)、fatx_diskio.c (新設 約 120)、ffunicode.c (上流)、tools/prototypes/fatx_imports.def (新設) |
| 組み | sys/conf/modules.mk (+7)、build/select.mk (+5)、tools/module_schema.py、build/core.yaml (+3)、ppc-powermac.mk (+3) |
| 文書 | THIRD_PARTY.md、LICENSES 2 本、docs/06_filesystem.md §6-8・§6-1、DEVELOPMENT.md §2 |
- 大きさ (見積もり、未測定): 常駐 +約 1 KB (両機種)。部品 約 82〜90 KB (FF 15〜17、表 約 62、橋と diskio 約 5)。メモリは読んだ時だけ 約 23〜25 ページ + mount ごとに 約 3.6 KB。起動 FD は 0。
- スタック: 1 回の呼び出しが約 1.4 KB、入れ子 2 段で約 3 KB。16 KB (sys/include/memmap.h の `MEM_KSTACK_SIZE`) の中の見込み。実装の段で kdebug の `kstack_high_water` で 1 回見る。

## 11. 検査
| 検査 | 中身 | 変異 (失敗の名前) |
|---|---|---|
| vfs_mount_route (既存、X1a) | 2 つ目の `fat` を登録: 1 つ目が断る型は 2 つ目へ、両方断れば IO、同じ ops の二重だけ EXIST | `mount_next_same_name`: 輪を最初の 1 件で打ち切る → "second fat backend not tried" |
| **fatx_host** (新設、X1b) | Python の像作り (tests/support/fat_image.py 新設。FAT16・FAT32、512・2048 B、長い名前と CP932 の 8.3 を仕様どおりに直に書く = FatFs に依らない期待) を模型の Device で mount。一覧・読み・書いて読み戻す・rename・rmdir・名前の規則・2 GB の項目・`same_file` (別名)・**確かめの前は大きさ 0 の Device の mount**・世代の変化で STALE が umount まで続く・media_check が負・像の元の失効・書きの失敗の後の区別・読みだけの像と D88 の書きの断り | `fatx_media_gen`: 世代の比べを外す → "fatx media change" |
| 同、**旗 1 の組み** (境目 11) | Python の exFAT の像作りは作らず、`-DFF_USE_MKFS=1` で組んだ FatFs で作る。模型の Device は 8 GB の疎なファイル。`fatx_vol_take` → `f_mkfs` (`FM_EXFAT` と `FM_SFD`、au 1 MB) → `f_mount` → `f_open`・`f_lseek` で 5 GB の項目 → `f_close` → `f_mount(0)`・`fatx_vol_drop` → VFS から mount し、一覧・読み書き・4 GB−1 の頭打ち・開くと NOSYS を見る | — |
| **fatx_dist_no_exfat** (新設、X1b) | 既定の組みの fatx.mod (両機種) に `EXFAT   ` が無い。select.mk の既定が 0。core.yaml・荷物・CI の定義に `FEATURE_EXFAT=1` が無い | `exfat_default_on`: 既定を 1 に → "exFAT in distribution module" |
| 既存で追う物 | input_exec_command の変異 `ex_print_fat` の置き換え先を ops.inc に。ppc_common_compile・pc98_loop_mount・fdc_device・atapi_mount は通る事。third_party_licenses は ffunicode.c の行 | — |
- X1a の完了条件: ff.o・fatfs_vfs.o・fat_diskio.o が直しの前と同じ (kernel.bin は vfs.c が変わるので比べない)。

## 12. 段分けと受入
| 段 | 中身 | 大きさ | 並列 |
|---|---|---|---|
| X1a | 常駐: vfs の直し、名前の行、橋の inc 分け、ffconf の切り替え、vfs_mount_route | 半日〜1 日 | usb-stor の B1 と並列。S2 より先 (境目 10) |
| X1b | 部品 (PC-98): ffunicode の取り込みと許諾、fatx_vfs・diskio・代理、旗、検査 2 つ、上流の直しの確かめ | 1 日 | X1a の後 |
| X1c | PowerMac: 同じ部品、荷物、許諾の文 | 半日 | 実装済み。製品 CD・HDD と試験用 sh に収録。救済 FD・物理導入用の小型 root・C-GUI は除外 |
- 受入 (両機種で同じ手順): FAT32 の像 (長い名前・日本語・DOS の 8.3) を置く → `losetup <像> 0` (cmd_mnt.c の `cmd_losetup`) → `mount /m lo0 fat` → `ls /m` → `cat` → `cp` で書く → `umount /m` → 付け直して読む → ホストで像を照合。1 回目の mount で `[fatx] module rc=0` が 1 行出る。PC-98 は NP21/W (像は /host)、PowerMac は QEMU (HDD に導入した後)。
- USB (`udN`) の受入は usb-stor の S2・S3。fatx の側の直しは無い (flush は vfs.c から装置へ、§7)。

## 13. 未決
無し。部品を読む時 (最初の mount) と FatFs の版 (R0.15 のまま) は PM 決定。別名の制限は `same_file` で狭め、残りは §6 の仕様の行。

## 14. 作らない物・未確認
- 作らない: 常駐の FatFs の直し、HD・FD の長い名前、98 形式の区画、GPT、mkfs、mtime を書く口 (fatfs_vfs.c の `fatfs_ops`)、2 GB を超える書きの止め、自動の復帰、部品を降ろす事、自動 mount、BUSY・pinned を別名でも効かせる直し。
- 未確認: ffunicode.c の実物 (頭の検査の文・表とソースの大きさ)。FF:2 の patch1 の出所。部品の実寸・reloc の数・スタックの深さ。起動の後に約 25 ページの続きが取れるか (GUI を動かした後)。NEC の独自の 2 バイト半角の 8.3 は `?` になる見込み。CI の所要。
