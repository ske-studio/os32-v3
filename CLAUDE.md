# CLAUDE.md — AI コーディングアシスタント向けガイダンス

指示と参照の入口。更新先は [docs/INDEX.md](docs/INDEX.md) を参照。

## 体制

正典は [ROLES §0](docs/tasks/agents/ROLES.md)。
3 役: PM (分解・統合・受入・権限)、実装者 (worktree 隔離)、独立レビュアー (読み取りだけ、書き手と別のモデル)。
**OS32 はシングルタスク (前景 1 本・協調切替)** — 設計・レビュー・実装・検査のどの段でも、シングルタスクで要らない機能 (並行・横取り・飢餓・悪意の相手・現実に起きない番号の一周) を入れない。予算が足りない時は棚卸しし、観測は kdebug へ ([POLICY_DEV](docs/POLICY_DEV.md) §10 の 3 行)。
**前の版との互換は考えない** (U152) — 利用者はユーザー 1 人で、いつも全部を同じ版で組み直す。設計・レビュー・実装・検査・ユーザーへの説明のどれでも、前の版の物が動かなくなる事を欠点に数えず、聞かず、古い形の受け口や試験を作らない ([POLICY_DEV](docs/POLICY_DEV.md) §10)。
**他の機種へ移す時も UX/UI を揃える** — シェルのコマンド・表示とエラーの文言・GUI の操作は全機種で同じ。違いは下の層で吸収し、受入は利用者の入口を通して両機種で同じ手順 ([POLICY_DEV](docs/POLICY_DEV.md) §10「機種の間で UX/UI を揃える」)。
PM の推奨は基本的に承認、[D2] と実機の物理操作は個別承認。設計の往復は「Fable が起草 → Opus と sol が並列にレビュー → 別の Opus が採否 → PM が確定稿に畳む」の 1 巡 (DECISIONS U86) で、決着しない争点はユーザーへ。
承認済みスコープの中では止まらずに進め、止まるのは [D1]〜[D4] の承認・仕様の分岐・スコープ拡大・独立レビューが要る地点。
このリポジトリ os32-v3 が現行 (os32 の v2.x は戻り先、[VERSIONS](docs/decisions/VERSIONS.md) §2)。
main に入れた後に見つかった不具合は、3 段で直す時期を分ける (カーネルも同じ、[POLICY_DEV](docs/POLICY_DEV.md) §1、U151)。カーネルの機能は整数演算が第一で、浮動小数点が要るときは実装前にユーザーに確認する。装置は HAL の口の実装として作る ([POLICY_DEV](docs/POLICY_DEV.md) §1)。

実装者の完了条件と PM の取り込み・節目の検査は [ROLES §0「検査」](docs/tasks/agents/ROLES.md) に従う。実装者は触った機種の `make all` と触った検査を回し (ROLES §0「検査」、os32-delegate)、PM は取り込みの CI・受入と節目の全体の `make all` を担当する。手本がある移植は [PORT_FLOW](docs/tasks/agents/PORT_FLOW.md) に従い、宣言・コーディングの段ではビルドしない。

## Build Commands

ビルド・配備・検査の正典は [docs/08_build.md](docs/08_build.md) §8-1「ビルド手順」・§8-2「ビルドパイプライン」・§8-4「ホスト側イメージ生成ツール」(配備と「検査の 3 段」)。
`make all` / `make kernel` / `make programs` でビルドする。PowerMac は `make ARCH=ppc PLATFORM=powermac all` (`PLATFORM=powermac` だけでは組めない)。
対象の検査は `python3 -B -m tests.infra.ci run --check <id>`。取り込みは文書だけでも [ci_v2 §4・§10](docs/design/tools/ci/ci_v2.md) の関門に従う。
PM の作業のスキル: **[os32-design-rally](.claude/skills/os32-design-rally/SKILL.md)** (設計の往復)・**[os32-delegate](.claude/skills/os32-delegate/SKILL.md#2-実装の依頼の型)** (実装の依頼)・**[os32-land](.claude/skills/os32-land/SKILL.md#3-検査)** (取り込み・CI・push)・**[os32-realhw-update](.claude/skills/os32-realhw-update/SKILL.md#1-ノートへの依頼の形-この順で書く)** (実機の更新はノートのセッションに頼む)・**`run-os32`** (NP21/W のゲストを叩く)・**[os32-emu-remote](.claude/skills/os32-emu-remote/SKILL.md)** (NP21/W の受入を別の機械の pc98emu に頼む)・**[os32-ci-read](.claude/skills/os32-ci-read/SKILL.md)** (CI の結果を読む・回し直す)・**[os32-ci-inventory](.claude/skills/os32-ci-inventory/SKILL.md)** (CI の所要の参考記録)・**[os32-archive](.claude/skills/os32-archive/SKILL.md)** (票を要約してアーカイブへ)・**[os32-design-fold](.claude/skills/os32-design-fold/SKILL.md)** (追記が積み重なった設計を今のコードに合わせて畳む)・**[os32-decision-fold](.claude/skills/os32-decision-fold/SKILL.md)** (ユーザー決定を正典の一覧へ)・**[os32-touched-checks](.claude/skills/os32-touched-checks/SKILL.md)** (差分から回す登録検査を引く)・**[os32-land-docs](.claude/skills/os32-land-docs/SKILL.md)** (文書だけの候補を main へ)・**[os32-ledger](.claude/skills/os32-ledger/SKILL.md)** (持越し台帳の行を立てる・閉じる)・**[os32-realhw-check](.claude/skills/os32-realhw-check/SKILL.md)** (実機の確かめをノートに頼む)・**[os32-pm-tick](.claude/skills/os32-pm-tick/SKILL.md)** (PM の定期の確認)。
KAPI 変更後は `make clean` → `make all` ([ABI])。
`make deploy` は HostDrv、`make deploy-kernel` / `deploy-boot` は NP21/W 停止後 ([D1])。

## Project Constraints

正典: [docs/CONSTRAINTS.md](docs/CONSTRAINTS.md)。

- **[C1]** 内部は GNU11、公開 SDK ヘッダは C89/GNU89、SQLite は GNU89。暗黙の宣言・int、VLA 等を禁止。
- **[C2]** カーネルの文字列操作は `sys/kern/kstring.h` を使う。
- **[C4]** 番地・サイズ・パスは定数の 3 層管理に従う。
- **[C5]** 物理番地とポインタの変換は `P2V` / `V2P` 等に集約する。
- **[ABI]** `sdk/kapi.json` を正とし、版上げ・clean ビルドを行う (足すだけなら末尾へ。並べ替え・削除は ABI の世代も上げる)。ラッパーは生成する。
- **[HW1]** EGC / GRCG / GDC の描画コマンドを使わず HAL を通す。
- **[HW2]** DMA バッファは 64KB 境界をまたがない。
- **[HW3]** 新しいハードウェアはメーカー資料と BSD/MIT 実装を参照し、GPL を写さず、禁止されたリバースエンジニアリングをしない。
- **[L1]** GPL / LGPL の物はカーネル・部品・`/sys` の共有ライブラリ・KAPI/SDK に入れず、KAPI だけでやり取りする別リポジトリのユーザーランドのアプリにする。
- **[V1]** HostDrv の配備だけでは検証にならない。
- **[V3]** リモート実行の curl タイムアウトは最低 15 秒、長時間は 60 秒以上。
- **[V4]** 失敗・手順飛ばし・未確認をそのまま報告する。
- **[D1]** NP21/W を停止してから NHD に配備する。
- **[D2]** 不可逆な操作は事前に承認を得る。NHD 配備・再作成、ini の一時変更、エミュレータ試験の承認済み範囲は正典 [D1]/[D2] を参照する。
- **[D3]** 秘密情報の内容を出力しない。
- **[D4]** `docs/archive/` はユーザーの指示があるときだけ参照し、作業の根拠にしない。

## 触る前に読む 1 か所

| 何をするか | 読む場所 |
|---|---|
| 知らないサブシステムに触る | [`docs/WORK_GUIDE.md`](docs/WORK_GUIDE.md) (作業別の入口)・[`docs/DEVELOPMENT.md`](docs/DEVELOPMENT.md) §2 (ファイル地図) |
| **落とし穴を先に知る** (検証・配備 / 実機と NP21/W の差 / カーネル・FS / GUI・入力) | [`docs/POLICY_DEBUG.md`](docs/POLICY_DEBUG.md) §4 冒頭の「領域別の早見」 |
| 番地・帯域 | [`docs/02_memory.md`](docs/02_memory.md) §2-1 (説明の正典。地図は `make docs-gen` → `build/out/MEMMAP.md`、定義は `sys/include/memmap.h`、PC-98 の起動の番地は `sys/platform/pc98/platform_boot_layout.h`) |
| ビルド・配備・検証を選ぶ | [`docs/08_build.md`](docs/08_build.md) §8-4 |
| KAPI の追加・変更 | スキル **[os32-kapi-add](.claude/skills/os32-kapi-add/SKILL.md)**、[`docs/KAPI_SPEC.md`](docs/KAPI_SPEC.md) §3-1 ([ABI]) |
| 共通・CPU・機種・装置の境目に触る (層の検査、機種のヘッダ、ソースの移動) | スキル **[os32-arch-sep](.claude/skills/os32-arch-sep/SKILL.md)**、[`docs/design/tools/check_layers.md`](docs/design/tools/check_layers.md) §8 |
| 検査を足す・試験の固定を直す・変異の目印 | スキル **[os32-test-basis](.claude/skills/os32-test-basis/SKILL.md)**、[`docs/POLICY_DEV.md`](docs/POLICY_DEV.md) §6 |
| エミュレータ上の障害 / ini の変更 | スキル **`run-os32`** / **`os32-emu-config`** (ini は PM だけ) |
| 実行モデル (CPL=3、資源回収) / 描画 | [`docs/09_exec.md`](docs/09_exec.md) / [`docs/05_drivers.md`](docs/05_drivers.md) §5-5 |

**External programs** — The CRT calls `main` by name; see the [SDK application contract](sdk/README.md#アプリを書くときの約束).
In-tree programs live under `userland/`. The `apps/` and `game/` submodules are deferred under
[H-7](docs/tasks/v3/T2H_EXTERNAL_GATE.md#再開前に揃える-8-項目); rebuild after KAPI or SDK library changes once reopening is approved.

## Documentation

ソースツリーの図は [`docs/08_build.md`](docs/08_build.md) §8-3 が正典。

| Document | Content |
|---|---|
| [`docs/INDEX.md`](docs/INDEX.md) | 索引。冒頭の「情報単位ごとの正典」表が**更新先を 1 か所に決める**。§1〜§10 の技術仕様と `docs/tasks/` の領域別設計もここから辿る |
| [`docs/CONSTRAINTS.md`](docs/CONSTRAINTS.md) | 制約規則の正典 ([C1]〜[D4] の理由と詳細) |
| [`docs/WORK_GUIDE.md`](docs/WORK_GUIDE.md) / [`docs/DEVELOPMENT.md`](docs/DEVELOPMENT.md) | 作業別の入口 (索引) / ファイル地図 (§2) — 未知のサブシステムはここから |
| [`docs/KAPI_SPEC.md`](docs/KAPI_SPEC.md) | KernelAPI 仕様と追加手順 (§3-1) |
| [`docs/POLICY_DEV.md`](docs/POLICY_DEV.md) / [`POLICY_DEBUG.md`](docs/POLICY_DEBUG.md) | 開発規約 / デバッグ (反映確認 §2、教訓集 §4、道具箱 §5) |
| [`docs/ROADMAP.md`](docs/ROADMAP.md) | リリース計画 (v1.x GUI シェル〜) |
| `docs/hw/` | PC-9800 ハード資料のミラー (`tools/sync_hwdocs.sh`)。**著作権物・gitignore・コミット禁止**。Bible と矛盾したら UNDOCUMENTED を採る |
| `~/np21w-src/docs/` (WSL 側のフォーク) | NP21/W ai-debug フォーク。WSL 側が正で、`make build && make deploy` で Windows にミラーされる |
