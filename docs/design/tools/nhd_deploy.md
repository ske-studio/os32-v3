# tools/nhd_deploy.py — NHD の配備と区画操作

> 状態: **現行 (2026-10-31)**

NHD の ext2 区画を扱い、ファイルや起動部品を配備する。
区画表とジオメトリも検査する。

## 落とし穴

- **媒体配置**: 直接配置したデータが ext2 区画に重なるとスーパーブロックを壊す。
  現行のカーネルと対の部品は ext2 の `/boot` に置く (`tools/nhd_deploy.py`)。

- **区画表**: `classify_pt_layout` は NHD の幾何と LBA 1 を読み、最初の OS32 項目の範囲を
  `pc98pt.entry_range` で確かめる。標準配置で読めない・項目が無い・LBA 1 が短い・読み取りに失敗した場合は
  `pt_guard` が配備を断る。ローカル像が無ければ通し、NHD ヘッダが無ければ警告して通す。
  `do_sync` と `do_sync_from_hostdrv` は入口と `ensure_mounted_for_kernel` で検査する。
  マウント済みなら像の照合後、未マウントなら `do_mount` が取り込み後・losetup 前に検査する。
  `do_deploy` は来歴の照合前に `push=True` で検査し、ヘッダ無しも断る。

- **使用中の媒体**: NP21/W が NHD を開いていると配備が失敗し、古い像を起動しうる。
  停止してから配備し再起動後に `ver` と成果物を照合する。配備の失敗は終了コードで確認する。
  `ensure_local_nhd` はローカル像の存在を確認するが、稼働中の全直接呼出しを拒否する仕組みではない (`tools/nhd_deploy.py`)。
  配備失敗の回帰は `test_nhd_deploy_failure.py (旧版 cb877993f7dc)` の `test_enospc_is_not_reported_as_success()`。
