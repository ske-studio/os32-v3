# 作り直しの決まりのうち今も効く物

> 索引: 作り直しの段が上位として指した決まり
> 上位: [TASK_RESTRUCTURE.md](TASK_RESTRUCTURE.md)

作り直しは 2026-11-27 に終わった。日常の決まりは [ROLES](../agents/ROLES.md) §0、試験は [POLICY_DEV](../../POLICY_DEV.md) §6、関門は [ci_v2](../../design/tools/ci/ci_v2.md)。ここに残すのは次の 4 つだけ。

1. 1 段で変えるのは 1 種類。置き場の移動と中身の変更を同じコミットに入れない。中身の責務を分け直す時は [P8](P8.md) の候補の表に足す。
2. 置き場だけを動かす時もビルド・対象の検査・起動で確かめる。ふだんは像のバイト比較も `Sep-Changes:` の宣言も求めない。問題が起きた時に `tools/build_compare.sh` などで調べる ([sep_identity](../../design/tools/ci/sep_identity.md))。
3. 古い検査は移さない・直さない。タグ `v3-pre-restructure` で読める。新しい検査は設計から書き、要る所から足す。
4. 棚卸しの表と数は道具が出す。人が書くのは判断と理由だけ。
