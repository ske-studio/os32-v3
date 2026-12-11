# restructure-build の所要の短縮と一過性の失敗への備え（設計票）

> 状態: **確定 (2026-12-11、sol 照合 4 回、ユーザー決定で 4 回目)** — 起草 fable。照合ごとの変更は §13〜§16
> 上位: [ci_v2](ci_v2.md) (結果と取り込み判定の正典)・[POLICY_CI](../../../POLICY_CI.md) (G13・G14)

全件の run が 73 分かかり、1 ジョブの一過性の失敗 (HTTP 429・ランナー喪失) で全体を回し直している。
この票は、検査の集合と検出力を変えずに、所要を 20 分以内にし、落ちたジョブだけを回し直せるようにする段を決める。

## 0. ユーザー決定と範囲

| 日付 | ユーザーの言葉 | この票での扱い |
|---|---|---|
| 2026-12-11 | 「OK」(PM の提案 ② 429 の恒久の直し・③ 落ちたジョブだけの回し直しを安くする、を設計の往復に出す) | 段 A・段 B |
| 2026-12-11 | 「とりあえず、案1.2.3を承認」 | 案 1 = 段 C、案 2 = 段 D、案 3 = 段 F (別の票にせず、この票の後ろの段) |
| 2026-12-11 | 「案五は不採用」 | 案 5 (gfx2_packed_core の変異を週次へ) は採らない。この票に入れない |
| 2026-12-11 | 「4 回目で直して確定 (推奨)」 | 設計の照合の往復を 1 回足す (3 回 → 4 回)。r3 の指摘を直した r4 で確定する (§15) |
| 2026-12-11 | 「案六保留」 | 案 6 は (a) 候補で通った SHA の main の run の使い回し・(b) main だけ cancel-in-progress を外す、とも保留。この票に入れない |

案の番号は 2026-12-11 の所要の報告 (fable、リポジトリの外の PM の作業場所に保存) の物。要る数字は §2 に写した。
案 4 (gfx2_packed_core を場合の組で別の ID に分ける) はこの票の段に入れない。C-1 の後に 500 秒を越えた時に、計測を添えて PM へ返す (§5.6、§11 P-2)。

段は 5 つ: **A** (429)・**B** (落ちたジョブだけの回し直し)・**C** (案 1)・**D** (案 2)・**F** (案 3)。E は欠番 (案 6(b) を外した)。
- 2026-12-11「CI の作業を別の流れに」— この票の段は本線とは別の流れで、本線の PM が起こした CI の機能 PM が進める。main への取り込みは本線の PM (分担は [ROLES](../../../tasks/agents/ROLES.md) §0 の「CI の流れ」)。

## 1. 完了の基準

次の表の値が全部測れた時に終わり。今の値は run 48659350859 (wt/int-d3-a 9a414bfc8、全件 108 行・変異 869 本、成功) から。

| # | 測る物 | 今 | 終わりの値 | 測り方 | 満たす段 |
|---|---|---:|---:|---|---|
| K1 | 全件の成功 run の所要 (run の作成 → collect の完了、待ちを含む) | 73.0 分 (1 本) | 途中の値: C・D の後の全件の成功 run 1 本が 40 分以内。終わりの値: F-2 が main に入った後の `wt/int-*` の push の run のうち、適格な物 (全候補が選ばれ、試行 1 で成功) を古い順に連続で 5 本取った**中央値が 20 分以内** (ci_v2 §6 の「統合 push」と同じ標本。main の run と適格でない run は数えず、選び直しもしない) | `gh run view` の createdAt と collect の completedAt。5 本の run の番号と値を ci_v2 §6 に残す | C・D・F |
| K2 | 束の実測の最大 (summary の `durations`) | 4,070 秒 (x86-checks-1)、host 2,033 秒 | どの束も **900 秒以内** | summary-N の `durations` | C・D (x86)、F (host) |
| K3a | 重みの警告のうち host の束を除く物 (§6.2 の 3 種) | 3 倍超 8 行・未計測 13 行 (x86 9、ppc 4)・900 秒超 3 束 | **0 件** | collect の出力と summary の `weight_warnings` | D |
| K3b | 重みの警告の全部 (host の束の 900 秒超を含む) | 上に host の 1 束を足した数 | **0 件** | 同上 | F-2 |
| K4 | 1 つの行列 (checks-x86・checks-ppc のそれぞれ) の中で同時に動く枝の最大 | 15 (checks-x86) | **8 以下** (8 は暫定値。§7.2) | `gh run view --json jobs` の startedAt と completedAt の重なり | A |
| K5 | 1 ジョブだけ落ちた run の回し直し | run 全体 (73 分) と媒体の起動のやり直し | 落ちたジョブと collect だけが回り、land_gate が ACCEPTED を出し、作り直していない媒体の起動記録がそのまま通る実演 **1 回** | §8.7 の実演 | B |
| K6 | 検査の集合と検出力 | 108 行・869 本、全部 RED | 各段の前後で `plan --full --gate main --mutate` の (id, config) と必須変異の集合が同じ (この票が足す変異の分だけ増える。§10)、全部 RED | plan.json の比較と summary | 全段 |

ci_v2 §6 の目標 (全件成功の統合 push の中央値 30 分以内) は、K1 の終わりの値 (5 本の中央値) で満たした事にする。

## 2. 今の実測

### 2.1 所要を決めている物

| 検査 | 束 | 正常 秒 | 変異 本 | 変異 秒 | 計 秒 | 登録の x86_seconds |
|---|---|---:|---:|---:|---:|---:|
| gfx2_packed_core | x86-checks-1 | 80 | 46 | 3,669 | 3,749 | 45 |
| collection_contract | host | 108 | 40 | 1,824 | 1,932 | (host は重み無し) |
| gfx2_session_switch | x86-checks-5 | 32 | 29 | 914 | 946 | 25 |
| gfx2_pc98_bind | x86-checks-2 | 53 | 25 | 427 | 479 | 12 |
| gfx2_draw_abi | x86-checks-7 | 53 | 24 | 411 | 463 | 未計測 |
| gfx2_gf_display | x86-checks-3 | 45 | 18 | 303 | 348 | 55 |
| gfx2_trident_draw | x86-checks-4 | 24 | 27 | 161 | 185 | 30 |
| gfx2_cirrus_draw | x86-checks-2 | 24 | 15 | 135 | 159 | 6 |

- ジョブの所要 (同じ run): x86-checks-1 69.0 分、checks-host 34.2 分、x86 のほかの束 1〜22 分、artifacts 3.2 分、collect 0.3 分。
- x86 の 92 行の実測の和は 8,821 秒。束は 15 本で、うち 9 本は未計測の行が 1 行ずつ単独で入った束 (ジョブ約 1 分)。
- 伸びた境目は K1b-核 (7bd0d0e6d、12-08): 30 分 → 65 分。所要は「場合の数 × (変異 + 1) × 約 2 秒」で、段ごとに伸びて job の期限 150 分に近づく。

### 2.2 原因

`tests/support/gfx2_host.py` の `run_host` は、場合ごとに fixture と製品の単位を全部 `gcc` 1 回で組み直す。
gfx2_packed_core は 49 場合 × (変異 46 + 1) = 2,303 回の全組み直しを 1 コアで直列に回す。
製品の 23 単位は場合の印 `-DTEST=n` を読まないので、49 回のうち 48 回は同じ物の作り直し。
collection_contract は実行器 (`tests/infra/ci.py` の `execute`) が変異 40 本を 1 本ずつ直列に回す (1 本約 45 秒)。

### 2.3 一過性の失敗

| run | 起きた事 | 今の戻し方 |
|---|---|---|
| 48647752638 attempt 1 (main b507f230f) | x86-checks-4 の Set up job で `actions/download-artifact` の tarball の取得 (codeload.github.com) が HTTP 429 を 3 回返して失敗。checks-x86 の 15 本が同じ秒に始まった。collect は全束の success を求めるので連鎖で失敗 | run 全体の回し直し |
| 48556085177 attempt 1 | x86-checks-1 が 95 分でランナー喪失 (ログ無し) | 同上 |

`gh run rerun --failed` は使えない。成果物の名前が作った試行の番号を含み (`plan-1`)、読む側が「自分の試行の番号」で探す (`plan-2`) ので、回し直されなかった plan が見つからない (2026-12-01 から分かっている、[os32-ci-read](../../../../.claude/skills/os32-ci-read/SKILL.md))。

## 3. 前提

- **検査の集合と検出力は変えない** (G14)。検査を外す・週次へ移す・変異を減らす案はこの票に無い。重みの作り直しと検査の中の並列化は G14 が PM に任せている範囲。
- **G13**: 並列にした検査は、前後と直列 (`jobs=1`) で変異ごとの結果が一致する事、runner のメモリの上限を越えない事を確かめる。出力の順を保つ。
- **CI の検査は取り込みの関門** (G1)。警告は関門でない — 赤にしない物は §6.2 の重みの知らせだけで、PM が読む場所を決める。
- **OS32 はシングルタスク**。この票は CI の道具の票で、製品のソースには触らない。道具の側でも、起きない事 (別の run の成果物の混入・同じ木への同時の書き込みを許す仕組み) への備えを足さず、成果物が run ごとである事と木を分ける事で済ませる。
- CI と手元は同じ入口 (G7)。判定は YAML の shell に書かず `tests/infra/ci.py` に置く。CI の道具には host の試験と変異を付ける (G9)。
- 新しい関門の動きは、入れる前に赤を 1 回実演する (G12)。

## 4. 段の一覧と順

1 段は半日〜1 日。どの段も共有のヘルパか workflow か登録に触るので、候補の run は全件になる (ci_v2 §10)。
先に C を入れると、後の段の候補の run が短くなる。

| 順 | 段 | 中身 | 触るファイル | 行数の見積もり | 見込み |
|---:|---|---|---|---:|---|
| 1 | C-1 | `run_cases` を足す。gfx2_packed_core・gfx2_session_switch を載せる | `tests/support/gfx2_host.py`・検査 2 本 | +70、±45 | x86-checks-1 69 分 → 約 8 分 |
| 2 | C-2 | 残りの 7 本を載せる | 検査 7 本 | ±70 | x86 の和 8,821 → 約 3,400〜3,700 秒 |
| 3 | D | x86_seconds・ppc_seconds を実測で登録し直す。collect に重みの知らせ | `tests/registry.toml`・`tests/infra/ci.py`・`tests/infra/collection_contract.py`・ci_v2 §6・スキル 1 行 | 登録 約 60 行、+25、+25 | K1 の途中の値、K3a |
| 4 | A-1 | checks-x86 に `max-parallel: 8` | `.github/workflows/restructure-build.yml` (ジョブ 1 つ) | +1 | K4 (x86) |
| 5 | A-2 | checks-ppc に `max-parallel: 8` (A-1 が main の CI を通った後の別のコミット) | 同上 (ジョブ 1 つ) | +1 | K4 (ppc) |
| 6 | B-0 | GitHub の回し直しの動きを使い捨ての枝で観測 (main に入れない) | (無し) | 0 | §8.2 の 10 項の記録 |
| 7 | B-1a | 実行器が作った試行を読めるようにする (workflow は触らない。新しい引数が無ければ今の動き) | `tests/infra/ci.py`・`tests/support/media.py`・`tests/infra/collection_contract.py`・登録 | +90、±8、+90、変異 +5 | 普通の run が今と同じ |
| 8 | B-1b | 束の workflow の checks ジョブ: plan と PowerPC の像を全部の試行から取る | `.github/workflows/restructure-check-bundle.yml` (ジョブ 1 つ) | ±10 | 普通の run が今と同じ |
| 9 | B-1c | collect ジョブ: plan と束の結果を全部の試行から取り、ジョブと成果物の一覧を実行器に渡す | `.github/workflows/restructure-build.yml` (ジョブ 1 つ) | ±12 | `--failed` で collect が緑 |
| 10 | B-2 | land_gate・ci_fetch が作った試行の媒体を受ける。文書とスキル。実演 | `tools/ci/land_gate.py`・`tools/ci_fetch.sh`・`tests/infra/landing_evidence.py`・登録・ci_v2・スキル 3 本 | ±30、±15、±50、変異 +2、文書 ±20 | K5 |
| 11 | F-1 | 実行器の変異の段を「木ごとの働き手」に組み替える (印のある行だけ並列)。登録の印 | `tests/infra/ci.py`・`tests/support/registry.py`・`tests/infra/collection_contract.py`・`tests/infra/registry_fields.py`・登録・registry_v2 | ±70、+6、+70、+10、変異 +5 | 印の行は 0 本のまま、前後で結果が同じ |
| 12 | F-2 | collection_contract に印を付ける | `tests/registry.toml`・ci_v2 §6 | +1、記録 | checks-host 34 分 → 約 11 分、K2・K3b・K1 |

縛る順は 3 つだけ: D は C の後、B-0 → B-1a → B-1b → B-1c → B-2、F-2 は F-1 の後。A-1・A-2 は独立で、どこに入れてもよい (1 行ずつなので、429 がまた出たら先に入れる)。

workflow に触る段は、POLICY_CI の R5 (1 コミットで替えるのは 1 つの workflow の 1 つのジョブまで。各コミットは main の CI を 1 回通してから次へ) に合わせて A-1・A-2・B-1b・B-1c の 4 コミットに分けた。どのコミットの後も、回し直しの無い普通の run は通る (B-1a の後は workflow が古い引数のまま、B-1b の後は束が `plan-1` を拾い collect は今のまま)。部分の回し直しが通るのは B-1c の後。

## 5. 段 C — 製品の単位を 1 回だけ組み、場合を並列に回す（案 1）

### 5.1 対象の検査

同じ fixture を、場合の印だけ変えて 2 回以上組む検査 9 本。
手元の計測は main 0695fa0ac の写し、gcc 15.2、16 コアの機械。「今」は今の `run_host`、後の 2 列は §5.2 の形の試作 (verify 1 回分)。

| 検査 | 場合 | 製品の単位 | 場合の印 | 今 秒 | jobs=1 秒 | jobs=4 秒 | 製品の組み 今 → 後 |
|---|---:|---:|---|---:|---:|---:|---|
| gfx2_packed_core | 49 | 23 | `TEST` | 88.0 | 26.6 | 8.1 | 1,127 → 23 |
| gfx2_session_switch | 22 | 15〜16 | `CASE`・`OF_FIXTURE`・`GFX2_PROVIDER_BODY`・`PARENT_ORIGIN`・`PARENT_HEIGHT` | 30.0 | 12.5 | 4.0 | 331 → 31 |
| gfx2_pc98_bind | 11 | 66 | `PARENT_CASE` | 38.2 | 6.9 | 2.2 | 726 → 66 |
| gfx2_gf_display | 13 | 66 | `RECOVERY` | 48.1 | 10.5 | 3.6 | 858 → 66 |
| gfx2_trident_draw | 5 | 87 | `TRI_DIRECT`・`TRI_PARENT_CASE` | 23.8 | 7.3 | 2.5 | 435 → 87 |
| gfx2_cirrus_draw | 5 | 65 | `CIRRUS_CASE` | 17.1 | 5.0 | 1.7 | 325 → 65 |
| gfx2_gf_route | 5 | 90 | `ROUTE_CASE` | 22.9 | 6.1 | 2.1 | 450 → 90 |
| gfx2_pc98_window | 2 | 62 | `WINDOW_TRIP` | 6.5 | 3.7 | 1.2 | 124 → 62 |
| gfx2_gf_preflight | 2 | 66 + 差し替え 1 | `REGISTERED` | 7.7 | 4.7 | 1.8 | 132 → 67 |

- 試作では 9 本とも全部の場合が終了コード 0 で、**実行ファイルは今の組み方とバイト単位で同じ** (場合ごとに sha256 を比べた)。
- gfx2_session_switch の製品の組は 3 つになる: 通常 (15 単位)・OF (`-include` が 2 つ付く 4 場合、同じ 15 単位を別の鍵で組む)・場合 36 (`palette_state.c` が 1 つ増える)。15 + 15 + 1 = 31。
- 報告の「11 本」は数え直して 9 本。`run_host` を 2 回以上呼ぶ検査はほかに pc98_present_measure・gfx_measure・gfx_provider_boundary があるが、fixture が呼び出しごとに違うか、場合ごとの定義 (`KDEBUG_MEASURE`・`GFX_MEASURE_DIAG`) を製品の単位が読むので、載せない。
- `run_host` を 1 回だけ呼ぶ残りの約 130 本は変えない (`run_host`・`host_check` はそのまま残す)。

### 5.2 helper の形 (境目)

`tests/support/gfx2_host.py` に足す。場合を「製品の単位・共通の引数・場合の印」の 3 つに分けて受け取る。

```python
def run_cases(fixture, cases, *, gc_sections=False, jobs=None):
    """cases と同じ順で、場合ごとの結果を返す。
    cases: [(sources, cflags, marks), ...]
      sources  製品の単位。今 run_host に渡している並びのまま
      cflags   製品の単位と fixture の両方に渡す引数。製品の目的ファイルの鍵に入る
      marks    fixture だけに渡す場合の印。-DNAME か -DNAME=値 だけを受ける
    結果: Result(kind, code, output)。kind は "exit" (probe の終了コード)・
          "build" (gcc の終了コード)・"timeout"。output は gcc と probe の出力"""

def settle(result, observations):
    """1 場合の結果を今の run_host と同じ形で確定する。output を出し、
    "build" は CalledProcessError、"timeout" は TimeoutExpired、
    0 でない終了コードは SystemExit(f"FAIL {理由}") を上げる"""
```

中の手順:

1. 一時ディレクトリを 1 つ作る (verify の呼び出しごと。変異をまたいで目的ファイルを使い回さない)。
2. 全部の場合の `marks` から名前を集め、`#pragma GCC poison NAME …` を 1 行ずつ書いた `marks.h` を作る。
3. 製品の単位を、鍵 `(単位のパス, cflags の並び)` ごとに 1 回だけ組む。引数は今の `run_host` の並び (固定の引数 → gc の引数 → `cflags` → `-I` の並び) で、`cflags` の前に `-include marks.h` を置き、末尾を `-c 単位 -o u<鍵の番号>.o` にする。`marks.h` は `cflags` の中のどの `-include` より前、つまり最初の強制 include になる。`marks` は渡さない。
4. 場合ごとに、fixture を `cflags + marks` で `-c` して `f<場合の番号>.o` を作り、リンクして `probe<場合の番号>` を作り、`qemu-i386` で実行する (期限は今と同じ 30 秒)。リンクの引数は、固定の引数 → gc の引数 → `cflags` の全部 (`-Wl,--wrap=…`・`-Wl,-e,…` を含め、組む時と同じ並びのまま) → `f<n>.o` → 製品の目的ファイル (その場合の `sources` の順) → `-o probe<n>`。今の 1 回の `gcc` が中で作る並び (fixture が先、製品が `sources` の順) と同じ。
5. 一時の名前は全部 helper の一時ディレクトリの下に置き、場合の番号と鍵の番号で分ける (場合どうし・単位どうしで同じ名前を書かない)。
6. 3 と 4 を `ThreadPoolExecutor` で回す。gcc (製品の単位・fixture・リンク) と probe の stdout・stderr は手順ごとに貯め、途中で例外は上げない。結果は `cases` の順のリストで返す。
7. `settle` は 1 場合について、fixture の組みの出力 → その場合が使う製品の単位の出力 (`sources` の順) → リンクの出力 → probe の出力、の順で出してから、この順で最初に失敗した手順の例外を上げる (組みとリンクは `CalledProcessError`、期限は `TimeoutExpired`、0 でない終了コードは `SystemExit`)。今の 1 回の `gcc` はコマンド行の順 (fixture → `sources`) に組み、どれかが失敗しても残りを組んでからリンクをやめる (gcc 15.2 で確かめた) ので、組みの失敗の時も、失敗していない単位の診断を含めて同じ順になる。1 つの手順の中は stdout の分 → stderr の分の順に出す。親の出力が合流している時に今の `run_host` と順が同じなのは、どの手順も stderr に書いた後で stdout に書かない間 (今の 9 本は満たす。§17 S-1)。

検査の側はループを今のまま残し、`run_host(...)` の呼び出しを結果の `settle(...)` に置き換える。

```python
# tests/gfx/gfx2_packed_core.py の verify (後)
cases = [(UNITS, FLAGS, [f"-DTEST={n}"]) for n in range(1, 50)]
failures = []
for n, result in zip(range(1, 50), run_cases("gfx2_packed_core", cases, gc_sections=True)):
    try:
        settle(result, {1: reason(n)})
    except SystemExit as exc:
        failures.append(f"case {n} {exc}")
if failures:
    raise SystemExit("\n".join(failures))
```

- **出力の順と止まり方**は検査の側のループが決めるので今と同じ。全部の場合を集める検査 (packed_core・session_switch)、最初の失敗で止まる検査 (gf_display・gf_route・trident_draw・pc98_window・gf_preflight)、条件付きで止まる検査 (cirrus_draw は「Cirrus init failure」以外で打ち切る、pc98_bind は 10 → (0, 4) を集める → 残りは最初で止まる) の 3 通りがそのまま残る。止まった後ろの場合の結果は捨てる (回した分が無駄になるのは失敗の時だけ)。
- 場合は今も「場合ごとに新しいプロセス」で独立なので、先に全部回しても結果は変わらない。
- gfx2_session_switch の `provider.inc` は、verify の頭で一時ディレクトリに 1 回作り、OF の 4 場合で共用する (今は場合ごとに作り直している。中身は同じ)。`-include gfx_hal.h` と `-include …/platform_display_fallback.h` は `cflags` に置く (製品の鍵が分かれる)。

### 5.3 製品の単位が場合の印を読まない事の確かめ

`marks` を製品の単位に渡さなくなるので、製品の単位が印を読んでいたら試験の中身が変わる。これを helper が毎回の組みで止める。

- 製品の単位は、最初の強制 include として `marks.h` を読んで組む (§5.2 の 3)。`cflags` の `-include` (例: `gfx2_pc98_base.inc`) の中で印を読んでも止まる。`#pragma GCC poison` は、それより後でその名前が `#if NAME == 3`・`#ifdef NAME`・`#if defined(NAME)`・本文の式のどこに出ても「attempt to use poisoned」のコンパイルエラーにする (gcc 15.2 で 4 通りとも確かめた)。
- エラーは "build" の結果になり、`settle` が今のコンパイル失敗と同じ形で上げる。正常の検査は FAIL、変異は UNDETECTED で赤になる。緑のまま中身が変わる道は無い。
- 余分な費用は無い (別に前処理を回さない)。`-include marks.h` を足しても目的ファイルは変わらない (§5.1 の実行ファイルの一致で確かめた)。
- `gcc -E -dU` の比較は採らない。印を定義しないで回すと `#if NAME == 3` を拾えず (確かめた)、定義して回すと場合の数だけ前処理が要る。
- 印にできるのは、製品の単位が読まない `-D` だけ。読む定義 (pc98_present_measure の `KDEBUG_MEASURE` のような物) は `cflags` に置く。その時は場合ごとに製品を組むので、今と同じ結果で速くならないだけ。
- `marks` に `-D` 以外 (`-include`・`-Wl,`・`-I`) が来たら helper が ValueError で止める。
- poison は、poison より前に定義されたマクロの展開に出る名前を止めない (GCC の仕様)。コマンド行の `-D` と `-imacros` は強制 include より前に効くので、helper が `cflags` を見て、`-D名前=値` の値に印の名前が字句として入っている時と、`-imacros` がある時は ValueError で止める (今の 9 本にはどちらも無い)。
- それでも残る読み方は、受入の「場合ごとの実行ファイルが変更前と同じ」の比較で出る (§5.5。印を読む単位があれば、印を渡さない新しい組み方で実行ファイルが変わる)。この比較は載せる検査ごとに必ず残す。

### 5.4 並列の数

`jobs` は正の整数。既定は環境変数 `OS32_CHECK_JOBS`、無ければ CPU の数 (`len(os.sched_getaffinity(0))`)。実際に使う数は `min(jobs, 8, 場合の数)`。0・負の数・整数でない値は ValueError で止める。

- GitHub の hosted runner (公開リポジトリの ubuntu-24.04) は 4 vCPU・16 GB なので、CI では 4。束のジョブは検査を 1 本ずつ直列に回すので、ほかの検査と CPU を取り合わない。
- 上限 8 は手元の機械のメモリのため。メモリは、検査のプロセスとその子 (gcc・ld・qemu-i386) を合わせた山で測る (`/usr/bin/time -v` の最大常駐は 1 プロセスの値なので使わない)。C-1 の候補の枝に、束のジョブの最後でそのジョブの cgroup v2 の `memory.peak` を出す一時の手順を足し、**合否はこの値が 8 GB (runner の 16 GB の半分) 以内**である事で決める。1 秒ごとに `ps` で取るプロセス群の RSS の和は短い山を落とすので参考の値にとどめ、合否に使わない。`memory.peak` が読めない runner では合否を出さず、参考の値を添えて PM へ返す。一時の手順は main に入れない。
- `OS32_CHECK_JOBS=1` が G13 の直列の比較。実行器は環境変数をそのまま検査に渡す。

### 5.5 受入・変異・戻し方

| 項目 | 中身 |
|---|---|
| 受入 (手元、段ごと) | 載せた検査ごとに `python3 -B -m tests.infra.ci run --check <id> --mutate` を、変更前・`OS32_CHECK_JOBS=1`・既定の 3 通りで回し、正常が PASS、**変異ごとの結果が 3 通りで全部 RED** で一致する事。組みを失敗させた時 (fixture に誤りを 1 つ、製品の単位に誤りを 1 つ、の 2 通り) に、gcc の診断の本文 (一時のパスを除く)・その順・検査の終了コードが変更前と同じ事。最後の 1 行 (`tests/support/media.py` の `main` が出す `CalledProcessError` の文字列) は一時のパスと gcc の引数の並びを含み、同じ形の再実行どうしでも一致しないので比べない。新しい形ではこの行のコマンドが「失敗した手順 1 つのコマンド」になる。載せる検査の変異の `fail` の文言にコマンドの表記を目印にする物が無い事を、検査ごとに登録で確かめる。場合ごとの実行ファイルの sha256 が変更前と同じ事 (使い捨てのスクリプトで比べ、報告に載せる。木には入れない) |
| 受入 (run) | C-1 の候補 run: x86-checks-1 の `durations` が 4,070 → 900 秒以内、gfx2_packed_core の正常 + 変異が 3,749 → 500 秒以内 (越えたら §11 P-2)、全行 PASS・全変異 RED、束のジョブのメモリの山が 8 GB 以内 (§5.4)。C-2 の候補 run: 候補で回る 6 本 (gfx2_gf_preflight は週次だけ) の和が 1,263 → 200 秒以内。C-2 の候補 run の実測は 257 秒で 200 秒を越えた (200 秒は手元 16 コアの倍率からの見込み、runner は 4 コア)。検査の集合と検出力は変わらないので PM の判断で受け入れた (2026-12-11) |
| 赤の実演 (G12) | 使い捨ての枝で (1) packed_core の場合 1 つの期待を壊す → その場合の名前で FAIL、残りの場合も報告される (2) 製品の単位 1 つに `#if TEST == 1` を足す → poisoned のエラーで FAIL。main には入れない |
| 変異 | 足さない。`gfx2_host.py` を対象にする変異は今も無く、helper の誤りは載せた 9 本の変異 181 本 (46+29+25+18+27+15+5+4+12。gfx2_gf_preflight の 12 本は週次だけ) が RED にならない事で出る |
| 触る既存の検査と固定 | `gfx2_host.py` は約 140 本の検査の入力 (共有のヘルパなので全候補が回る)。collection_contract の固定 (`verify_fixed_plans` の packed・session・bind の組) は検査の ID だけを見るので変わらない。x86_seconds は D で直す (C では触らない) |
| 戻し方 | 段のコミットを revert。`run_host` を残しているので、検査 1 本だけ戻す事もできる |

### 5.6 見込みと予備

- 手元の比 (今 → jobs=4) を CI の実測に当てると、gfx2_packed_core は 3,749 → 約 350〜450 秒、gfx2_session_switch は 946 → 約 120〜190 秒、候補で回る 8 本の和は 5,958 → 約 560〜810 秒。x86 の和は 8,821 → 約 3,400〜3,700 秒。
- hosted の 4 vCPU での並列の倍率は確かめていない (§11)。C-1 の候補 run で gfx2_packed_core が 500 秒を越えたら、行ごとの秒・jobs の値・runner の CPU の数を添えて PM へ返す。場合の組で別の ID に分けるか (案 4) は、その計測を見た別の判断で、この票の段には入れない。
- gfx2_draw_abi (463 秒、`run_host` を使わない) は 300 秒を越えたまま残る。G13 の表 (スキル os32-ci-inventory) に「並列にしていない・理由」を残すのは D の記録で行う。

## 6. 段 D — 重みの登録し直しと知らせ（案 2）

C-2 が main に入った後の、最初の全件の成功 run の summary を標本にする。

### 6.1 登録し直し

手順は [registry_v2「PowerPC の構成別重み」](../checks/registry_v2.md#powerpc-の構成別重みppc_seconds) のまま (x86 も同じ測り方)。

1. 標本は `identity.mutate=true`・`rc=0`・全行 PASS・全必須変異 RED の `summary-N`。N はその run の成功した試行の番号で、中の `identity.attempt` が N と同じ事を確かめる (別の試行・失敗した試行の集計を使わない)。
2. 行ごとに正常秒 + 全変異秒を切り上げ、`tests/registry.toml` の `x86_seconds`・`ppc_seconds` に書く。対象は、標本の `rows` にある x86・ppc の行のうち (a) 標本の SHA の登録でその構成に重みが無い行 (DEFERRED の行を除く。§6.2 の `unmeasured` と同じ条件で、名前の一覧では決めない) (b) 実測が登録の 1.3 倍を越えるか 0.7 倍を下回る行。書いた後に、同じ標本と新しい登録で (a) を数え直し、5 で PM へ返した行のほかは 0 行である事を確かめる。(a) の行の名前と数は ci_v2 §6 の表に残す (設計の時点は 13 行: x86 9 (gfx2_draw_abi・gfx2_session_exit・gfx2_session_handoff・kapi_range・nfd_bios_read・v86_kcg_ports・v86_mouse_pack・v86_mouse_ports・v86_mouse_wiring)、ppc 4 (gfx2_draw_abi・gfx2_of_pixels・gfx2_of_session・input_exec_boundary)。標本の run 48729117756 では 14 行で、gfx2_pixel_ops / powermac が増えた。§18)。
3. 前後で `python3 -B -m tests.infra.ci plan --full --gate push --mutate` (registry_v2 の手順 3 と同じ関門) の (id, config) と必須変異の集合が同じ事を確かめ、束への割り当てと束ごとの登録の和を、前後の登録と実測の秒と一緒に ci_v2 §6 に表で残す。更新を入れた枝の新しい成功 run で、x86・ppc の束の `durations` が 900 秒以内である事を同じ表に足す。
4. 登録の上限は 900 秒のまま (`tests/support/registry.py` の `BUNDLE_SECONDS`)。束の目安 300 秒 (`x86_bundles`) も変えない。
5. 実測が 900 秒を越える行は登録できない (lint が拒む)。値を書かずに、行の秒を添えて PM へ返す (G13 の分割の判断。この段では分けない)。その行は `unmeasured` に残り、K3a はその行が片付くまで閉じない。

見込み (C の後の実測の見積もりで `pack_groups` を回した): x86 の束は 15 → 11〜12 本、登録の和の最大は 463 秒 (gfx2_draw_abi の単独)、ほかは 300 秒以内。x86 のジョブの最長は約 9 分。

### 6.2 知らせ (collect が出す)

`tests/infra/ci.py` の `collect` が、次の 3 種を要約の最後に表で出し、`summary.json` の `weight_warnings` に同じ物を入れる。**終了コードは変えない** (所要は runner で揺れるので、赤にすると関門が揺れる)。

| 種類 | 条件 | 今 (run 48659350859) |
|---|---|---|
| `over` | x86・ppc の PASS の行で、実測 (正常 + 全変異) が 60 秒以上、かつ登録の 3 倍を越える | 8 行 (gfx2_packed_core 3,749/45、gfx2_session_switch 946/25、gfx2_pc98_bind 479/12、gfx2_gf_display 348/55、gfx2_trident_draw 185/30、gfx2_cirrus_draw 159/6、gfx_provider_boundary 72/2、gfx2_mpeg_prefix 65/8) |
| `unmeasured` | x86・ppc の行に登録の重みが無い (DEFERRED の行を除く) | 13 行 |
| `budget` | 束の `durations` が 900 秒を越える (host を含む) | 4 束 (x86-checks-1・-2・-5、host) |

- 60 秒の下限は、数秒の行の揺れ (登録 2 秒・実測 7 秒) を拾わないため。
- 読む場所: 候補の run の要約 (`GITHUB_STEP_SUMMARY`) と、PM が取り込みの前に読む summary。スキル [os32-ci-read](../../../../.claude/skills/os32-ci-read/SKILL.md) に「`weight_warnings` が空でない時は次の取り込みまでに重みを直すか、G13 の表に理由を書く」の 1 行を足す。
- land_gate は `weight_warnings` を見ない (取り込みの判定を変えない)。

### 6.3 受入・変異・戻し方

| 項目 | 中身 |
|---|---|
| 受入 (run) | D の候補 run (全件): `weight_warnings` が host の束の `budget` 1 件だけ (K3a)、x86・ppc の束の `durations` の最大が 900 秒以内 (K2)、run の所要が 40 分以内 (K1 の途中の値)。host の 1 件は F-2 で消す (K3b) |
| 変異 (足す 2 本、collection_contract) | `mute_weight_over` (3 倍の比較を外す → 「weight warning missing」)、`mute_bundle_budget` (900 秒の比較を外す → 「bundle budget warning missing」)。fixture は束の JSON を 3 つ渡す: 登録 10 秒・実測 100 秒の行 (`over`)、重みの無い x86 の行 (`unmeasured`)、`seconds` が 901 の束 (`budget`)。3 種が 1 件ずつ `weight_warnings` に出る事と、`collect` の終了コードが知らせの無い時と同じ (0) 事を見る |
| `FIXED_MUTATIONS` | `tests/infra/collection_contract.py` の `FIXED_MUTATIONS` (検査ごとの変異の ID の並びを実計画と完全一致で照合する固定) の collection_contract の並びに `mute_weight_over`・`mute_bundle_budget` を同じコミットで足す。足さないと collection_contract が落ちる |
| 触る既存の検査と固定 | collection_contract (ci.py が入力、変異 40 → 42)。変異 `x86_pack_target` の目印 `return pack_groups(groups, "x86", 300)` と `verify_placement` の期待は変えない。登録の更新で registry_fields・test_registration と、重みを変えた行の検査が選ばれる |
| 戻し方 | 重みは登録の行を戻すだけ (束の割り当てが前に戻る)。知らせは ci.py のコミットを revert |

## 7. 段 A — 同じ秒に始まるジョブを抑える（429）

### 7.1 比べた手

| 手 | 中身 | 効き | 費用・危なさ | 判断 |
|---|---|---|---|---|
| **a. `max-parallel`** | checks-x86・checks-ppc の `strategy` に上限 | 同時に始まる本数を、束の数に関係なく上限で抑える | 2 行。束が上限を越える時に 2 巡目が要る | **採る** |
| b. アクションの取得を減らす | 束のジョブの `actions/checkout`・`download-artifact` を `git`・`gh` の `run:` に置き換える | 1 ジョブ 3 個 → 1 個 (`upload-artifact` は置き換えられない) | コンテナのジョブに `gh` と認証が要る。取得した成果物の照合を自前で書く。3 か所の意味が変わる | 採らない |
| c. 束の本数を減らす | x86 の束の目安 300 秒を上げる (600 秒で 6〜7 本) | 本数が半分 | `x86_pack_target` の変異と `verify_placement` の期待を作り直す。登録が増えるとまた本数が増える (上限にならない) | この票では採らない (§11 U-1) |
| d. アクションをリポジトリに写す | `actions/*` の配布物を `.github/actions/` に置く | 取得が 0 | 数 MB の他人のコードを持ち、更新を追う | 採らない |
| e. タグを SHA に固定 | runner の像が持つ版に合わせる | 像が持つ間だけ取得が 0 | 像の更新で外れる。合わせ続ける手間 | 採らない |

b〜e のどれも 429 を無くす保証は無い (閾値は公開されていない)。a は上限を 1 か所で決められ、戻すのも 2 行。
a でも残る 429 とランナー喪失は、段 B で「落ちたジョブだけ回し直す」で受ける。

### 7.2 数は 8

コミットは 2 つ (R5): A-1 が checks-x86、A-2 が checks-ppc。A-1 が main の CI を 1 回通ってから A-2 を入れる。

```yaml
  checks-x86:
    strategy:
      fail-fast: false
      max-parallel: 8
  checks-ppc:
    strategy:
      fail-fast: false
      max-parallel: 8
```

8 は**暫定値** (PM 決定、§11 P-1)。429 の閾値を示す観測は無い。

- `max-parallel` は行列ごとの上限で、縛るのは 1 つの行列の中で同時に動く枝の数。run 全体で同じ秒に始まるジョブの数は縛らない (plan の直後の powerpc 6 本 + artifacts + checks-host は今のまま)。K4 も行列の単位で測る。
- 落ちた時の本数は 15 (checks-x86、所要の報告が調べた 10 本の run のうち 1 本)。同じ run で plan の直後の 8 本と checks-ppc の 6 本の同時開始は通っているが、構成が違う組なので、x86 の行列の閾値は分からない。
- 8 は「落ちた本数の約半分で、F の後も K1 に入る上限」として置く。429 がまた出たら 6 に下げ、その時は K1 を測り直す (下の表の見積もりでは約 21 分で K1 を越えるので、測った値を添えて PM へ返す)。

所要への影響 (x86 の側の壁時計 = artifacts 3.5 分 + 行列):

| 時点 | x86 の束 | 上限なし | `max-parallel: 8` | run の所要を決める物 |
|---|---|---:|---:|---|
| 今 (C の前) | 15 本 (1 本 69 分、6 本 9〜22 分、8 本 約 1 分) | 73 分 | 73 分 (x86-checks-1 が 1 巡目に入る時。約 1 分の束が空けた枠に残りが入る) | x86-checks-1 |
| C・D の後 | 11〜12 本 (各 5〜9 分) | 約 12.5 分 | 約 15〜18 分 (2 巡目が 3〜4 本) | checks-host (34 分) — 影響なし |
| F の後 | 同上 | 約 12.5 分 | 約 15〜18 分 | x86 の側。run は約 16〜19 分で K1 (20 分以内) に入る |

- 上限を 6 にすると F の後が約 21 分で K1 を越える。10 以上は落ちた本数に近づく。
- 行列の枝が並びの順に始まるかは GitHub が約束していない。C の前に A を入れて x86-checks-1 が 2 巡目に回ると、その run は最大で約 20 分伸びる。順を C の後にしたのはこのため。
- checks-ppc は今 6 本で上限に当たらない。手動の全件 (`workflow_dispatch`) で 18 本になる時に 3 巡になる (取り込みの関門ではない)。

### 7.3 受入・変異・戻し方

| 項目 | 中身 |
|---|---|
| 受入 (run) | A-1・A-2 のそれぞれの候補 run (全件): `gh run view --json jobs` の startedAt と completedAt で、checks-x86・checks-ppc のそれぞれで同時に動いている枝が 8 本以下 (K4)。全行 PASS・全変異 RED。run の所要が §7.2 の表の範囲 |
| 429 が出ない事 | 1 回の run では示せない。A の後の全件の run 10 本で Set up job の失敗が 0 件、を B-2 の完了の時に数えて ci_v2 §6 に書く。出たら上限を 6 に下げ、K1 を測り直す |
| 変異 | 足さない。上限は検査の結果を変えない設定で、試験で固定すると数を変えるたびに落ちるだけになる |
| 触る既存の検査と固定 | `restructure-build.yml` は collection_contract の入力 (選ばれて回る) で、workflow の変更は全候補。`strategy` を見る固定は無い |
| 戻し方 | コミットごとに 1 行を消す (revert 1 回ずつ) |

## 8. 段 B — 落ちたジョブだけの回し直し

### 8.1 決まり

成果物の名前は**変えない** (作ったジョブの試行の番号を含む)。変えるのは読む側で、「自分の試行の番号」で探すのをやめ、**作った試行**を探す。

| 成果物 | 名前 (今のまま) | 今の読み方 | 後の読み方 |
|---|---|---|---|
| 計画 | `plan-<P>` | `plan-<自分の試行>` | 束は `plan-*` を全部取り、番号の最も大きい物を使う (実行器が選ぶ)。collect は `plan-*` のうち、plan のジョブの最後の実行の試行の物を読む (§8.3)。呼び出し側の 3 ジョブ (checks-host・checks-x86・checks-ppc) と plan のジョブは変えない |
| PC-98 の媒体 | `os32-<枝>-<sha7>-a<M>` | artifacts の出力 `name` (今も作った試行の名前が渡る) | 変えない |
| PowerPC の像 | `ppc-<像>-<sha>-a<M>` | `ppc-*-<sha>-a<自分の試行>` | `ppc-*-<sha>-a*` を全部取り、像ごとに番号の最も大きい物を使い、使った名前を束の JSON に残す (`tests/support/media.py` の `distributed`)。collect が、その像を作ったジョブの最後の成功した実行の名前と比べる (§8.3) |
| 束の結果 | `checks-<B>-<束>` | `checks-<自分の試行>-*` を 1 つのディレクトリに混ぜる | `checks-*` を成果物ごとのディレクトリに取り、collect が束ごとに「その束のジョブの最後の実行の試行」の物だけを拾う (ジョブの一覧から。§8.3) |
| 集計 | `summary-<A>` | — | 変えない (A は collect の試行 = 最新の試行) |
| 合格の札 | `verified-<sha>-a<A>` | land_gate・ci_fetch が最新の試行の番号で探す | 変えない |

collect は全ジョブを `needs` に持つので、どの回し直しでも必ず回る。だから `summary`・`verified` の番号はいつも最新の試行で、「最新の試行が完了・成功し、その番号の札がある」という取り込みの条件 (ci_v2 §8) は今のまま。

### 8.2 B-0: 先に観測する事

設計は GitHub の文書にある動き (失敗したジョブとそれに依存するジョブだけが新しい試行で回る・成功したジョブの出力は引き継がれる・前の試行の成果物は取得できる) に依る。入れる前に使い捨ての枝 (`wt/ci-rerun-probe`、`wt/int-` で始めない) で実物を見る。
枝には、run ごとに次の仕込みをした一時のコミットを積む。main には入れない。

| run | 仕込み (試行と場所) | 操作 | 見る項 |
|---|---|---|---|
| α | 試行 1: 束 X を、結果の成果物を上げた後で落とす。試行 3: 束 Y (試行 1 で成功) を、結果を上げる前に落とす | 試行 1 の後に `--failed` (試行 2)。その後に全体の回し直し (試行 3) | 1〜6 (2 は媒体の名前が試行 1 のまま渡る側)・8 (試行 2)、10 (試行 3) |
| β | 試行 1: artifacts と powerpc の枝 1 本を、成果物を上げた後で落とす | `--failed` | 2 (媒体の名前が試行 2 に変わる側)・7・8 |
| γ | 試行 1: 束 X を結果を上げた後で落とす。試行 2: 束 X を数分眠らせる | `--failed` の後、X が動いている間に一覧を取り、`gh run cancel` | 9 |

**1 つでも想定と違えば、B-1a 以降は入れず、回し直しは今のまま run 全体にする** (観測を PM へ返す)。
8 だけは別の道を残す。`filter=latest` が、回し直していないジョブの `run_attempt` を想定どおりに返さない時 (公開の仕様に決まりが見つからない) に備え、B-0 で同じ run の試行別の一覧 (`…/runs/<id>/attempts/<n>/jobs`、n は 1 から最新まで) も保存する。試行別の一覧から「そのジョブが実際に動いた最後の試行と結論」を決められる事が観測で確かめられた時に限り、`job_attempts` の入力を試行別の一覧に替えて進む (PM が決める)。どちらでも決められなければ、全体の回し直しのまま。

| # | 見る事 (想定) |
|---:|---|
| 1 | `--failed` で回るのが、落ちた行列の枝 1 本と collect だけである |
| 2 | 試行 2 のジョブから見た `needs.plan.outputs.*` (kapi_base・bundles・ci_image) が試行 1 の値である。`needs.artifacts.outputs.name` は、媒体を作り直していない run α では試行 1 の名前のまま (継承)、作り直した run β では試行 2 の名前に変わる |
| 3 | 試行 2 のジョブから見た、回し直していないジョブの `needs.<job>.result` が success である |
| 4 | 試行 2 から、試行 1 の成果物を `name:` でも `pattern:` でも取得できる |
| 5 | 試行 1 で結果を上げてから落ちた束が、試行 2 で `checks-2-<束>` を上げられ、両方が残る |
| 6 | 回し直したジョブの `github.run_attempt` が 2、`GITHUB_SHA` と workflow の中身が試行 1 と同じである |
| 7 | 媒体のジョブを成果物を上げた後で落とした run の `--failed` で、そのジョブ・それに依存する束の全部の枝・collect が回り直し、試行 1 と 2 の媒体の成果物が両方残る (PC-98 と PowerPC の枝 1 本のそれぞれ) |
| 8 | ジョブの一覧 (`gh api repos/<repo>/actions/runs/<id>/jobs?filter=latest`) が、ジョブごとに最後の実行の `conclusion` と `run_attempt` を返す。回し直していないジョブは試行 1 のまま、回し直したジョブは 2。collect のジョブから `actions: read` で読める。同じ時に試行別の一覧と成果物の一覧 (`…/runs/<id>/artifacts`) も保存し、前の試行の成果物が期限切れでなく載っている事を見る |
| 9 | 回し直しの途中 (束が動いている間) の一覧では、その束の `conclusion` が空。取り消した後は、run の結論が `cancelled` で、その試行の `verified` の札が無い (collect が回ったかどうかでは判定しない) |
| 10 | 試行 1 で成功して結果を上げた束を、全体の回し直し (run α の試行 3) で成果物を上げる前に落とすと、一覧のその束は `failure`・新しい試行で、成果物は試行 1 の物しか無い (collect がこれを拾わない事は §8.6 の fixture で見る) |

### 8.3 B-1a〜B-1c: 実行器と workflow

workflow は 2 コミット (R5)。先に実行器 (B-1a) を main に入れる。

```yaml
# B-1b: restructure-check-bundle.yml の checks ジョブ
      - uses: actions/download-artifact@v4
        with: { pattern: "plan-*", path: "${{ runner.temp }}/plans" }             # plans/plan-<試行>/plan.json
      - run: python3 -B -m tests.infra.ci select-plan --mutate --gate "$GATE" --plan-dir "$RUNNER_TEMP/plans" --output "$RUNNER_TEMP/planned/plan.json"
      # ここから下は今のまま: ISO の道具の導入・media の 2 手順と実行器は $RUNNER_TEMP/planned/plan.json を読む
      - uses: actions/download-artifact@v4
        if: inputs.ppc_media
        with: { pattern: "ppc-*-${{ github.sha }}-a*", … }
      - run: python3 -B -m tests.infra.ci run … --plan-file "$RUNNER_TEMP/planned/plan.json"
    env:
      OS32_PC98_ARTIFACT: ${{ inputs.pc98_artifact }}      # 束の JSON の products に書く名前

# B-1c: restructure-build.yml の collect ジョブ
  collect:
    permissions: { contents: read, actions: read }                                # ジョブと成果物の一覧を読む
    steps:
      - uses: actions/download-artifact@v4
        with: { pattern: "plan-*", path: "${{ runner.temp }}/planned" }
      - uses: actions/download-artifact@v4
        with: { pattern: "checks-*", path: "${{ runner.temp }}/artifacts" }      # merge-multiple をやめる
      - if: always()                                                              # 先の成果物の取得が失敗した後も一覧は取る
        env: { GH_TOKEN: "${{ github.token }}" }
        run: |
          gh api --paginate "repos/$GITHUB_REPOSITORY/actions/runs/$GITHUB_RUN_ID/jobs?filter=latest&per_page=100" > "$RUNNER_TEMP/jobs.json"
          gh api --paginate "repos/$GITHUB_REPOSITORY/actions/runs/$GITHUB_RUN_ID/artifacts?per_page=100" > "$RUNNER_TEMP/run-artifacts.json"
      - if: always()
        run: python3 -B -m tests.infra.ci collect … --plan-dir "$RUNNER_TEMP/planned" --artifacts "$RUNNER_TEMP/artifacts" --jobs "$RUNNER_TEMP/jobs.json" --artifact-list "$RUNNER_TEMP/run-artifacts.json"
```

`gh api --paginate` の出力 (ページごとの JSON が続けて出る) は加工せずに保存し、読むのは実行器 (判定を YAML に書かない、G7)。

束の workflow には、plan を `$RUNNER_TEMP/planned/plan.json` から読む手順が実行器のほかに 2 つある (ISO を調べる道具の導入と、媒体の要否を決める `media`)。`plan-*` で取ると置き場が `plan-<試行>/` の下に変わるので、取った直後の 1 手順 (`select-plan`) で、使う plan を検証して今と同じパスに 1 度だけ置き、3 つの読み手がそれを共有する。`select-plan` は番号の最大の plan を選び、`identity` が自分と `same_run`・試行が自分以下である事を確かめて写す (外れたら終了コード 2 で、後ろの手順は回らない)。`--mutate --gate "$GATE"` は後ろの `run` と同じ値を渡す。`identity` には mutate と gate が入るので、渡さないと既定 (mutate=false) になり、`--mutate` で作った plan を `same_run` が拒む。

実行器 (`tests/infra/ci.py`、+90 行、B-1a)。`identity` の形 (sha・kapi_base・run・attempt・mutate・gate) は変えず、`attempt` を「その JSON を作ったジョブの試行」と読む。

```python
def same_run(a, b):
    """試行の番号を除いて同じ run・同じ候補・同じ関門か。"""
    return {k: v for k, v in a.items() if k != "attempt"} == {k: v for k, v in b.items() if k != "attempt"}

def job_attempts(jobs):
    """ジョブの一覧 (jobs?filter=latest の 1 行 1 ジョブ) から、plan・artifacts・powerpc の像ごと・
    束ごとに、最後の実行の (conclusion, run_attempt) を返す。ジョブの名前は workflow の形
    (plan、artifacts、powerpc (<像>)、checks-host / checks、checks-x86 (<束>) / checks、
    checks-ppc (<束>) / checks) で読み、同じ名前が 2 つある時は ValueError。"""

def select_results(root, attempts):
    """root/checks-<試行>-<束>/ から、束ごとに「そのジョブの最後の実行の試行」のディレクトリを返す。
    そのディレクトリがあれば、ジョブの結論が success でなくても返す (落ちた束の行・ログ・証拠を
    集計に出すため)。合格は別に止める: 結論が success でない束 (failure・cancelled・空)・一覧に
    無い束・その試行のディレクトリが無い束は、名前を付けて誤りに入れる。
    番号の小さいディレクトリへは下がらない。"""

def attempt_order(plan, bundles, own):
    """plan ≤ 束 ≤ 自分 の順を確かめ、外れた物の名前を返す。"""
```

- `select-plan` (足す入口) が `--plan-dir` の `plan-<n>/plan.json` のうち n の最大を検証して `--output` に置く。`run` (束) は今のまま `--plan-file` で読む。plan の `identity` が自分と `same_run` で、plan の試行 ≤ 自分の試行。束の JSON に、読んだ plan の試行を `plan_attempt` として残す。今の「plan の JSON が期待とまるごと同じ」の比較は、`identity.attempt` を plan の値に置いた期待と比べる形にする。束の JSON に `products` (使った媒体の成果物の名前の並び。`OS32_PRODUCT_DIR` の中の `ppc-*` のうち像ごとの最大と、PC-98 は入力 `pc98_artifact` の名前) を足す。
- `collect` の CI の入力は `--artifacts`・`--jobs`・`--artifact-list` の 3 つで 1 組。次のどれも、それぞれ独立した ERROR (rc=2) の条件にする。
  - 3 つのうち 1 つか 2 つだけが指定された。
  - `--jobs` か `--artifact-list` のファイルが無い・空・JSON として読めない。
  - 一覧のページごとの `total_count` が食い違う、または件数の和が `total_count` と違う。
  - 一覧の中に同じ `id` が 2 回ある (ジョブの一覧・成果物の一覧のそれぞれで)。
  - ジョブの一覧に同じ名前のジョブが 2 つある。
  - 計画が要るジョブ (plan・選んだ媒体を作るジョブ・選んだ束のジョブ) がジョブの一覧に無い。
- 一覧を取る手順は `if: always()` で、先の成果物の取得が失敗した後も実行する (collect が、欠けたジョブや成果物を名前で挙げられるように)。取得の手順 (`gh api`) や成果物の取得が失敗すればジョブが失敗し、`verified` は `if: success()` なので出ない。collect の手順も `if: always()` で回り、ERROR の summary を残す。
- `collect`: 3 つの入力がある時は次の順で確かめ、どれかが外れたら ERROR。(1) `job_attempts` で各ジョブの最後の実行の結論と試行を読む。(2) `--plan-dir` から plan のジョブの試行の `plan.json` を読む (無ければ ERROR)。その `identity.attempt` が plan のジョブの試行と同じ。(3) `select_results` で束ごとの結果を選ぶ。今の `read_bundle` は束の `identity` が collect の `identity` とまるごと同じ事を求める (試行 1 の正常な束を試行 2 の collect が拒む) ので、CI の経路では束ごとに、collect の `identity` の `attempt` をその束のジョブの試行に置き換えた物を期待の値として `read_bundle` に渡す。plan の JSON と期待の比較も、`attempt` を plan のジョブの試行に置いた期待で行う。束の `plan_attempt` が (2) で読んだ plan の試行と同じ事も求める (束が実際に読んだ plan が、collect の選んだ plan である事)。(4) 計画が選んだ媒体 (`selection.pc98` が none でなければ PC-98、`selection.powerpc` の像ごと) について、作ったジョブ (`artifacts`・`powerpc (<像>)`) の結論が success である事を見て、成果物の名前を `…-a<そのジョブの試行>` と確定し、成果物の一覧にその名前で期限切れでない物がちょうど 1 つある事を見て (その媒体を読む束が 0 本でも確かめる)、その媒体を使う束が `products` に残した名前が全部これと同じ (PC-98 は artifacts の出力 `name` とも同じ)。(5) `attempt_order`。その後、選んだディレクトリの束の JSON・ログ・証拠を今の `--output` に集めて、今の照合に入る。
- `job_errors` (各ジョブの結果が success か skipped か) は変えない。
- `summary.json` に `attempts` を足す: `{"plan": P, "bundles": {"host": 1, "x86-checks-4": 2, …}, "products": {"pc98": "os32-…-a1", "powerpc": {"core": "ppc-core-…-a1", …}}}`。`products` は (4) で確定した名前で、計画が選んだ媒体の分だけを持つ (束の自己申告の寄せ集めではない)。
- 3 つの入力がどれも無い時 (手元の `run`・`collect`) は今の動きのまま。

### 8.4 古い結果が混ざらない保証

| 混ざり方 | 止める所 |
|---|---|
| 別の run・別の SHA の成果物 | 成果物は run ごとにしか見えない (GitHub)。回し直しは同じ SHA・同じ workflow で回る (B-0 の 6)。その上で collect が束の `identity` の sha・run・kapi_base・gate・mutate を自分と比べる (今と同じ比較から attempt だけを外す) |
| 束の最後の実行が失敗・取消・実行中なのに、前の試行の成功の結果が残っている | `select_results`: ジョブの一覧でその束の結論が success でなければ ERROR (その試行の結果があれば、行・ログ・証拠は集計に出す)。`job_errors` (行列をまとめた結果) も今のまま赤にする |
| 束の最後の実行の成果物が欠けていて、前の試行の PASS がある | `select_results` は「ジョブの最後の実行の試行」のディレクトリだけを拾う。無ければ ERROR で、番号の小さい物へは下がらない。拾った束の JSON の `identity.attempt` もその試行と比べる |
| 古い plan の束 (plan が後の試行で作り直された) | 束の `plan_attempt` を collect が読んだ plan の試行と比べる。plan の JSON の試行を plan のジョブの最後の実行の試行と比べた上で、`attempt_order`: 束の試行 ≥ plan の試行。plan が回り直せば全ジョブが依存で回り直すので、普通は起きない。起きたら ERROR |
| 古い登録・古い選択の束 | 登録と選択は SHA と基点で決まる。collect が候補の登録から計画を作り直して plan の JSON と比べる (今のまま)。束も自分で同じ比較をする |
| 基点が違う束 (枝の候補で main が進んだ後に全体を回し直した) | `identity.kapi_base` の比較。全体の回し直しでは plan の試行が上がり、全部の束が回り直す。`--failed` では plan の出力がそのまま渡る (B-0 の 2) |
| 作り直す前の媒体で回した束 (全部の束がそろって古い媒体を使った時を含む) | collect が、計画が選んだ像ごとに、作ったジョブの最後の成功した実行の成果物の名前を確定し、束が `products` に残した名前と比べる。束どうしの比較ではないので、全部が同じ古い名前でも ERROR。確定した名前の実体は成果物の一覧で 1 つである事を見るので、読む束が 0 本でも媒体の欠けは ERROR。媒体のジョブが回り直せば、依存の束は GitHub が全部回し直す (B-0 の 7) |
| 起動記録が古い媒体の物・計画が選んでいない像の物 | land_gate (§8.5): 起動記録の像が計画の選んだ像で、成果物の名前が最新の試行の summary の `attempts.products` のその像の名前と同じ |

### 8.5 B-2: land_gate・ci_fetch と文書

`tools/ci/land_gate.py` (±30 行):

- `verify`: 最新の試行 A が完了・成功し、`verified-<sha>-a<A>` が 1 つある事 — **変えない** (変異 `accept_stale_attempt`・`accept_built` の目印の行はそのまま)。
- `planned_boots`: 先に `verified-<sha>-a<A>` の summary を読み、`summary.identity.attempt == A`。`attempts` の無い summary は拒む (候補の run は候補自身の workflow で回るので、B-2 の後は新形式しか来ない)。plan は `plan-<summary.attempts.plan>` を読み、`plan.identity` はその番号で比べる (今は両方 A)。選択・行・変異の照合は今のまま。
- `medium_digest`・`verify_boot`: 媒体の名前の `-a<n>` は起動記録の `attempt` (媒体を作った試行) にする。その名前が `summary.attempts.products` の、その機種・その像の名前と同じ事を求める。PowerPC の起動記録の `image` は、照合した計画の `selection.powerpc` にある像でなければ拒む (今は決め打ちの 6 像のどれでも PowerPC の起動として通る)。この所属の確かめは名前の照合より先に行い、診断を分ける (「boot image outside selection plan」)。今の「起動記録の attempt == 最新の試行」は、この名前の一致に置き換わる。
- 証拠 JSON の形は変えない。最上位の `attempt` は最新の試行、`boots[].attempt` は媒体を作った試行 (回し直しが無ければ同じ値)。

`tools/ci_fetch.sh` (±20 行): 札は最新の試行で探す (今のまま)。媒体は札の summary で決める。

| 札 (`verified-<sha>-a<A>`) の summary | 媒体の決め方 |
|---|---|
| `attempts.products.pc98` がある (新形式) | その名前の物を取る (札と媒体を同じ集計で結ぶ) |
| `attempts` の鍵そのものが無い (B-2 より前の run の旧形式) | 今の決まりで読む: 札と同じ試行の名前 `os32-<枝>-<sha7>-a<A>`。旧形式として読むのはこの時だけ |
| `attempts` はあるが `products` に `pc98` が無い (文書だけ・PC-98 の媒体を選ばない計画) | 状態は MISSING。`--media-ancestor` で親へたどる動きは今のまま |
| `attempts` はあるが形が合わない (`products` が表でない、名前が `os32-<枝>-<sha7>-a<n>` の形でない、n が A より大きい、その名前の成果物が一覧に無い) | 拒む (終了コード 1)。旧形式の読み方へも番号の最大へも下がらない |
| 札が無く `--allow-built` | `os32-<枝>-<sha7>-a*` の番号の最大 |

文書 (同じコミット):

| 場所 | 今の決まり | 後 |
|---|---|---|
| ci_v2 §4 | 「再実行時は全ジョブを回し直す。計画と各束の結果は attempt ごとの成果物に保存し、collect は今回の attempt の分だけを集計する」 | 落ちたジョブとその依存だけの回し直しを許す。collect は束ごとに、その束のジョブの最後の実行の試行の結果を集計し、ジョブの結論・媒体の名前・plan ≤ 束 ≤ collect の順を確かめる |
| ci_v2 §5 | 「再実行は全ジョブを対象にする。以前の attempt の媒体や合格札は使えない」 | 以前の試行の合格札は使えない (変えない)。媒体は、最新の試行の集計が使った物 (`attempts.products`) なら、前の試行で作った物も使える |
| ci_v2「P6-2〜P6-4 の取り込み手順」 | 「再試行は全ジョブを指定する」 | `--failed` でよい。媒体を作り直した時だけ起動記録を取り直す |
| ci_v2 §0・§8・§10 | 「同じ run の最新 attempt の札」「最新 attempt が完了・成功」「最新 attempt の VERIFIED」 | 変えない。§10 の「計画と最新 attempt の…」は「計画 (summary が指す試行の物) と…」に 1 か所直す |
| スキル os32-ci-read・os32-land・os32-emu-remote | 回し直しは run 全体。回し直したら各機種を起動し直す | `gh run rerun <id> --failed`。summary の `attempts` で、どの束がどの試行の結果かを読む。媒体の番号が変わっていなければ起動記録はそのまま |

回し直しを使う場面は、環境の失敗 (Set up job・ランナー喪失・取得の失敗) に限る、とスキルに書く。検査の FAIL を回し直して通す事は今の run 全体の回し直しでもでき、この段で関門の強さは変わらないが、PM は summary の `attempts` で回し直した束を取り込みの記録に残す。

### 8.6 触る既存の検査と固定

| 検査 | 触る所 | 追従 |
|---|---|---|
| collection_contract | fixture の `identity` (attempt="1") と `run_bundle`・`collect` の呼び出し。`collect(plan, args, identity)` の形は保つ (新しい入力は `getattr` で読む) | 足す fixture (ジョブの一覧は JSON の fixture)。成功の fixture: 試行 1 のままの束 (host・x86) と試行 2 で回し直した束が混ざり、plan は試行 1、collect は試行 2 → rc 0 で `summary.attempts` に 1 と 2 が並ぶ。束に試行 1 と 2 のディレクトリがあり一覧が試行 2・success → 2 を拾う。束の `plan_attempt` が collect の選んだ plan の試行と違う → ERROR。ジョブと成果物の一覧がそれぞれ 2 ページに分かれた fixture → 全部のページを読んで通る。一覧に同じ `id` が 2 回 → ERROR。`select-plan` が試行 1 と 2 の plan から 2 を置く・`same_run` でない plan を拒む。一覧が試行 2 で試行 2 のディレクトリが無く、試行 1 の PASS はある → ERROR。一覧の結論が failure・cancelled・空 (実行中) → ERROR。一覧に束が無い → ERROR。plan より古い束 → ERROR。全部の束が同じ古い像の名前を残し、一覧のその像が新しい試行 → ERROR。`identity.attempt` と一覧の試行の違い → ERROR。一覧の結論が failure でその試行の結果がある → 行とログが集計に出て、結論で ERROR。3 つの入力の 1 つだけを渡す → ERROR。一覧のファイルが無い・空・ページの件数が合わない → ERROR。選んだ媒体を読む束が 0 本で、成果物の一覧に確定した名前が無い・2 つある・期限切れ → ERROR |
| collection_contract の変異 (ci.py 11 本・workflow 1 本) | `drop_empty_bundle` の目印 (`if not plan:` と次の行の頭) の直後に `products` を足すので、目印の 2 行は字句を保つ。`omit_evidence_upload` の目印 `/results/evidence/` は束の workflow に 1 回だけのまま。`allow_reuse` の `allowed = ("PASS", "FAIL",` の行は触らない | 足す 5 本: `skip_product_listing` (成果物の一覧の実体の確かめを外す、「missing media accepted」)、`ignore_job_attempt` (一覧の試行のディレクトリが無い時に番号の最大へ下がる、「stale bundle accepted」)、`ignore_job_conclusion` (結論の確かめを外す、「unfinished bundle accepted」)、`skip_attempt_order` (順の確かめを外す、「bundle older than plan accepted」)、`ignore_product_mismatch` (媒体の名前の比較を外す、「stale media accepted」) |
| collection_contract_regress (週次) | ci.py の目印 3 本 (`ignore_other_checks`・`skip_unknown_path`・`skip_without_base`) は選択の関数の中で、触らない | 手元で `--gate weekly --check collection_contract_regress --mutate` を 1 回 |
| landing_evidence | land_gate の fixture (run_attempt=2 の run、成果物の一覧、ci_fetch の偽の `gh`) | 足す fixture: 媒体が試行 1・札が試行 2 → ACCEPTED、媒体に試行 2 があるのに起動記録が試行 1 → 拒否、`attempts.products` に無い媒体 → 拒否、試行 1 と 2 の媒体が両方ある時に ci_fetch が札の summary の名前の物を取る、旧形式の札 → 同じ試行の名前で取る、`pc98` の無い札 → MISSING で `--media-ancestor` が今と同じ、形の合わない新形式 → 拒否、`attempts` の無い summary を land_gate が拒否。所属の fixture は矛盾した札で作る: 計画が選んでいない PowerPC の像について、札の `attempts.products` にも有効な媒体の名前を載せ、その像の起動記録を出す → 所属の診断で拒否 (名前の照合では拒まれない形にして、所属の確かめだけが止めている事を見る) |
| landing_evidence の変異 (land_gate 13 本・ci_fetch 2 本) | B-2 が直す行 (`planned_boots` の plan の名前と `identity` の比較、`verify_boot` の `attempt != run['run_attempt']`、`medium_digest` の名前) を目印にする変異は今は無い。近くにある目印 — `accept_stale_attempt` (`or number(run['run_attempt']) != attempt`)・`accept_built`・`accept_failed_summary` (`or summary["rc"] != 0`)・`ignore_current_base`・`allow_missing_red`、ci_fetch の `call_base_verifier`・`skip_docs_media_fallback` — の行は字句を保つ | 足す 2 本: `accept_unlisted_medium` (`attempts.products` の名前との一致を外す)、`accept_unselected_image` (計画が選んだ像の確かめを外す。fail は所属の診断「boot image outside selection plan」で、上の矛盾の fixture が検出する) |
| x86_media_build・ppc_media_build・ppc_boot ほか | `tests/support/media.py` の `distributed` (約 40 本の検査の入力) | 像の番号の最大を選ぶ 8 行。変異 `x86_missing_iso` の目印は別の関数 |

### 8.7 受入・戻し方

| 項目 | 中身 |
|---|---|
| 受入 (手元) | collection_contract・landing_evidence を `--mutate` で、足した変異を含めて全部 RED |
| `FIXED_MUTATIONS` | `tests/infra/collection_contract.py` の `FIXED_MUTATIONS` に、B-1a は collection_contract の並びへ `skip_product_listing`・`ignore_job_attempt`・`ignore_job_conclusion`・`skip_attempt_order`・`ignore_product_mismatch`、B-2 は landing_evidence の並びへ `accept_unlisted_medium`・`accept_unselected_image` を、それぞれ同じコミットで足す |
| 受入 (B-1a・B-1b・B-1c の候補 run) | 3 コミットのそれぞれで、普通の全件の run が今と同じに通る (R5: main の CI を 1 回通してから次へ)。B-1c の後は `summary.attempts` が全部 1 |
| 実演 (B-2、G12・K5) | `wt/int-*` の使い捨ての候補で (1) 試行 1 の束 1 本を Set up の後で落とす → collect が ERROR、`verified` が無い (2) `gh run rerun --failed` → 回ったのがその束と collect だけ、試行 2 の collect が緑、`summary.attempts.bundles` がその束だけ 2 (3) 試行 1 の媒体で取った起動記録で land_gate が ACCEPTED (4) 逆の実演: 媒体のジョブを**成果物を上げた後で**落として回し直す (PC-98 の artifacts で 1 回、PowerPC の枝 1 本で 1 回)。試行 1 の媒体で取った起動記録を land_gate が拒み、試行 2 の媒体の記録で通る。取り込まずに枝を消す |
| 戻し方 | 成果物の名前を変えていないので、B-2 → B-1c → B-1b → B-1a の順に revert すれば「全体の回し直しだけ」に戻る。戻した後の古い道具 (land_gate・ci_fetch) で扱えるのは、全部のジョブが最新の試行で回った run (回し直し無し、または全体の回し直し) だけ。部分の回し直しで緑になった run (`summary.attempts` に最新でない番号がある。`plan-1` と札 2 の組) は古い道具では読めないので、取り込みの前なら run 全体を回し直してから使う。取り込み済みの run は記録として残すだけで、照合し直さない |

## 9. 段 F — 変異を木の写しで並列に回す（案 3）

### 9.1 今の形

`tests/infra/ci.py` の `execute` は、候補の写し 1 本 (`tree`) で build → verify を回した後、変異を 1 本ずつ「対象のファイルを退避 → 書き換え → verify → 戻す」で直列に回す。
変異ごとの秒は `outcomes` に入り、`run_bundle` は行の正常秒を「行の壁時計 − 変異の秒の和」で出す。

### 9.2 境目

変異 1 本の体を関数に出し、変異の段を「木を 1 本ずつ持つ働き手」に組み替える。働き手が 1 人の時が今の直列で、**道は 1 本**にする (直列と並列で別のコードを持たない)。

```python
def run_mutation(tree, m, row, cmd, env, destination):
    """変異 1 本を、渡された木 1 本の中だけで回す。
    触る場所は tree と destination/<変異 ID> だけ。行のログには書かず、文字列で返す。
    戻り値: (outcome, text)。outcome は今と同じ dict(result, seconds[, reason])"""
    # 今のループの体をそのまま移す: evidence の消去・退避・mutate・verify・
    # RED の判定・failure()・戻し・touch。print(…, file=log) は text に貯める

def execute(candidate, row, cpu, config, mutations, env, log, outcomes, destination,
            jobs=1, timing=None):
    …  # build と正常の verify は今のまま (tree で 1 回)
    began = time.monotonic()
    workers = min(jobs, len(mutations)) if row.get("parallel_mutations") else 1
    with contextlib.ExitStack() as stack:
        trees = [tree]
        for _ in range(max(workers, 1) - 1):
            extra = Path(stack.enter_context(tempfile.TemporaryDirectory()))
            shutil.copytree(tree, extra, symlinks=True, dirs_exist_ok=True)
            trees.append(extra)
        free = queue.SimpleQueue()
        for item in trees:
            free.put(item)

        def one(m):
            own = free.get()
            try:
                return run_mutation(own, m, row, cmd, env, destination)
            finally:
                free.put(own)

        with ThreadPoolExecutor(max(workers, 1)) as pool:
            for m, (outcome, text) in zip(mutations, pool.map(one, mutations)):
                log.write(text)                 # 登録の順
                outcomes[m["id"]] = outcome     # 登録の順
    # 上の with の全体を try に入れ、次の 2 行は finally で行う (変異の段が例外で抜けても壁時計を残す)
    if timing is not None:
        timing["mutation_wall"] = time.monotonic() - began
    return "PASS", "build and verify passed"
```

`run_bundle` の側:

```python
            # timing = {} は行のループの先頭 (exemption の分岐より前) に置く。免除の行は mutation_wall が 0
            status, reason = execute(candidate, row, cpu, config, mutations, env, log, outcomes,
                                     destination, jobs=getattr(args, "mutation_jobs", 1), timing=timing)
        seconds = time.monotonic() - began - timing.get("mutation_wall", 0.0)
        records.append(dict(…, seconds=seconds, mutation_wall=timing.get("mutation_wall", 0.0), …))
```

- **順**: `pool.map` は渡した順に結果を返す。ログの行と `outcomes` の鍵は登録の順で、今と同じ。
- **木**: 写しは正常の verify が通った後の `tree` (build の後の状態) から作る。働き手は自分の木だけを書き換え、終わりに戻す (今の `finally` のまま) ので、同じ木で次の変異を回せる。写しは 96 MB で 1 本 1 秒未満 (手元)。
- **秒**: 並列では変異の秒の和が壁時計を越え、今の引き算だと正常秒が負になる (束の JSON の検証が拒む)。正常秒は「行の壁時計 − 変異の段の壁時計」にし、変異の段の壁時計を行の `mutation_wall` に残す。変異ごとの `seconds` は今のまま、その変異 1 本の経過。
- **秒の読み方**: 変異ごとの秒の和は「使った計算の量」、`mutation_wall` は壁時計で、並列の行では和の方が大きい。collect の変異の表は「Mutation seconds」(和) の隣に「Mutation wall」の列を足し、遅い検査の行と束の秒は壁時計 (行の `seconds` + `mutation_wall`、束の `durations`) で出す。`read_bundle` は `mutation_wall` を `seconds` と同じ条件 (有限で 0 以上の数) で検証し、欠けた行は invalid にする。`check_prerequisites` が前提の不足で書く行 (今は `seconds=0`・`mutations={}`) にも、免除の行 (`exemption` で NOT_APPLICABLE・DEFERRED になり `execute` を呼ばない行) にも、collect が欠けた行に作る NOT_RUN の行にも `mutation_wall=0` を入れる。`timing` は行のループの先頭で空にする (`execute` の直前だけで作ると、免除の行で未定義か前の行の値になる)。collection_contract の前提不足の fixture で、足りない道具の名前の診断が invalid に化けずに残る事を見る。build・正常の verify で止まった行は 0、変異の段が例外で抜けた行は抜けた時点までの壁時計を持つ (行の状態は今と同じ ERROR)。§6.2 の `budget` は束の壁時計、`over` は重みのある x86・ppc の行だけなので、印の行 (host) で数え方は変わらない。
- **証拠**: `save_evidence` の先は `destination/<変異 ID>` で、変異ごとに別。
- **例外**: 変異 1 本の OSError・ValueError は今と同じくその変異の ERROR。ほかの例外は `pool.map` の結果を読む所で上がり、今と同じに行の外へ出る。
- `ppc_link_session` の `sfs_end` の特別扱い (媒体の sha256 を行のログに出す) は体と一緒に `run_mutation` に移る。
- 働き手の数: `run` に `--mutation-jobs N` を足す。N は正の整数で、既定は環境変数 `OS32_MUTATION_JOBS`、無ければ CPU の数。実際に使う数は `min(N, 8, 変異の数)`。0・負の数・整数でない値は ValueError で、実行器は終了コード 2 で止まる。hosted では 4。`--mutation-jobs 1` が G13 の直列の比較。CI と手元は同じ既定 (G7)。collection_contract の fixture は `args` にこの欄を持たないので 1 になる。

### 9.3 許す印の決まり

並列にしてよい行は、登録の任意の欄 `parallel_mutations = true` で宣言する。欄が無い行は働き手 1 人 (今と同じ)。

`tests/support/registry.py` の `validate` が次を求める (lint と registry_fields が落とす):

1. 値は `true` だけ (false や数は書かせない。要らない行は欄を書かない)。
2. `environment` が `python` か `python-yaml`。
3. `arch` が `host` だけ。

2 と 3 が「まず Python だけの行」。今の登録で当てはまるのは 13 本で、変異が多いのは collection_contract (40 本、1,824 秒) だけ。次は landing_evidence (18 本、計 51 秒) で、付ける利が無い。**F-2 で印を付けるのは collection_contract の 1 本**。
cross・QEMU の行 (`linux-*-cross`・`qemu-ppc*`) に広げるのは別の判断 (§11)。

### 9.4 揺れる検査を除く条件

印を付ける行は、lint の 3 条件に加えて、次を満たす事を付ける段で確かめて報告に書く。1 つでも外れたら付けない。

| # | 条件 | 確かめ方 |
|---:|---|---|
| 1 | verify が書くのは、自分の木 (カレントディレクトリ)・`OS32_VERIFY_OUT`・自分で作った一時ディレクトリだけ。元の checkout (`OS32_CHECK_REPOSITORY`)・`HOME`・`OS32_MEDIA_ROOT_CACHE`・`OS32_KAPI_CACHE`・名前を決め打ちした `/tmp` の下に書かない | 本体と、本体が呼ぶ道具の grep。collection_contract は一時の git リポジトリと `patch` だけで、該当なし (2026-12-11 に grep で見た) |
| 2 | 決め打ちの資源を使わない: TCP・UDP の番号、QEMU・エミュレータ、ループバックのマウント、`make` (自分で `-j8` を使う) | 同上。collection_contract の `socket` は `patch` で差し替えた偽物 |
| 3 | 時間で判定しない: 経過の上限・sleep の後の観測が、CPU を分け合うと外れる形になっていない | 本体の `timeout`・`sleep`・`monotonic` の grep |
| 4 | 決定的: `--mutation-jobs 1` と既定で、変異ごとの結果 (RED・UNDETECTED・ERROR) が同じ。RED でない物は reason も同じ | それぞれ 2 回、計 4 回の結果を並べる |
| 5 | 正常の verify が、同じ木で 2 回続けて通る (前の実行の残りに依らない) | 手元で `verify` を 2 回 |

### 9.5 collection_contract の変異の目印の追従

collection_contract は `tests/infra/ci.py`・workflow 2 本・`tests/registry.toml` を入力に持ち、変異 40 本のうち 12 本が ci.py と束の workflow の字句を目印にする。週次の collection_contract_regress が ci.py の 3 本を持つ。
`mutate` は目印がファイルに**ちょうど 1 回**ある事を求めるので、F-1 の組み替えで次を守る。

| 変異 | 目印 (ci.py の字句) | F-1 での扱い |
|---|---|---|
| `forward_red` | `if result != "RED" else None` | この行は `execute` のループの体にあり、`run_mutation` に移る。字句をそのまま保つ。fixture の期待 (「expected RED forwarded」— 期待どおりの RED の出力が行のログに出ない事) は、`text` に貯める形でも同じに成り立たせる |
| `drop_empty_bundle` | `if not plan:` と次の行の `pending.write_text` | `run_bundle` の頭。F-1 は `run_bundle` の下の方 (execute の呼び出しと秒) だけを直し、この 2 行は触らない |
| `allow_linked_root`・`allow_linked_row` | `if destination.is_symlink():` (2 本が同じ目印) | `clear_row_evidence` の中。足すコードに同じ字句を書かない (1 回のまま) |
| `ignore_local_selection`・(週次) `skip_unknown_path` | `if bundle.partition("-")[0] in cpus:` | 触らない。足すコードに同じ字句を書かない |
| `allow_reuse` | `allowed = ("PASS", "FAIL",` | `collect` の中。触らない |
| `first_missing_only` | `raise MissingPrerequisites("\n".join(sorted(missing)))` | 触らない |
| `x86_pack_target`・`light_first`・`share_unmeasured`・`repack_filtered` | 束の割り当ての 4 行 | 触らない |
| (週次) `ignore_other_checks`・`skip_without_base` | 手元の選択の 2 行 | 触らない |
| `omit_evidence_upload` | 束の workflow の `/results/evidence/` | F は workflow に触らない |

fixture の側: collection_contract は `run_bundle(source, plan, args, {}, identity)` と `collect(plan, args, identity)` を直に呼ぶ。この 2 つの引数の形は変えない (働き手の数は `getattr(args, "mutation_jobs", 1)`、秒は `execute` の任意の引数)。

足す fixture と変異 (G9。collection_contract に 4 本、registry_fields に 1 本)。
並列の fixture は時間に依らせない。fixture は `ci.subprocess.run` を包みに差し替え、変異 2 本には別々のファイルを対象にさせ (木を共有する変異の下でも、Barrier より前に同じファイルの書き換えが競らない)、変異の段の verify の呼び出しを親の側の `threading.Barrier(2)` (期限付き) で待たせて、働き手 2 人が同時に中に居る状態を必ず作る。包みは呼び出しの `cwd` (木) を記録する。`ci.time.monotonic` は fixture の偽の時計にし、包みが Barrier を抜けるたびに 100 秒進める (ほかでは進まない)。これで、変異 2 本の秒の和は 300 以上、変異の段の壁時計は 200 と、割り当ての順に依らずに決まる。

| 変異 ID | 書き換え | fixture が見る事 (fail の文言) |
|---|---|---|
| `unordered_outcomes` | `pool.map(one, mutations)` の結果を逆順にする | 変異 4 本 (RED 3 本・UNDETECTED 1 本) の行で、`outcomes` の鍵とログの行が登録の順。さらに ID ごとに、結果・ログの診断の行・証拠 (`evidence/<行>/<構成>/<変異 ID>/` は UNDETECTED の 1 本だけにあり、中身がその変異の書き換えた値) が自分の ID の物である事 (「mutation outcome order」) |
| `share_mutation_tree` | `trees.append(extra)` を `trees.append(tree)` にする | 印のある行・働き手 2 人・別々のファイルを対象にする変異 2 本で、Barrier の中で記録した `cwd` が 2 つ別。同じ `cwd` が 2 回記録されたら失敗と確定する (「mutation trees are shared」) |
| `ignore_parallel_mark` | `if row.get("parallel_mutations")` を `if True` にする | 印の無い行・働き手 2 人・変異 2 本で、記録した `cwd` が 1 つ。Barrier は使わない (印を無視すると、空いている木は先入れ先出しなので 2 本目は必ず 2 つ目の木を取る) (「unmarked row ran in parallel」) |
| `sum_mutation_seconds` | 正常秒の引き算を変異の秒の和に戻す | Barrier と偽の時計の fixture で、行の `seconds` が 0、`mutation_wall` が 200 で、束の JSON が読める。引き算を和に戻すと −100 以下になる (「negative normal seconds」) |
| `parallel_on_cross` (registry_fields) | `validate` の environment の条件を外す | `linux-x86-cross` の行に印 → lint が拒む (「parallel_mutations outside python rows」) |

collection_contract の変異は F の分で +4 本 (D の +2、B の +5 と合わせて 40 → 51 本)。F-2 の後はこれも並列で回る。

### 9.6 見込み・受入・戻し方

- 見込み: 変異 1,824 秒 ÷ 4 = 約 460 秒 + 正常 108 秒 + 写し → collection_contract は 1,932 → 約 600 秒。checks-host は 34 分 → 約 11 分。run は x86 の側 (約 16〜19 分) が決める (K1)。
- collection_contract の verify が中でどれだけ CPU を使うか、正常 108 秒の重い所はどこか、は確かめていない (§11)。F-2 の最初に `verify_*` ごとの秒を測り、倍率が 2 倍に届かない時は PM に返す。

| 項目 | 中身 |
|---|---|
| `FIXED_MUTATIONS` | F-1 のコミットで、`tests/infra/collection_contract.py` の `FIXED_MUTATIONS` の collection_contract の並びに `unordered_outcomes`・`share_mutation_tree`・`ignore_parallel_mark`・`sum_mutation_seconds`、registry_fields の並びに `parallel_on_cross` を足す |
| 受入 (F-1、手元) | 印のある行が 0 本の状態で、collection_contract・registry_fields・landing_evidence を `--mutate` で回し、足した 5 本を含めて全部 RED。束の JSON の行の `seconds` と変異ごとの `result` が F-1 の前と同じ (秒は揺れの範囲) |
| 受入 (F-1 の候補 run) | 全件。全行 PASS・全変異 RED。どの行も `mutation_wall` ≒ 変異の秒の和 (働き手 1 人)。束の `durations` が前の run の ±10% |
| 受入 (F-2、手元) | §9.4 の 5 条件の記録。`--mutation-jobs 1` と既定を 2 回ずつ、その時点の全部の変異 (D・B の後なら 51 本) の結果が 4 回とも全部 RED |
| 受入 (F-2 の候補 run) | checks-host の `durations` が 2,033 → 900 秒以内 (K2)、`weight_warnings` が空 (K3b)、この run の所要が 20 分以内、host の束のジョブのメモリの山が 8 GB 以内 (§5.4 と同じ測り方)。K1 の終わりの値は、この後の全件の成功 run 5 本の中央値で閉じる |
| 赤の実演 (G12) | 使い捨ての枝で、collection_contract の変異 1 本の `fail` の文言を壊す → その変異だけ UNDETECTED で、残りの変異が全部回り、collect が赤、失敗のログと証拠が成果物にある。並列でも「全部回して全部挙げる」(G2) が保たれる事を見る |
| 戻し方 | F-2 は登録の 1 行を消す (直列に戻る。実行器はそのまま)。F-1 は revert。F-2 を先に戻せば F-1 は印の行が無く、動きは直列と同じ |

## 10. 触る既存の検査と固定の一覧（横断）

| 物 | C | D | A | B | F |
|---|---|---|---|---|---|
| `tests/support/gfx2_host.py` (約 140 本の入力) | 足す | — | — | — | — |
| `tests/infra/ci.py` (collection_contract・collection_contract_regress の入力と変異の対象) | — | collect に知らせ | — | run・collect・summary | execute・run_bundle |
| workflow 2 本 (collection_contract の入力。変更は全候補) | — | — | 1 行ずつ 2 コミット | 束の checks ジョブと collect ジョブを 1 コミットずつ (collect に `actions: read` と 2 つの一覧) | — |
| `tests/registry.toml` (registry_fields・test_registration・collection_contract の入力) | — | 重み 約 60 行、変異 +2 | — | 変異 +7 | 変異 +5、印 1 行 |
| `tests/infra/collection_contract.py` の `FIXED_MUTATIONS` (変異の ID の並びを実計画と完全一致で照合) | — | collection_contract に 2 | — | collection_contract に 5、landing_evidence に 2 | collection_contract に 4、registry_fields に 1 |
| `tests/support/registry.py` | — | — | — | — | 任意の欄 |
| `tools/ci/land_gate.py`・`tools/ci_fetch.sh` (landing_evidence の入力と変異の対象) | — | — | — | B-2 | — |
| `tests/support/media.py` (約 40 本の入力) | — | — | — | 8 行 | — |
| 変異の本数 (全件 869 本から) | ±0 | +2 | ±0 | +7 | +5 |

- 変異の目印 (`old`) がずれると `mutation target not unique` の ERROR で赤になる。各段の完了の条件に、触ったファイルを対象にする変異を `--mutate` で全部回す事を入れる (collection_contract・landing_evidence・週次の collection_contract_regress)。
- 検査の期待の出所は ci_v2 と registry_v2 の節。B-2・D・F-1 は同じコミットで節の文を直す (検査の登録の `spec` が指す見出しの名前は変えない)。
- 登録の任意の欄を足すのは F-1 だけ。registry_v2 の「仕様 §8 の 13 項」の後に任意の欄の 1 行を足す。

## 11. 確かめていない事と未決

確かめていない事 (段の中で測る):

| 事 | 測る段 |
|---|---|
| hosted の 4 vCPU での `run_cases` の倍率 (手元は 16 コアで jobs=4) | C-1 の候補 run |
| 載せた 9 本の変異 181 本が新しい形で全部 RED になる事 | C-1・C-2 の手元の受入 (gfx2_gf_preflight は `--gate weekly` で) |
| 429 の原因 (runner の像が持つアクションの写しから外れた版を取りに行った、という見立て) と閾値 | 分からないまま。A の上限と B の回し直しで受ける |
| ランナー喪失 (run 48556085177) の原因 | ログが取れず不明。B の回し直しで受ける |
| GitHub の回し直しの細かい動きと、ジョブの一覧の中身 | B-0 の 10 項 |
| collection_contract の verify の中の重い所と、4 並列の倍率 | F-2 の最初 |

決まった事 (2026-12-11、PM):

- **P-1** `max-parallel` は 8 を暫定値で入れる。429 がまた出たら 6 に下げて K1 を測り直す (§7.2)。
- **P-3** 回し直しを使う場面の決まり (環境の失敗に限る・summary の `attempts` を取り込みの記録に残す) は、スキル os32-ci-read に書く (§8.5)。
- **P-4** `run_host` を 1 回だけ呼ぶ約 130 本を `run_cases` に載せる件は別の票にする (この票の段に入れない)。
- **U-1** x86 の束の目安は 300 秒を維持する (この票の後の束は 11〜12 本)。目安を変えるのはユーザーの判断で、変える時は変異 `x86_pack_target` と `verify_placement` の期待を作り直す 1 段になる。

PM へ返す条件:

- **P-2** C-1 の候補 run で gfx2_packed_core (正常 + 変異) が 500 秒を越えたら、行ごとの秒・jobs の値・runner の CPU の数を添えて PM へ返す。場合の組で別の ID に分けるか (案 4) は、その計測を見た別の判断で、この票の段には入れない。
- B-0 の 10 項のどれかが想定と違った時 (§8.2)、D で実測が 900 秒を越える行が出た時 (§6.1 の 5)、`max-parallel` を 6 に下げて K1 を越えた時 (§7.2)。

この票に入れていない物: 案 5 (不採用)、案 6 (a)(b) (保留)。

## 12. 調べ方

- 所要: `gh run view --json jobs` (run 48659350859・48647752638)、run 48659350859 の `summary-1`、main 0695fa0ac の `plan --full --gate main --mutate` (出力はリポジトリの外)。
- 段 C の計測: `git archive` で取った main 0695fa0ac の写しをリポジトリの外に展開し、今の `run_host` が出す gcc の引数を記録して、今の組み方と §5.2 の形の試作を同じ場合で回した。実行ファイルは場合ごとに sha256 を比べた。試作はリポジトリに入れていない。
- 束の見積もり: summary の実測に手元の倍率を掛け、今の `pack_groups` をそのまま呼んだ。
- ソース・workflow・登録は読んだだけ。`docs/archive/` は読んでいない。

## 13. 照合 r1→r2 の変更

1. (P1) 全部の束が同じ古い媒体を使う穴: collect が、計画が選んだ像ごとに作ったジョブの最後の成功した実行の成果物の名前を確定し、束の `products` と比べる (§8.3 の (4)、§8.4)。
2. (P1) 最新の束の成果物が欠けた時に古い PASS を拾う穴: 「番号の最大」をやめ、ジョブの一覧の結論と試行で束の結果を選ぶ (`job_attempts`・`select_results`)。実行中・取消・欠落を B-0 の 8〜10 と fixture に足した (§8.2、§8.3、§8.6)。
3. (P1) land_gate が計画の選んだ像を見ない穴: 起動記録の像が `selection.powerpc` にある事と、名前が `attempts.products` のその像の名前と同じ事を求める。ci_fetch の VERIFIED の媒体も札の summary の名前で取る (§8.5)。
4. (P1) 足す変異が `FIXED_MUTATIONS` の完全一致で落ちる件: D・B・F の受入表と §10 に、足す ID と並びを書いた (§6.3、§8.7、§9.6)。
5. (P2) `marks.h` を最初の強制 include にし、`cflags` の `-D` の値に印の名前がある時と `-imacros` を helper が拒む。実行ファイルの比較を受入に必ず残す (§5.2 の 3、§5.3)。
6. (P2) 分割した組みの、組む引数・リンクの引数・目的ファイルの順・一時の名前・出力と例外を出す順を書いた (§5.2 の 3〜7)。
7. (P2) jobs は正の整数で、実際の数は `min(指定, 8, 件数)`。メモリは束のジョブのプロセス群の山 (cgroup の `memory.peak`) で測り、8 GB 以内 (§5.4、§9.2、§9.6)。
8. (P2) D の標本は成功した試行と `identity.attempt` の一致を確かめ、前後の比較は `--gate push`、900 秒を越える行は登録せず PM へ返す (§6.1 の 1・3・5)。
9. (P2) D の fixture に 900 秒超の束と未計測の行を足し、3 種の知らせと終了コードが変わらない事を見る (§6.3)。
10. (P2) `max-parallel` の 8 は暫定値で、縛るのも K4 も行列の単位。6 に下げる時は K1 を測り直す (§1、§7.2、§7.3)。
11. (P2) B の逆の実演と B-0 は、成果物を上げた後で落とす (PC-98 と PowerPC)。B-0 が 1 つでも外れたら B-1・B-2 を入れず、全体の回し直しのままにする (§8.2、§8.7)。
12. (P2) F の変異ごとの秒 (和) と壁時計 (`mutation_wall`) を分けて表に出し、`read_bundle` で検証し、例外で抜けた時も `finally` で残す (§9.2)。
13. (P2) F の fixture は親の側の Barrier と偽の時計で重なりと秒を固定し、ID ごとの結果・ログ・証拠の対応を見る (§9.5)。
14. (P2) K1 の終わりの値を全件の成功 run 5 本の中央値にし、K3 を K3a (D、host の束を除く) と K3b (F-2、全部) に分けた (§1、§6.3、§9.6)。
15. (P2) P-2 は「500 秒を越えたら計測を添えて PM へ返す、ID の分割は別の判断」。P-1 は 8 を暫定、P-3 はスキル os32-ci-read、P-4 は別の票、U-1 は 300 秒を維持 (§11)。

反論: なし (15 件とも採った)。

## 14. 照合 r2→r3 の変更

1. (P1) `filter=latest` の `run_attempt` は公開の仕様に決まりが無い: B-0 の 8 で実物を見て、試行別の一覧も保存する。外れたら全体の回し直しのまま。試行別の一覧で決められると観測できた時だけ入力を替える (§8.2)。
2. (P1) 一覧の取得の失敗・不正: CI の入力を 3 つで 1 組にし、欠け・空・ページの件数の食い違い・不正な一覧は ERROR。取得の失敗では `verified` が出ない (§8.3)。
3. (P1) 選んだ媒体を読む束が 0 本でも札が出る穴: 成果物の一覧で、確定した名前の期限切れでない実体がちょうど 1 つある事を見る。変異 `skip_product_listing` を足した (§8.3 の (4)、§8.4、§8.6)。
4. (P1) 旧形式の札と媒体の無い札: ci_fetch の決め方を表にした (旧形式は `attempts` の鍵が無い時だけ同じ試行の名前、`pc98` が無ければ MISSING で `--media-ancestor` を維持、形の合わない新形式は拒む)。land_gate は `attempts` の無い summary を拒む (§8.5)。
5. (P1) `accept_unselected_image` の fixture: 選んでいない像の有効な媒体を札にも載せた矛盾の fixture にし、所属の確かめを名前の照合より先に行って診断を分ける (§8.5、§8.6)。
6. (P1) R5 との衝突: A を A-1・A-2、B-1 を B-1a (実行器)・B-1b (束の checks ジョブ)・B-1c (collect ジョブ) に分け、どのコミットの後も普通の run が通る順にした。plan は出力でなく `plan-*` から選ぶ形にして、呼び出し側の 3 ジョブを触らない (§4、§7.2、§8.1、§8.3)。
7. (P2) B-0 の仕込みを run ごとの表 (α・β・γ) にし、取消は run の結論と札の不在で判定する (§8.2)。
8. (P2) 落ちた束の最新の試行の結果は、行・ログ・証拠を集計に出し、合格はジョブの結論で止める (§8.3 の `select_results`、§8.4)。
9. (P2) 戻した後に古い道具で扱える run と、全体の回し直しが要る run を書いた (§8.7)。
10. (P2) `settle` の出す順を fixture → `sources` の順 → リンク → probe にし、組みを失敗させた時の出力と終了コードの比較を受入に足した (§5.2 の 7、§5.5)。
11. (P2) メモリの合否は cgroup の `memory.peak` だけで決め、RSS の和は参考の値。読めない runner では合否を出さず PM へ返す (§5.4)。
12. (P2) `check_prerequisites` が書く行にも `mutation_wall=0` を入れ、前提不足の診断が残る事を fixture で見る (§9.2)。
13. (P2) 木の分離の fixture は別々のファイルを対象にする変異 2 本にし、`cwd` の重複で失敗を確定する (§9.5)。
14. (P2) K1 の中央値は、F-2 の後の適格な `wt/int-*` の run を古い順に連続で 5 本 (§1)。

反論: なし (14 件とも採った)。

## 15. 照合 r3→r4 の変更 (ユーザー決定で 4 回目)

1. (P1) `plan-*` に切り替えると束の準備の 2 手順 (ISO の道具の導入・`media`) が古いパスを読む件: 取った直後の `select-plan` の 1 手順で、検証した plan を今と同じ `planned/plan.json` に 1 度だけ置き、2 手順と実行器が共有する。実行器の `run` は `--plan-file` のまま (§8.3)。
2. (P1) `read_bundle` が collect の試行とのまるごとの一致を求めて試行 1 の束を拒む件: CI の経路では、束ごとに一覧で確定した試行を期待の値に置いて渡す (plan の比較も同じ)。新旧の束が混ざる成功の fixture を足した (§8.3 の (3)、§8.6)。
3. (P2) 束の JSON に `plan_attempt` を残し、collect が自分の選んだ plan の試行と比べる (§8.3、§8.4、§8.6)。
4. (P2) B-0 の 2 を、媒体の名前が α では試行 1 のまま・β では試行 2 に変わる、に分けた (§8.2)。
5. (P2) 組みの失敗の比較は診断の本文・順・終了コードにし、`CalledProcessError` の行 (一時のパスと引数) は比べない。`fail` の文言がコマンドの表記に依らない事を確かめる (§5.5)。
6. (P2) `timing` は行の先頭で空にし、免除の行と collect の NOT_RUN の行にも `mutation_wall=0` を入れる (§9.2)。
7. (P2) 一覧の中の `id` の重複を拒み、2 ページに分かれた一覧の fixture を足した (§8.3、§8.6)。

反論: なし (7 件とも採った)。

## 16. 照合 r4 の後の直し (PM 決定 2026-12-11)

照合 r4 は r3 の 7 件を反映済みと認め、残りは次の 3 件。PM 決定で、これを直して確定とし、照合はもう回さない。

1. (P1) `select-plan` の呼び出しに `--mutate --gate "$GATE"` を渡し、後ろの `run` と `identity` の条件を揃える (§8.3)。
2. (P2) ジョブと成果物の一覧を取る手順を `if: always()` にし、先の成果物の取得が失敗した後も実行する。取得の失敗の時は `verified` を出さず、ERROR の集計を残す (§8.3)。
3. (P3) collect の入力の誤りの条件を、必須のジョブの欠落と一覧の中の `id` の重複を含めて、1 つずつ独立した条件として書き直した (§8.3)。

## 17. C-1 の取り込みで後の段へ送る項目

| # | 出所 | 中身 | 送り先 |
|---|---|---|---|
| S-1 | C-1 の sol レビュー P3 | `settle` は手順ごとに stdout を出してから stderr を出す。CI のように親の出力が合流している時、同じ手順が stderr → stdout の順に書くと、ログの順が今の `run_host` (子が親の fd に直に書く) と逆になる。合否・例外・終了コードは変わらない。直すなら手順ごとに両方のストリームを 1 本に合わせて貯め、書いた順で再生する (§5.2 の 6・7 の文を直す) | 閉じた (直さない)。設計者の観測 (2026-12-11): 今の 9 本の正常と変異 181 本の 11,520 手順で stdout に書いた手順は 0、実行器は `stderr=STDOUT` の 1 本で最後の行と `fail` の部分一致だけを読む。開け直すのは、載せる fixture に「fd 2 に書いた後も fd 1 に書く」道を足す時か、cflags に gcc・ld が stdout に書く引数を足す時 (その時は親の fd 1 と 2 が同じ時だけ 1 本に貯める) |
| S-2 | C-1 の sol レビュー P2 (C-1 で直した) | §5.3 の拒否に `-Wp,`・`-Xpreprocessor`・`@応答ファイル` を足した (`marks.h` より前に効く間接の前処理引数)。起動の `OSError` は手順の結果に持ち、`settle` が最初に失敗した手順の例外として上げる | 記録だけ (C-2 の 7 本の cflags に該当は無い) |
| S-3 | D の設計者の追記 (§18) | 週次だけの構成 24 行 (x86 11、ppc 13) に重みが無い。候補の run には出ず K3a に効かない。週次の collect の `unmeasured` の知らせは赤にならないので許容 (PM 判断 2026-12-11) | 週次だけの構成の重みは、週次の成功 run を標本にして別の作業で |

## 18. D の実装の時の追記 (設計者 fable、2026-12-11)

astra が D で止まった 1 件 (§6.1 の 2 の対象の 13 行の列挙に、設計の後に本線の 400c4b7d5 で足された gfx2_pixel_ops / powermac が入っていない) への答え。

- §6.1 の 2 の対象を、名前の列挙から「標本の登録で重みが無い行」(§6.2 の `unmeasured` と同じ条件) に改めた。gfx2_pixel_ops / powermac は `ppc_seconds = { powermac = 5 }` (正常 2.290 + 変異 1.831 = 4.122 秒の切り上げ)。標本の 110 行で設計の後に足されて重みが無い行は、この 1 行だけ (登録の 3 版を機械で照合)。
- 標本の後に main へ足された行が D の候補 run に `unmeasured` で出たら、その run の summary を §6.1 の 1 の条件で標本にして、同じ規則で足す。
- 送り (PM へ、D に入れない): 週次だけの構成 24 行 (x86 11、ppc 13) にも重みが無い。候補の run には出ないので K3a に効かない。登録するなら週次の成功 run を標本にする別の作業。
