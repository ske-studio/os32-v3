# ext2 の mount で扱えない媒体を断る

> 状態: **現行 (2026-12-24) — 実装済み (main 9df8a52db)、受入済み (req436、Ra266 は 276af3789)**
> 出所: docs/tasks/v3/V3_PLAN.md の ext2 mount、ユーザー 2026-12-24「塞ぐ。」、fable r1 (3c28eb085) を sol・Opus がレビューし PM が確定。

前景 1 本、協調切替、攻撃者なし、装置故障への追加対策なしを前提にする。印の値は公開の ext2 資料と mke2fs 1.47.2 の像で照合した。FreeBSD ext2fs と索引を落とす規則の原文は未確認。

## 1 媒体の判定

sys/fs/ext2/ext2_super.c の ext2_mount は魔法の数を確かめた直後に ext2_mount_supported で先頭の 2 条件を順に調べる。最後に従来のグループ数の上限を調べる。

| 条件 | 扱いと理由 |
|---|---|
| s_log_block_size が 0・2 以外 | 拒否。1024 B と 4096 B に対応し、2048 B は扱わない |
| rev が 1 以外、INCOMPAT が FILETYPE (0x2) と完全一致しない、または RO_COMPAT に 0x3 以外のビットがある | 拒否。rev 0、filetype 無し、recover、meta_bg、extents、64bit、flex_bg、huge_file、gdt_csum、dir_nlink、extra_isize、metadata_csum など |
| グループが 16,384 を超える | 拒否。LBA28 の上限は 128 GiB |
| inode 128 / 256 B | 許可。sys/fs/ext2/ext2_inode.c の ext2_read_inode は SB の歩幅を使い、書き戻しは先頭 128 B だけを更新する。256 B では再利用時に以前の作成時刻などが残る |
| RO_COMPAT sparse_super (1)、large_file (2) | 許可。主 SB/GDT のみ更新。通常ファイルは三重間接まで (1 KiB で 16,843,020 ブロック、4 KiB で 1,074,791,436 ブロック)。穴は 0 として読み、削除・切り詰めで表も返す。2 GiB 以上の inode の書き込み前に主 SB の large_file を立て、以後残す。fsck は控えとのこの差を許す。復旧用 FD も三重間接対応版を使う |
| COMPAT | 判定しない。再生不要の has_journal、resize_inode の予約ブロックは使用中。ext_attr と dir_index は §2 の扱い |

sys/fs/ext2/ext2_file.c の ext2_unlink と rmdir は dirent の型を使う。型の無い媒体では rm がディレクトリ名を消せてしまい、追加時に型を書くと名前長の上位バイトを壊す。2026-04-13 より前の OS32 が作った印の無い HDD も拒否し、移行ツールは作らない。
間接ブロックと 32 B の連続 GD だけを扱う。ジャーナル再生・更新や検査合計の更新はできない。VFS の mount に読み取り専用の指定はなく、I/O エラー後の ext2_check_writable を転用しない。s_state の VALID は問わず ERROR_FS の既存警告を保つ。

### B3 の配置と作業域

| ブロック | セクタ数 | first_data_block | 主 GDT | 群の最大ブロック数 | 単・二重・三重間接の先頭 |
|---|---:|---:|---:|---:|---|
| 1 KiB | 2 | 1 | 2 | 8192 | 12・268・65804 |
| 4 KiB | 8 | 0 | 1 | 32768 | 12・1036・1049612 |

主 SB は区画先頭 + 1024 B の 2 セクタ。空き数の同期はここを読み直し、エラーと large_file の印は先頭の 1 セクタだけを更新する。予備の SB は sparse 群の先頭、GDT はその次。通常の同期は予備を更新しない。追加はブロック単位で本文から公開の順に書き、置換 rename は inode 番号のある 1 セクタだけで公開する。読み書きとも 128 セクタまで (1 KiB で 64 ブロック、4 KiB で 16 ブロック)。

1 KiB では ctx の作業域と GDT の窓を埋め込み、HD の書きと読みの枠は共有する。loop は書きだけ私有し読みの覚えを使わない。4 KiB では SB の検査後に ctx 用 4 枚、GDT の窓 2 面、書きの bitmap 5 枚・間接表 6 枚・inode 表 1 枚と読みの 4 枚をまとめて私有する。書きの開始と破棄で管理欄だけを消す。確保できなければ `[EXT2] not mounted: not enough memory for 4096-byte blocks` を出す。一覧はコールバック中の書き込みに備え、別に 1 ブロックを確保する。

### format と起動用区画

`format hdUpN` で表の最初の OS32 項目より後かつ 512 MiB 超のときだけ 4 KiB。PC-98 の OS32、PowerMac の Apple_UNIX_SVR2 をそれぞれ表順に数える。後続を根にする運用は対象外 (PC-98 の根の mount は一般のページを配れるようになる前なので、4 KiB の作業域を取れない)。番号なし・FD・loop・hdprep・installer は 1 KiB。4 KiB の format は専用の 1 ブロックを確保してから `[EXT2] format: 4096-byte blocks` を表示して書き始める。確保失敗は `format: not enough memory` で無書き込み。

総ブロック数 B に対して min(B/4, max(65536, B/16)) を群数で割り、各群を 1 ブロック分の inode 数 (8 または 32) の倍数へ切り上げる。513 MiB では各群 6592 個、768 MiB では計 49152 個。format 時には large_file を立てない。

## 2 更新の規則

- sys/fs/ext2/ext2_dir.c の ext2_add_entry は親がディレクトリと確認できた直後に INDEX_FL (0x1000) だけを落とし、成功経路の inode 書き戻しに含める。302 項目を線形に読めることを確認した。追加は先頭ブロックの .. の余白 (位置 24) にある索引の根を上書きし得る。先行書き込みは増やさず、削除と inode 番号だけの置換、SB の dir_index は変えない。
- sys/fs/ext2/ext2_inode.c の ext2_truncate_blocks は上書きなら file_acl と属性分の i_blocks (2 または 8 セクタ) を残す。最後の名前が消えた時は file_acl と i_blocks を 0 にして inode を先に書く。属性の参照数が 2 以上なら 1 減らし、それ以外はブロックを返す。範囲外や見出し不一致なら属性ブロックには触れず、消す事は最後まで進めて漏れの印を付け、呼び手が EXT2_ERR_IO を返す。
- Linux の短いシンボリックリンク (59 B 以下) とデバイスの inode は、block[] にブロック番号でない物を持つ。ext2_truncate_blocks は、通常のファイルとディレクトリの外で i_blocks が属性の分しか無ければ、block[] を解放しない。リンクは `rm` で消せる (たどる機能は無い)。
- sys/fs/ext2/ext2_fmt.c の fmt_write_super は ext2.h の FILETYPE と SPARSE_SUPER の定数を共有する。形式は不変。

## 3 利用者への表示

両機種とも console_printf で赤の 1 行を出す。先頭 2 件は EXT2_ERR_MAGIC、最後は EXT2_ERR_IO。VFS の -1、シェルの `mount: failed -1`、KAPI は不変。

```text
[EXT2] not mounted: block size %u (supported: 1024, 4096)
[EXT2] not mounted: unsupported features (rev %u, incompat 0x%x, ro_compat 0x%x)
[EXT2] not mounted: too large (%u groups, max 32)
```

PC-98 は根の失敗で root panic、PowerMac では sys/platform/powermac/root_boot.c の platform_ext2_vfs_mount による HDD root の診断も残る。起動時に必要な処理を常駐させ、読み取りだけの起動ローダは変更しない。

## 4 媒体と検査

設計時に調べた NP21/W の os32.nhd は rev 1、1024 B、inode 128、COMPAT ext_attr・resize_inode・dir_index、INCOMPAT 2、RO_COMPAT 3、state 0 で通る。60 ディレクトリに索引はなく属性・三重間接・2 GiB 超もなかった。installer、hdprep、format、PowerMac の根は COMPAT 0、INCOMPAT 2、RO_COMPAT 1 で通る。配布 FD・ISO は ext2 を含まない。

ext2_mount_features は模型円盤で format 直後と COMPAT 0x3c・RO_COMPAT 3 を許可し、recover・extents・64bit・filetype 無し・未知の RO_COMPAT 単独・2048 B・rev 0・16,385 グループを無書き込みで拒否すること、§2 の flags と blocks を調べる。1 KiB・4 KiB の実像で単独・共有・最後の共有先の削除、置き換え、rmdir、属性付き短リンクの削除を試し、空き数・削除 inode・65 番の使用ビットと e2fsck -fn を確認する。変異は INCOMPAT・サイズ比較、INDEX_FL 解除、短リンクの判定の省略、共有中の解放、削除時の属性の残留。ext2_format_shell の種は `-O none,filetype` にする。

## 5 両機種の受入

losetup と `mount /m lo0 ext2` を使う。成功例は ls・読み書き・umount 後にホストの `e2fsck -fn` が清いこと。拒否例は §3 の行とシェルの失敗、像の SHA 不変を確かめる。

- 成功は `mke2fs -t ext2 -b 4096`、`mke2fs -t ext2 -b 1024 -I 128`、同じ条件の -I 256、再生不要の `mke2fs -t ext3 -b 1024`。
- 拒否は `mke2fs -t ext2 -b 2048`、`mke2fs -t ext4 -b 1024`、`mke2fs -t ext3 -b 1024` に `debugfs -w -R "feature needs_recovery"` を施した像。
- 300 個入りのディレクトリを `e2fsck -fyD` で索引付きにし、1 個作成後に debugfs stat の Flags が 0x0。索引付きで rename・unlink・mkdir・rmdir も試す。setfattr で外部属性を付けた小ファイルを上書きし、続けて `rm` して `e2fsck -fn` が問題を報告しないことを確かめる。`ln -s` で作った短いリンクの `rm` も試す。各操作後に整合を確認する。
- NP21/W は現行 NHD で root OK、PowerMac は HDD 起動。Ra266 の実物は未確認のため、**更新前に HDD の SB を読んで適合を確認する**。個別承認後に HDD 起動と ver を確認する。復旧用に /boot/rescue.img と救済 FD を用意する。

番号付きの後続区画を format して表示を確かめ、mount・df・4 GiB 超の書き込みと追記・削除・再起動後の読み取りを両機種で確認する。後続区画の作成と修復には同じ 4 KiB 対応版の核と fsck を使う。root-split の統合時には両機種で paging の後に boot_usr_mount が来ることを確認する。
