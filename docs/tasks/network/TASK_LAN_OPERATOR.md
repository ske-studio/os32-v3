# TASK_LAN_OPERATOR — 操作口を LAN が既定・serial が退避先に、PowerPC の PLN1 を link に統合

> 2026-11-20 の見直しで x86 の形に改めた ([DESIGN_X86_AUDIT](../../decisions/ppc/DESIGN_X86_AUDIT.md))。

> 状態: **実装中 (2026-12-13)** — 設計は確定 ([LAN_OPERATOR_DESIGN](../../decisions/network/LAN_OPERATOR_DESIGN.md))。X (c7bade1ff〜3cf0bf06b)・G (e836ca4c4・1022a721b)・U5 (81dedc6bc・3512eb226 ほか)・P4b とその直し (07871922f・97b2bd0b5)・lo-perf (86fccb025) は main。PowerPC の P1〜P5 は os32powerpc の担当で、READY・保存・G4 の受入の記録の照合が残る。
> 上位: [HOST_SERVICES_PLAN](HOST_SERVICES_PLAN.md)、[TASK_NET_HOSTSVC](TASK_NET_HOSTSVC.md) (§0 の「link と SFS の 2 本を共存し、最後は 1 本を目指す」)。

## 0. ユーザー決定 (2026-11-14)
| 項目 | 決定 (原文の要旨) |
|---|---|
| 既定 | 「LAN の口を既定にしてシリアルをフォールダウン先にしてほしい」。gshell も「同じように」 |
| 計画との関係 | 「ラリーは追加しても良いですがホストサービス計画に照らし合わせてください」 |
| exec の例外 | 「操作口として例外」: OS32 がホストに頼むサービスではなく、ホストから操作する口。サービスの一覧と `os32.` の予約名を使わない |
| PLN1 | 「PLN1 はホストサービスの計画書を読まずに実装した節があるので統合して link として実装してください。流用できる部分は流用しなるべくバイナリを壊さないに越したことは無いですが、変更はやむを得ないです」 |
| G4 実機 | 「古い版で実機の確認が取れればあとは qemu の確認だけで大丈夫」、補足「完成前にLANの機能を試すと言う意味の今の版の確かめです。別に実機で確認しない意味ではないです」: 移行の前に今の PLN1 の版で G4 実機の LAN を確かめる。移行の各段 (P1〜P4) の受入は QEMU (7450・7455)。既定を link に切り替えた後に G4 実機の確認を 1 回行う |
| セキュリティ | 「VPN とローカルで動いているのでセキュリティは気にしないで」: 操作口・Host Services に認証や番地の制限を足さない |
| host_agent | 「host agent をサーバーサービス化」: NIC ごとに常駐 (systemd など)。CLI は loopback の操作口 (TCP 8027) でつなぐ |

## 1. 詳細設計 (確定) の要約
- x86・PowerPC とも、Host Services の link (EtherType 0x88B5) に載せる。ホスト → ゲストは NOTIFY、ゲスト → ホストは host_open/host_write + WDATA。新しい EtherType は足さない。KAPI は con_sink_capture の 1 本を末尾に足す。
- LAN の実行中は rshell_active を下ろす。serial の写しと busy 待ちを止め、キー待ちの期限は保つ。退避は、送る前 (agent がいない・READY が無い) だけ。送った後は UNKNOWN として止める。
- gshell の GSERIAL は、受理を返してから引き渡す。同じ行を NOTIFY に載せ、応答は host_open/host_write で返す。
- PowerPC: BEACON は HELLO に、診断・端末・HostFS・LOG は link の上に移す (共通の `LOG` サービス)。前景の一巡で GEM の受信を進め、link の処理と送信は `link_dispatch_fg` で進める。
- 段の表 (terra に出す 1〜3 ファイル・400 行以下) と受入の表は、設計の §6・§7。

## 2. 分担 (2026-11-14、本線 PM と PowerPC PM)
| 受ける側 | 段 (設計 §6 の行) |
|---|---|
| 本線 | X 系 (X7・X8 を含む)、G 系、U5、P4b (host_agent.py の SFS CALL の結線、X6・U5d と同じファイルを直列に触る) |
| PowerPC | P1・P2 の NIC/link、P3 の端末後端、P4 の SFS CALL と P5 の共通 link transport を接続。P3③d/⑤ は main 585dbbdb4、P5-t は main 87d1cb919、P5-sd/fs は main 5212da21f（統合 c798c2d8）。残る P3⑥ と P5 は PPC_SHELL_ALIGN_X86_DESIGN に従い、製品シェルでコマンドの結果・再起動後の READY・保存を受け入れる。 |

- 順: PowerPC の P1 は、x86 の受入 (X・G) の後に始める。共通のファイル (link.c・nic.c) を触る段は、出す前に相手に知らせる。
- X7・X8 は、PowerPC PM が PowerPC の build と QEMU の ppc-fb・sc_run で回帰を確かめる。

- P4b: 実装済・独立レビュー待ち — SFS CALL 宣言/応答・1000ms 絶対期限・世代単位 backend、検査: `/home/hight/os32-tmp/run/lo-p4b/REPORT.md`。
- U5d: 後半の実装済・独立レビュー待ち — raw SFS は無応答で分離し、SFS CALL に root/allow-write/peer の設定を結線、検査: `/home/hight/os32-tmp/run/lo-p4b/REPORT.md`。
