# sys/fs/vfs.c — 設計
> 状態: **現行 (2026-11-18)** — 出所: TASK_EXT2_EMPTY_NAME の契約を今のソースと照らして要約
ソース: `sys/fs/vfs.c` (`vfs_rel_is_root`・`vfs_write`・`vfs_rm`・`vfs_rename`・`vfs_mkdir`・`vfs_rmdir`)・`sys/fs/vfs_fd.c` (`vfs_open_internal`)

VFS の API の一覧・パスの長さ・最終要素の `.` / `..`・FD の失効の正典は `docs/06_filesystem.md` §6-1。ここではマウント点への操作と、rename・FAT のパス判定を扱う。

## マウント点そのものへの操作はドライバへ渡さない

`vfs_resolve_path` が末尾の `/`・`//`・`.` を畳むので、`/hd0`・`/hd0/`・`/hd0//`・cwd が `/hd0` のときの `""` は、`vfs_route` の後の相対パスがどれも `"/"` になる (`vfs_rel_is_root`)。この形は FS のルートで、名前を持たない。ドライバへ渡すと、親 `/` + 名前 `""` に分かれて名前の無い項目を作ったり、ルートを消そうとしたりする。そこで VFS が先に断り、**ドライバには 1 回も届かない**。

| 操作 | マウント点そのものなら |
|---|---|
| `vfs_mkdir` | `VFS_ERR_EXIST` (`mkdir("/")` と同じ。ルートは必ず在る) |
| `vfs_write` | `VFS_ERR_ISDIR` |
| `vfs_rm` | `VFS_ERR_ISDIR` |
| `vfs_rmdir` | `VFS_ERR_INVAL` |
| `vfs_rename` (元・先のどちらか) | `VFS_ERR_INVAL` |
| open (`O_CREAT` 付きも) | 種別が DIR なので `VFS_ERR_ISDIR`、`O_CREAT` と `O_EXCL` の組は `VFS_ERR_EXIST` (`docs/design/fs/vfs_fd_open.md`) |

- `mkdir /hd0/a/`・`/hd0//b`・`/hd0/a//c/` は畳まれて通常の名前になるので作れる (ドライバには `"/a"` などで届く)。
- ext2 側にも同じ守り (`ext2_vfs_mkdir` のルート = EXIST、`ext2_name_check`) があり冗長だが、ext2 以外のドライバのために VFS でも断る。

検査: `make check-ext2-empty-name-host` (`test_ext2_empty_name.py (旧版 1972f33be05e)`)。段 `vfs`・`root` が `/hd0` と `/` に載せた ext2 で、段 `synth` が合成ドライバを `/syn` に載せて、ドライバまで届かないことを見る。

## 通常ファイルの置き換え

書き込み可能な FS では、同じマウント内の通常ファイルを既存の通常ファイルへ `rename` すると宛先を置き換える。使用中の実体の BUSY 判定と旧宛先の FD の失効は VFS が担う。

- FAT は FatFs が FR_EXIST を返したときに両方の種別を見る。宛先がディレクトリなら EXIST、元だけがディレクトリなら NOTDIR。両方が通常ファイルなら宛先を消してから改名を再試行する。この間の電源断や媒体故障には備えない。
- RAMFS は同じファイルなら成功を返す。元の名前を先に変え、旧宛先の領域を解放して表の末尾をその位置へ移す。`df` の空きはデータ領域の上限から確保済み容量を引いた値を RAMFS_GROW 単位で示す。

## FAT のパス判定

FR_NO_PATH の場合、先頭から途中の要素を順に調べ、通常ファイルなら NOTDIR、見つからなければ NOTFOUND を返す。一覧取得では最後の要素が通常ファイルでも NOTDIR になる。改名では元を stat できた場合に宛先を調べ、それ以外は元を調べる。

設計と検査は [SAFE_REPLACE_DESIGN §1・§3・§5](../../decisions/fs/SAFE_REPLACE_DESIGN.md) を参照。
