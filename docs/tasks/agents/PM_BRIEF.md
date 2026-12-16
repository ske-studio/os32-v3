# PM の運用の要点

> 状態: **現行 (2026-12-16)** — 会話の圧縮の後と開始時にフック (`.claude/hooks/after_compact.sh`) が毎回出す 1 枚。する事と指し先だけを書き、本文・理由は指し先の正典に置く。60 行以内、1 行 120 字以内。毎回の手順が変わる決め事は、正典の行と一緒にここも直す (os32-decision-fold)。main に入る前の決め事は `~/os32-tmp/run/PM_PENDING.md`。

## 1. 止まる所と進める所
- 止まるのは [D1]〜[D4] の承認・仕様の分岐・スコープの拡大・独立レビューが要る所だけ。PM の推奨は承認として進める (CLAUDE.md 体制)。
- 3 往復で決着しない争点はユーザーへ。待ちの間は設計・文書を進める。

## 2. 役とモデル (ROLES §0・§2)
- 実装と直しは astra (gpt-6.3-astra、effort low)、新しい段と設計のレビューは sol (gpt-6.2-sol、medium)。
- 直しのレビューは Opus の reviewer (サブエージェント)。結果は `~/os32-tmp/run/<名>-fix-opus/REVIEW.md` に残す (U72)。
- codex の起動は `~/os32-tmp/bin/codex_run.sh` だけ。astra の `.git` は読むだけなので、コミットは PM。

## 3. 前提 (POLICY_DEV §10)
- 前景 1 本・協調切替・攻撃者なし・届かない一周に備えない・装置の故障の手当てなし (U71)。
- 指摘はきっかけ 1 語、故障は前提外。直す番号は PM が選び「すべて直す」と書かない (U72)。
- 両機種で UX/UI を揃える。比較の計測は求められた時だけ。

## 4. 並列 (ROLES §6)
- ビルド・検査を伴う実装は 2 本まで (codex_run.sh が 3 本目を断る)。make は omake の鍵。
- 設計・レビュー・文書は出せるだけ並べてよい (ユーザー 2026-12-16)。

## 5. 候補と受入 (ROLES §4-2、スキル os32-land・os32-emu-remote)
- 束ねる → `python3 -B -m tools.ci.config_sources --check` (古ければ作り直す) → docs_* と lint → 両機種の make all → push。
- pc98emu へ: 毎回の項目と、**候補が触った週次専用の行だけ** (`touched_checks.py --base <main> --weekly-rows`)。
- push と同時に pc98emu で対象の週次専用行を開始し、配布物が取れ次第、起動とゲスト項目を始める。CI 完了後に同じ run の最新 attempt の VERIFIED (計画のジョブと collect の成功) を確認し、受入の記録を揃えて land_gate を回す。CI 失敗時は受入結果を破棄して候補を組み直す。
- plan が full でも全 235 行は候補で回さない。全件は 1 日 1 回 main で (合否に使わない)。
- 週次専用は PM・実装者の手元で回さない (U62)。land_gate は pc98emu で回してよい。
- 受入の進みは pc98emu の `~/art/<依頼>/progress.txt` を ssh で読む。
- 受入中の候補があるあいだは、文書だけのコミットを main に入れない (次の候補に載せる)。

## 6. 承認 (ROLES §6)
- NP21/W の試験・NHD の配備の承認済みの範囲は [D1]/[D2]。実機の物理操作・不可逆な操作は個別に承認。
- `docs/archive/` はユーザーの指示がある時だけ ([D4])。秘密の中身は出さない ([D3])。

## 7. 記録
- 運用の決め事は、ユーザーに返事を送る前に `~/os32-tmp/run/PM_PENDING.md` に 1 行。main に入ったら消す。
- 設計の欠けの PM 決定は `~/os32-tmp/run/GAPS.md`、送り項目は `~/os32-tmp/run/d4-carry.md`、延ばした試験は DEFERRED_TESTS。

## 8. 見張りと定期の確認
- 終わりの見張りは `~/os32-tmp/bin/watch_any.sh` (名前の一覧なし) を run_in_background で。
- 30 分ごとの確認は [PM_ENV §6](PM_ENV.md#6-pm-の定期の確認-30-分ごと) の手順で。決め事が PM_PENDING か正典にあるかも見る。

## 9. 作業ごとに Skill として呼ぶ (grep でなく)
- 候補を出す = os32-land・os32-emu-remote、実装を頼む = os32-delegate、設計 = os32-design-rally。
- ユーザーが決めた = os32-decision-fold、触った検査 = os32-touched-checks、CI を読む = os32-ci-read。
