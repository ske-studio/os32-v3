# sys/fs/serialfs/serialfs.c — 設計
> 状態: **現行 (2026-11-18)** — 出所: TASK_SERIAL_HOSTFS 部品 B (§1-v2 B-3') の契約を今のソースと照らして要約
ソース: `sys/fs/serialfs/serialfs.c` (VfsOps・`sfs_status`)・形式 `sys/fs/serialfs/sfs_proto.h`

SerialFS の VFS の口。要求 / 応答は `sys/fs/serialfs/sfs_client.c`、セッションは `sys/fs/serialfs/serialfs_session.c`。
hsync と push が使う操作を満たす。

## 常駐 /host の一括転送

PowerMac の KBOOT_LINK でだけ、起動時に `SfsPersistentConfig.bulk` に `sfs_bulk_ops` を渡す。
常駐 client の file と stream の読み書きは `sys/fs/serialfs/sfs_bulk.c` に渡す。
メタデータ、PC-98 と UART は従来の SFS を使う。ホストは両経路で公開範囲と書込み許可を共有する。

1 回の VFS 操作を 32768 B 以下に分け、短い READ は EOF とする。WRITE は毎回 CREATE を指定する。
途中や CLOSED の失敗は負で返し、部分数を返さない。NOSYS でも SFS へ再送しない。
割込み禁止中と IRQ 内は IO。各範囲の開始前に受信を処理し、AGAIN・HOSTDOWN・FULL は最大 100 tick 待つ。
開始後は [link の一括転送](../../net/link_host_api.md#カーネルの一括転送) を進め、受信残件がない巡だけ待つ。
poll の終端で成否とも枠を閉じる。無進捗の期限後も次の要求を新しい rid で開始できる。

## VFS の契約

- `stat`: 種別 (`SFS_KIND_FILE` / `DIR` / `OTHER`)・サイズ・0 でない mtime (UNIX 秒 UTC) を返す。
- `get_file_size`: ディレクトリには `OS32_ERR_ISDIR`。
- `list_dir`: ファイルには `OS32_ERR_NOTDIR`。エントリは境界を検査し、途中で切れた列挙を OK にしない。コールバックの前に
  頁を手元へ写す (コールバックが FS に触ると受信器の中身が書き換わる)。LS に mtime は載せない (hsync は別に stat する)。
- `read_stream`: 要求より多く返さず、EOF の前に 0 を返さない。
- `write_file` は先頭だけ切り詰める。0 B でも空ファイルを作る。`write_stream` は切り詰めず、0 B は何もしない。
- `SAME_FILE` (0x19) は長さ付きパスを二つ取り、status 0 と等価なら 1、異なれば 0 の 1 バイトを返す。ホストの装置・inode を比較し、パス方式はリンクを辿る。比較に失敗した転送は書込み前に止める。
- パス方式の `STAT` はパスの後に 1 を付けて照会すると、リンク先が無ければ NOTFOUND。従来の要求では切れたリンクを OTHER と返す。新しい転送は許可範囲内にリンク先を作成できる。`UNLINK_TARGET` (0x18、長さ付きパス一つ、成功時は status 0) は失敗時の回収用で、直近の作成で記録したパスと実体を確認して消す。通常の `UNLINK` は指定された名前を消す。固定方式はリンクを辿らない。二つの追加要求には対応するホストツールが必要。
- `set_mtime` / `create_excl` は持たない (`OS32_ERR_NOSYS`)。
- 「無い」は `OS32_ERR_NOTFOUND`、UART の通信失敗は `OS32_ERR_IO`、LAN の無応答は `HOSTDOWN`。

## ホストの status (`sfs_status`)

0 以上はそのまま、既知の `OS32_ERR_*` だけを通し、それ以外 (契約違反の値) は `OS32_ERR_IO` に畳む。status は **int で読む**
(64 ビットのホスト試験で `i32` を経ると負の値が正に化ける)。契約違反の応答 (要求より多い READ・`/` を含む名前・進まない
cookie・知らない status) は IO。

## 確かめ

`make check-serialfs-host` (`test_serialfs.py (旧版 3080b693e474)`) の C の段 (VFS の契約と障害の注入)。
