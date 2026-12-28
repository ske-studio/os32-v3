# TASK_RESTRUCTURE — ソースの置き場と検査の体制の作り直し (入口)

> 索引: 残ったファイルを並べる親 (子は `> 上位:` でここを指す)
> 状態: **現行 (2026-12-23)** — 作り直しは 2026-11-27 に完了 (main b04a87e97、A7 承認は U31)。段ごとの記録とユーザーの仕様の原文はアーカイブへ移した。

| ファイル | 中身 |
|---|---|
| [DECISIONS.md](DECISIONS.md) | **ユーザーの決定の一覧 (今も足している正典)** |
| [RULES.md](RULES.md) | 作り直しの決まりのうち今も効く物 |
| [P8.md](P8.md) | 中身の責務を分け直す候補の表 (1 行 = 後で 1 本の票) |

CI の段 P6-0〜P6-6 は main。残るのは、全件の所要が目標の時間を超えた時の測定だけで、未発動 (20 回以上の push で、選択外になる検査の失敗を数える)。

今の配置は [ownership](../../design/build/ownership.md) と [HAL の配置](../../design/build/hal_layout.md)、CI は [ci_v2](../../design/tools/ci/ci_v2.md)、登録は [registry_v2](../../design/tools/checks/registry_v2.md)。
