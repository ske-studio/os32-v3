# collection_contract の 1 回あたりの照合を軽くする (設計票)

> 状態: **確定 (2026-12-12、sol 照合 3 回)** — 起草 astra (gpt-6.3-astra)。往復の稿と照合は ~/os32-tmp/run/cc-speed/ (DESIGN.r1〜r3・REVIEW.r1〜r2) と ~/os32-tmp/run/cc-speed-rv3/。ユーザー決定 2026-12-12「ok」(照合を軽くする段を CI の流れに足す)
> 完了の基準: §5.3 の性能の受入 (CI で案 C の bundle-host ≤ 800 秒、案 C に 5 本足した版 < 900 秒) と、変異 46 本・週次 8 本の変異ごとの終了コードと最後の診断が基点と一致
> 上位: [CI_SPEED_DESIGN](CI_SPEED_DESIGN.md)


2026-12-12 改稿。基点は main `6d5b3229169e8308b09c17e3ea5243ef710af07c`。
§2 と §4 前半は r1 の基点 `d7c9eb471a0904a0a320f028fd81951da367b48e` の内訳・試算で、ログの起点は `/home/hight/os32-tmp/run/cc-speed/`。r2 の手元の実測は §4 後半、性能受入は §5.3、指摘への対応は末尾に記す。r3 は設計の改稿のみで、計測用 CI は未実行。
ユーザー決定は CI の高速化にこの段を加えること。今回の依頼で性能の判定値を指定。方式・段名と計測用 CI の起動方法は §6 の提案。
根拠は `docs/design/tools/ci/CI_SPEED_DESIGN.md` §1・§9、`ci_v2.md` §6、`docs/POLICY_CI.md` G2・G3・G13・G14・R3・R8、`docs/POLICY_DEV.md` §10、登録の仕様 `docs/decisions/ppc/PPC_SHELL_ALIGN_X86_DESIGN.md`「製品の収集計画」。

## 1. 判断の要点

**C（照合の順を変え、同じパスの書式判定を一度にする）を推奨する。** 変更先は `tests/infra/collection_contract.py` だけ。正常回の重複計算を減らし、変異が壊した箇所に早く到達する。正常と変異で同じ verify を通す。新しい並列処理、永続キャッシュ、変異 ID ごとの分岐は不要。

依頼票の CI run 48957905334 → 48971846942 で正常行が 68 → 91 秒、変異の壁時計が 656 → 949 秒。後者の host 束 1,084 秒のうち残りは約 44 秒。ほかの行が同じなら正常と変異の合計を 1,040 → 856 秒以下で 900 秒に収まる。§5.3 の C 単独の条件には同じ仮定で 756 秒以下が必要になる。F-2 の並列化後に一度 796〜875 秒まで下がったが、上側の余裕は 25 秒しかなかった。これらは PACK の値で、今回 CI は起動していない。

## 2. 何に時間がかかるか（r1 の計測）

測定場所は `/home/hight/os32-tmp/run/cc-speed/`。以下のログ名はすべてここからの相対パス。実木は読み取りだけ。preflight は全項目 OK（`preflight.log`）。フォントは揃っていたため書き込みを伴う修復は行っていない。Python 3.14.4、CROSS_DIR=/home/hight/opt/cross、HOST32_RUNNERS=qemu、TMPDIR は同じ run ディレクトリ。HEAD から一時コピーを作り、保管文書・ハード資料・サブモジュールの中身は展開せず、登録検査と同じく追跡名だけを .check-index.json に渡した。

`python3 -B tests/infra/collection_contract.py local verify` の正常終了は **82.46 秒**（`base.log`、`base.time`）。fixture の故意の削除に伴う git の fatal、集計の失敗例や UNDETECTED は内部で期待する出力。外側の終了コードは 0。以下は別の完走。計時の負担と同時実行の負荷が違うため、各列の内訳をその回の合計に対して読む。親子は重複する。

| 対象 | perf_counter の累積秒 | cProfile の累積秒 | 回数・範囲 |
|---|---:|---:|---|
| verify | 163.88 | 337.19 | 1 |
| verify_selection | 162.34 | 335.32 | 1 |
| ├ verify_fixed_plans | 102.10 | 259.97 | 1、固定計画の CLI を 96 回 |
| ├ image_dependencies | 31.14 | 24.57 | 1、宣言済みの像の調査 |
| ├ impact（固定計画・削除例の外） | 20.79 | — | 5,110、うち追跡パス 5,081 |
| ├ verify_deleted_paths | 4.52 | 4.69 | 1 |
| └ verify_candidate_registry | 0.18 | 0.44 | 1 |
| verify_mutation_workers | 0.37 | 0.44 | 1 |
| verify_link / placement / plan_files / weight_warnings | 0.010 / <0.001 / 0.029 / 0.004 | 各 0.11 以下 | link は 3 回、他各 1 |

- `time-base.time` の固定計画の内側では `ci.main` が 96 回 79.78 秒、`comparison` が 102 回 64.04 秒、`manifest` が 96 回 19.61 秒。`comparison_inputs` が 23.27 秒、`validate` が 108 回 23.42 秒。git 呼び出し 1,697 回の 23.96 秒は各関数内にも含まれる。外側の 96 計画だけでなく直接呼ぶ比較や異常系も数えている。
- 全体の `base.prof` と `profile-summary.log` では `Inventory.__init__` 224 回 120.17 秒、公開パス用の match 約 276 万回。主に追跡名と SDK のパターン数に依存する。登録行の増加だけでは説明できない。リビジョンごとに追跡名・宣言が変わり、削除時は旧版も使うため、作業ディレクトリを鍵に Inventory を共有する案は採らない。
- `registry.validate` は全体で 117 回 78.84 秒。うち `relative` が 1,290,865 回 55.51 秒。登録の仕様書・構成別入力・変異対象の文字列を Path に繰り返し変換している。`impact` は全体で 5,216 回 36.79 秒、sources 照合の生成式は約 5,534 万回。プロファイルの秒を通常の短縮秒にそのまま使わない。
- `verify_fixed_plans` にはすでに全文を鍵とする TOML 2 件・YAML 4 件の局所キャッシュと deepcopy がある（94d549465）。解析後も基点の検証・候補との差・選択・出力は毎回計算する。F-2 の手元の 44 秒中 30 秒という参照値とは版も負荷も異なる。

### 登録件数の影響

登録は 295 行（`[[check]]` 単位）、355 構成、sources 合計 10,404、config_sources 延べ 9,349、変異 1,761。F-2 の手元の基点 025593745 は順に登録 291、sources 10,104、config_sources 9,345、変異 1,692。件数差だけで CI の 23 秒増を説明できるとは言えない。

`scaling.log` は gfx2_upload_copy（1 構成、sources 17、変異 5）を ID と変異 ID を変えて追加した合成入力。各 3 回のプロセス CPU 秒の中央値。全体の正常試験とは別に、同じ追跡名の 20 件おき 255 パスとその先頭 50 パスで計測。impact の宣言済み像は空に固定し、登録走査の増分を見る。追加行に config_sources はない。

| 処理 | 295 行 | 300 行 | 445 行 | 590 行 |
|---|---:|---:|---:|---:|
| impact ×255 | 0.844 | 0.900 | 1.122 | 1.450 |
| direct_checks ×50 | 0.179 | 0.167 | 0.228 | 0.288 |
| TOML 解析 1 回 | 0.257 | 0.240 | 0.400 | 0.466 |
| deepcopy 1 回 | 0.018 | 0.015 | 0.039 | 0.038 |
| validate 1 回 | 0.193 | 0.147 | 0.173 | 0.210 |
| 同じパスの判定を再利用した validate 1 回（充填後） | 0.034 | 0.037 | 0.051 | 0.047 |

`impact.py` は各パスで全行の sources・spec・各構成をたどる。大きさは概ねパス数 ×（登録行数＋入力数＋構成数）。`direct_checks` は差分パスごとに構成別入力・変異も走査する。`ci.manifest` は全行の入力と該当変異を展開し、`validate` と解析・複製は登録の総量に応じて増える。一定の幅の行を加えると走査量はほぼ一次で増える。5 行差は測定の揺れに埋もれ、実時間が毎回一定の傾きで増えるとは言えない。

## 3. 比較する三案

### A　固定計画の中だけで登録パスの書式判定を再利用する

基点の `tests/infra/collection_contract.py` の `verify_selection` で、固定計画を呼ぶ間だけ次の形にする。内側の関数と局所変数は新設。A は元の位置、C は B の移動先で使う。

```python
from functools import cache
from tests.support import registry
original = registry.relative
cached = cache(original)

def relative(name):
    return cached(name) if isinstance(name, str) else original(name)

with patch.object(registry, "relative", relative):
    verify_fixed_plans(registered, inventory)
```

鍵は正規化前の文字列、値は現行 `tests/support/registry.py` の真偽だけ。空白・絶対パス・親参照・表記の検査で、ファイルの有無、root、SHA、gate、順序に依存しない。配列や辞書などは元の関数にそのまま渡し、ハッシュ化しない。例えば仕様書パスが配列なら `relative` が False を返し、`validate` の `ValueError("invalid spec path")` に至る。`original` を patch 前に捕まえるので再帰しない。固定計画を抜けると元に戻り、失敗時も同じ。`verify_candidate_registry` は範囲外。将来 `relative` がファイル状態に依存する時は再利用を外す。

検証単位は毎回全行。重複 ID、構成との対応、旧登録の欠落・不正、仕様書と本体の存在、変異の定義は今まで通り。validate の戻り値、行・辞書、Git の結果、plan は保存しない。スコープを抜ければ patch が戻る。変異ごとに別の Python で空から始まり、ファイルへの保存はない。r1 で試しに選択照合全体に広げた測定（`time-relative.time`）では固定計画の validate が 23.42 → 7.42 秒。ただし全体は 163.88 → 166.46 秒で、像の依存調査などの揺れが上回った。全体への採否は範囲を絞った C で比べる。

### B　独立した照合の順序だけを変える

1. `tests/infra/collection_contract.py` の `verify` の `verify_selection()` を、実行器・集計・workflow の照合と一時ディレクトリの片付けが完了した後に移す。リンク・束の割り当ては先頭に残す。
2. 同  の `verify_selection` の `verify_fixed_plans` を、個別の製品・削除・全件の例を通した直後、`spec_paths` と追跡パスのループの前に移す。手書きは移動 2 行と意図のコメント約 2 行。

実行器側は別の仮データで動き、選択の結果を読まない。固定計画が使う登録、inventory と declared_images は移動先でも設定済み。固定計画の Git は専用の一時ディレクトリで、patch は戻してから全パスに進む。新しい条件分岐はない。最初の不一致で Failure を返す現行の動作を使う。正常時と異常を見逃した時は最後まで全照合を通る。異常が複数ある時は最初の診断が変わり得るため、登録ごとの fail と基点の最終診断の両方を照合する。正常ログ中の試験群の順も変わる。外側の変異の順、残りの変異の実行、失敗ログ・証拠の収集は変わらない。

- 登録順の 9、14、15、20、41〜46 番（計 10 本）は、従来は選択照合の完了待ち。変更後は実行器側で止まる。例は `omit_evidence_upload`、`forward_red`、`sum_mutation_seconds`。
- 16、18、21〜40 番（22 本）は固定計画で失敗する。追跡パスの一巡を待たずに済む。17 番 `drop_declared_configs` は逆に固定計画を通ってから全パス中で止まる（r1 の単体確認 `drop-test.log`）。残り 13 本のうち1、4〜8 番のリンク・配置関係は同じ、個別の選択例 7 本には軽い実行器の分が上乗せされる。
- 変異別の省略指定を導入すると、将来の追加分や複数箇所に効く変更を分類し続ける必要がある。現行の RED 条件は終了 1 と出力全体への期待語の出現（`tests/infra/ci.py`）。`derive_media_from_rows` の `media` は正常出力にも含まれる。別の失敗で終了 1 になっても RED が付く場合があり、§5 では変異ごとに最終診断まで比較する。

### C　B の順序と A の再利用を組み合わせる（推奨）

移した固定計画の呼び出しを A で囲む。試作差分は追加 15 行（空行・移動分込み）、削除 2 行。B だけでは正常回の走査は減らず、A だけでは変異の多くが重い照合を終えるのを待つ。C は両方の処理を減らす。変更箇所は `/home/hight/os32-tmp/run/cc-speed-r2/candidate.diff.log`。登録、期待値、変異、実行器、workflow、製品には変更を加えない。F-2 の木の分離と並列数を維持し、内側は sys.argv、os.environ、ci.ROOT、標準出力、同じ Git 作業木を書き換えるため直列に保つ（G13）。

## 4. 試作の結果と CI の見込み

### 同時に開始した正常回の比較（r1）

r1 は文字列だけを渡す入力で直接キャッシュした旧試作。非文字列を通す分岐を加えた r2 とは版も異なる。

別の一時コピー 3 本で `verify("local")` を直接呼び、関数の前後で経過時間と CPU 時間（子プロセス込み）を測った。変異の測定も走っている高負荷下で各 1 回。秒の絶対値は §2 と比較しない。

| 正常回 | 経過秒 | CPU 秒 | 固定計画の CPU 秒 | validate の CPU 秒 |
|---|---:|---:|---:|---:|
| 現行 295 行 | 249.17 | 135.19 | 76.32 | 20.86 |
| C 295 行 | 215.80 | 121.45 | 62.03 | 5.61 |
| C 300 行 | 227.15 | 123.35 | 62.30 | 5.73 |

3 本とも正常終了し、Inventory 224 回、impact 5,216 回、validate 117 回。現行と C の固定計画 96 件（gate・パス・構成・製品・変異）と入力移動例 4 件の出力は順序込みで一致した。計画 JSON 全体を比較したわけではない。追加 5 行は §2 と同じ合成データを登録に追記した計画照合だけで、実際の新検査の実行時間を含まない。ログは `paired-{base,both,grow5}.time` と同名の .log、`paired-compare.log`。

### CI の試算（r1、秒）

| 案 | 正常 1 回 | 変異 46 本の壁時計 | host 束 | 手書き |
|---|---:|---:|---:|---:|
| 現行（run 48971846942） | 91 | 949 | 1,084 | — |
| A　パス判定だけ | 82〜86 | 873〜905 | 999〜1,035 | 約 11 行 |
| B　順序だけ | 91 前後 | 543〜594 | 678〜729 | 約 4 行 |
| **C　併用** | **82〜86** | **495〜572** | **621〜702** | **約 15 行** |

行数は r2 の見積もり。秒の表は 4 並列を仮定した二つのシナリオの概算。信頼区間や保証値ではない。ほかの host 行等を 44 秒で固定した。新しい host 検査の本体を回す場合はその分も足す。C で正常と変異がともにさらに 10% 延びると 679〜768 秒。CI の runner、並列数、Git・コピーの待ち、実際に増える入力・構成・変異に左右される。

**試算法**（`forecast.log`）。変異は検出位置が違うので正常秒を 46 倍しない。

1. 現行の正常回を 1 とする。上の同時測定から、個別例・像の用意等 0.28、全パス等 0.11、先に動かす軽い例 0.01、固定計画 0.60 と近似。C の CPU 削減 10% を固定計画から引く。効果が薄い場合は順に 0.35、0.08、0.025、0.545、削減 6% と仮置きした。
2. `/home/hight/os32-tmp/run/ci-speed-f2/serial-{1,2}/bundle-all.json` の各変異の秒を使い、同じ 46 本のどこまで進むかを推定。固定計画の前半の 16 番を 3%、終盤の 38 番を 100% として間を時間に比例させ、範囲外を両端に丸める。17 番は全パスの 65% で失敗と近似。個別の選択例は 12 番に対する時間比（上限 1）、リンク・配置の 6 本は終盤まで進む 10 本の中央値に対する比。古い版の秒は相対位置だけに使った。
3. 各案で最初の失敗までに通る区間だけを足し、登録順に空いた働き手へ割り当て、最後に終わる秒を求める。CI 変異壁時計は 949 ×（各案の最終秒 ÷ 現行の最終秒）。正常は 91 ×（1 − 削減率）。8 並列も同ログに参考として残した。コピー時間を独立には推定していない。


### r2 の試作と測定条件

ログの起点は **`/home/hight/os32-tmp/run/cc-speed-r2/`**。実木は読み取りのみ。基点一致、フォントを含む preflight は全項目 OK（`preflight.log`）。Python 3.14.4、`CROSS_DIR=/home/hight/opt/cross`、`HOST32_RUNNERS=qemu`、TMPDIR はログの起点。基点を git archive で一時展開し、保管文書・ハード資料・外部サブモジュールの中身を除外。読み取り用の Git オブジェクト参照と独立した index を一時コピーに用意した。3 版とも CLI の SHA は基点を示す。版の違いはコピー内の未コミット差分で、`candidate.diff.log` と `methods.log` に記録した。

| 版 | 登録 | 構成 | sources 延べ | 登録変異 | 追跡名 |
|---|---:|---:|---:|---:|---:|
| base（基点） | 296 | 357 | 10,663 | 1,783 | 5,084 |
| candidate（C） | 296 | 357 | 10,663 | 1,783 | 5,084 |
| grow5（C に 5 本追加） | 301 | 362 | 10,748 | 1,808 | 5,089 |

- `prepare.log` で 3 版とも lint 成功。grow5 は `gfx2_upload_copy` を 5 本複製し、検査 ID と変異 ID に `_0`〜`_4` を付けた。同名の検査本体も複製して追跡名に加えた。各 1 構成・17 入力・5 変異。追加分の本体と 25 変異は x86 の束に属し、今回の測定対象は登録増が host に及ぼす費用。新しい host 検査を実行する場合の費用は含まない。
- `plans.log` と `plans/<gate>/<版>/plan.json` で基点と C の全件計画の entries が順序込みで一致。main・push 各 124 構成、weekly 357 構成。grow5 では 129・129・362 構成。3 版の main の host は同じ 10 行・変異 96 本（うち `collection_contract/local` が 46 本）。登録の一部だけを選んだ束は用いない。
- `relative.log` は試作から patch 部分を抜き出し、配列・辞書・None・数値・真偽値・不正パス・有効な文字列とその反復を元の関数と比較。配列の仕様書パスで同じ ValueError、範囲外で関数の復元も確認した。
- `tests/infra/ci.py` は通常 RED の出力を証拠に残さないため、**計測用コピーのみ**全版共通で `run_mutation` の verify 直後に記録を加えた（`trace.diff.log`）。CLI 最上位だけで変異 ID 別に終了コードと未加工の結合出力を保存し、判定・実行順は変更しない。記録の費用も測定値に含む。
- r1 の週次対象は `run_bundle` 直接呼び出しで `identity.gate=main` だった。週次の根拠には数えず、今回は §5 の週次 CLI を使った。r1 の単一行の実測は基点 119.4 + 755.5 秒、旧 C 210.4 + 393.3 秒だった。これも今回の host 束の成否には使わない。

### r2 の手元の実測（秒、参考値）

3 版とも §5.1 の CLI を使った。main は `--full --bundle host --mutation-jobs 8 --mutate`、週次は `--gate weekly --check collection_contract_regress --mutate`。各 1 回。表の「ほか」は束から主対象の正常秒と変異壁時計を引いた値で、他の 9 行と行間の時間を含む。右端は別実行で、host の合計には含まれない。

| 版 | 主対象の正常 | 主対象の mutation_wall | ほか | bundle-host | 週次 1 行の束 |
|---|---:|---:|---:|---:|---:|
| 基点 | 39.71 | 548.40 | 390.60 | 978.71 | 84.73 |
| C | 84.90 | 368.63 | 416.12 | 869.65 | 140.39 |
| C に 5 本追加 | 87.23 | 219.84 | 155.53 | **462.60** | 259.72 |

- 3 版の証拠は `/home/hight/os32-tmp/run/cc-speed-r2/{base,candidate,grow5}-main/bundle-host.json` と `/home/hight/os32-tmp/run/cc-speed-r2/{base,candidate,grow5}-weekly/bundle-all.json`。各ディレクトリの `cli.log` にコマンドと終了コード、`summary.json` に gate・結果と壁時計、`trace/` に変異ごとの生出力がある。主対象の正常秒は木のコピー・build を含む。3 版とも main は `10 rows rc=0`、週次は `1 rows rc=0` で、各 CLI ログの末尾は `exit=0`。
- 基点から C で変異の壁時計は 179.77 秒減った。正常回は 45.19 秒延びた。2 つを合わせると 588.11 → 453.54 秒。host 全体では 109.06 秒短縮し、基点の予算警告が消えた。手元の候補は 869.65 秒。両版とも §5.3 の CI での合否は未判定。
- 基点と C は実行時間帯が重なり、5 本追加版は両者の終盤に開始した。週次や別計測も一部重なる。手元の他行のうち `landing_evidence` が基点 330.4 秒、C 338.5 秒を占め、r1 の CI 試算で置いた「ほか 44 秒」とは負荷が異なる。正常回の短縮、5 本だけの限界費用、CI での秒数はこの比較から断定できない。
- 5 本追加後は手元の 1 回で 10 行 PASS・96/96 RED、束は 462.60 秒（`compare-grow5.log`）。この回の `landing_evidence` は 114.8 秒。ほかの行でも待ちが短く、C より 5 本追加版が速いことを追加の効果とは解釈しない。追加版の `restore_cpu_bundle`・`full_public_contract`・`ignore_forced_selection` の診断には新しい 5 構成が過不足なく現れた。登録が異なるため、同一登録での診断一致の判定は基点と C の対で行う。

### 診断と計画の照合結果

1. `compare-main.log` で基点と C の正常時の固定計画 96 件と入力移動例 4 件は順序込みで一致。正常ログのこの比較だけ、標準エラーの途中混入に備えて r1 と同じ既知の Git 診断 3 件を除いた。変異の出口は加工前の出力で判定した。主対象 46 本は両者とも登録順で RED、各終了 1。週次 8 本は 3 版とも gate が weekly、行 PASS、全件 RED、終了 1 と最終行が初回から完全一致（`compare-weekly.log`）。
2. `derive_media_from_rows` は両者とも `userland/rust/libos32gui/src/lib.rs` で、PowerPC の期待 6 構成に対し実際が空という同じ製品選択の診断。文字列 `media` は正常ログにもあるため、期待語の有無だけで同一の検出と判断できない。
3. 初回の最終行は主対象の **41/46 が文字列一致**。集合の表示順だけが違う `restore_cpu_bundle`・`full_public_contract`・`overwrite_path_union`・`ignore_forced_selection` は欠落・余分の各集合が同一。`stop_on_old_declaration` は一時 Git の SHA だけが異なった。両版でこの 5 ID を個別に build、変異、verify し、`PYTHONHASHSEED=0` で前 4 本が完全一致。最後の 1 本は依然 SHA が違い、`seed.log` の比較は失敗した。これだけ両 Git 日時もそろえて再照合し、SHA を含め完全一致（`dated.log`）。**同じ条件での個別確認を含めて 46/46 一致**（`strict.log`）。追加照合の秒は束に足さない。
4. 範囲を host 全体に広げると、初回は 89/96 の最終行が完全一致。上記 5 本のほか `landing_evidence` の 2 本にも一時 SHA の違いがあり、日時をそろえた `landing.log` では一致。補助集計の初版は期待語が最終行にもあると仮定し、多行診断の `cross_non_docs_media` で止まった。期待語を出力全体で検査し、最終行を独立に比較して **96/96 一致**（`strict-all.log`）。判定コードには変更なし。`compare-main.log` と `compare-grow5.log` の別検査の MISMATCH はこの一時 SHA 2 件。追加版は性能測定用で、日時固定の再照合対象は基点と C だけ。

今回は設計と試作に限る。A・B 単独の通し、実装時の直列対照と並列反復、同一木での連続正常回、CI とそのメモリ、実登録後の計測は未実施。実木にソース変更はなく、機種ビルド・層検査一式・起動は対象外。CI の完了判定は残る。

## 5. 実装の単位と受入条件

**実装は F-2 の後の一段を推奨する。** 仮称「collection_contract の照合短縮」。変更は §3 C の 1 ファイルで、計測用の記録を実装に含めない。PM が `docs/design/tools/ci/CI_SPEED_DESIGN.md` に段名、前後の値、run 番号を 8〜12 行程度記録する案。並列対象の追加と独立に判定できる。

### 5.1 手元の機能・診断比較の入力と実行条件をそろえる

実装基点と候補、その候補に §4 の 5 本を追加したものを別の一時コピーにする。登録と本体、対象外の差分がないことを確認し、同じ Python、同じ CPU・メモリ条件、同じ並列数で実行する。出力先は毎回空の別ディレクトリを使う。実装時は 3 版で同じ `PYTHONHASHSEED=0` を指定し、一時 Git の日時も固定する（例として `GIT_AUTHOR_DATE` と `GIT_COMMITTER_DATE` をともに `2026-12-12T00:00:00Z` にする）。これらは手元の診断比較用に限る。

```sh
python3 -B -m tests.infra.ci lint
python3 -B -m tests.infra.ci plan --full --gate "$gate" --mutate --output "$plan_out"
python3 -B -m tests.infra.ci run --gate main --full --bundle host --mutation-jobs "$jobs" --mutate --output "$host_out"
python3 -B -m tests.infra.ci run --gate weekly --check collection_contract_regress --mutate --output "$weekly_out"
```

- plan は main・push・weekly の 3 回。基点と候補は SHA などの実行識別情報を分離し、entries 全体（順、検査、構成、束、入力、変異）を比較する。固定例の 96 計画は gate・パス・構成・製品・変異まで、入力移動例 4 件も順に比べる。候補の正常 verify は同じ木で連続 2 回通す。
- host は 3 版とも同じ main の全件、変異あり。計画から host を抜き出し、行・構成・適用される変異 ID と順を実行記録と照合する。5 本追加後も同じ host 集合で、追加した x86 構成が全件計画に含まれることを確認する。登録の行数、計画の構成数、変異数を記録する。
- 週次は全版で上記 CLI を使用し、bundle と summary に `identity.gate == "weekly"` かつ `mutate == true` が残ることを確かめる。週次専用の行が除外されず、正常 PASS と登録 8 本の実行を確認する。
- 実装時は基点・候補で `python3 -B -m tests.infra.ci run --check collection_contract --all-configs --mutate --output "$out"` を `--mutation-jobs 1` 付き 1 回と既定 2 回でも比べる。週次は登録どおり直列。並列版のメモリが CI runner の上限を超えないことも確認する。

### 5.2 同じ不具合で止まったことを確かめる

1. 各版の一時コピーで §4 の記録を有効にする。並列の完了順に依存せず、検査・構成・変異 ID ごとに `proc.returncode` と `proc.stdout` を保持する。対象の構成は両検査とも local のみ。記録先を版・実行ごとに分け、RED の場合も残す。通常の行ログや結果 JSON の RED 表記だけから最終診断を推定しない。
2. 登録、計画、結果、記録の ID を突き合わせる。重複・欠落・余分・結果順の違い、正常回の失敗、UNDETECTED・ERROR は不可。各 ID が RED、終了 1、未加工出力に登録の fail があることを要求する。基点と候補で、各 ID の **終了コードと最後の空でない診断行全体**（`proc.stdout.rstrip().splitlines()[-1]`）を対にして照合し、空出力は不合格とする。
3. 文字列の一致を先に調べる。順不同の集合表示だけが異なる場合は、元の両行を残し、`plan … rows: missing …, extra …` の二つの集合についてだけ要素を比較する。パス・gate・欠落と余分の区別・全要素を保存し、差のあった ID は同一の固定 seed で再現し文字列の一致まで確認する。一時コミットの SHA に差が出た場合も、該当 ID の両版で日時をそろえ、SHA を含む同一の診断を求める。期待語だけへの短縮や診断からのパス・数値の一括削除はしない。診断そのものが異なるものは RED でも受け入れない。
4. 主対象 46 本と週次 8 本の全 ID に適用し、実装時に追加された変異も含める。直列と並列、反復にも同じ基準を適用する。`derive_media_from_rows` は製品選択のどこが違ったかまで確認する。検出箇所が変わった場合は、移動とキャッシュを別々に戻して原因を分ける。

固定例、全追跡パス、`FIXED_MUTATIONS`、削除側の登録と宣言、候補の不正、強制全件、空の束、異常時の続行、証拠、出力順、作業木の分離、壁時計の検査を保つ。`drop_new_include_layer` と `drop_new_include_dialect` の置換対象を一意に保つ。登録・変異・警告・予算の変更は含めない。

### 5.3 性能の判定

**性能は CI で両版が次の条件をともに満たした時に受け入れる。** 各版の `summary.json` にある丸め前の秒を使う。

| 計測する版 | 合格条件 | 境界の扱い |
|---|---|---|
| 案 C | `durations["bundle-host"] <= 800` | 800 秒ちょうどは合格 |
| 案 C に §4 の 5 本を追加 | `durations["bundle-host"] < 900` | 900 秒ちょうどは不合格 |

§4 の手元の 869.65 秒と 462.60 秒は負荷の異なる参考値。手元の追加計測や試算、正常回だけの秒、変異秒の和、準備を含むジョブの所要は判定に使わない。既存の 900 秒の予算警告と別に両条件を判定する。

#### 計測用 CI の起こし方

**現行の CLI で計測と集計はできる。現行の workflow の起動方法だけでは条件がそろわない。** r2 レビューで再現した通常 push の差分選択は C が host 1 行、5 本追加版が 3 行。既存の `workflow_dispatch` は全件でも gate が weekly になる。plan と束の双方がイベントから gate を決め、束は plan を照合する（`.github/workflows/restructure-build.yml`、`restructure-check-bundle.yml`）。`kapi_base` の指定だけでは切り替わらない。

- **推奨**　PM が使い捨ての 2 枝（例 `measure/cc-speed-c`、`measure/cc-speed-grow5`）だけに同一の計測用 workflow を置き、この 2 枝への [push](https://docs.github.com/en/actions/reference/workflows-and-actions/events-that-trigger-workflows#push) で各 1 回起こす。この枝名は通常の `restructure-build` の push 対象（main・`wt/**`、同 :3–4）の外。専用の host ジョブ 1 本で下記を実行でき、既存の plan・週次・取り込みの手順に変更が残らない。
- **別案**　使い捨ての枝で既存の `restructure-build.yml` の手動起動先を同じ計測ジョブに一時的に替え、各枝を ref に指定して `workflow_dispatch` する。起動時点を選べるが、既存の workflow と計測 run の区別が要る。枝だけに新しいファイルを置いて手動起動する方法は、[既定枝に workflow が必要という条件](https://docs.github.com/en/actions/reference/workflows-and-actions/events-that-trigger-workflows#workflow_dispatch)を満たさない。

いずれも計測用の差分と合成 5 本は取り込まない。計測 run は性能の証拠に限り、取り込み候補そのものの `wt/int-*` の CI と land_gate は通常どおり別に通す。

#### 同じ条件で全 host を測る

1. C の実装 SHA を記録し、両版に同一の計測用変更を加える。両計測 SHA 間の差が §4 の登録と追跡した検査本体 5 本だけであることを確認する。§4 の診断採取用の変更、§5.1 の seed・日時固定を含めない。
2. 両版とも通常の host と同じ GitHub-hosted `ubuntu-24.04` の VM（コンテナなし）で履歴を全取得し、通常の host と同じ依存を用意する（`restructure-check-bundle.yml`）。`OS32_CI_BASE` と `OS32_KAPI_BASE` は共通の実装基点 SHA に固定する。`--mutation-jobs` と `OS32_MUTATION_JOBS` は指定しない。runner 種別、Python 版、CPU 数と既定並列数を記録し、両版でそろえる。既定は `os.cpu_count() or 1`、並列対象の実効値はその値・8・変異数の最小、他は 1（`tests/infra/ci.py`）。手元の 8 を転記しない。
3. 各版の同じジョブ内で空の出力先を使い、main の全件計画を作ってから host だけを変異込みで走らせる。`run` 自身がその束を集計する（`tests/infra/ci.py`）。

```sh
python3 -B -m tests.infra.ci plan --gate main --full --mutate --output "$RUNNER_TEMP/planned"
python3 -B -m tests.infra.ci run --gate main --full --bundle host --mutate \
    --plan-file "$RUNNER_TEMP/planned/plan.json" --output "$RUNNER_TEMP/results"
```

#### 判定前に照合する証拠

- 各版で `planned/plan.json`、`results/bundle-host.json`、`results/summary.json` と実行条件を同じ run・attempt の成果物に保存する。各 run の最新 attempt で計測ジョブと run がともに success であることを確認し、3 ファイルの `identity` が一致し、`sha`・`run`・`attempt` がその版の head SHA・run ID・attempt、`kapi_base` が共通基点、`gate == "main"`、`mutate == true` であることを確かめる。run URL と attempt を版ごとに残す。
- 計画の `selection.full == true` を確認し、各版の main の全登録対象から得た host の全行と `entries` の `bundle == "host"` を突き合わせる。各行の `(id, config)` と適用変異 ID の列を、束の `records` と集計の `rows`（変異は `mutations` のキー）に順序込みで照合する。両版の host も同一とし、重複・欠落・余分を認めない。r2 基点では両版とも 10 行・96 変異。追加 5 構成・25 変異は全件計画の x86 側で増分を確認する。
- 全行 PASS、全適用変異 RED、集計の `rc == 0`・`errors == []` を求める。束の `seconds` と集計の `durations["bundle-host"]` の一致を確認して上表を適用する。証拠が欠ける場合や条件が違う場合は未判定とし、該当版を同じ条件で測り直す。
- どちらかの時間条件を満たさなければ不合格。F-2 を維持し、行別の正常秒・`mutation_wall`・他行の内訳と警告で原因を調べる。検査の削減や予算の変更はしない。実登録が増えた時にも再測定し、増えた行が host ならその本体・変異も含める。

## 6. 決定待ち

| 項目 | 推奨 | 別案 |
|---|---|---|
| 方式と実装単位 | **C を一段**（仮称「collection_contract の照合短縮」）。正常回の重複計算と変異時の待ちを減らす | B のみなら差分は小さいが、正常回の重複計算が残る。A 単独は r1 の試算で予算を超える |
| 計測用 CI の起動方法 | **使い捨ての 2 枝に限った専用 workflow を push で起動** | 各枝で既存 workflow を一時変更し、枝を指定して手動起動 |

## r2 からの変更

- P2（性能）　§4 の手元の値を参考に限定し、§5.3 で同じ CI runner 種別・既定並列数・変異込みの実測を必須とした。C は 800 秒以下、C に 5 本追加した版は 900 秒未満の両方を要求する。
- P2（選択と証拠）　§5.3 に main 全件の計画と host 実行のコマンド、全行・構成・変異 ID と成功した run・attempt の照合を明記した。現行の起動方法の不足と選択肢を示し、§6 を更新した。案 C と §5.2 の診断比較は維持した。

## PM の決定 (2026-12-12、sol の照合 r3 の後)

計測用の CI は、専用の workflow を足さず、使い捨ての統合の枝 `wt/int-cc-speed-measure-c` と `wt/int-cc-speed-measure-c5` に、同じ `build/image.mk` のコメントの差分を加えて push し、今の restructure-build の全件選択 (main のゲート) で回す。両 run の比較の基点が同じ SHA であることを成果物で照合する。PC-98 と PowerPC のジョブも走るが、workflow を読む検査 (POLICY_CI の R6) を増やさない方を採る。計測の後、2 本の枝は消す。

## 性能の受入の結果 (2026-12-12)

| 版 | run | bundle-host | collection_contract (正常 / 変異の壁時計) | host の行・変異 |
|---|---|---:|---|---|
| 前 (int-1212c、main 6d5b32291 の前の候補) | 48971846942 | 1,084 秒 | 91 / 949 秒 | — |
| 案 C (`wt/int-cc-speed-measure-c`、996731e53) | 48985725304 | **430 秒** (≤ 800 ✓) | 51 / 252 秒 | 10 行・96 |
| 案 C に 5 本 (`wt/int-cc-speed-measure-c5`、4609d99be) | 48985722894 | **518 秒** (< 900 ✓) | 60 / 306 秒 | 10 行・96 |

2 本とも kapi_base は 6d5b32291、gate は main、mutate は真、weight_warnings と errors は空。計測の枝 2 本は計測の後に消した。
