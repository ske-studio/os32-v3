# net/ — 設計
> 状態: **現行 (2026-11-18)** — 出所: DEP_DIR_D1_DESIGN (D1 で移した)・NET_HOSTSVC_DESIGN・TASK_NET_HOSTSVC (要約して移した)
ソース: `net/`

### link

| `sys/net/link.c` | `link_init()` で状態を有効化する前。失敗なら診断して return（初回は link_ready=0、既存状態を変更しない） |

link_init の登録の置き場は関数の先頭 (kmemcpy より前、登録が失敗したら状態を変えずに戻る)。

## Host Services の LAN の経路

LAN の /host と netcd は両機種で link を通り、host_agent が受ける。メタ情報と netcd は SFS CALL、ファイルの読み書きは一括転送。一括読みの本文は NIC から列の末尾へ、借りた先頭枠から読み手へと 2 回写す。旧い救済 FD の生の SFS も同じエージェントが受ける。

| 経路 | ゲスト | ホスト | 運ぶ物 | 設計書 |
|---|---|---|---|---|
| 共用の NIC | `sys/net/nic.c`・`sys/net/nic_rx.c` | — | link の受信待ち行列を持ち、先頭の枠を貸す | [nic](nic.md) |
| link | `sys/net/link.c`・`sys/net/link_host_api.inc` | `tools/host_agent.py` | TIME・CLIP・PRINT・GET (`os32.http`)・LIST | [link_host_api](link_host_api.md)・[tools/host_agent](../tools/host_agent.md)・[tools/host_services](../tools/host_services.md) |
| 知らせ | `sys/net/link_notify.c`・`sys/net/host_mailbox.c` | `tools/host_notify.py` | NOTIFY・ALIVE | [link_notify](link_notify.md)・[host_mailbox](host_mailbox.md)・[tools/host_notify](../tools/host_notify.md) |
| LAN 版 SFS | `fs/serialfs/` (常駐の /host)・`sys/dev/block/netcd.c` | `tools/host_agent.py` | /host のファイル (パス + offset)・仮想 CD のブロック | [serialfs_persistent](../fs/serialfs/serialfs_persistent.md)・[netcd](../drivers/block/netcd.md)・[tools/host_agent](../tools/host_agent.md) |
| SDK | `userland/lib/host/` | — | `host_call`・LIST の名前の解決 | [host_call](../userland/lib/host/host_call.md) |

### 共通の決まり

- OS32 に TCP/IP・DNS・HTTP・TLS・プリンタドライバを載せない。重い処理はホストが行い、OS32 は要求を出して結果を受け取る。ホストのサービスを足しても KAPI は変えない。
- **カーネルはホストの「落ちている」状態を覚えない。** 要求ごとの 1000ms の期限で相手が答えなければ、その要求だけを `HOSTDOWN` で返す。再試行するかはアプリが決める。
- ホストは起動ごとに新しい世代 (0 でない u32) を持ち、ALIVE (起動時と 5 秒ごと) と HELLO の応答で知らせる。世代が変わったら既存の資源 (/host の FD・仮想 CD の FD・LIST の番号) は `STALE`。同じ世代の ALIVE と、休止による張り直しでは失効させない。
- 受信と状態機械を進めるのは前景の協調点だけ。IRQ0 (tick) と装置の IRQ は前景に頼む印を立てるだけで、IRQ から link・NIC の部品・VFS へ呼び戻さない。
- 書き込みの許可はホストの `--allow-write` だけ。暗号・認証・送り手の許可リストは足さない ([POLICY_DEV](../../POLICY_DEV.md) §10)。接続の推奨 (普段の LAN と分けた口から 1 対 1) はリポジトリの README。
- NP21/W は既定で HostDrv が `/host`。LAN の SFS の試験は LGY-98 の上で同じ SFS を通す。
- UART の `sfs run` は従来の形式で使える。LAN の運び手は [段 8](../../decisions/network/LAN_BULK_STAGE8_DESIGN.md) に従う。

### 誤りの番号 (`sdk/include/os32/os32_kapi_shared.h`)

| 値 | 意味 |
|---|---|
| `HOSTDOWN` (-18) | リンクが UP でない・NIC 未 bind・要求の相手が 1000ms 答えない |
| `TIMEOUT` (-19) | SDK の `host_call` の全体の期限 (送信の待ちの期限切れにも使う) |
| `STALE` (-11) | 既存の資源の失効 (古いセッション・ホストの再起動・媒体の交換) |
| `AGAIN` (-14) | まだ・空 |
| `ROFS` (-15) | ホストが書き込みを許していない |
| `IO` (-1) | 壊れた応答・媒体の I/O |

## 索引

- [sys/net/nic.c](nic.md)
- [sys/net/link_host_api.inc](link_host_api.md)
- [sys/net/link_notify.c](link_notify.md)
- [sys/net/host_mailbox.c](host_mailbox.md)
- [link_wire](link_wire.md)

## LAN の転送測定

`lanbench` は PC-98 では `/usr/bin`、PowerMac では HDD 導入後の `/bin` にあり、シェルが名前で探す。
PowerMac の通常の CD で起動したときは、ホストの公開ディレクトリに
`build/out/ppc-powermac/user/diag/lanbench.bin` を置き、下の測定コマンドに
`--host-lanbench` を足して `/host/lanbench.bin` を起動する。
ホスト側の公開ディレクトリを
`/srv/os32` とした例。legacy はその中の lanbench.dat と lanwrite.dat を測定に使い、上書きする。

```sh
python3 tools/lan_bulk_bench.py --mode legacy --machine pc98 --nic lgy98 --sha "$SHA" --host-root /srv/os32 --csv legacy.csv
```

常駐の `/host` があれば LAN の rshell から直接起動する。常駐していない PC-98 では
`--port COM1` などを足す。シリアルの rshell が `sfs run lanbench ...`
を一行で受け取り、転送には LAN を使う。LAN の rshell で `sfs run` を使うには常駐の /host が要る。
ゲストで `sfs lan on` を実行し、ホストでは `sudo python3 tools/host_agent_service.py --config <設定> --root /srv/os32 --allow-write lanwrite.dat`
を起動する (`--root` は `--host-root` と同じディレクトリ)。
非転送時は `--mode baseline` を使う。KDEBUG の設定にかかわらず転送量と時間、速さの個票と集計が出る。
速さ (payload_Bps) は `transfer_us` で計算する。これは開いてから閉じるまでの `elapsed_us` から、読んだ中身の CRC と
照合の時間 `check_us` を引いた値 (ユーザー決定 2026-12-23)。照合は毎回する。読みは、全部をメモリに読み終えてから 1 回だけ照合する。塊ごとに照合すると、その間に進んだ先読みで実際より速く見えるため (2026-12-23)。`--stim` は今も塊ごとに照合する。この形の前の像の `transfer_us` とは直に比べない。`check_us` が空の行は速さに CRC の時間が
入っている (古い像と `--stim` の測定。CRC は Ra266 の `lanbench micro` で 4 MiB につき約 0.22 秒)。入力と表示の遅延は[測定像の手順](../kdebug/kdebug_module.md#lan-の転送中の応答を測る)に従う。
