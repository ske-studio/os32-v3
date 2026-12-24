# ext2 の mount で扱えない媒体を断る

> 状態: **現行 (2026-12-24) — 実装済み、受入待ち**
> 出所: docs/tasks/v3/V3_PLAN.md の ext2 mount、ユーザー 2026-12-24「塞ぐ。」、fable r1 (3c28eb085) を sol・Opus がレビューし PM が確定。

前景 1 本、協調切替、攻撃者なし、装置故障への追加対策なしを前提にする。印の値は公開の ext2 資料と mke2fs 1.47.2 の像で照合した。FreeBSD ext2fs と索引を落とす規則の原文は未確認。

## 1 媒体の判定

sys/fs/ext2/ext2_super.c の ext2_mount は魔法の数を確かめた直後に ext2_mount_supported で先頭の 2 条件を順に調べる。最後に従来のグループ数の上限を調べる。

| 条件 | 扱いと理由 |
|---|---|
| s_log_block_size が 0 以外 | 拒否。I/O は 1024 B 固定で GDT は block 2 から読む。4 KiB の媒体では位置が違う |
| rev が 1 以外、INCOMPAT が FILETYPE (0x2) と完全一致しない、または RO_COMPAT に 0x3 以外のビットがある | 拒否。rev 0、filetype 無し、recover、meta_bg、extents、64bit、flex_bg、huge_file、gdt_csum、dir_nlink、extra_isize、metadata_csum など |
| グループが 16,384 を超える | 拒否。LBA28 の上限は 128 GiB |
| inode 128 / 256 B | 許可。sys/fs/ext2/ext2_inode.c の ext2_read_inode は SB の歩幅を使い、書き戻しは先頭 128 B だけを更新する。256 B では再利用時に以前の作成時刻などが残る |
| RO_COMPAT sparse_super (1)、large_file (2) | 許可。主 SB/GDT のみ更新。通常ファイルは三重間接まで (1 KiB × 16,843,020 ブロック)。穴は 0 として読み、削除・切り詰めで表も返す。2 GiB 以上の inode の書き込み前に主 SB の large_file を立て、以後残す。fsck は控えとのこの差を許す。復旧用 FD も三重間接対応版を使う |
| COMPAT | 判定しない。再生不要の has_journal、resize_inode の予約ブロックは使用中。ext_attr と dir_index は §2 の扱い |

sys/fs/ext2/ext2_file.c の ext2_unlink と rmdir は dirent の型を使う。型の無い媒体では rm がディレクトリ名を消せてしまい、追加時に型を書くと名前長の上位バイトを壊す。2026-04-13 より前の OS32 が作った印の無い HDD も拒否し、移行ツールは作らない。
間接ブロックと 32 B の連続 GD だけを扱う。ジャーナル再生・更新や検査合計の更新はできない。VFS の mount に読み取り専用の指定はなく、I/O エラー後の ext2_check_writable を転用しない。s_state の VALID は問わず ERROR_FS の既存警告を保つ。

## 2 更新の規則

- sys/fs/ext2/ext2_dir.c の ext2_add_entry は親がディレクトリと確認できた直後に INDEX_FL (0x1000) だけを落とし、成功経路の inode 書き戻しに含める。302 項目を線形に読めることを確認した。追加は先頭ブロックの .. の余白 (位置 24) にある索引の根を上書きし得る。先行書き込みは増やさず、削除と inode 番号だけの置換、SB の dir_index は変えない。
- sys/fs/ext2/ext2_inode.c の ext2_truncate_blocks は file_acl が非ゼロなら属性 1 ブロック分の 2 セクタを i_blocks に残す。上書きはそこから加算する。削除時に属性ブロックが漏れる制限は残る。
- Linux の短いシンボリックリンク (59 B 以下) とデバイスの inode は、block[] にブロック番号でない物を持つ。ext2_truncate_blocks は、通常のファイルとディレクトリの外で i_blocks が属性の分しか無ければ、block[] を解放しない。リンクは `rm` で消せる (たどる機能は無い)。
- sys/fs/ext2/ext2_fmt.c の fmt_write_super は ext2.h の FILETYPE と SPARSE_SUPER の定数を共有する。形式は不変。

## 3 利用者への表示

両機種とも console_printf で赤の 1 行を出す。先頭 2 件は EXT2_ERR_MAGIC、最後は EXT2_ERR_IO。VFS の -1、シェルの `mount: failed -1`、KAPI は不変。

```text
[EXT2] not mounted: block size %u (only 1024 is supported)
[EXT2] not mounted: unsupported features (rev %u, incompat 0x%x, ro_compat 0x%x)
[EXT2] not mounted: too large (%u groups, max 32)
```

PC-98 は根の失敗で root panic、PowerMac では sys/platform/powermac/root_boot.c の platform_ext2_vfs_mount による HDD root の診断も残る。起動時に必要な処理を常駐させ、読み取りだけの起動ローダは変更しない。

## 4 媒体と検査

設計時に調べた NP21/W の os32.nhd は rev 1、1024 B、inode 128、COMPAT ext_attr・resize_inode・dir_index、INCOMPAT 2、RO_COMPAT 3、state 0 で通る。60 ディレクトリに索引はなく属性・三重間接・2 GiB 超もなかった。installer、hdprep、format、PowerMac の根は COMPAT 0、INCOMPAT 2、RO_COMPAT 1 で通る。配布 FD・ISO は ext2 を含まない。

ext2_mount_features は模型円盤で format 直後と COMPAT 0x3c・RO_COMPAT 3 を許可し、recover・extents・64bit・filetype 無し・未知の RO_COMPAT 単独・4096 B・rev 0・33 グループを無書き込みで拒否すること、§2 の flags と blocks を調べる。変異は INCOMPAT 比較、ブロックサイズ比較、INDEX_FL 解除の各省略。ext2_format_shell の種は `-O none,filetype` にする。

## 5 両機種の受入

losetup と `mount /m lo0 ext2` を使う。成功例は ls・読み書き・umount 後にホストの `e2fsck -fn` が清いこと。拒否例は §3 の行とシェルの失敗、像の SHA 不変を確かめる。

- 成功は `mke2fs -t ext2 -b 1024 -I 128`、同じ条件の -I 256、再生不要の `mke2fs -t ext3 -b 1024`。
- 拒否は `mke2fs -t ext2 -b 4096`、`mke2fs -t ext4 -b 1024`、`mke2fs -t ext3 -b 1024` に `debugfs -w -R "feature needs_recovery"` を施した像。
- 300 個入りのディレクトリを `e2fsck -fyD` で索引付きにし、1 個作成後に debugfs stat の Flags が 0x0。索引付きで rename・unlink・mkdir・rmdir も試す。setfattr で外部属性を付けた小ファイルの上書きと、`ln -s` で作った短いリンクの `rm` も試す。各操作後に整合を確認する。
- NP21/W は現行 NHD で root OK、PowerMac は HDD 起動。Ra266 の実物は未確認のため、**更新前に HDD の SB を読んで適合を確認する**。個別承認後に HDD 起動と ver を確認する。復旧用に /boot/vmkernel.old と救済 FD を用意する。
