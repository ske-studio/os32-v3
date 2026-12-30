# sys/fs/ext2/ext2_file_read_run.inc — 読取保持

> 状態: **現行 (2026-10-31)**

`ext2_read_file()` と `ext2_read_stream()` の共通の範囲読取を持つ。
inode.size と要求サイズで remaining を制限し、bmap が返す物理番号が 1 ずつ増える
完全なブロックの連続区間を作る。`EXT2_IO_SECTORS` (128 セクタ) を上限に
`ext2_read_data_blocks()` を 1 回呼び、宛先へ直接転送する。
EOF・穴・端数・物理不連続を越えない。1 KiB なら 64 ブロック、4 KiB なら 16 ブロックごとに要求を分ける。

端数は [ext2_file_read_cache](ext2_file_read_cache.md) で処理する。
完全なブロックの読取は端数枠を照合・登録・置換しない。直接・単間接・二重間接・三重間接の穴は、要求範囲内を 0 で埋めて次へ進む。
間接表そのものが未割当なら配下全体が穴になる。途中の bmap／データ読取失敗は負の IO を返す。連続区間の調査で次の表の故障が
先に判明する場合もあり、失敗時の宛先内容を成功した部分読取として扱わない。
[回数・境界・失効の試験](../../tools/tests/ext2_read_cache_host.md) を参照。
