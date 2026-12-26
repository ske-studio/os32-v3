# sys/fs/isofs/iso9660_media.c — ISO の媒体の境目 (Device ごとの世代・FD の失効・載せ直し)

> 状態: **現行 (2026-12-26)** — 出所: NET_HOSTSVC_DESIGN・TASK_NET_HOSTSVC (要約して移した)
ソース: `sys/fs/isofs/iso9660_media.c`・`sys/fs/isofs/iso9660_media.h`・`sys/fs/isofs/iso9660.c`・`sys/fs/vfs.h` (`resource_check`・`resource_refresh`・`vfs_fd_stale_mount`・`vfs_resource_stale_mount`)・`sys/fs/vfs_fd.c`・`sys/hal/block/dev.h` (`media_check`・`blk_read_u32`・`dev_media_check`)

ISO の読みとキャッシュの寿命そのものは [iso9660](iso9660.md)。ここは媒体が替わった・相手が落ちた時の扱い。

## 口

- Device の末尾の任意の欄: `blk_read_u32` (u32 の LBA、あれば旧 `blk_read` より優先。旧い口へは範囲が int に収まる時だけ渡し、それ以外は `INVAL`) と `media_check(dev, &generation)` (NULL は交換しない媒体で世代 0)。どちらも task の中だけ。
- VfsOps の末尾の任意の hook: `resource_check(ctx, &generation)`・`resource_refresh(ctx)`。ISO は `iso9660_resource_check`・`iso9660_resource_refresh`、/host は `serialfs.c` の `sfs_resource_check`・`sfs_resource_refresh` (常駐の世代、[serialfs_persistent](../serialfs/serialfs_persistent.md))。
- VFS は全部のパスの操作の前と、FD の read・write・fstat・seek の前に check を呼ぶ。下記の物理 CD の開始時を除き、変化を見つけたその操作は `STALE`、次の操作で refresh。close は通信せずに解放する。

## 不変条件

- 媒体の世代は Device ごと (ATAPI 全体の世代を見ない)。
- netcd などの交換できる媒体で世代が変わったら、`vfs_fd_stale_mount` で既存の FD に永久の失効の印を付け、パス・LRU・先読み・PVD を全部捨てる。世代が巡っても印は戻さない。FD は失効の後に旧い内部のポインタを見ない。
- ATAPI と USB の物理 CD では、`vfs_path_prepare` が open・stat・パス指定の read・chdir・ドット直前の検査・一覧の先頭窓に `path_probe` を呼ぶ。TEST UNIT READY で交換を検出したら、FD の世代を記録する前、または一覧を通知する前に 1 回 refresh する。ATAPI の reset や UNIT ATTENTION で世代が進んだ場合も旧 FD は失効する。
- netcd・loop はこの確認を行わない。書き込める USB 媒体の交換後は umount まで失効が続く。
- refresh は mount と ctx の外枠を保ち、中身 (PVD とルート) だけを作り直す (umount・mount し直さない)。PVD を読む前後で媒体の世代が違えば `STALE`。外枠の解放は本当の umount の時だけ。
- `HOSTDOWN`・`STALE` は `IO` に潰さずそのまま返す (物理 CD の媒体なしは `OS32_ERR_NOMEDIUM`、その他の ATAPI 固有の負値は `IO` に写す)。失敗した読みを成功として返さない。媒体が無い時に古いキャッシュを成功として返さない。

## 確かめ

- `pc98_loop_mount`・`pc98_loop_mount_regress`・`usbstor_blk_host` で交換時の PVD・旧 FD・一覧の通知・空トレイを照合する。

- `test_hostsvc_media.py (旧版 be4ac6ff194e)` (`hostsvc_media_host.c`: キャッシュの hit の直前の像の差し替えで旧い PVD・ディレクトリを返さず載せ直す、ATAPI の回帰)。
