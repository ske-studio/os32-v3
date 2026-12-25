---
name: os32-land-docs
description: 文書だけの候補 (差分が docs/**・**.md・.claude/** の文書だけ) を組んで wt/int-* に push し、CI の VERIFIED と空の boots で main に入れる。スキルの直し・台帳の照合・決定の畳み込み・アーカイブの取り込みで使う。コードを含む候補・落ちた時の直しは os32-land。
---

# os32-land-docs — 文書だけの候補を main に入れる

規則の正典は [ROLES §0「検査」「取り込みの順」](../../../docs/tasks/agents/ROLES.md) と [ビルド §8-6](../../../docs/08_build.md#候補の-push-前の照合)。
ここは文書だけの候補の手順を順に並べた物。コードを含む候補、落ちた時の直し、早送りの塊は [os32-land](../os32-land/SKILL.md)。

## 1. 出すか載せるか

- 受入中の候補があるあいだは単独で出さず、文書の枝に溜めて次の候補に載せる (DECISIONS U74、os32-land §1)。急ぐ文書 (今の作業の前提を変える物) だけ単独の候補にする。
- 両機種の `make all` は回さない。照合 (`config_sources --check`)・docs_* 4 本・lint で足り、媒体は CI が組む (DECISIONS U75)。
- pc98emu への起動の依頼は要らない。計画が媒体を選ばないので、証拠の boots は空 (ROLES §0「検査」)。

## 2. 候補作業木を作る

```bash
cd /home/hight/os32-v3 && git fetch origin main
base=$(git rev-parse origin/main)
candidate=/home/hight/wt/os32-v3/<a か b>   # コミットし終えた側 (U134)
test -z "$(git -C "$candidate" status --porcelain)" && git -C "$candidate" switch --detach "$base"
```

## 3. 組み立て

```bash
cd "$candidate"
CANDIDATE_MSG=<コミット文のファイルの絶対パス> TMPDIR=/home/hight/os32-tmp/run/<名>/tmp \
  tools/ci/build_candidate.py "$candidate" "$base" "docs=<完全SHA>" ...
```

- 段は親が 1 つのコミットごとに 1 つ (`段名=完全SHA`)。適用の順に並べる。帰属の 2 行もコミット文のファイルに書く。
- 呼び方の注意 (`CANDIDATE_MSG` はファイルのパス・`TMPDIR` は候補の外・`yes` を 2 回・止まった時は手で commit せず戻して最初から) は os32-land §2。
- 使うのは末尾の `<SHA> OK` の SHA だけ。道具は全件照合 (`config_sources --check`)・lint・plan まで回す。

## 4. 文書の検査 (候補作業木で)

```bash
for id in docs_links docs_navigation docs_source_refs docs_status; do
    python3 -B -m tests.infra.ci run --check "$id" || exit 1
done
```

## 5. push

```bash
git fetch origin main && test "$(git rev-parse origin/main)" = "$base"   # 違えば §2 からやり直す
git push -f origin "$sha":refs/heads/wt/int-<日付><記号>
```

- 待ちはスキル [os32-ci-read](../os32-ci-read/SKILL.md) の「候補の run を待つ」。同じ run の最新 attempt で計画のジョブと集計が success (VERIFIED) かを見る。

## 6. 早送り

証拠の JSON:

```json
{"sha": "<完全SHA>", "run_id": 0, "attempt": 1, "boots": []}
```

- `land_gate.py` は候補作業木の中で、HEAD が候補 SHA・未コミット無しの状態で回す (それ以外は道具が断る)。
- 早送りと push、作業木と枝の片付けは os32-land §5 の塊と、その後の箇条に従う。載せた文書の枝も main に入ったら消す。
