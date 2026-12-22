# TASK_LAN_BULK — LAN の一括転送 (link の新しい op、/host の LAN 経路を link へ一本化)

> 状態: **実装中 (2026-12-20)** — G1・H2・H2n・H3・E-cap・Cw と縮めの段 1a は main (8c9d04d04・8ec208f9c・4e4d7b5cb・c54e0c7ce・dece9f82e・b6f1c6e1c・1a950e2fa)。段 1a は実機 Ra266 で速さと計算の後の再開を確認。次は縮めの残りの段 (os32powerpc、PowerMac の実パレットの後)。詳細設計は [LAN_BULK_DESIGN](../../decisions/network/LAN_BULK_DESIGN.md)。
> 完了の基準: 詳細設計 §9 の受入に合格する。
> 上位: [TASK_NET_HOSTSVC](TASK_NET_HOSTSVC.md) (§0 の「link と SFS の 2 本を共存し、最後は 1 本を目指す」はこの票の決定で 1 本に寄せる)。Tier との口は [TASK_IO_TIER](../v3/TASK_IO_TIER.md)。

## 0. ユーザー決定 (2026-11-14)
| 項目 | 決定 (原文の要旨) |
|---|---|
| 発端 | 「Ethernet の 1 フレーム 256B で送ってますか？ … chunk して 256B×5 の 1280B までを最大送れるようにしてはどうでしょうか？」 |
| 方針 | 「独自のプロトコルとして設計しましょう。設計は TCP や NetBEUI など様々な歴史的経緯とその棲み分けを論点で。設計ラリーにはユーザーも参加します」 |
| 目標 | 「理論値の 7 割を目指す … この頃の PC だと CPU が追いつかない可能性があるので CPU 使用率を加味して」(100Mbps で 8.75MB/s、P-II 266) |
| 本文の大きさ | 「割り切って 1024 でいい」 |
| 輻輳制御 | 「無しで実装し問題を確認してから考えてもよい」(受け手の credit は要る) |
| 網 | 「同一セグメント内のみでいい。超える時はホストサービス経由」 |
| 一本化 | /host そのものを Host Services に移す (「現時点になってやめられると判断した」)。/host の LAN 経路は全部 link へ、今の LAN 版 SFS の形式は互換の対象から外す (fallback なし)、HostDrv は機能として残す、シリアル版 SFS は形式を変えずに逃げ道として残す |
| 書き込みの完了 | 今の約束 (ホストの OS が受け取って close = 完了、fsync なし) を引き継ぐ。大きいファイルでも溢れない説明に「納得」 |
| CPU の上限 | I/O の Tier 制御の案 (TASK_IO_TIER) で扱う。一括転送は Tier2 の項目 |
| 評価 | 転送中の入力・表示の遅れも合否に入れる。合格線は 4MiB 転送中に入力→応答/表示 p95≤50ms・max≤100ms (推奨どおり) |

## 1. 詳細設計 (確定) の要約
- link (EtherType 0x88B5) に OPEN/OPENED/BULK_DATA/BULK_ACK/CLOSE/CLOSED/PROBE と FS_META/FS_RESULT を足す。本文 1024B、32bit のビットマップの選択再送、grant は転送全体の通し番号の右端、OPEN は VFS 呼び出し 1 回、1 フレームで足りる転送は OPENED にデータを載せる。
- 律速は受信の枠: x86 の SW RX を 4 枠から「16〜22 + 制御 1」へ広げる段を持つ。PowerMac の GEM は枠を増やせるかを資料で確かめ、増やせない間は出た値を記録する。
- link の処理は IRQ0 から前景へ移す (FG が 10 jiffy 回さなければ IRQ0 が 1 回救う)。/host の待ちは NIC の下半分と受信を直接回し HLT しない。
- 段の表は設計の §8、受入は §9、実機の測定の計画 (先に測る道具) は §7。

## 2. 段の状態
| 段 | 状態 |
|---|---|
| 設計と main の照合 | 済 (2026-12-19、24 件を確定設計の末尾の追記に。M0 を M0a・M0b・M0c に分けた) |
| 測定の道具 (§7) M0a・M0b・M0c | main (3c7a2448a) |
| 0・A・B1・B2・C・K・E0a・G・H1・E0b・E0c | main (3c7a2448a〜f2851126e) |
| G1・H2・H2n・H3 | main |
| 縮め (2026-12-20) の段 1a・1b・2 | main (1a950e2fa、88f678a37) |
| 段 3・4a | os32powerpc の PR (E-cap は段 4a で取り下げ) |
| 段 4b・5〜8 | 未着手 |
