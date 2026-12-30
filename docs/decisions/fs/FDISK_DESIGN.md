# fdisk — 区画の表示・編集と、区画の名前

> 状態: **現行 (2026-12-25)** — 段 1〜5 は main、両機種で受入済み (段 5 は req450・453・476)。残りは DOS での確認。使い方は [fdisk.1](../../manpages/fdisk.1)、入れる順は [INSTALL](../../../INSTALL.md#起動区画とデータ区画に分けて入れる-pc-98)。
> 出所: fable が起草し、Opus と sol がレビューした確定稿の要約 (2026-12-25)。

## 1 段

| 段 | 中身 | 状態 |
|---|---|---|
| 1 | 名前 hdUpN、番号付きの mount・format・df、重なりの判定 | main (276af3789) |
| 2・3 | fdisk (PC-98、PowerMac) | main (138c58c9f) |
| 4 | install・cdinst が区画を残して入れ直す | main (d8448464d) |
| 5 | FAT の区画の初期化と `mount hdUpN fat` | 両機種で受入済み、DOS の確認待ち |

## 2 区画の名前

- `hdUpN` の N は fdisk の番号 (1〜63)。`hdU` は今までどおり最初の OS32 の区画を指す。
  `sys/fs/vfs.h` の VFS_HD_UNIT・VFS_HD_PART、KAPI の口は OS32_DRV_HDPART。
- 使用中かは `vfs_part_busy` の 1 本で、物理の範囲の重なりとして見る。mount・format・生の書き・fsck が
  同じ関数を使うので、`hd0` と `hd0p1` のような別名でも断る。
- `OS32_FsInfo` の part_start・part_sectors (KAPI v111) で、付いている区画を表の項目と照合する。
- `format hdUpN` は区画の全部を使う。種類が合わない番号は断り、`yes` を求める。

## 3 fdisk

- 操作 (`-l`、p・n・d・w・q・?) と文言は両機種で同じ。共通は `userland/cmds/fdisk/fdisk.c`、
  違いは `sys/platform/*/fdisk_backend.c` に置く。
- PC-98 の表は `sys/fs/pc98pt.c`・`pc98pt_edit.c`。PowerMac は OpenBSD の pdisk (`lib/pdisk`、無改変) を
  `pdisk_shim.c`・`pdisk_media.c` で包む。元の 512 バイトを持ち、変わった欄だけを差し替える。
- 守りは `w` の前の commit_check の 1 か所。使用中の区画と、ルートのある HDD の起動区画が変わっていれば断る。
  ルートが無い HDD の起動区画は、番号を指定した `d` に警告して通す。
- `yes` 以外では書かない。LBA 0、区画の中身、触らない項目のバイトは変えない。
- 範囲外か重なる項目は `!` を付け、`d` を断る。IBM PC 形式と SASI は表示だけ。
- PowerMac の空の HDD は先に hdprep で表を作る。PC-98 は削除しても番号を詰めない。
- PC-98 の起動用と FAT は BIOS に見える範囲の中、後ろの OS32 は
  [LBA28 の上限まで](PC98_LARGE_PART_DESIGN.md)。空きは LBA 1632 以上の最初のシリンダ境界から数える。

## 4 区画を残す入れ直し

条件と残る物の正典は [03_disk](../../03_disk.md) の「ほかの区画を残して再インストールする」。
区画表は変えず、OS32 の区画の長さも変えない。条件に合わない HDD は全消去 (`ERASE`) の道だけにする。

## 5 FAT の区画

- PC-98 の種類は 2,047.5 MiB まで mid A1h・sid A1h (FAT16)、それより大きければ mid 20h・sid E1h (FAT32)。
  32 MiB 未満は作らない (`platform_fdisk_add`)。PowerMac は DOS_FAT_16・DOS_FAT_32。
- FAT16 の区画は MS-DOS 5.00 で読み書きを確かめた。FAT32 を PC-98 の DOS・Windows から読む確かめは無い。

- `format hdUpN fat` は区画名・容量・種類を表示し、yes の後に KAPI v114 の fat_format を呼ぶ。
  省略は ext2 専用。既存 FAT の検出や警告は行わない。今回の初期化結果の DOS 互換性は未確認。
- PC-98 では MID 下位 7 ビットが 20h〜24h で SID 下位 7 ビットが 21h または 61h の場合だけ初期化する。
  先頭シリンダと LBA 0〜17 を保護する。PowerMac では APM の DOS_FAT_16・DOS_FAT_32 だけが対象。
  装置外・重なり・32 MiB 未満・FAT16 の上限超過を断る。
- `mount /dos hdUpN fat` は 512 B セクタ専用。part_range が開始と長さを返すので番号なしとの二重 mount も断る。

- 初期化は常駐の FatFs でなく部品 [fatx.mod](FAT_MODULE_DESIGN.md) の側で行う。FF_USE_MKFS は 1。
- 核の入口で、書き込みの許可・区画の種類・`vfs_part_busy` を確かめてから呼ぶ。
- BPB の隠しセクタ・ヘッド・セクタは区画の開始と表の幾何に合わせ、FAT は 2 組置く。
