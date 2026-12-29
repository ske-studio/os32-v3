# 新 CI の結果と取り込み判定

> 状態: **現行**。`restructure-build` の設計と取り込みの関門の正典。2026-12-29 に畳んだ (畳む前の版: `git show cfcf7e759:docs/design/tools/ci/ci_v2.md`)。

- 取り込みは、候補 SHA の指定 run の最新 attempt で、選択計画の全行の集計 (変異込み) が成功し、計画が要る機種の起動記録を照合できた時だけ (§4・§8)。
- 検査と変異は、途中の push も取り込み候補も、変更の所属で選ぶ (§10、U29)。週次は全件。
- 行ごとの重みの正は `tests/registry.toml`、今の束は plan.json。

| 何をする時 | 読む節 |
|---|---|
| 取り込みの条件・起動記録を確かめる | §0・§4・§8 |
| 検査の選ばれ方・手元の `run --check` | §10 |
| 検査を登録する・入口のサブコマンドを使う | §1・§2 |
| 結果の状態の意味を引く | §3 |
| 媒体の状態 BUILT・VERIFIED・ACCEPTED と `ci_fetch` | §5 |
| 束の割り振りと重み・所要の定義 | §6 |
| build-setup のキャッシュ (cache-warm) | §7 |
| 模擬の取り込み | §8 の「登録の印だけの模擬」 |

## §0 最小 workflow と仮の関門

workflow (`.github/workflows/restructure-build.yml`) は候補 SHA を直接 checkout し、x86 の製品と配布媒体の生成、PowerPC の 2 像 (`link-sh`・`powermac`、`tests/support/media.py` の `PPC`) のビルドを並列で行い、独立したジョブは失敗後も続ける。PowerPC の各構成では、出力先の `PPCKERN.ELF` と `boot.iso` がともに非空の通常ファイルであることを求める。各ジョブが必須ファイルの一覧と sha256 を出す。ふだんは像のバイト比較も `Sep-Changes:` の宣言も求めない。問題が起きた時に `tools/build_compare.sh` などで調べる。ビルド破損・コンパイラ不足・必須ファイル欠落はそれぞれ赤とする。

ノートは tools/ci_fetch.sh で候補 SHA の媒体を取得する。pc98emu は依頼の run 番号と成果物名を指定して `gh run download <run-id> -n <成果物名>` で媒体を取り、同じ run の最新 attempt の札 `verified-<SHA>-a<n>` の有無を報告する。ci_fetch --sha は同じ SHA の別の run を選ぶことがある。PC-98 媒体を作り §10 で起動が要る取り込みでは pc98emu が U30 の計画に従って候補媒体を NP21/W で手動起動する。配布の計画では HDD 起動で `selftest_fail=0` を確認する。文書だけの候補の受入は §10 に従う。PowerPC の起動用の像は QEMU で確認する。記録には候補 SHA、媒体を出した run ID・attempt 番号、媒体の sha256、到達点、画面またはログの所在を書く。

公開インストール CD の問題を `tools/ci/compare_install_iso.py` で調べる時は ISO 9660 と HFS のパス・各ファイルの SHA-256（HFS は両フォーク）、Apple の起動情報とパーティションの物理・論理範囲を照合し、時刻は除く。
ISO 9660 の一次ボリューム記述子は、OS32 のマウント条件を満たし、マウント時に読む欄が両盤で一致することを確かめる。

## §1 新しい検査の登録

候補コミット S の登録を列挙し、各検査の名前、組、環境、arch、対象条件、必要な像、変異の対応を登録から読む。検査の正本は S の登録とする。lint は仕様 §8 の登録欄と変異 ID の一意性を確認し、必須欄の欠落を拒む。

全件の plan.json には候補 SHA・run ID・attempt 番号と、その版の登録が要求する検査名・構成・変異 ID を列挙する。文書を含むパスの分類は [P1-2 の所有の入口](../../build/ownership.md) に S を指定して取得する。workflow にパスの一覧を転記しない。各ジョブはこの表を分担し、集計は未提出の行にも名前を付けられる。

変更パスの分類がすべて `docs` のときは、§10 の文書検査とその登録変異を計画する。

製品検査の対象と書き方は P1-4 で定める。

## §2 共通入口

入口は `python3 -m tests.infra.ci` (`tests/infra/ci.py`)。サブコマンド lint は登録を検査し、plan は SHA と関門 (`--gate`) から計画 (plan.json) を作り、run は計画と束の ID を受け、collect は全登録の検査・構成・必須変異 ID と結果を一度突き合わせる。計画から漏れた検査も含め、欠けた行を NOT_RUN、重複・余分な行や別 SHA・run の混入を ERROR とする。集計がなければ取り込めない。必須の赤があれば非ゼロ、ERROR を含めば 2 を優先する。

要約に状態別件数、失敗した名前と末尾、所要上位、束ごとの秒数を載せ、JSON と失敗ログを保存する。受入では異なる束の検査を 2 本故意に落とし、両名とログ、残りの実行、最終ジョブの赤を確認する。環境不足は別に実演する。

赤の実演 (2026-11-27、run 45955692227 attempt 1): READY の期待値を変えると PowerPC の像 6 構成はビルドに成功し、ppc_boot の core・link が失敗、残り 4 構成は合格した (PC-98 は計画外)。checks-ppc と collect が失敗し land_gate は rc=1。bundle と失敗した 2 構成のログ・両 CPU の証跡が残り、serial 末尾は LAN STATE まで読めた。
照合待ち: (1) 理由欄は最初の 7450 の期限切れだけだった。7455 の理由の併記 (c) は 1127h で修正予定。(2) G6 は os32powerpc の手元の記録で照合する。

### 変異の写しでの Rust 標準ライブラリの再利用

描画 ABI の検査 `gfx2_draw_abi` だけは、変異の間、写しの木と構成ごとに Cargo の target を 1 つ持ち、標準ライブラリを使い回す (`tests/infra/ci.py` の `run_mutation`、`tests/gfx/gfx2_draw_abi.py` の `prepare_build`)。

- 置き場は写しの木の `.gfx2-mut/gfx2_draw_abi/<構成>`。写しの木と一緒に消える。構成・写し・ジョブをまたいで共有しない。
- 使うのは変異の検査だけ。通常の検査・単独の実行・媒体の作成は、毎回空の一時 target で組む。外から渡した `OS32_GFX2_MUT_TARGET` は `ci.py` が外す。専用の引数 `--gfx2-mut` で置き場が決まりと違えば終了値 2。
- 使い回す条件は、前回の完了印の鍵 (道具の実体・環境・引数・設定ファイル) と、target の全ファイルの SHA-256 の一覧が一致する事。違えば target を消して空から組む。鍵を決められない設定 (決まり以外の Cargo の設定、相対の `@path`、許していない rustc の旗など) では使い回さず、一時 target で組む。
- 検査用の crate `gfx2-draw-abi` は毎回消して組み直す。使い回すのは `core` と `compiler_builtins` だけ。
- 使い回しの手入れ自体が失敗したら終了値 2 (ERROR)。変異を検出した RED に数えない。

## §3 結果ファイル

各束は JSON に候補 SHA・run ID・attempt 番号を記し、検査名と構成ごとに状態、理由、所要秒、ログの所在を出す。SKIP は出さず、該当する検査名と構成の行で次のいずれかに判定する。

| 状態 | 判定根拠 |
|---|---|
| PASS | 対象の検査を実行し、期待値と一致した。 |
| FAIL | 実測が期待値に反した。失敗箇所をログに残す。 |
| ERROR | 必要な道具の欠落などで正常に判定できない。 |
| NOT_RUN | 必須の実行結果が欠けている。 |
| NOT_APPLICABLE | 登録の対象条件が構成に当てはまらない。該当条件を記す。 |
| DEFERRED | 承認済みの延期台帳 ID と取り込み条件を記す。 |
| REUSED | 同じ SHA・同じ環境の完了した成功実行の結果を使う状態。名前だけを定義している。照合は実装していない (A6)。 |

変異には検査名・構成・変異 ID を付ける。検査ごとに宣言数、実行数、狙った異常を検出して赤になった数、変異の所要秒を出す。環境異常での終了は検出数に含めない。

## §4 全件の集計

verify は毎回、候補の木内の空ディレクトリを OS32_VERIFY_OUT で受け取る。期待 RED の出力は転送しない。実失敗の最終診断を JSON と集計に載せ、木内 evidence/ の証拠を束の results/evidence/<検査>/<構成>/<normal または変異 ID>/ に保存する。各 case の上限は計 4 MiB、テキスト各 256 KiB で、manifest.json に省略バイト数を記す。

集計ジョブは全ての束を needs に指定し、失敗時も各束の終了を待って collect を実行する。再実行時は全ジョブを回し直す。計画と各束の結果は attempt ごとの成果物に保存し、collect は今回の attempt の分だけを集計する。

集計は候補の登録と同じ gate で基点との差分を再計算し、選択行・変異と媒体ジョブの要否を照合する。

§10 で起動が要る取り込み候補では、pc98emu の手動起動記録を CI の外から受け取る。§0 の媒体の ID と sha256 を照合し、到達点を起動検査の行に反映する。PC-98 配布の HDD 起動記録には到達点とは別に起動 selftest の失敗数を整数の `selftest_fail` として記録し、0 を必須とする。起動記録を照合する機種は §10 の計画で決まる。

CI は媒体を組むジョブで `OS32_BUILD_COMMIT` に候補の HEAD の短縮 SHA (7 桁) を渡し、tools/gen_build_id.py がそれを os32_build_commit に書く。build/kernel.mk が build_id.o をリンクして vmkernel.lz4 を生成し、build/image.mk の FDD 媒体にもこのカーネルが入るため、文書だけのコミットでも媒体の sha256 が変わる。継承の判定には完成した媒体の sha256 を使う。

collect は §2 の照合を行い、通常検査の状態別件数と変異の件数を別表にする。必須の FAIL・ERROR・NOT_RUN、必須変異の欠け・未検出があれば赤。対象外は理由を残し、延期は台帳の取り込み条件を満たす時だけ許す。集計には候補 SHA・run ID・集計した attempt 番号を記す。
collect の結果は成果物 `summary-<attempt>` に残る。通常の失敗と変異の UNDETECTED・ERROR の構成別ログは `checks-<attempt>-<束>` にある。

| 入力例 | 期待する判定 |
|---|---|
| 必須の起動記録がない | 起動検査を NOT_RUN として取り込みを止める。§8 の模擬と §10 の U150 は除く。検査行の NOT_RUN は許さない。 |
| 起動検査で期待する画面に届かない | FAIL とログを残し、他の束を最後まで集めて赤にする。 |
| 同じ SHA・環境の成功実行がある | 候補の push は実行する。main への push は、同じ SHA の候補の run が VERIFIED なら回さない (`tools/ci/reuse_candidate.py`)。 |
| 実機検査に承認済み台帳 ID があり、今回の取り込みを許す条件に該当する | DEFERRED として別計上し、取り込みを許す。 |
| 文書だけを変更した取り込み候補 | §10 で選んだ文書検査と変異の成功を同じ候補の最新 attempt で照合する。 |

## §5 成果物

配布ジョブは媒体名に `-a<attempt>` を付けて BUILT を公開する。検査ジョブは同じ run の同名の配布物を展開し、SHA256SUMS を照合する。全件集計と依存ジョブが成功した場合だけ、collect が集計 JSON を別の成果物 `verified-<SHA>-a<attempt>` として公開する。再実行は全ジョブを対象にする。以前の attempt の媒体や合格札は使えない。

Ra266 の tick-s1 計測には、対象 ref の restructure-build を手動で起動し、boolean 入力 `diag_tick_s1`（既定 false）を選ぶ。専用ジョブは `TICK_PROBE_BUILD=1` の HostDrv 一式（`tick/tickprobe.bin` を含む）を tar.gz にし、同じビルドの `kernel.map`、`obj/sys/platform/pc98/tsc_clock.o`、外側の `SHA256SUMS` とともに `tick-s1-<SHA>-a<attempt>` として公開する。run 番号と成果物名を指定して取得し、pc98emu が NP21/W で起動した同じ tar.gz を実機に渡す。この任意ジョブは §10 の計画、VERIFIED の集計、land_gate の照合の対象外。

ci_fetch の既定は VERIFIED 以上。`--allow-built` は実機調査向け。`--evidence JSON` では land_gate が対象機種の起動記録を照合し、合格した媒体を ACCEPTED と表示する。受入記録は PM の証拠 JSON とログに保持する。

問い合わせ時に、媒体の manifest（SHA、構成、ビルド run/attempt、artifact ID、sha256）、§4 の集計、受入記録から次を導く。

| 入力例 | 問い合わせの答え |
|---|---|
| S の媒体がある | BUILT。集計前でも ci_fetch で取得できる。 |
| 同じ S の最新の全件集計が success | VERIFIED。§8 の取り込みに使える。 |
| S の媒体の sha256 を記した受入記録がある | ACCEPTED。その媒体の受入を確認できる。取り込みには §4 の success が要る。 |

## §6 全件の所要

行の `seconds` は行の壁時計から変異の段の壁時計 `mutation_wall` を引いた正常秒。集計では変異ごとの秒の和と壁時計を併記し、遅い行の所要には `seconds + mutation_wall` を使う。

途中の push と main への取り込み候補は、ともに §10（U29）の規則で検査と変異を選ぶ。週次の main の全件は pc98emu の機械で日曜の深夜に自動実行する（U63）。GitHub の手動実行は workflow_dispatch で起動し、関門 weekly で全件を測る。修正済み不具合の再発確認で 1 部品・関数に閉じる物は別 ID の weekly_only にし、またぐ本筋は push・候補に残す (U64)。登録の weekly_only の構成は weekly だけで回す（U51・12-02 のユーザー決定、PowerPC の構成の全部）。
週次を `workflow_dispatch` で hosted runner 上で実行する場合も、`link_layers/powermac` の変異は 4 並列 (元の木と写し 3 個) で回す。

2026-12-03 のユーザー決定「治ったCIは週次に回していってください。またいだ単位はそのままでいい」: 直した不具合のために足し、一度通った再発検査は、検査全体が一つの部品・関数に閉じるなら週次専用とする。
入力から exec、HAL から装置のように複数の部品をまたぐ検査は、push・候補に残す。独立に回せる再発の場合と変異は別の検査 ID に分けて週次へ移し、本筋は push・候補に残す。
分けられない場合は検査全体の単位で判定する。

**runner の範囲（A1 推奨）** は全件 hosted で始める。もう一案は信頼済み push の x86 ビルドだけをセルフホストで回す方式。同じ SHA のビルドを比べ、結果が一致し、待ち時間が短くなると確認できるまで分岐を保留する。

x86 は通常の構成と週次専用の構成を別の群にする（2026-12-02 のユーザー決定「５本ぐらいに」）。構成別の `x86_seconds` は PowerPC と同じく成功した集計の正常秒と変異秒の和を切り上げる。各群の割り当ては `x86_bundles` で決める。選択後の行に `pc98_distribution` の対象構成（現在は `x86_media_build/pc98`）を含む束だけが後発（最大 1 並列）となり、artifacts の成功後に同じ試行の配布物を受け取る。配布物を使えるのは宣言した行に限る。残りの束は plan の直後から最大 12 並列で走る。利用者を追加する時は製品選択も同時に更新し、小変更で対象行と distribution が共に選ばれることを確かめる。collect は両系列を待ち、計画から求め直した先発・後発の一覧と各束の結果を照合する。
`ppc_boot` と `ppc_product_rshell` が配布物を使う事の確かめは、持越し台帳の CI-EARLY-PPC-WEEKLY。

**PowerPC の束** (`tests/infra/ci.py` の `ppc_bundles`・`pack_groups`): 環境 qemu-ppc-net の行を net、qemu-ppc の L4 を guest、残りを build の群にする。x86 と同じ詰め方で、各群で単独の束にする行 (重みの登録が無い行と、登録重みが 1 束の上限 — PowerPC 720 秒 (`PPC_PACK_SECONDS`)、x86 300 秒 — を超える行) を取り分け、残りは重い行から順に（同値は id、config の辞書順）、合計が最小の束（同率は若い番号）へ入れる。入れると上限を超える時は束を 1 つ増やす。単独行は id、config 順に末尾へ置く。全件で決めた束を保って登録順で返し、絞り込みと U29 の選択後に空束を行列から除く。今の行数と束数は `python3 -B -m tests.infra.ci plan --full --gate push --mutate` の plan.json で確認する。

**所要の報告**: 通常検査と変異にかかった秒数を分けて結果表に残す。統合 push の所要は最初の run 作成から最後の必須ジョブ完了までを測る。途中と全件、待ちと実行を分けて同じ定義で報告し、短縮のために検査を落とさない。

**重みの知らせ**: collect は要約末尾と `summary.json` の `weight_warnings` に同じ知らせを出す。x86・ppc の PASS 行の実測が 60 秒以上かつ登録の 3 倍超なら `over`、x86・ppc の行が DEFERRED 以外で未登録なら `unmeasured`、束 (host を含む) の所要が `BUNDLE_SECONDS` (900 秒) を超えたら `budget` とする。知らせは終了コードに影響しない。

**踏んだ罠**: hosted の揺れで束の所要は上限を超える。run 46292575385 の ppc-guest-2 904 秒と run 46297670987 の ppc-net-1 914 秒は例外として認めた。`ppc_link_session/link-sh` は hosted で 575〜670 秒と動いた。

### collection_contract の変異の並列

登録の `parallel_mutations = true` で変異を並列に回す。`CI_SPEED_DESIGN.md` §9.4 の並列の条件は次のように満たす。

| §9.4 の条件 | 満たし方 |
|---|---|
| 1 書込み先 | fixture と一時 Git リポジトリは各回の一時ディレクトリ内。verify の出力先も各作業木内（`verify_fixed_plans`、`ci.verify`）。Make の照会は SQLite の準備を含め `BUILD_OUT` を一時コピー内の構成別出力先に固定し、`CCACHE=` で ccache を無効にする。 |
| 2 固定資源 | socket と QEMU の前提は模擬。像の依存関係を読む Make は一時コピーで `-j1 -kBnp`（`ownership_images.observe`）。 |
| 3 時間による判定 | 変異の秒は偽時計で判定し、働き手 2 人の到着を Barrier (期限 10 秒) で待つ（`verify_mutation_workers`）。 |
| 4 変異ごとの結果 | 毎回、登録順の同じ変異が全部 RED。 |
| 5 正常対照 | 同じ木で verify が 2 回続けて成功する。 |

実測 (2026-12-12): 直列 約 1,091 秒 → 既定 8 並列 約 305 秒、4 回とも 46 本が RED。

### 重みの更新の記録

重みの更新は直近だけをここに置く。前の更新は git の履歴で見る。[CI_SPEED_DESIGN](CI_SPEED_DESIGN.md) がここに残すと決めた数え (K1・429・再検討) は消さない。行ごとの重みの正は `tests/registry.toml`。

2026-12-16 C2: x86 の先発を 7 → 12 枠に。登録し直した x86_seconds は stage2 46・gfx2_overlay 68・gfx2_wm_bind 159・gfx2_wm_commit 150・gfx2_wm_lease 96・gfx2_mpeg_export 182 (各 1 標本、run 49680303908・49689554685 など)。
照合待ち: 取り込み後の最初の成功 run でこの重みを見直す。

## §7 旧経路の停止と撤去

旧 workflow (check・build・sep・selfhost-probe) は起動しない。新 CI は登録 (`tests/registry.toml`) の検査だけを実行する。

切り替えの前後の数字。所要は §6 の定義 (run の作成から最後の必須ジョブの完了まで) で測った。

| 指標 | 旧 CI | 新 CI に切り替えた直後 (2026-11-27) |
|---|---|---|
| 成功した全件の統合 push | 5 回、中央値 1,984 秒 (約 33 分) | run 45864031551・45878003338・45906841847 の 3 回で約 23・24・41 分 |
| 登録した検査 | 814 本 | 23 本、構成に展開して 54 行 |
| 変異 | 総数は不明 | 52 件 |

検査は切り替えの後に順次書き直したので、この件数の差から検出範囲の増減は言えない。

PC-98 と PowerMac のビルド環境は build-setup と ppc-setup が用意する。land_gate.py と ci_fetch は restructure-build の結果を読む。

build-setup の時間切れや apt キャッシュのミスが続き始めたら、PM が `gh workflow run cache-warm --ref main` を実行する。手動起動は workflow が既定枝の main に入ってから使える。保存先は実行した ref の範囲なので、候補枝 `wt/int-*` から再利用するには main を指定する。既定では `ubuntu-24.04` の apt と i386 のコンパイラを準備する。`-f warm_ppc=true` を付けると、独立したジョブで PPC のコンパイラも準備する。

cache-warm は、道具と apt を `actions/cache/save` の段で直に保存する。入れ子の composite の後始末 (`Post job cleanup`) は、`Input required and not supplied: path` の警告だけを出して保存しない事がある。成功の表示だけで保存を判断せず、`gh api repos/<所有者>/<名>/actions/caches` の一覧で新しいキーを確かめる。

各 runner の `Cache saved with key:` に出た `apt-debs-v1-…` のキー全体を控える。既にヒットしていた場合は `Cache apt archives` の `Cache restored from key:` でキーを確認する。次の候補 CI で、対応する runner の `Cache apt archives` に同じキーの `Cache restored from key:` が出ることを確認する。apt のキーは ImageVersion を含む。

## §8 取り込み SHA の固定

関門は文書だけでも S 自身を検査する。§1・§4 の対象外の行の実行時間は 0 分。媒体を作る取り込み候補にはビルドと §10 で必要な起動受入も要る。pc98emu の記録待ちは別に計る。

取り込み後の媒体取得では、`ci_fetch.sh --sha S --media-ancestor` で文書差分だけを第一親へたどれる。要求した SHA と媒体の SHA を表示し、取り込みの証拠は引き続き S の run に結び付ける。
差分計画と同じく、削除側の所有と媒体入力は第一親から、候補に残る側は候補から判定する。改名は削除と追加として扱う。

push 前に候補の作業木で `python3 -B tools/ci/land_gate.py --needs-boot origin/main` を実行する。HEAD との差から `needs-boot=yes` と理由のパス、または `needs-boot=no` を表示する。CI の成果物と gh は使わない。

清潔な候補作業木で origin/main を fetch し、HEAD が指定した完全 SHA、origin/main がその祖先であることを確認する。候補版の land_gate が main gate の plan と summary を再計算する。本線から証拠付き取得する場合は `tools/ci_fetch.sh --sha "$sha" --branch "$integration" --evidence "$evidence" --candidate-tree "$candidate" --dir "$dest"`。相対の媒体・ログ・保存先は呼出元を基準とする。

取り込み時は候補 SHA である S の指定 run の最新 attempt が完了・成功したことを照合する。選択した全行の成立は同じ attempt の collect が検査し、欠落や失敗があれば run が失敗する。

本線作業木が main 枝で、HEAD が候補で照合した origin/main と一致することを確認してから S を merge --ff-only し、main を push する。origin/main が進んだ場合は新基点で候補を push し直し、必要な起動証拠を取り直す。受入記録には候補 SHA、run、attempt と起動した媒体の sha256 を残す。

### 登録の印だけの模擬

[模擬手順](LANDING_TRIAL.md) §1〜4 に従う。PM は通常受入と早送り・push の成功後、基点 B0 から進んだ B の完全 SHA で
`~/os32-tmp/landed/<B>/` に ACCEPTED、VERIFIED 集計、原本 evidence.json、添字順の媒体・ログの実体を一度だけ保管する。
受入時のハッシュを照合して最後に ff.json を書く。集計の ci_image は plan ジョブの出力と同じ固定 ref を使う。

候補 C では `python3 -B tools/ci/land_gate.py "$C" --trial-only --evidence "$json"` を直接実行する。
trial の組を現在の origin/main の記録と照合し、原本とログのハッシュ、保管媒体、B0→B の通常受入を再検証する。
B と C の固定 ref、各 7 件の公開物、計画、集計、必須変異を確認して C の両機起動だけを省く。
成功ログ TRIAL_OK に C と B の SHA・run・attempt、B0、固定 ref、省いた機種を残す。
模擬で早送りや次回の保管をしてはならない。通常入口と ci_fetch.sh は trial キーがあれば拒否する。

## §9 A1 で示す簡略化

| 削った手順・検査 | 理由 |
|---|---|
| 取り込み時の期待集合の再計算 | §4 の集計が全登録から欠落を検出する。 |
| 複数箇所での attempt の成功確認 | §8 で一度確認すれば、取消後に残った結果での取り込みを防げる。 |
| 再利用元を何段もたどる照合 | 実行した PASS を直接参照できなければ、その検査を回せる。 |
| 選択の測定と変異専用の測定手順 | 当面は全件を回し、短縮が必要になった時に §6 の記録で判断できる。 |
| 旧ジョブごとの移管台帳 | P3 で旧 workflow をまとめて止め、P7 で旧入口と一緒に撤去する。 |
| 製品の並行・競合・多重実行試験 | OS32 で同時に走るアプリは 1 本で、切替点は park・yield・終了に限られる。 |
| 起動記録の作成者の権限検証 | 開発者は PM 1 人であり、媒体の取り違えは run/attempt と sha256 の照合で検出できる。 |
| A6 前の REUSED の照合実装 | 全件を回す間は再利用する結果がない。 |
| 成果物の状態の保存・更新 | 媒体、集計、受入記録から問い合わせ時に導ける。 |
| 専用の取り込み主体と権限設定、B・S の組の保存 | PM が判定済みの SHA を指定して早送りする。 |
| 像の再生成比較 | U149 に従い、問題が起きた時に手で調べる。 |

## §10 変更の所属による選択（U29）
`gates = []` の build_identity と install_iso_content は名指し専用。push・main・週次・全件・差分・分類からの選択には含めない。`run --check <id>` は関門や変更機種にかかわらず実行でき、`--config` と `--mutate` も使える。`--base` は付けない (環境の OS32_CI_BASE も外す)。

登録の `class` (U140) はパスごとの直接選択に使う。kernel・boot・fdcmd・util・shell・devtool は従来の照合で選ぶ。「いつも」は差分と無関係に毎回走る意味ではない。
gui・lib・device・app は従来の照合に当たった構成を次の順で絞る。

1. その分類の対象パスなら残す。ディレクトリは境界で照合する。
2. `tests/` 以下は拡張子を問わず残す。ただし共通の `tests/support/media.py` はこの条件から除く。
3. その構成の変異の `replace` 先なら残す。
4. 週次専用（`weekly_only`）を除いて、そのパスに kernel・fdcmd・util・shell の一致も、1〜3 で残る構成もなければ、絞る前の一致を全部残す。boot・devtool だけでは動作を確かめられないため。

削除側の照合、登録差、空の差分、全件と週次の選択は従来どおり。間接的な影響は月曜の週次全件で拾う。
手元の `python3 -B -m tests.infra.ci run --class gui` はその分類の ID を `--check` に展開し、`--config` の指定がなければ `--all-configs` を付ける。文書だけの変更でも両機種が対象になる。未知名・登録 0 件はエラー。週次専用の構成を実行するのは `--gate weekly` の時だけ。

手元の `run --check <id>`（`--mutate` を含む）は、origin/main との merge-base から作業木までの差分と Git の無視対象外の未追跡ファイルに、従来の製品所属による機種判定を適用する。対象機種について指定した検査の構成を回し、外れた構成は `NOT_SELECTED` と変更の所属を表示する。指定した検査の全構成が外れた場合も、各構成の理由を表示し、実行件数 0・終了値 0 で集計する。host の検査は常に対象。比較元を取得できない時や所属不明の変更では全構成を対象とする。`--config <構成>` はその構成だけ、`--all-configs` は指定検査の全構成を対象とする。関門による適用条件は維持し、`--gate weekly` では作業木で絞り込まない。

main push は更新直前の SHA、枝は origin/main と候補の merge-base を基点とする。各パスの行を合流し、通常の plan.entries から週次専用構成を除く。週次・手動全件は全登録構成を対象とする。媒体・SDK・programs は従来の製品依存で計算し、検査行とは独立に集計する。

候補の直接選択では、KAPI の末尾追加と版の +1 を確認できた場合だけ、`impact.py` の `KAPI_SDK` 8 パス分を `kapi_abi`（pc98・powermac）と `kapi_sync`（pc98・link-sh）に置き換える。sys 側など他の入力からの選択は維持する。通常 CI ではこの置き換えを行わない。
版・総数・新スロット・全表を検査する行を追加するときは、同時に `KAPI_VERIFY` と `collection_contract` の独立した固定期待を更新する。

| 差分 | 通常の検査行 |
|---|---|
| 製品ソース・内部ヘッダ・公開契約・配備文書 | パスと所属に一致する登録構成。PC-98 配布が要る場合は x86_media_build/pc98 を加える。SDK・lib・userland の PC-98 向けと共通の入力には ring3_instructions/pc98。 |
| build/sources の .mk | src_owner/local、build_sources・include_layers・link_layers の pc98 と上記配布検査。所有宣言のソースルート内の翻訳単位の追加・削除にも build_sources/pc98。 |
| 純文書 | docs_links・docs_navigation・docs_source_refs・docs_status。登録仕様の節に該当すれば test_registration/local。 |
| 検査本体・個別道具・fixture | 入力の一致する構成。本体はその全構成。関門・ci-image 専用レシピ・登録入力のない共有 fixture には collection_contract・landing_evidence・registry_fields・test_registration の local。 |
| 登録 | registry_fields/local と test_registration/local。追加・更新 ID の候補構成を加える。削除は残った登録で照合し、改名は削除と追加に分ける。 |
| 共通の選択器・ヘルパ・workflow（通常ジョブが使う image/key.sh・registry.py・inputs.txt を含む）・一般ビルド規則・KAPI 生成元と生成先・ABI 境界・所属不明（`full`） | 直接入力に一致する構成と、`STRUCTURAL_CHECKS`・`GATE_CHECKS`（collection_contract を含む）の登録構成。 |

全件を選ぶのは週次・手動の weekly 関門・明示全件・空差分・比較不能の場合。通常関門では週次専用構成を除く。媒体の判定は維持し、起動記録の要否は U150 に従う。間接の破損は月曜の pc98emu の週次（自動検査の全登録・再利用なし）で検出し、最長 7 日の遅れを許容する（U29、2026-12-21）。

通常の push・main で `ppc_hdd_install_7450/powermac` を選ぶのは、検査本体・登録入力・変異先・当該登録が変わった場合。削除は基点の登録で照合する。空差分・比較不能・明示全件・週次では含める。

登録を変更したら製品は全媒体を選び、基点 SHA の登録と候補の登録を比較する。基点の登録の読取・解析・検証に失敗したら検査は全候補とし、媒体は独立に判定する。通常は週次専用を除く。

直接入力は `sources` のファイル・ディレクトリ境界とパスの所属機種で照合する。固定変異先も対応構成の入力となる。include・生成元・ホスト試験の引数を追加、削除、移動したら同じ候補で登録を更新する。削除側には基点の所有・登録を使い、現在も登録された構成を選ぶ。媒体宣言は追加で候補、削除で基点、変更で双方を見る。候補の配備宣言不正は計画失敗、必要な旧宣言が読めない場合は全媒体・全候補となる。

### ゲストの分類別試験

両機種の Full（DEBUG を含む）で、文字シェルで `source /test/kernel.sh` を実行する。
GUI の端末では、プログラムから別のプログラムを起こす事をカーネルが断るので、子を起こす試験が FAIL になる。GUI の端末で走らせるのは lib など、子を起こさない分類にする。
遠隔では `python3 tools/rshell.py --timeout 120 --status cmd 'source /test/kernel.sh'` と頼む。
終了値 0 と末尾の `kernel: PASS 本数` の両方を確認する。出力の欠落や中断は合格にしない。
kout_test は、対象の無い項目（NP2 でない機械など）を飛ばしても 0 を返す。
取り込み後の定期確認では kernel を 1 回、他の分類は指定時だけ同じ形で実行する。

`userland/deploy.yaml` の test 行の `class` は登録検査と共通（SDK は lib）。
`run` には正常時に 0 で終わる無人試験の配備先と引数を 1 行で書く。続けて走らせて 1 つの事を見る物は、行の並びで書く。
機種ごとに絞った後、実行行のある分類だけを `/test/<分類>.sh` に生成する（128 行、各 255 バイトまで）。
目視・入力待ち・装置の占有・異常終了の確認は個別に行う。手順は [受入一覧](../../../../tools/guest_acceptance.yaml) を参照。
台本は `set +e` で開始し、非 0（未実施の 2 を含む）ごとに `分類: FAIL 名前` を表示して次へ進む。
集計用に環境変数 `OS32_TEST_FAILED` を使い、集計後に消す。失敗時は `分類: FAIL` を表示し、
最後の `/sbin/t_exit.bin -q 1` の値で呼び元に戻る。試験の作業用に書き込み可能な `/tmp` を用意する。

### 選択結果の確認

PM は変更した動作ごとに関係行の expect と検査内容を照合する。該当行がなければ候補 SHA・パス・利用入口・構成・期待・結果・ログを記録し、削除では旧入口の消失か移行を確認する。PowerMac system.c の HAL 動作は候補で hal_contracts/powermac を指定する。比較器 tools/ci/compare_install_iso.py の単独変更は通常の行と媒体が空になる。問題時には `python3 -B -m tests.infra.ci run --check install_iso_content --mutate` で比較器を確かめる。

plan.json は基点、候補、run、attempt、変更パスの分類、媒体、選択した登録構成・変異と省略理由を記録する。集計は計画を再計算し、各ジョブの success / skipped と個別の結果を照合して VERIFIED を出す。取り込み時に現在の origin/main と候補から同じ選択を再計算し、計画と最新 attempt の VERIFIED 集計（終了値・実行識別・選択と省略理由・各行と変異の結果）、提出された起動記録を照合する。文書だけの push と候補は文書検査の成功で VERIFIED とし、取り込み時は `"boots": []` で ACCEPTED とする。U30 の文書だけの候補の扱いを変更した（ユーザー 2026-12-03「ドキュメントだけのメインへのマージなのにビルドや検査が走るのを止められないのか？」「検査の時に検査が回るのは理解できる」）。

U150（2026-12-26）では、基点から候補までの差分が外部命令・アプリ（gshell を含む）・説明書・検査・文書など起動に影響しない物だけなら、両機種とも `"boots": []` でよい。任意に出した記録は計画の一部の機種でも照合する。カーネル・読み込む部品・ローダ・KAPI・媒体の作り方・シェル・共有ライブラリ・crt に関わる変更、本体の文言 (シェルに焼き込まれる)、ビルド設定、配布一覧、削除・改名、不明な物があれば計画の全対象機種の記録が要る。所有表と計画のパス分類を使い、計画・検査・媒体ビルド・VERIFIED と §8 の模擬は変えない。

検査本体だけの変更（例 arch が host だけの `tests/infra/collection_contract.py`）も、計画が媒体を選ばなければ `"boots": []` で受け入れる。どちらも同じ候補の最新 attempt の VERIFIED が必要。

PC-98 の起動種別は照合済みの計画で決める（U30）。`selection.pc98=fd` は候補の os32_boot.d88 を起動し、`ver` の Commit（候補 SHA の先頭 7 桁以上）、Image CRC（16 進 8 桁）、FD loader を記録する。FD は KDEBUG を含まず selftest は不要。`distribution` は HDD 起動で整数の `selftest_fail=0` が必須。計画と異なる起動種別は拒む。

束の割り振りの規則は §6。重みは `docs/design/tools/checks/registry_v2.md` の「PowerPC の構成別重み」の手順で、成功した hosted run の結果から手で直す。重みの校正の道具は作らない (PM の決定 2026-12-28)。束の割り振りの前後の所要を比べる受入は記録が無い。前との比べはしない (U156) ので行わない。
所要の短縮 (製品の単位を 1 回だけ組む・重みの登録し直し・変異の並列) と同時開始の上限は [CI_SPEED_DESIGN](CI_SPEED_DESIGN.md) (2026-12-11 確定)。段 B は不採用とし、§4・§5 に従って run 全体を回し直す。 [CI_SPEED_DESIGN §8](CI_SPEED_DESIGN.md#8-段-b--不採用)
