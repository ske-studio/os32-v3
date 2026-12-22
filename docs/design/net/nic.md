# sys/net/nic.c — 1 枚の NIC を link と LAN 版 SFS で共用する (選択・寿命・受信の振り分け)

> 状態: **現行 (2026-11-18)** — 出所: NET_HOSTSVC_DESIGN・TASK_NET_HOSTSVC (要約して移した)
ソース: `sys/net/nic.c`・`sys/net/nic.h`・`sys/net/nic_rx.c`・`sys/net/nic_rx.h`・`sys/net/rx_work.c`・`sys/net/rx_work.h`・`sys/dev/net/ne2000/nic_lgy98.c`・`sys/dev/net/ne2000/lgy98.c`・`sys/dev/net/e82557/nic_e82557.c`・`sys/dev/net/e82557/lan_module.c`・`sys/dev/net/e82557/lan_module.h`・`sys/platform/powermac/lan_service.c`・`tools/lan_bridge.py`

全体の形は `docs/design/net/README.md` の「Host Services の LAN の経路」。

## 何をするか

- NIC を受信するのはここだけ。link (`sys/net/link.c`) と LAN 版 SFS (`sys/fs/serialfs/sfs_lan.c`) は NIC を直接読まず、`net_rx_take()` で自分の待ち行列から取る。
- 送信は `net_tx()` (Ethernet のフレーム全体、FCS なし)。待たない。0 = 受理、`AGAIN` = 後でもう一度、未 bind は `HOSTDOWN`。

## 装置の選択と寿命 (`sys/net/nic.c` が持つ)

| 口 | 契約 |
|---|---|
| `net_adapter_register_named(name, priority, adapter, rx_state)` | 検出した装置だけが登録する。LGY-98 は `lgy98.c` (vmkernel、`nic_lgy98.c` も常にビルドし、使うかは実行時に LGY が見つかったかで決まる)。82557 は `lan_module.c` (lan.mod)。提供者が名前と AUTO の優先順位を指定する。同じ順位に別の adapter、同じ名前に別の順位は `BUSY`。lan.mod の数値登録口は従来どおり |
| `net_start(name, peer)` | `name` に登録名 (`"82557"`・`"lgy98"`・`"gem"`) を渡して明示選択する。`NET_NIC_AUTO` (NULL) は登録順によらず優先順位の小さい装置を選び、82557 → LGY-98 → GEM の順。未 bind で該当装置が無ければ `NOSYS`。`acquire` は task で呼び、82557 は `lan_module_session_acquire()` で lan.mod の参照を握る。同じ装置・同じ peer での 2 回目は既存のハンドシェイクを保って 0、違えば `BUSY`。未固定 peer から固定 peer への移行は、確立済みの相手と矛盾しなければ許す。peer=NULL なら相手の選別は各プロトコルに任せる |
| `net_bind(ops)` | 起動中に 1 回。`link_init()` をここで呼び、tick (`net_jiffy`) は常駐で 1 回だけ登録する。`link_init` 自身は tick を登録しない (二重登録で link が初期化されなくなるため) |
| `net_unbind()` | 受信の処理中なら遅らせる。`bound` を下ろしてから両方の待ち行列を捨て、最後に task で `release`。tick は登録したまま `bound` で門を閉じる |

- 選択の実装は `sys/net/nic.c` の 118 行。登録は 82557 が `sys/dev/net/e82557/lan_module.c` の 273 行、LGY-98 が `sys/dev/net/ne2000/lgy98.c` の 131 行、GEM が `sys/platform/powermac/lan_service.c` の 299 行。PC-98 の起動時の設定による選択の上書きは実装しておらず、`sys/platform/pc98/kernel_boot_memory.inc` の 60 行 は `NET_NIC_AUTO` を使う。PowerMac は GEM を名前で選ぶ (`sys/platform/powermac/lan_service.c` の 301 行)。
- vmkernel は lan.mod の記号とリンクできない。82557 の adapter と netcd の登録口は `LanModuleApi` の表の欄 (`adapter`・`netcd_register`) を通す。表を変えたら `LAN_MODULE_API_SLOTS`・`LAN_MODULE_OPS_VERSION` を上げる。

## 受信の余裕

- `net_rx_credit_bytes()` は未 bind なら 0、bind 中は装置の `rx_credit_bytes` を返す。link はこの値をページに換算して WINDOW を決める。bulk のために段ごとの空きを予約しない。
- LGY-98 は ring と RXQ の小さい方、82557 は空き RFD 数に応じて返す。GEM は取得済みで稼働中なら FIFO の空き枠数 (最大 23) × 1514 バイト、それ以外は 0 を返す。

## 受信の振り分け (`sys/net/nic_rx.c`)

- link は 23 枠、SFS は 4 枠の独立した環状 FIFO。1 枠は FCS を除くフレーム全体 (1514 B)。
- 末尾は `(head + count) % slots`。取り出しは前景だけが行う。コピー後に割り込みを止めて長さと count を公開する。取り出しは成功時だけ先頭を進める。
- `net_rx_demux_budget()` の判定の順: Ethernet の長さ → EtherType 0x88B5 → 固定 peer なら送り手 → 宛先 (自分宛て、または broadcast) → payload の先頭 3 バイト。
- **SFS かどうかは 3 バイト全体 (`05 53 46`) で決める。** link の EOF (op=5) と SFS の ENQ (0x05) は同じ値なので、先頭 1 バイトで判定してはいけない。ホスト側の `tools/lan_bridge.py` も同じ 3 バイトで SFS を link へ通さない。
- broadcast を受けるのは link の HELLO だけ。SFS は自分宛てだけ。
- link の待ち行列が満杯の間はフレームを NIC に残す (link は前景の一巡ごとに取り出すので、ACK や応答の連続を捨てない)。SFS の待ち行列は読み手がいないと満杯のままになり得るので、満杯なら新着を捨てて `net_rx_sfs_dropped` に数える。
- `net_rx_take()`: 空なら 1 回だけ受信を進めてから取る。0 / 空 `AGAIN` / 容量不足 `NOSPC` (`*len` に要る長さ、消費しない) / 不明なプロトコル `INVAL`。SFS の空読みでは `net_nic_poll_once()` が前景を一巡する。link は先に `net_rx_queued()` を調べ、空なら再入しない。
- `net_rx_reset(protocol)` は指定した行列の head と count だけを 0 に戻して空にする (受信の処理中なら終わってから)。

## 受信を誰がいつ進めるか

- `IO_SVC_NET_RX` と直接の poll は `progress_fg()` を共用する。装置 → demux → link の FIFO 受信 → 期限 → 再送タイマ → 通知 → 制御または通常送信 → 一括転送の順に各段を一度実行する。装置は `fg_service` があればそれを使い、なければ `poll` を使う。NE2K 単独 BH の batch 内は demux だけを進める。
- provider では装置の残りを最大 1 単位に絞って戻し、demux に同じ slice を渡す。直接なら demux 用に同じ時間・件数の予算を取り直す。時間切れでも先頭 1 枚を引き取れる。link 受信は provider で 1 枚、直接なら demux 枚数と 1 の大きい方まで。以後の各段は残り時間によらず最大 1 件。
- 開始できた巡で pending と link_due を消す。処理中の新着は再要求する。終了時は保留 poll と reset を片付け、所有解除後に unbind する。
- tick の `net_jiffy()` (IRQ0) は link を進めない。`net_tick()` で poll だけの NIC の poll と受信の予約をし、`link_due` を立てて `io_request(IO_SVC_NET_RX)` で前景に頼むだけ。IRQ の中の振り分けと link の救いは無い (LAN_BULK 縮め 段 1a、[LAN_BULK_DESIGN](../../decisions/network/LAN_BULK_DESIGN.md))。前景が長く協調点に戻らない間は link は進まず、戻った時に期限を評価する。
- 前景の待ち (`idle_wait_step` と、ring3 の待ちの `_halt`) は、直前の一巡で link が `IO_MORE` を返した間 (`net_link_backlog()`) は休まずにもう一巡する。残りが「NIC がまだ受けられない送信」だけなら link は `IO_WAIT` を返し、待ちは休んでよい (装置の要求か次の tick の前景で再び試す)。
- 再入は `ticking` で防ぐ。処理中に来た要求は `poll_due`・`link_due` に残し、終わりの `rx_finish()` でまとめて 1 回だけ行う。82557 の回復の tick を共通の poll で二重に行わない。
- 前景の予算と Tier の扱いは `docs/tasks/v3/TASK_IO_TIER.md` と `docs/tasks/network/TASK_LAN_BULK.md` の側で変わる。

## 確かめ

- `test_hostsvc_nic.py (旧版 144988ea1d46)`・`test_hostsvc_nic_rx.py` (3 バイトの判定、EOF=5 を SFS にしない、SFS 満杯時も link を受信)。
- `test_hostsvc_link_core.py`・`test_hostsvc_lgy98.py`・`test_hostsvc_lgy98_attach.py`・`test_hostsvc_e82557.py` (装置の登録と選択、LGY の無い機械で 82557 の lan.mod の輸入が解決する)。
- 共通の土台は `hostsvc_fixture.h (旧版 b120953abc20)` (libc なし ILP32、偽の adapter・時計・IF)。
