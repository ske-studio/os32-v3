---
name: os32-ci-read
description: restructure-build の候補 run を確認し、失敗の原因を調べて回し直す。
---

# os32-ci-read — CI の結果を読む

## 候補の run を待つ

CI の待ち方はここの 1 通りだけ (PM_ENV §5・os32-land §4 はここを指す)。

```bash
run_id=$(gh run list --workflow restructure-build.yml --branch "$branch" --event push -L 20 \
  --json databaseId,headSha --jq ".[] | select(.headSha==\"$sha\") | .databaseId" | head -1)
gh run watch "$run_id" --interval 300 --exit-status   # Bash の run_in_background で 1 本だけ
```

- `--commit "$sha"` は run があっても空を返す事があるので使わない (`--json headSha --jq` で絞る。手元に jq は無い)。
- run ID が空なら push 先の枝と SHA を確かめる。push の直後は数十秒おいて引き直す。
- `gh run watch` を何本も裏で回さない (API の上限)。自前の for・sleep のループも書かない。

## 失敗を調べる

`gh api "repos/{owner}/{repo}/actions/runs/$run_id" -q .run_attempt` で最新 attempt を、`gh run view "$run_id" --json jobs` で落ちたジョブを特定し、`gh run view "$run_id" --log-failed` で登録 ID と失敗理由を読む。手元では `python3 -B -m tests.infra.ci run --check <id>` を回す。変異の再現には `--mutate` を付ける。回し直しは run 全体 (`gh run rerun <id>`) — `--failed` は成果物 plan-2 が見つからずに落ちる (2026-12-01)。B-0 の項目 8 では、最新・試行別のどちらのジョブ一覧でも未再実行の行に新しい試行番号と id が付き、番号から実際に動いた最後の試行を特定できなかった。回し直したら同じ run の最新 attempt を確認し、その成果物で計画の各機種を起動し直す。

候補 SHA を `wt/int-*` に push し、`restructure-build` の同じ run の最新 attempt が選択計画の集計まで成功したことを確かめる。計画が選んだ機種の起動記録を揃えて `python3 -B tools/ci/land_gate.py <SHA> --evidence <JSON>` を回す。文書だけの候補は `"boots": []` ([os32-land-docs](../os32-land-docs/SKILL.md))。JSON の例は [os32-land](../os32-land/SKILL.md)。

取り込み前に最新 attempt の plan.json で main の基点、対象の媒体・検査、対象外の理由を確認する。plan が欠けた run は取り込めない。

候補 run の要約末尾と summary.json の `weight_warnings` を読み、空でない時は次の取り込みまでに重みを直すか、G13 の表に理由を書く。
