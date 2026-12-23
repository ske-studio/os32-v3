# fs/ — 設計
> 状態: **現行 (2026-10-31)** — 出所: DEP_DIR_A_DESIGN・DEP_DIR_D2_DESIGN・DEP_DIR_D3_DESIGN (D1 で移した)
ソース: `fs/`

- FSの媒体I/Oは既存Device/VFS経由を維持。256/512B変換、part_offset控除、範囲演算、丸め、失敗時の初期値はFS側で維持。新ヘルパ内で再計算しない。

### ide_limits

`sys/fs/ide_limits.h` は共通契約から上限を得て mask を維持（hd名/bootinfo幾何/MBR選択は変えない）。

### vfs_fd

- stdinは既存canonical処理をVFSに残す。新しいTTY・Deviceインスタンスは不要。

```c
/* sys/fs/vfs_fd.c: リダイレクトの先行判定、size==0、部分読出しはそのまま。 */
int c = input_getchar_kapi(); /* 従来kbd_getchar_kapiと同じprovider */
if (c < 0) return i ? (int)i : c;
if (c == '\r') c = '\n';
p[i++] = (u8)c;
if (c == '\n') break;
```

### vfs_device

```c
/* sys/fs/vfs_device.h: VFS 内部契約。VFS_DEV_* の既存値は固定。 */
enum vfs_name_mode { VFS_NAME_DIGIT_PREFIX, VFS_NAME_PREFIX, VFS_NAME_EXACT, VFS_NAME_DIGIT_EXACT };
struct vfs_device_name {
    const char *prefix;
    int mode, type, first, count;
};
void vfs_device_names_register(const struct vfs_device_name *rows, unsigned n);
```

### vfs

- 一覧は親の列挙に成功してから直下の可視のマウント点を加える。親側で実体が見つかった名前は重ねない。追加行はディレクトリ、サイズと日付は 0。窓と停止判定を通常行と共用し、子には問い合わせない。

- rows/件数を VFS が保持、実体は sys/platform/pc98/boot_names.c。pc98_boot_bind で一括登録、確保不要。VFS/FS の通常 init でこの表を消さない。未登録時は parse/番号検証とも失敗。
- 純粋な字句解決表であり、drivers/dev の実在 Device 表とは別。fd2/3 や不在 hd も旧来の parse は成功するため dev_find 成功を条件にしない。PC-98 の lo0〜lo3 は DIGIT_EXACT で末尾まで照合し、VFS_DEV_LOOP と slot 番号に解決する。ext2 に渡す符号は OS32_DRV_LOOP(slot)。マウント数は同じ slot の HD と区別し、umount 成功後に減る。
- マウントの登録・状態／種別／装置名の照会・解除（checked umount を含む）・I/O の経路選択は、登録パスの末尾の `/` を同一視する。これらの照会と解除 は指定されたマウント点だけを照合し、I/O は最長一致のマウントを選ぶ。[HDPREP の選択から書込みまで](../../decisions/fs/HDPREP_DRIVE_DESIGN.md#選択から書込みまで)
- loop の ext2 をマウントしている間は暗黙・範囲指定の format を BUSY にし、detach も拒否する。像の FD を保持している間、シェルの umount は所属するマウントを BUSY とする。前景 SFS の終了では強制的に外し、失効した FD への loop I/O は次のセッションでもエラーになる。この場合、checked umount は sync が失敗しても未書込みの変更を捨てた旨を端末に 1 行出して外し、detach 後は同じ slot を再利用できる。像の FD が有効なら sync 失敗時はマウントを残す。書込み可能な FD と同じ像の重複装着は同じマウントの inode（パスで動く FS は正規化した名前）で判定する。
- loop 上の ext2 の書込みから背後の ext2 に再入するため、各 loop は独立した作業域を持つ。ブロックビットマップは実グループ数だけ書込み開始時に確保し、完了・中止で返す。HD 単独の読書き要求の種別・LBA・セクタ数を維持する。
- DIGIT_PREFIX は prefix 直後の **1 桁だけ**を範囲検査し、末尾は無視。COM、COM0、COM9、COMxyz は全て SERIAL/1。hostdrv0 は失敗。大小文字は区別。成功するまで出力ポインタへ書かない。

- 使う文脈は起動/協調/KAPI、IRQ 内で parse/mount しない。ABI・マウント衝突判定・FS 側の型検査はそのまま。

名前のレジストリの登録を mount の前提にしない。
装置の番号の上限は VFS 側の定数 (`VFS_DEV_UNIT_MAX` 等)
名前→装置の解決だけに絞る。

## 索引

- [fs/ext2/](ext2/README.md)
- [sys/fs/isofs/iso9660_media.c](isofs/iso9660_media.md)
- [sys/fs/serialfs/serialfs_persistent.c](serialfs/serialfs_persistent.md)
- [sys/fs/serialfs/sfs_block.c](serialfs/sfs_block.md)
- [pc98pt](pc98pt.md)
- [vfs_fd_open](vfs_fd_open.md)
- [vfs_path_kind](vfs_path_kind.md)
- [vfs_set_mtime](vfs_set_mtime.md)
- [vfs](vfs.md)
- [vfs_fd_fstat](vfs_fd_fstat.md)
