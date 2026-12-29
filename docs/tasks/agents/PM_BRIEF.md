# PM の運用の要点

> 状態: **現行 (2026-12-23)** — 会話の圧縮の後と開始時にフック (`.claude/hooks/after_compact.sh`) が毎回出す 1 枚。する事と指し先だけを書き、本文・理由は指し先の正典に置く。60 行以内、1 行 120 字以内。毎回の手順が変わる決め事は、正典の行と一緒にここも直す (os32-decision-fold)。main に入る前の決め事は `~/os32-tmp/run/PM_PENDING.md`。

## 1. 止まる所と進める所
- 止まるのは [D1]〜[D4] の承認・仕様の分岐・スコープの拡大・独立レビューが要る所だけ。PM の推奨は承認として進める (CLAUDE.md 体制)。
- 設計の往復は「fable 起草 → Opus と sol の並列レビュー → Opus の採否 → PM が final」(U86、r2 は採否が要る時だけ)。
- 決着しない争点はユーザーへ。待ちの間は設計・文書を進める。

## 2. 役とモデル (ROLES §0・§2)
- 実装は astra (gpt-6.3-astra、effort low)。依頼に RESULT.md 末尾の「## 自己反省」5〜10 行を付ける (U86)。
- 依頼は軽く (U98): 構造の検査 8 本と前からある変異は CI、変異は足した分だけ 2 本まで、設計は要る節だけ抜いて渡す。
- astra の実装のレビューは Opus の reviewer だけ。直しは sol (gpt-6.2-sol、medium) が同じ作業木で続きから (U86)。
- 直しのレビューも Opus の reviewer。結果は `~/os32-tmp/run/<名>-fix-opus/REVIEW.md` に残す (U72)。
- sol の tokens used は 256k が見直しの目安、約 384k を超えたらユーザーへ。依頼ごとに控える (U87、単価は ROLES §2)。
- codex の起動は `~/os32-tmp/bin/codex_run.sh` だけ。codex は git add -N まで (U88)、コミットは PM。

## 3. 前提 (POLICY_DEV §10)
- 前景 1 本・協調切替・攻撃者なし・届かない一周に備えない・装置の故障の手当てなし (U71)。
- 前の版との互換は考えない (U152)。依頼の前提に必ず書く。ユーザーへの説明で「前の版が動かなくなる」を欠点に挙げない、聞かない。
- 指摘はきっかけ 1 語、故障は前提外。直す番号は PM が選び「すべて直す」と書かない (U72)。
- 両機種で UX/UI を揃える。比較の計測は求められた時だけ。繰り返す試験・測定は内容・単位・回数と止める条件・時間・決める事の 5 つを書く (U92)。

## 4. 並列 (ROLES §6)
- ビルド・検査を伴う実装は 2 本まで (codex_run.sh が 3 本目を断る)、substream は 1 本 (U89)。make は omake の鍵。
- 設計・レビュー・文書は出せるだけ並べてよい (ユーザー 2026-12-16)。

## 5. 候補と受入 (ROLES §0「取り込みの順」・§4-2、スキル os32-land・os32-emu-remote)
- main に入れる条件は VERIFIED と、毎回の項目 + land_gate の ACCEPTED だけ。週次専用の行と手の項目は入れた後 (U100・U101)。週次専用の行は 1 日 2 回、main の先端でまとめて回し、全部通ったその版だけに `good-` (U130)、製品の不具合なら `bad-`、実機で通ったら `ra266-` のタグ (`tools/ci/tag_version.sh`、U102)。揃った段は 1 本にまとめる。CI は main と `wt/int-*` だけで走る (先回りはしない、U130)。
- 束ねる → docs_* と lint → push。
- コードを含む候補の push は `tools/ci/push_candidate.sh <名> <a か b>` だけ (両機種の make all・CI の host の束の検査・run の番号まで。触った検査は段ごとに手元で回し、push の前には回さない。U116・U185)。
- pc98emu へ: 条件 = 毎回の項目 + land_gate。A を必ず先頭に並べる。入れた後 = 手の項目。**週次専用の行は 1 日 2 回**、前にまとめて回した版からの和集合
  (`python3 -B .claude/skills/os32-touched-checks/touched_checks.py --base <前に回した版> --weekly-rows`、U130)。
- KAPI・CRT・newlib を変えた候補の受入に、ユーティリティの 3 項目 (`printf abc > a.txt` → `sha256sum a.txt`、`gzip -c a.txt > a.gz` → `gunzip -c a.gz`、`seq 1 3`) を足す (U99)。
- 週次専用は手元で回さない (U62)。例外の `build_sources` 全構成・`ppc_common_compile`・pcat は push の道具が自動で回す (U126)。
- 週次専用行の変異の回は月曜の週次だけ (U98)。検査の側の誤りだけで落ちたら組み直さず、直しを次の候補へ。
- 受入の進みと結果は pc98emu から SendMessage で受ける。ssh・scp は git を通せない物 (権利物のデータ・手元で組んだ exe) を置く時だけ (U83)。
- 受入中の候補があるあいだは、文書だけのコミットを main に入れない (次の候補に載せる)。文書だけの候補は make all を回さない (U75、os32-land-docs)。

## 6. 承認 (ROLES §6)
- NP21/W の試験・NHD の配備の承認済みの範囲は [D1]/[D2]。実機の物理操作・不可逆な操作は個別に承認。
- `docs/archive/` はユーザーの指示がある時だけ ([D4])。秘密の中身は出さない ([D3])。

## 7. 記録
- 運用の決め事は、ユーザーに返事を送る前に `~/os32-tmp/run/PM_PENDING.md` に 1 行。main に入ったら消す。
- 設計の欠けの PM 決定は `~/os32-tmp/run/GAPS.md`、送り項目は `~/os32-tmp/run/d4-carry.md`、延ばした試験は DEFERRED_TESTS。

## 8. 見張りと定期の確認
- 終わりの見張りは `~/os32-tmp/bin/watch_any.sh` (名前の一覧なし) を run_in_background で。
- 30 分ごとの確認はスキル os32-pm-tick (正典は [PM_ENV §6](PM_ENV.md#6-pm-の定期の確認-30-分ごと))。
- 別の機械のセッションの承認待ちは ListAgents で見て、その場でユーザーに知らせる。

## 9. 作業ごとに Skill として呼ぶ (grep でなく)
- 候補を出す = os32-land・os32-emu-remote、文書だけの候補 = os32-land-docs、実装を頼む = os32-delegate。
- 設計 = os32-design-rally、台帳の行 = os32-ledger、実機の確かめ = os32-realhw-check、定期の確認 = os32-pm-tick。
- ユーザーが決めた = os32-decision-fold、触った検査 = os32-touched-checks、CI を読む = os32-ci-read。
- 実機の更新 = os32-realhw-update、NP21/W を叩く = run-os32、票のアーカイブ = os32-archive、設計を畳む = os32-design-fold、CI の所要 = os32-ci-inventory。

## 10. os32powerpc (substream の PM) の読み替え
- ビルドを伴う依頼は 1 本 (U89)。NP21/W・実機は触らず、要る項目は PR に書いて os32pm へ。main への取り込みを待たず枝に続きを積み、載せ直しは PR の直前の 1 回だけ。PR は「1 つの事ができる」大きさ (U129)。
- 手元は 5 構成 (core・link・link-sh・powermac・neg1) を組む事と週次専用でない触った検査まで。週次は `--weekly-rows` を PR に付ける。
- 渡すのは main の上の一直線の枝の PR まで。候補の組み立て・pc98emu への依頼・取り込みは os32pm。
