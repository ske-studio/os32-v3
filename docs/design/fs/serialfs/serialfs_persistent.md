# sys/fs/serialfs/serialfs_persistent.c — LAN 常駐の /host (共有の SFS client・mount の世代・期限)

> 状態: **現行 (2026-11-18)** — 出所: NET_HOSTSVC_DESIGN・TASK_NET_HOSTSVC (要約して移した)
ソース: `sys/fs/serialfs/serialfs_persistent.c`・`sys/fs/serialfs/serialfs.h`・`sys/fs/serialfs/serialfs.c` (`sfs_rpc`・`sfs_resource_check`)・`sys/fs/serialfs/serialfs_session.c`・`sys/fs/serialfs/sfs_client.c` (`sfs_request_deadline`・`sfs_client_call_deadline`・`sfs_client_hello_deadline`・`sfs_client_oneway_deadline`)・`sys/fs/serialfs/sfs_client.h`・`sys/fs/serialfs/sfs_link_io.c` (`sfs_link_put_until`)・`sys/platform/pc98/kernel_boot_memory.inc` (`kernel_boot_hostsvc`)・ホストは `tools/lanfs_host.py` ([tools/lanfs_host](../../tools/lanfs_host.md))

## 何をするか

- LAN では LINK_MAX_PAYLOAD 以下の応答を各ハンドルの relay に受ける。owner 1 が READY の本文を読みかけても owner 0 の HELLO は共有リングを待たない。大きい応答だけがリングを占有し、close または持ち主の終了で返す。

- VFS は LAN 常駐の `/host` を `LAN`、UART のセッションを `COM1` として登録する。df と導入時の退避先の判定はこの装置名を使う。
- PC-98 の `pc98_sfs_start` は `/etc/netcd.cfg`、`/etc/system.cfg` の順に SFS_LAN=1 を選び、同じファイルの SFS_LAN_PEER を使う。前者は起動 FD 用で HDD に写さない。PEER だけの netcd.cfg は LAN 無効時にも相手を固定する。
- 起動時または on 直後の `sfs run` で mount し、HELLO は最初の利用まで送らない。ホスト不在や off の後も再起動まで常駐する。
- NP21/W は既定で HostDrv が `/host` を持つ。既に `/host` が載っていれば `sfs_persistent_start` は `BUSY` で、HostDrv を上書きしない。

## 誰が状態を持つか

- このファイルが唯一の共有 client (`struct SfsPersistent` の `client`) と mount の世代 `generation` を持つ。netcd (仮想 CD) も同じ client を使い、client を新しく作らない。
- `sfs_persistent_client()` は借用の読み取り専用 (sid・seq を見るため)。通信と変更は `sfs_ensure_session` と `sfs_request_deadline` だけが行う。
- sfs_link_io.c は受信バッファを静的に持つ。PC-98 は常駐開始に成功した後で sfs_link_poll を登録する。sfs_link_poll は RESPONSE を見た回に、そのまま本文の読みへ進む (流れを取る事で link が WINDOW を出すので、回を分けると 1 巡ぶん遅れる)。

## セッションと世代

- `sfs_ensure_session(deadline)` が HELLO をし直す条件: sid が無い / 前回の使用から 30 秒 (`SFS_PERSISTENT_IDLE_TICKS`) / 張り直しの予約 / seq が 0xF000 を超えた (`SFS_PERSISTENT_SEQ_LIMIT`、超えていれば先に BYE)。HELLO の nonce は起動の token の CRC32 から始めて毎回 +1 し、失敗した交換の nonce を使い回さない。
- **sid と FD の世代は別。** 30 秒の休止や seq の上限による張り直し、同じ世代の定期の ALIVE では既存の FD を失効させない。
- FD を失効させる (世代を進める) のは 2 つだけ: ホストが知らない sid だと答えた (`SFS_T_ERR`、`sfs_persistent_stale`)、ALIVE のホスト世代が変わった (`sfs_alive_observe`)。古い FD の read・write・fstat・seek は `STALE`、close は解放できる。次の open は新しいセッションで始まる。世代が巡っても失効の印は戻さない (VFS の `vfs_fd_stale_mount`)。
- ALIVE は [net/host_mailbox](../../net/host_mailbox.md) の `host_alive_snapshot()` で観測する。通番が変わっただけなら張り直しの予約、世代が変わったら失効。観測を消費せず、HELLO の間に来た新着は次へ残す。
- ホストの停止中は「落ちている」状態を持たない。要求ごとに通信を試し、答えが無ければその要求が `HOSTDOWN`。連続の失敗で LAN の client を DEAD に固定しない。

## 期限 (10ms tick、比較は `(i32)(now - deadline) >= 0`)

- LAN の 1 回の RPC は入口から 1000ms (`SFS_OPERATION_TICKS`=100) の絶対期限を持ち、ensure・HELLO・送信の待ち・再送に同じ期限を渡して取り直さない。同じ sid/seq の再送は 100ms ごと (`SFS_LAN_RETRY_TICKS`=10)。答えが無ければ `HOSTDOWN`。
- 期限は VFS の 1 操作ではなく RPC ごと。大きなファイルの読み書きは RPC が続く間それぞれに 1000ms ある。
- sfs_link_put_until は同じ要求と期限を保持する。本文を送る前に STALE なら同じ期限で開き直す。
- 応答は `struct SfsReply` (呼び手が data・capacity を用意) に status ごと写す。容量不足は `NOSPC` (要る長さだけ返す)、壊れた応答は `IO`。status の解釈は `serialfs.c` の `sfs_status` (既知の負値はそのまま、それ以外は `IO`、ホストの書き込み拒否は `ROFS`)。
- ホストが `SFS_T_ERR` を返したら、1 回だけ送った要求 (再送していない) に限り、ホストで実行されていないので同じ期限の中で HELLO し直し、[ファイルの大きさの幅](serialfs.md#lan-の大きいファイル) を確認して 1 回だけ送り直す (write も)。再送した要求は送り直さない。
- 期限が切れた write は「適用されたか分からない」。新しい sid で自動的にやり直さない。同じ sid/seq の重複はホストの応答のキャッシュが二重に実行しない。

## `sfs run` との関係 (LAN の scope)

- 常駐している時、KAPI の `sfs_begin`/`sfs_end` (`serialfs_session_begin`/`_end`) は scope の開始・終了になる。`sfs_persistent_scope_begin_owned` は呼び元の owner を記録し、`sfs_persistent_scope_end_owned` は同じ owner の scope を閉じる。開始で毎回 HELLO し、HOSTDOWN なら 1 回だけやり直し (各 1 秒)、終了で BYE も unmount もしない。開始と終了の表示 (`sfs: transport=lan … sid=`・`sfs: exit=N`) は常駐でない時と同じ形。
- 常駐の間も `sfs run hsync` が使える。

## 落とし穴

- ホストの `SFS_T_ERR` は理由を問わず全部 `STALE` に扱う (知らない sid 以外の拒否も)。HOSTSVC-1 は変更不要。ほかの拒否に当たる長すぎる本文はゲストが送る前に断る。
- scope の開始に失敗するとシェルが理由を表示する。成功時は NIC 名を表示する。
- ホストの再起動の後は FD が `STALE` になる。アプリは開き直す。

## 確かめ

- `test_hostsvc_persistent.py (旧版 030af773a023)` (sfs run の外の読み書き、コマンド終了後も mount、ホストの再起動で古い FD が STALE・新しい open は成功)・`test_hostsvc_sfs_deadline.py` (入口から 1000ms + 1 tick で HOSTDOWN、次の要求で再送信)・`test_hostsvc_serialfs.py`・`test_hostsvc_sfs_lan.py`・`test_hostsvc_open.py`・`test_hostsvc_init.py` (起動の結線と設定の鍵)・`test_serialfs.py` (UART の既存の動作)。

## 絶対期限での交換終了

確定設計 §2 の終了契約。期限付き交換は送信を試みた後の期限切れで、
同じ前景交換から任意の cancel を一度呼んでから HOSTDOWN を返し、timeouts を一つ増やす。
通知には put と同じ ctx、符号化済みの全バイトと長さ、絶対期限を渡す。
送信前の期限切れと正常応答では通知しない。常駐の同期 transport は cancel を 0 とする。
LAN モジュールはローダーが全関数スロットを照合するため、自身の text 内の空の cancel を登録する。
期限付き片道送信は put 中の期限到達、または put 自身の TIMEOUT で一度通知する。
seq 更新時に受理された BYE は ensure が所有し、次の時計確認と HELLO の組み立ての前に cancel する。

PowerMac link は保存した絶対期限・長さ・全バイトが一致する保留だけを解放する。
OPEN 前は予約を消し、ハンドルがあれば前景で close(handle, 0) を一度発行する。
同じフレームを有効な別期限で再送しても元の期限と結果を保つ。保留を取り消した後の再送は TIMEOUT を返す。
poll が先に終わった場合、後続の cancel は完了結果を保つ。絶対期限・長さ・全バイトが一致し、
その交換の READ が共有 RX に格納した応答に限り、未読分をすべて破棄する。
seq 更新の BYE は OPEN 前に消える。ホストは次の HELLO の新 nonce で旧 sid を閉じる。

## sfs_lan_config

起動時に `sfs_lan_config_read` は /etc/netcd.cfg の SFS_LAN が 1 ならそこを選ぶ。
それ以外は /etc/system.cfg の値（未設定なら PC-98 は 0、PowerMac は 1）が
1 ならそちらを選ぶ。どちらも 1 でなければ /host を無効にし、参照先は netcd.cfg に戻る。
選んだファイルの SFS_LAN_PEER が空なら自動、指定時はコロン区切りの 2 桁の
16 進数 6 組で相手を固定する。書式違いは OS32_ERR_INVAL とし /host を作らない。

PowerMac は root のマウント後、LAN 開始前に一度読み、固定先をリンクにも渡す。
off でも直列端子のない G4 の起動ログと rshell を保つためリンクは起動する。
/host とそれを使う netcd の登録は行わない。
