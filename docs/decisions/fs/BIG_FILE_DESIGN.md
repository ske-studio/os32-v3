# 大きいファイル — 2 GiB・4 GiB を超えるファイル

> 状態: **現行 (2026-12-24)** — 段 B1〜B4 は main、段 B5 (LAN で 4 GiB 超) は実装済み・受入待ち。VFS と KAPI の細部は [06_filesystem](../../06_filesystem.md) の「大きいファイルと FD」。
> 出所: fable が起草し、Opus と sol がレビューした確定稿の要約 (2026-12-24)。

ユーザー (2026-12-24)「２GB以上も対応DVDなどの10GB位あるファイルも想定しているので。」

## 1 段

| 段 | 中身 | 状態 |
|---|---|---|
| B1 | VFS と KAPI の位置・大きさを 64 ビットに (KAPI v112) | main (138c58c9f) |
| B2 | ext2 の三重間接の書きと large_file | main (138c58c9f) |
| B3 | 後ろの区画の 4 KiB ブロック | main (d8448464d) |
| B4 | コマンドとファイラ | main (93e9b23fd) |
| B5 | LAN の /host で 4 GiB 超 | 実装済み・受入待ち |

## 2 上限

| 所 | 1 ファイル |
|---|---|
| ext2 | 1 KiB ブロックで約 16.06 GiB。4 KiB では区画の大きさで決まる |
| LAN の /host (起点対応) | 2^56−1 バイト |
| FAT・HostDrv・シリアルの /host | 4 GiB−1 |
| hsync | 2,047 MiB |
| 旗なしで開いた FD | 2 GiB−1 |
| シェルのパイプ | 64 KiB を超える分はメモリと /tmp に保存 (07_shell.md §7-3、受入待ち) |

## 3 KAPI

- 口は sys_lseek64・sys_stat64・sys_fstat64 と、open の旗 `KAPI_O_LARGEFILE`。旗なしの open は 2 GiB 以上を
  OVERFLOW で断る。O_TRUNC と O_CREAT の処理より先に断るので、中身は変わらない。
- 旧い stat・fstat は 4 GiB 以上で OVERFLOW。seek は失敗したら位置を動かさない。
- 標準入出力のリダイレクトは、核が常に旗を付けて開く。

## 4 ext2

- 2 GiB 以上の大きさを inode に書く前に、主スーパーブロックの large_file を立てる。
- ブロックは 1024 と 4096 だけ。4096 は、番号付きの format で、表の最初の OS32 (PowerMac は最初の
  Apple_UNIX_SVR2) でない 512 MiB 超の区画に使う。起動用の区画はいつも 1024。
- 4096 の作業域は mount のたびに確保する。配置の計算は `sys/fs/ext2/ext2_layout.c` の 1 か所で、
  inode の数はブロック数 B から min(B/4, max(65536, B/16)) を出し、グループごとにブロックの単位へ切り上げる。

## 5 コピー

- cp・mv は 16 MiB 以上で進みを出す。書く前に宛先で末尾まで seek し、入り切らない大きさを理由つきで断る。
- 置き換えは [別名に書いてから入れ替える](SAFE_REPLACE_DESIGN.md)。

## 6 段 B5 の LAN 転送

- SFS の版は 1 のまま、STAT64・LIST64 の 2 命令で大きさを伝える。本文は [SerialFS](../../design/fs/serialfs/serialfs.md) の流れを使い、S_OPEN に 64 ビットの起点を載せる。
  相手が対応するかは、つないだ時に `/` への STAT64 で確かめ、INVAL なら 4 GiB−1 で使う。

## 7 受入と、扱わない物

- 10 GB の実物を書く試験はしない。ユーザー (2026-12-24)「１０GBのテストはしなくて良い。やるならqemuで通ったらPC98系も大丈夫とする。」
- 扱わない: ファイルの途中への切り詰め、2048 バイトのブロック、起動用の区画の 4 KiB。
