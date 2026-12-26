# 新しい検査の登録と結果

> 状態: P1-5 確定 (2026-11-26、sol 確定可)。

候補 SHA の手書き登録 `tests/registry.toml` と生成表 `tests/registry.config_sources.toml` を合わせて正本とする。TOML は標準の tomllib でコードを実行せずに表と配列を読める。1 契約が 1 個の `[[check]]` に対応し、本体のパスは所属と ID から決まる。本体の配置は tests_v2.md「本体と入力の置き場」に従う。

## 仕様 §8 の 13 項

| 項 | 欄 | 書く値・読み方 |
|---|---|---|
| 1 検査 ID | id | 全登録で一意の英小文字・数字・アンダースコア |
| 2 仕様 ID と期待の出所 | spec | 現行文書のパスと節見出しの組。節が仕様 ID を兼ねる |
| 3 所属 | subsystem | tests 下の担当ディレクトリ名 |
| 4 分類 | level | L0 静的、L1 ビルド・成果物、L2 実関数、L3 結合、L4 システム、L5 実機、M 検査品質。実行順とは独立 |
| 5 対象ソース | sources | 製品パス又は Make ターゲットとその入力。make: の後は Make の目標名。依存不明時は全件へ広げる |
| 6 実行環境 | environment | 実行器が用意するツール・バックエンドの組の名前 |
| 7 対応 arch | arch | 対象 CPU と、その CPU で実行する構成名の配列。各要素が計画の 1 行 |
| 8 前提生成物 | needs | 入力に必要な生成物名の配列。空配列は前提なし |
| 9 合否条件 | expect | 観測する結果と合格条件 |
| 10 限界 | limits | この観測で保証できない範囲 |
| 11 必須の関門 | gates | push・main のうち要求する関門。空配列は `run --check <id>` で名指しする時だけ実行し、週次・全件にも含めない。指定内は常時対象を既定とし、条件付きならここに適用条件も宣言 |
| 12 所要 | seconds | 実行器が各結果に書く実測秒。所要の予想値は不要 |
| 13 変異 | mutations | 1 個以上の宣言。ID は全登録で一意。適用構成・操作対象・操作の時点と内容・検出すべき失敗を指定 |
| 選択用の必須欄 | class | 下表の名前を 1 つ。level・subsystem とは独立 |

分類は各登録にだけ書く。指定の 4 分類は対象パスを最低 1 つ `sources` に含める。照合の正確な範囲は `tests/support/registry.py` の `class_owns`、選択は [ci_v2 §10](../ci/ci_v2.md) に従う。

| 分類 | 検査の対象 |
|---|---|
| kernel | カーネル、KAPI と生成物、公開ヘッダ |
| boot | 起動・媒体・導入 |
| fdcmd | フロッピー収録のコマンド |
| util | その他のユーティリティ |
| shell | シェルと組み込み命令 |
| devtool | ビルド・構造・文書・検査基盤・開発用の道具 |
| gui | userland の gshell・rust・端末ライブラリ、SDK の os32api/src |
| lib | userland/lib と SDK の残り |
| device | 装置、画面・音・入力の HAL、描画、IME・KKC、OPNA |
| app | 診断・見本、機種別アプリ (sh を除く)、mucom |

任意欄 `parallel_mutations = true` は、環境が `python` または `python-yaml` で arch が host のみの行に変異の並列実行を許す。週次専用の静的検査 `infra/link_layers` (linux-cross) に限り、`parallel_mutations = "powermac"` で ppc の powermac 構成だけを並列にできる。他の構成と欄を省略した行は直列で回す。

### PowerPC の構成別重み（ppc_seconds）

x86 の構成には任意の `x86_seconds` 表を付け、以下と同じ測定方法を使う。PowerPC の構成には任意の `ppc_seconds` 表を付ける。未計測の構成は値を省き。

1. hosted の `restructure-build` で conclusion が `success` の run を選ぶ。[workflow の collect ジョブ](../../../../.github/workflows/restructure-build.yml) は `if: always()` で失敗時も成果物を保存する。成功した attempt N の成果物 `summary-<N>` の `summary.json` だけを使い、`identity.attempt` が N に一致し、`identity.mutate` が true、`rc` が 0 で、対象行の全必須変異が RED であることを確認する。
2. 対象の `(id, config)` に一致する `rows[]` の `status` が `PASS` であることを確認する。その行の `seconds` と同じ行の `mutations` にある全変異の `seconds` を合計し、最後に切り上げた正の整数を `tests/registry.toml` の該当検査の `ppc_seconds.<構成>` に書く。run 45992489854 の attempt 1 では、`ppc_boot_clock/core` の正常 6.37 秒と変異 5.91、6.24、5.81 秒の合計は約 24.3 秒で、登録値は 25 秒になる。
3. 更新の前後で `python3 -B -m tests.infra.ci plan --full --gate push --mutate` を実行し、`(id, config)` の集合と各行の必須変異の集合が一致することを確認する。各行の束への割り当てと束ごとの登録重みを表にする。更新を入れた枝の新しい成功 run で、同じ手順で選んだ `summary.json` の `durations` にある各 `bundle-<束名>` の所要を記録する。更新前後の登録重みと実測秒を [ci_v2.md §6 全件の所要](../ci/ci_v2.md#6-全件の所要) の表に記録する。

### 構成別入力

手書き登録の最上位は `[[check]]` のみ。構成別に選ぶ ID には `config_sources = true` を指定する。省略時は sources を使う。false と登録内の配列表は受け付けない。
生成表には指定した ID ごとに同名の表を置き、arch の全構成をキーに追跡相対パスの配列を持たせる。両ファイルを必須とし、ID の過不足や不正な構成・パスは計画前に拒否する。
更新方法は [CI 設計](../ci/ci_v2.md#構成別入力の更新) に従う。

## 本体と登録の双方向照合

候補版の追跡集合から、検査の書き方で定めた所属直下の `<id>.py` を本体として列挙する。ID は上表の語彙に従う。支援・fixture は support 配下、パッケージ初期化は __init__.py とする。infra に同居する実行入口と実行器自身の単体試験は基盤として役割とパスを明示し、その範囲だけ本体集合から除く。登録にないという理由だけで支援と見なさない。データや他言語の fixture を本体と数えない。

本体と登録の (subsystem, id) は一対一に一致すること。未登録の本体、実体のない登録、重複 ID・重複した組を区別し、ID・所属・該当パスを報告する。各 spec は候補版に追跡された現行の正典と、その本文に一意に存在する節見出しを指す。欠落・重複・履歴の棚への参照は失敗とする。

手元・CI の共通入口は計画を作る前にこの照合を必ず呼ぶ。照合の起動は検査自身の登録行に依存しない。変異では正常対照を通した後、隔離木で登録だけを削り、同じ入口で残った本体が未登録と診断されることを観測する。逆方向は本体だけの欠落、出所は節だけの欠落をそれぞれ独立に確かめる。

## P4 順 1 の登録

```toml
[[check]]
id = "ppc_media_build"
class = "boot"
spec = { path = "docs/design/tools/ci/ci_v2.md", section = "§0 最小 workflow と仮の関門" }
subsystem = "infra"
level = "L1"
sources = ["make:all", "make:iso"]
environment = "linux-ppc-cross"
arch = { ppc = ["core", "link", "sh", "link-sh", "shell", "neg1"] }
needs = []
expect = "ビルド成功、PPCKERN.ELF と boot.iso が非空"
limits = "起動到達と再生成時の一致は別の検査"
gates = ["push", "main"]
mutations = [{ id = "ppc_core_missing_iso", config = "core", when = "after_build", remove = "build/out/ppc-kboot/boot.iso", fail = "missing boot.iso" }]
```

実行器は本体を起動する前に environment の前提を検査する。linux-ppc-cross では make・Python・媒体生成ツールと PowerPC クロスコンパイラ・binutils が実行でき、対象の newlib のヘッダと libc.a が読めることを確認する。qemu-ppc 族は PowerPC cross・QEMU・OpenBIOS ROM を要求し、qemu-ppc-net はさらに IPv4 loopback の UDP bind を要求する。束を始める前に対象構成の不足名を重複なく全て表示し、終了値 2 で止める。前提が揃って製品のコンパイル・リンクに失敗した場合や必須出力が欠けた場合は、本体が FAIL（終了値 1）を返す。make の依存は各構成の ARCH・PLATFORM・機能指定で展開する。所属・像の選択は候補版の[所有の入口](../../build/ownership.md)に従う。lint は表の必須欄・型、ID、構成と変異の参照、本体の所在、出所の実ファイルと節を確認する。例えば needs を省くと失敗し、spec.path が現行の棚に無い文書を指しても失敗する。空配列と欠落は区別する。

手元では作業木のルートで `python3 -B -m tests.infra.ci lint` と `python3 -B -m tests.infra.ci run` を実行する。run は取り込み候補の全構成を実行し、`--mutate` 付きでは合格した構成に登録の操作を加える。after_build の remove は通常ファイルを 1 つ削除、append は末尾に 1 バイト追加、replace は old が 1 回だけある場合に new に置換する。lint は、replace の old が対象に 1 回だけある事 (ビルドや検査の作る物は除く) と、CI の host で走る検査が読み込む Python の部品が標準・自前・`restructure-check-bundle.yml` の pip の行にある物だけである事も見る。各操作後は同じ verify を呼ぶ。

## 計画から集計まで

P6-1 が登録を読み、P6-2 の手元・CI 共通入口が環境・分類・arch で束を作る。workflow に名前とパスを列挙しない。候補 SHA・run ID・attempt の計画に ID・構成・必須の変異 ID を残し、collect は登録の全件と結果を照合する。通常の行は ID・構成・状態・理由・seconds・ログの所在を持つ。[CI 設計 §1〜§4](../ci/ci_v2.md)

| 状態 | 記録と関門 |
|---|---|
| PASS | 実行して期待どおり |
| FAIL | 実行して期待に違反。必須なら赤 |
| ERROR | ツール不足・基盤異常・別 SHA の行など。赤、終了値 2 |
| NOT_RUN | 必要なのに結果が欠けた ID・構成を集計側で補い、赤 |
| NOT_APPLICABLE | 登録の対象条件から外れた理由を記録 |
| DEFERRED | 承認済み延期台帳 ID と今回の取り込み条件を記録し、条件を満たす場合だけ許す |
| REUSED | 対象コミット・検査条件・環境・必要生成物・元の実行結果（直接の PASS）の一致を確認できる場合だけ。当面は使用せず、適用対象は毎回実行する（U11）。再利用の採否は A6 |

SKIP は出さない。変異は通常の PASS を確かめた後、登録から M として別に計画する。操作が指定対象に一意に作用し、狙った FAIL と診断が得られた時だけ検出に数える。例の欠落時には本体が missing boot.iso を出す。正常対照の失敗、操作不能、環境 ERROR は検出に数えない。検査ごとに宣言数・実行数・検出数・変異秒を別集計し、必須変異の欠け・未検出は赤。通常のみと変異込みの回の所要を区別する。main 候補も変更の影響から検査を選び、適用する必須変異を計画する。週次の全件は pc98emu の機械で日曜の深夜に自動実行し（U63）、手動は workflow_dispatch で全件を照合する（CI 設計 §10）。

## 成果物を取得するとき

成果物状態は登録欄に足さず、取得時に manifest（候補 SHA・構成・配布 run/attempt・artifact ID・sha256）、同じ SHA の全件集計、受入記録から導く。BUILT は生成済みで調査に取得可。VERIFIED は候補の指定 run の最新 attempt とその全件集計が成功し、取り込みに使える。ACCEPTED は対象 SHA・媒体 sha256 に結び付いた必要なゲスト・実機受入が完了したもの。受入だけで必須 CI を通過した扱いにはしない。文書だけの候補は文書検査を集計し、空の boots で受け入れる。[CI 設計 §5・§8](../ci/ci_v2.md)

## 実行と証拠の取得

`python3 -B -m tests.infra.ci run --output DIR` は通常の全件、`--mutate`
は変異込み。plan.json・構成別ログ・bundle JSON・summary.json を DIR に保存する。
CI は同じ入口の plan から CPU の束を引き、run に `--bundle` と
`--plan-file` を渡す。collect は候補の登録から計画を再計算し、各結果と照合する。
統合枝 wt/int-* と main は main 関門、途中の枝は push 関門。計画には登録が読むソースと入力の所有を載せる。変更範囲の判定は CI 設計 §10 に従い、判定できない変更は全件を実行する。
任意欄 weekly_only は、その登録の構成のうち週次・手動の回（関門 weekly）だけで回す構成名の配列（U51・12-02 のユーザー決定）。push と main の候補の計画からは束・ジョブ・行ごと外れ、weekly では gates の main と同じに扱って全件を回す。
任意欄 deferred は ledger（現行の持越し台帳の行 ID）・config・gates を持つ。
この組を承認した登録だけが当該関門で DEFERRED になる。config は構成名または同じ台帳 ID が対象とする構成名の配列。対象構成の変異は延期し、それ以外の構成の変異を実行する。
