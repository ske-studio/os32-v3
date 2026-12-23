# TASK_RESTRUCTURE — ソースの置き場と検査の体制の作り直し (入口)

> 索引: 残ったファイルを並べる親 (子は `> 上位:` でここを指す)
> 状態: **現行 (2026-12-23)** — 作り直しは 2026-11-27 に完了 (main b04a87e97、A7 承認は U31)。段ごとの記録とユーザーの仕様の原文はアーカイブへ移した。

| ファイル | 中身 |
|---|---|
| [DECISIONS.md](DECISIONS.md) | **ユーザーの決定の一覧 (今も足している正典)** |
| [RULES.md](RULES.md) | 作り直しの決まりのうち今も効く物 |
| [P6.md](P6.md) | CI の段。P6-0〜P6-6 は main。目標の時間を超えた時の測定 (20 push 以上) だけが未発動 |
| [P8.md](P8.md) | 中身の責務を分け直す候補の表 (1 行 = 後で 1 本の票) |

DECISIONS の中の `P1_LAYOUT.md`・`P4.md`・`P5.md` などの名前は、アーカイブした段の記録を指す。今の配置は [ownership](../../design/build/ownership.md) と [HAL の配置](../../design/build/hal_layout.md)、CI は [ci_v2](../../design/tools/ci/ci_v2.md)、登録は [registry_v2](../../design/tools/checks/registry_v2.md)。
