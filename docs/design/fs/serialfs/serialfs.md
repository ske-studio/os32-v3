# sys/fs/serialfs/serialfs.c — 設計
> 状態: **現行 (2026-11-18)** — 出所: TASK_SERIAL_HOSTFS 部品 B (§1-v2 B-3') の契約を今のソースと照らして要約
ソース: `sys/fs/serialfs/serialfs.c` (VfsOps・`sfs_status`)・形式 `sys/fs/serialfs/sfs_proto.h`

SerialFS の VFS の口。要求 / 応答は `sys/fs/serialfs/sfs_client.c`、セッションは `sys/fs/serialfs/serialfs_session.c`。
hsync と push が使う操作を満たす。

## 常駐 /host の一括転送

PC-98 と PowerMac の link 構成は常駐 client に `sfs_bulk_ops` を渡す。ファイルと [ネットワーク CD](../../drivers/block/netcd.md) が 1 本の流れを共有する。メタデータは SFS CALL を使う。

読むだけの open は VfsOps の任意の口 `open_read` で種別とサイズを得る。マウントの根は ISDIR。LAN は 0 バイトの読みで S_OPEN を 1 本送り、続く FD の読みが先読みを引き取る。目録の new は open で job が 1 つできる。シリアルは幅の確認後に STAT64 または STAT 1 回。書き込み、作成、切り詰めと、この口を持たない FS は従来の経路を通る。

要求全量を一度に渡す。read_file は必ず開き直し、FD は同じ名前で先読みの範囲にあれば続きを使う。
短い読みは EOF。write_file は空でも切り詰め、write_at64 は空なら何もしない。続きの書きは確認済みの位置から同じ名前へ送る時だけ流れを再利用する。
unlink・rename・mkdir・rmdir の入口、scope の切替、停止で流れを捨てる。メタ操作が失敗しても戻さない。
割込み禁止中と IRQ 内は IO。開始前に受信を処理し、AGAIN は最大 100 tick 待つ。
開始後は [link の一括転送](../../net/link_host_api.md#カーネルの一括転送) を進め、受信残件がない巡だけ待つ。
失敗時は負の値を返し、SFS へ再送しない。

## VFS の契約

- `stat`: 種別 (`SFS_KIND_FILE` / `DIR` / `OTHER`)・サイズ・0 でない mtime (UNIX 秒 UTC) を返す。
- `get_file_size`: ディレクトリには `OS32_ERR_ISDIR`。
- `list_dir`: ファイルには `OS32_ERR_NOTDIR`。エントリは境界を検査し、途中で切れた列挙を OK にしない。コールバックの前に
  頁を手元へ写す (コールバックが FS に触ると受信器の中身が書き換わる)。LS に mtime は載せない (hsync は別に stat する)。
- `read_at64`: 要求より多く返さず、EOF の前に 0 を返さない。
- `write_file` は先頭だけ切り詰める。0 B でも空ファイルを作る。`write_at64` は切り詰めず、0 B は何もしない。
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

## LAN の大きいファイル

HELLO ごとに幅を未確認に戻す。上限を決める前に `/` へ STAT64 を送り、成功なら広い形式、INVAL の応答なら従来の形式を使う。通信失敗は覚えずに返す。HELLO をやり直したら再送前にも確認する。
SFS v1 の STAT64 (0x1A) と LIST64 (0x1B) は STAT・LIST と同じ要求で、応答の大きさだけをリトルエンディアンの u64 にする。STAT64 は status の後に種別・大きさ・mtime の 13 バイト、LIST64 は cookie の後に種別・大きさ・名前長の 10 バイトと名前を繰り返す。仮想の目録も同じ形式を使う。

LAN のファイルの [S_OPEN](../../net/link_wire.md) は対応する相手に毎回、要求位置を起点として渡す。読みの先読み内と連続した書きは起点からの差が 2 GiB 未満の間だけ同じ rid を使う。差が 2 GiB に達したら新しい rid で開く。5 秒の無通信で STALE になったら起点を保ち、読み手の次の位置または書き込み確認済みの末尾から TRUNC を外して開き直す。切断後の転送再開はしない。

一覧の幅から上限は 2^56−1 バイト。これを超える大きさは OVERFLOW。流れのない接続と古い agent では FD の上限は 4 GiB−1 バイト。古い agent は一覧の大きさをこの値で丸める。4 GiB 近くを書くには両端を同じ版にする。
