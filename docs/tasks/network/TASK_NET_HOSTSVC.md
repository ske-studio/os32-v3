# TASK_NET_HOSTSVC — ネットワーク越しの Host Services (実機の /host・ネットワーク越しの CD・知らせのメールボックス・サービスの一覧)

> 状態: **受入完了 (2026-11-08)** — 今の仕様は [docs/design/net/README.md](../../design/net/README.md) (Host Services の LAN の経路) から辿る。段 A・B・C・D・H・I・S は main。実機 Ra266 (82557、main 61bf3518) で host の時刻・クリップボード (表示の環境が無いノートでは 503)・通知・ネットワーク越しの CD・LAN の SerialFS の読み書き・ホストの停止と再開・常駐の /host がある間の `sfs run hsync` まで全項目合格。実機受入で見つかった不具合 (再起動の後の ESTALE・SYN の連打と起動の 2 回・誤りの表示・Un10) は 48f57bb3・22f95279 で直して実機で確かめた。往復の版は `~/os32-tmp/run/net-hostsvc/`。
> os32.time の状態: **計画 (2026-12-20)** — 起動時と定期的にホストの時刻に合わせ、RTC に書き込む。切断中は RTC と tick で時刻を進める。両機種で同じ `date` を使い、`date -s` で手動設定する。
> 上位: [V3_PLAN](../v3/V3_PLAN.md) §8 P5。土台: [HOST_SERVICES_PLAN](HOST_SERVICES_PLAN.md) (リンク層の Host Services、KAPI v51)、[TASK_LAN_82557](../realhw/TASK_LAN_82557.md) (82557・LAN 版 SerialFS、L-C・L-D2・L-E)。

## 0. ユーザー決定 (2026-11-05、要旨。原文は往復の置き場の USER_DECISIONS)

| 項目 | 決定 |
|---|---|
| 範囲 | 「範囲はすべてです。」— 実機の /host の常時マウントと読み書き、ネットワーク越しの CD で cdinst を変えずにインストール、TIME・CLIP・印刷・wget を 82557 の実機で |
| プロトコル | リンク層 (sys/net/link.c・host_agent.py) と SFS (fs/serialfs・lanfs_host.py) の 2 本を共存。「実装完了時には1本になることを目指します。とりあえず、通信の保護のために残します。」 |
| ホストの生存 | カーネルは「落ちている」状態を覚えず、要求ごとの短い期限で応答が無ければその要求を即座に HOSTDOWN で返す。再試行はアプリが決める |
| 知らせ | ホストが自発的に送る NOTIFY をカーネルのメールボックス (64 通 × 256B、ヒープ) に溜め、アプリがサービス名で取り出す。ALIVE (起動と復帰) はその 1 つ。同じ世代の ALIVE は 1 枠に上書き |
| 仮想デバイス | 「フロッピーディスクなどのブロックではなく、仮想デバイスで大丈夫です。」ホストの実機器はホスト側のラッパー。取り外せる媒体と同じ扱いで張り直し・同一性・媒体交換 |
| 書き込み | ホストの `--allow-write` に任せる |
| 起動 FD | 2HD の残り 87KB・下限 64KB で使えるのは約 23KB。超えたら外す物 (推奨 fm.mod → pcm.mod) は実測のときにユーザー判断 |
| NP21/W の試験 | LGY-98 の上で同じ SFS を通す |
| アプリの口 | KAPI は汎用 (任意の要求の行) のまま経路を隠す。SDK に `host_call`、ホストに `LIST`、ハンドル 2 → 8 本 |
| 名前 | 「OS 標準のサービスであるという明示的な箇所」— `os32.` で始まる名前だけを OS 標準 (ske-studio が定めた) として予約。SDK の標準の関数は `os32_host_*`。それ以外は自由、拒否の仕組みは作らない |
| サービスの一覧 | 仮想 CD は `os32.iso9660`、DVD は `os32.udf` を名前だけ。`os32.mail`・`os32.feed`・`os32.chat` はスタブ (名前だけ)。ime・build・exec・ai・conv.text は作らない、開発運用は deploy だけ |
| 別の設計へ | `os32.time` (下の §1)、`os32.conv.image` (資源ごとに返す形式を指定できる — 「リソースごとに送り返すデータの形式をリニアに変えれなければホストサービスとしてはあまり価値がない」)、`os32.audio` / `os32.midi` (PCM のストリームとファイルの 2 方式、タイムコードで同期)、`os32.screen` (優先度低め)。順番は time → conv.image → audio/midi → screen |
| 危険 | 平文・認証なしで OS32 はホストを無条件に信用する。対策はしないが設計の末尾に「把握している危険」を残す。接続の推奨 (普段の LAN と分けた口からクロスケーブルで 1 対 1) は [README](../../../README.md) |

## 1. os32.time の要件

[OS32_TIME_DESIGN](../../decisions/time/OS32_TIME_DESIGN.md) の範囲は冒頭の状態行のとおり。縮めた設計の詳細は実装前に U82 の 1 巡で起こす。

- PM 決定: `sys_time` はローカル時刻。RTC の書き込みは実機で受け入れる (NP21/W は書き込みを捨てる)。
- 宿題: PM が RTC 実装前に [HW3] の BSD の手本 (FreeBSD の `pcrtc.c`) を取得して照合し、Ra266 で `date` の年を確かめる。

## 2. 段 (確定設計 §10・§11 の要約)

| 群 | 中身 | 像 |
|---|---|---|
| A (NIC 境界) | sys/net/nic.h・nic.c・nic_rx.c (1 本の受信を SFS とリンクへ振り分け)、LGY・82557 の adapter、link.c・link_rx.inc・sfs_lan.c の付け替え | vmkernel (82557 の adapter と sfs_lan は lan.mod) |
| B (知らせ) | link.h の NOTIFY・HELLO の伸長、link_notify.c、host_mailbox.c (64 通・ALIVE の世代)、KAPI の取り出し、gshell の出来事 | vmkernel・gshell |
| C (常駐の /host) | serialfs_persistent.c ほか (sfs run の外でも mount、期限・HOSTDOWN・世代と STALE、seq 0xF000 で張り直し) | vmkernel |
| D (仮想 CD) | sfs_proto.h の BOPEN/BREAD/BCLOSE、sfs_block.c・sys/dev/block/netcd.c (lan.mod)、iso9660 の媒体の一般化、vfs_fd の失効、cd_body.c の空き cdN | lan.mod・vmkernel・cd.mod |
| H (ホスト) | lanfs_host.py・host_image.py・host_notify.py・host_linux.py (Ubuntu の CLIP/PRINT)・host_agent.py・lan_bridge.py | ホスト |
| I (統合) | kapi.json と生成物・誤り番号 (HOSTDOWN・TIMEOUT)・起動の登録・fd_netcd_config.py (起動前の FD の /etc/netcd.cfg)・packages.yaml・install.c の fd_only | — |
| S (SDK) | host_call.c・libos32host.c・os32api の host.rs (os32_host_*、LIST で名前から番号) | SDK |

順序: 契約 (A1・B1・D1) → adapter と H 群を並列 → C・D の結線 → I ([ABI] の clean・all) → NP21/W → 82557 実機。試験は `旧ホスト試験 test_hostsvc_<項目>.py` (nic・deadline・persistent・write・image・isocache・mailbox・gui・linux・bootcd・seq・alive・race・handles・list・sdk・abi)。

## 3. os32.conv.image — 計画 ([CONV_IMAGE_DESIGN](../../decisions/network/CONV_IMAGE_DESIGN.md))

ユーザー決定「リソースごとに送り返すデータの形式をリニアに変えれなければホストサービスとしてはあまり価値がない」— ホストで変換した画像を gfx2 の面に表示する。静的な OSRI は `osri_show` を使う。
