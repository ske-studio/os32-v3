# 新 CI の結果と取り込み判定

> 状態: **現行 (2026-12-24)** — `restructure-build` の設計と関門の正典。§0 の仮の関門と P6 の段分けは作り直しの時の経緯。

P3 で最小の CI を入れる。移動後、P4 の最初の新しい検査と一緒に登録を作る。P6-2〜P6-4 は同じ取り込みで有効にする。

| 段 | 担当する節 |
|---|---|
| P6-0 | §0 最小 workflow と仮の関門 |
| P6-1 | §1 新しい検査の登録 |
| P6-2 | §2 共通入口 |
| P6-3 | §3 結果ファイル |
| P6-4 | §4 全件の集計と main の関門切替 |
| P6-5 | §5 成果物 |
| P6-6 | §6 全件の所要 |

## §0 最小 workflow と仮の関門

移動前の関門は現行 CI の全件 success。P3 の変更で旧 workflow 4 本を止め、候補 SHA を直接 checkout する新 workflow を入れる。x86 の make all と配布媒体の生成、PowerPC の 5 像のビルドを並列化し、独立したジョブは失敗後も続ける。PowerPC の各構成では、出力先の `PPCKERN.ELF` と `boot.iso` がともに非空の通常ファイルであることを求める。各ジョブが必須ファイルの一覧と sha256 を出す。ふだんは像のバイト比較も `Sep-Changes:` の宣言も求めない。問題が起きた時に `tools/build_compare.sh` などで調べる。ビルド破損・コンパイラ不足・必須ファイル欠落はそれぞれ赤とする。

配布物の名前は現行のままとし、ノートは tools/ci_fetch.sh で候補 SHA の媒体を取得する。pc98emu は依頼の run 番号と成果物名を指定して `gh run download <run-id> -n <成果物名>` で媒体を取り、同じ run の最新 attempt の札 `verified-<SHA>-a<n>` の有無を報告する。ci_fetch --sha は同じ SHA の別の run を選ぶことがある。PC-98 媒体を作り §10 で起動が要る取り込みでは pc98emu が U30 の計画に従って候補媒体を NP21/W で手動起動する。配布の計画では HDD 起動で `selftest_fail=0` を確認する。文書だけの候補の受入は §10 に従う。PowerPC の起動用の像は QEMU で確認する。記録には候補 SHA、媒体を出した run ID・attempt 番号、媒体の sha256、到達点、画面またはログの所在を書く。

仮の関門はこの票の変更だけを扱う。候補 SHA の指定 run の最新 attempt 自体が完了・成功し、同じ attempt のビルドが success で、基点と同じ到達点を確認した起動記録を §4 の条件で媒体に照合できれば通す。P6-2〜P6-4 を揃える取り込みで、同じ受入記録を入力とする §4 の全件集計に切り替える。

公開インストール CD の問題を `tools/ci/compare_install_iso.py` で調べる時は ISO 9660 と HFS のパス・各ファイルの SHA-256（HFS は両フォーク）、Apple の起動情報とパーティションの物理・論理範囲を照合し、時刻は除く。
ISO 9660 の一次ボリューム記述子は、OS32 のマウント条件を満たし、マウント時に読む欄が両盤で一致することを確かめる。

## §1 新しい検査の登録

候補コミット S の登録を列挙し、各検査の名前、組、環境、arch、対象条件、必要な像、変異の対応を P1-5 の登録から読む。書き直した検査の正本は S の新登録とする。lint は仕様 §8 の登録欄と変異 ID の一意性を確認し、必須欄の欠落を拒む。

全件の plan.json には候補 SHA・run ID・attempt 番号と、その版の登録が要求する検査名・構成・変異 ID を列挙する。文書を含むパスの分類は [P1-2 の所有の入口](../../build/ownership.md) に S を指定して取得する。workflow にパスの一覧を転記しない。各ジョブはこの表を分担し、集計は未提出の行にも名前を付けられる。

変更パスの分類がすべて `docs` のときは、§10 の文書検査とその登録変異を計画する。

製品検査の対象と書き方は P1-4 で定める。

## §2 共通入口

新設する入口を `python3 -m tests.infra.ci` とする案。サブコマンド plan は SHA と種別から計画を作り、run は計画と束の ID を受け、collect は全登録の検査・構成・必須変異 ID と結果を一度突き合わせる。計画から漏れた検査も含め、欠けた行を NOT_RUN、重複・余分な行や別 SHA・run の混入を ERROR とする。集計がなければ取り込めない。必須の赤があれば非ゼロ、ERROR を含めば 2 を優先する。

要約に状態別件数、失敗した名前と末尾、所要上位、束ごとの秒数を載せ、JSON と失敗ログを保存する。受入では異なる束の検査を 2 本故意に落とし、両名とログ、残りの実行、最終ジョブの赤を確認する。環境不足は別に実演する。

### 変異の写しでの Rust 標準ライブラリの再利用

描画 ABI の検査 `gfx2_draw_abi` だけは、変異の間、写しの木と構成ごとに Cargo の target を 1 つ持ち、標準ライブラリを使い回す (`tests/infra/ci.py` の `run_mutation`、`tests/gfx/gfx2_draw_abi.py` の `prepare_build`)。

- 置き場は写しの木の `.gfx2-mut/gfx2_draw_abi/<構成>`。写しの木と一緒に消える。構成・写し・ジョブをまたいで共有しない。
- 使うのは変異の検査だけ。通常の検査・単独の実行・媒体の作成は、毎回空の一時 target で組む。外から渡した `OS32_GFX2_MUT_TARGET` は `ci.py` が外す。専用の引数 `--gfx2-mut` で置き場が決まりと違えば終了値 2。
- 使い回す条件は、前回の完了印の鍵 (道具の実体・環境・引数・設定ファイル) と、target の全ファイルの SHA-256 の一覧が一致する事。違えば target を消して空から組む。鍵を決められない設定 (決まり以外の Cargo の設定、相対の `@path`、許していない rustc の旗など) では使い回さず、一時 target で組む。
- 検査用の crate `gfx2-draw-abi` は毎回消して組み直す。使い回すのは `core` と `compiler_builtins` だけ。
- 使い回しの手入れ自体が失敗したら終了値 2 (ERROR)。変異を検出した RED に数えない。

## §3 結果ファイル

各束は JSON に候補 SHA・run ID・attempt 番号を記し、検査名と構成ごとに状態、理由、所要秒、ログの所在を出す。P0-4 で帰属を取れなかった SKIP は、該当する検査名と構成の行で次のいずれかに判定する。

| 状態 | 判定根拠 |
|---|---|
| PASS | 対象の検査を実行し、期待値と一致した。 |
| FAIL | 実測が期待値に反した。失敗箇所をログに残す。 |
| ERROR | 必要な道具の欠落などで正常に判定できない。 |
| NOT_RUN | 必須の実行結果が欠けている。 |
| NOT_APPLICABLE | 登録の対象条件が構成に当てはまらない。該当条件を記す。 |
| DEFERRED | 承認済みの延期台帳 ID と取り込み条件を記す。 |
| REUSED | 同じ SHA・同じ環境の完了した成功実行の結果を使う状態。現段階では名前だけを定義し、照合の実装は §6 の A6 に送る。 |

変異には検査名・構成・変異 ID を付ける。検査ごとに宣言数、実行数、狙った異常を検出して赤になった数、変異の所要秒を出す。環境異常での終了は検出数に含めない。

## §4 全件の集計

verify は毎回、候補の木内の空ディレクトリを OS32_VERIFY_OUT で受け取る。期待 RED の出力は転送しない。実失敗の最終診断を JSON と集計に載せ、木内 evidence/ の証拠を束の results/evidence/<検査>/<構成>/<normal または変異 ID>/ に保存する。各 case の上限は計 4 MiB、テキスト各 256 KiB で、manifest.json に省略バイト数を記す。

集計ジョブは全ての束を needs に指定し、失敗時も各束の終了を待って collect を実行する。再実行時は全ジョブを回し直す。計画と各束の結果は attempt ごとの成果物に保存し、collect は今回の attempt の分だけを集計する。

集計は候補の登録と同じ gate で基点との差分を再計算し、選択行・変異と媒体ジョブの要否を照合する。

§10 で起動が要る取り込み候補では、pc98emu の手動起動記録を CI の外から受け取る。§0 の媒体の ID と sha256 を照合し、到達点を起動検査の行に反映する。PC-98 配布の HDD 起動記録には到達点とは別に起動 selftest の失敗数を整数の `selftest_fail` として記録し、0 を必須とする。起動記録を照合する機種は §10 の計画で決まる。

現行の PC-98 ビルドでは tools/gen_build_id.py が HEAD の短縮 SHA を os32_build_commit に書き、build/kernel.mk が build_id.o をリンクして vmkernel.lz4 を生成する。build/image.mk の FDD 媒体にもこのカーネルが入るため、文書コミットでも通常は媒体の sha256 が変わる。案として、配布ビルドの OS32_BUILD_COMMIT に直近の製品入力変更の SHA を指定し、候補 SHA は媒体の外の manifest に記録する。継承の判定には完成した媒体の sha256 を使う。

collect は §2 の照合を行い、通常検査の状態別件数と変異の件数を別表にする。必須の FAIL・ERROR・NOT_RUN、必須変異の欠け・未検出があれば赤。対象外は理由を残し、延期は台帳の取り込み条件を満たす時だけ許す。集計には候補 SHA・run ID・集計した attempt 番号を記す。

| 入力例 | 期待する判定 |
|---|---|
| 必須の起動記録がない | 起動検査を NOT_RUN として取り込みを止める。§8 の模擬と §10 の U150 は除く。検査行の NOT_RUN は許さない。 |
| 起動検査で期待する画面に届かない | FAIL とログを残し、他の束を最後まで集めて赤にする。 |
| 同じ SHA・環境の成功実行がある | 現段階では実行する。A6 で再利用を導入した場合だけ REUSED の候補。 |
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

run 46292575385 の ppc-guest-2 は 904 秒。B04 段 2 の候補 59ac22311 は束の割り振りによる超過を例外として認め、恒久対策は下の束の割り振りで扱う。
run 46297670987 の ppc-net-1 は 914 秒。B04 段 2 の直しの候補 353081e1a の検査は入っていない束の揺れで、同じく例外とし、束の割り振りで扱う。

途中の push と main への取り込み候補は、ともに §10（U29）の規則で検査と変異を選ぶ。週次の main の全件は pc98emu の機械で日曜の深夜に自動実行する（U63）。GitHub の手動実行は workflow_dispatch で起動し、関門 weekly で全件を測る。修正済み不具合の再発確認で 1 部品・関数に閉じる物は別 ID の weekly_only にし、またぐ本筋は push・候補に残す (U64、main d640009)。登録の weekly_only の構成は weekly だけで回す（U51・12-02 のユーザー決定、PowerPC の構成の全部）。
週次を `workflow_dispatch` で hosted runner 上で実行する場合も、`link_layers/powermac` の変異は 4 並列 (元の木と写し 3 個) で回す。

2026-12-03 のユーザー決定「治ったCIは週次に回していってください。またいだ単位はそのままでいい」: 直した不具合のために足し、一度通った再発検査は、検査全体が一つの部品・関数に閉じるなら週次専用とする。
入力から exec、HAL から装置のように複数の部品をまたぐ検査は、push・候補に残す。独立に回せる再発の場合と変異は別の検査 ID に分けて週次へ移し、本筋は push・候補に残す。
分けられない場合は検査全体の単位で判定する。

**runner の範囲（A1 推奨）** は全件 hosted で始める。もう一案は信頼済み push の x86 ビルドだけをセルフホストで回す方式。同じ SHA のビルドを比べ、結果が一致し、待ち時間が短くなると確認できるまで分岐を保留する。

x86 は通常の構成と週次専用の構成を別の群にする（2026-12-02 のユーザー決定「５本ぐらいに」）。構成別の `x86_seconds` は PowerPC と同じく成功した集計の正常秒と変異秒の和を切り上げる。初回は run 46780846856 attempt 2。各群の割り当ては `x86_bundles` で決める。選択後の行に `pc98_distribution` の対象構成（現在は `x86_media_build/pc98`）を含む束だけが後発（最大 1 並列）となり、artifacts の成功後に同じ試行の配布物を受け取る。配布物を使えるのは宣言した行に限る。残りの束は plan の直後から最大 12 並列で走る。利用者を追加する時は製品選択も同時に更新し、小変更で対象行と distribution が共に選ばれることを確かめる。collect は両系列を待ち、計画から求め直した先発・後発の一覧と各束の結果を照合する。
設計 §6 の受入表にある `ppc_boot` と `ppc_product_rshell` は、週次の候補の CI で `ppc_build` を通じて配布物を使うことを確かめる。

通常検査と変異にかかった秒数を分けて結果表に残す。run 45967552859 の PowerPC 36 行は直列で 1328 秒。PowerPC は qemu-ppc-net を net、qemu-ppc の L4 を guest、残りを build とする。各群で単独の束にする行 (重みの登録が無い行と、登録重みが 1 束の上限 — PowerPC 720 秒、x86 300 秒 — を超える行) を取り分け、残りは重い行から順に（同値は id、config の辞書順）、合計が最小の束（同率は若い番号）へ入れる。入れると上限を超える時は束を 1 つ増やす。単独行は id、config 順に末尾へ置く。全件で決めた束を保って登録順で返し、絞り込みと U29 の選択後に空束を行列から除く。次表は run 45992489854（main c34ee44f1、PowerPC 37 行・3 束）の時点で固定した記録。見積もりは旧 36 行の実測を束別に足した秒数、登録重みは同時点の 37 行の行別切り上げ値の合計。現在の PowerPC の行数と束数は `plan --full --gate push --mutate` が出す plan.json で確認する。実測秒は各 run の集計上の実行時間で、待ちと環境準備を除く。

| 束 | 旧 36 行の見積もり（秒） | 暫定 4 束の実測（秒） run 45977993423 | 3 束の行数（c34ee44f1） | 登録重み（秒） | 3 束の実測（秒） run 45992489854 | 同 run のジョブ所要（分） |
|---|---:|---:|---:|---:|---:|---:|
| ppc-build-1 | 518 | 552.1 | 28 | 530 | 510.9 | 10 |
| ppc-guest-1 | 337 | 231.4 | 8 | 358 | 352.5 | 7 |
| ppc-guest-2 | — | 16.1 | — | — | — | — |
| ppc-net-1 | 473 | 480.5 | 1 | 473 | 475.6 | 9 |

分割前の単一ジョブは約 20 分。暫定の ppc-guest-2 は `ppc_boot_clock/core` のみで、正常 4.8 秒と変異計 11.3 秒から登録重みを 17 秒とした。現行の ppc-guest-1 はこの行と `ppc_boot` の 6 構成、`ppc_ata_guest/sh` を含む。待ち込みの全件成功 push 中央値は PM の統合 run で採る。

2026-11-27 の重みの更新（registry_v2「PowerPC の構成別重み」の手順）。標本は main a77e100f1 の run 46021992053 attempt 1（identity.mutate=true、rc=0、対象行の全必須変異が RED）の summary-1。正常と全変異の秒の合計を切り上げて、`ppc_usb_lanq/link-sh` 95 秒（94.8）、`ppc_hwb_command/link-sh` 149 秒（148.1）、`ppc_hfs_cancel/link-sh` 99 秒（98.5）を新しく登録し、`ppc_boot_clock/core` を 17 から 20 秒（19.5）にした。`ppc_link_overflow/link-sh` は DEFERRED で実測が無いため未計測のまま（暫定 900 秒で単独の束、中は実行されない）。更新の前後で `plan --full --gate push --mutate` の（id, config）の集合と必須変異の集合は同じ。PowerPC の束は 7 から 4 に減り、登録重みの合計は ppc-build-1 28 行 530 秒、ppc-guest-1 9 行 460 秒、ppc-net-1 3 行 717 秒、ppc-net-2 1 行（overflow のみ）。同じ run の束の実測は ppc-build-1 535 秒、ppc-guest-1 286 秒、ppc-guest-2 98 秒、ppc-net-1 429 秒、ppc-net-2 95 秒、ppc-net-4 148 秒。更新後の成功 run 46026631361（attempt 1、mutate=true、rc=0）の束の実測は ppc-build-1 365 秒、ppc-guest-1 467 秒、ppc-net-1 594 秒、ppc-net-2（overflow、DEFERRED）0 秒で。ジョブの所要は build 8 分、guest 9 分、net-1 11 分、net-2 2 分。

2026-11-28 の重みの更新（同じ手順、2 回）。1 回目の標本は 456e108f2 の run 46121377310 attempt 2（summary-2）で、`ppc_link_session/link-sh` を手元の暫定 713 秒から 576 秒（正常 156.2 + 変異 4 本 418.8 = 575.1）に、未計測で暫定 900 秒だった `shell_switch_gate/link-sh` に 5 秒（2.3 + 1.9 = 4.1）を登録した。これを載せた 5ce1d1c27 の run 46139622097 attempt 1（summary-1、mutate=true、gate=main、全行 PASS・全必須変異 RED）で `ppc_link_session` が 663.9 秒に伸び、同じ束の `ppc_hwb_command` 154.8 秒・`ppc_usb_lanq` 89.9 秒と合わせた ppc-net-1 が 908.7 秒。2 回目はこの run を標本に、LAN の行を下表の値にした（`ppc_usb_lan` は未計測の暫定 900 秒で単独の束だった）。前後とも `plan --full --gate push --mutate` の（id, config）180 行と必須変異 439 本の集合は同じ。束の数は PowerPC 12 → 10。

| 行（link-sh） | 前の登録 | run 46139622097 の実測（正常 + 変異） | 新しい登録 | 前の束 | 新しい束 |
|---|---:|---:|---:|---|---|
| ppc_link_session | 576 | 663.9 | 664 | ppc-net-1 | ppc-net-1 |
| ppc_usb_lan | 未計測 | 79.8 | 80 | ppc-net-2（単独） | ppc-net-1 |
| ppc_usb_lanq | 95 | 89.9 | 90 | ppc-net-1 | ppc-net-1 |
| ppc_hwb_command | 149 | 154.8 | 155 | ppc-net-1 | ppc-net-3 |
| ppc_hfs_cancel | 99 | 66.7 | 67 | ppc-guest-1 | ppc-guest-1 |

新しい ppc-net-1 の登録重みは 834 秒（同じ run の実測の和 833.6 秒）、ppc-net-3 は 155 秒。`ppc_link_session` は 2 回の hosted で 575〜664 秒と 15% 動いたので、更新後の成功 run の束の実測を次の候補で記録する。

2026-11-28 夜（ext2 の format の段 9・10 の候補 e60dfcacf、run 46163822426 attempt 1、summary-1、mutate=true、全行 PASS・全必須変異 RED）。`ppc_link_session` は 670.2 秒（179.2 + 490.7）で ppc-net-1 の実測は 869.1 秒。新しい mac99 の受入 `ext2_format_shell` は手元で 1,102 秒になったので G13 に従って 2 つの ID に分けた。この run で暫定の重みだった ppc-guest-1 が実測 999.4 秒になったので、下表の値にした。

| 行 | 前の登録 | run 46163822426 の実測（正常 + 変異） | 新しい登録 | 前の束 | 新しい束 |
|---|---:|---:|---:|---|---|
| ppc_ata_guest/sh | 309 | 452.9（92.7 + 360.2） | 453 | ppc-guest-1 | ppc-guest-1 |
| ext2_format_shell/powermac | 475（手元） | 430.7（232.6 + 198.1） | 431 | ppc-guest-2 | ppc-guest-2 |
| ext2_format_shell_more/powermac | 440（手元） | 420.7（351.2 + 69.5） | 421 | ppc-guest-1 | ppc-guest-2 |

新しい登録重みの束は ppc-guest-1 が 571 秒、ppc-guest-2 が 852 秒。

統合 push の所要は最初の run 作成から最後の必須ジョブ完了までを測る。P0-4 の成功した統合 5 push は 1,773〜2,544 秒、中央値 1,984 秒。全 20 push 中の最長は 2,999 秒、ジョブの待ち中央値は 11 秒、最大 1,671 秒だった。途中と全件、待ちと実行を分けて同じ定義で報告し、短縮のために検査を落とさない。

2026-11-27 の赤の実演（run 45955692227、attempt 1）。READY の期待値を変えると PPC の像 6 構成はビルドに成功し、ppc_boot の core・link が失敗、残り 4 構成は合格した。PC-98 は計画外。checks-ppc と collect が失敗し、land_gate は rc=1。成果物には bundle と失敗した 2 構成のログ・両 CPU の証跡が残り、serial 末尾は LAN STATE まで読めた。理由欄は最初の 7450 の期限切れだけで、7455 の理由の併記 (c) は 1127h で修正予定。G6 は os32powerpc の手元の記録（ppc-tv2-ci/fix1、verified/g12.log）で照合する。

750 の製品入口と設定ファイルの NAP 検査を追加した時点の手元 QEMU runner による暫定重み。正常と変異の実測合計は `ppc_boot_750/core` が 30.69 秒、同 powermac が 79.07 秒、`ppc_configured_nap/powermac` が 89.18 秒で、各行の未計測時の 900 秒を 31・80・90 秒に更新した。全件 push 計画で各行と必須変異が一致することを更新前後で照合した。

| PowerPC の束 | 更新後の登録重み（束番号順、秒） |
|---|---|
| build 1–10 | 727、889、900、900、900、900、900、900、900、900 |
| guest 1–3 | 815、895、90 |
| net 1–3 | 834、900、155 |

2026-11-29 の起動検査分割後。手元の同じ QEMU runner で正常と必須変異を実行し、構成ごとの合計秒を切り上げた暫定重みを使う。7450/7455 の構成順は core、link、sh、link-sh、powermac、neg1。7400/7410 は各 CPU とも core と powermac の無入力起動だけを確認する。

| 起動検査 | 構成別の重み（秒） | 構成別の束（guest 番号） |
|---|---|---|
| `ppc_boot` | 8、11、50、46、48、8 | 1、1、1、1、1、1 |
| `ppc_boot_74xx` | 10、49 | 1、1 |

| 全件 push 計画の PowerPC 束 | 登録重み（番号順、秒） |
|---|---|
| build 1–10 | 727、889、900、900、900、900、900、900、900、900 |
| guest 1–3 | 871、895、201 |
| net 1–3 | 834、900、155 |

7450/7455 を含む guest-1 は8 組での 893 秒から 4 組で 871 秒となり、段 A の 672 秒を 199 秒上回る。重み更新前後で全件 push 計画の検査・構成・必須変異が一致した。

2026-11-29 の FD 起動と B04 の統合候補。run 46306762591（push、attempt 1）の旧 guest-2 は 984.9 秒。次表は成功行を使った暫定校正。FD 起動は前回の run 46300323430 の成功行（3 変異 RED）の丸め表示を使い、重みを安全側に 143 秒とした。

| 検査 / 構成 | 旧重み | 正常秒 | 変異合計秒 | 新重み | 旧束 → 新束（ppc- を省略） |
|---|---:|---:|---:|---:|---|
| ext2_format_shell / powermac | 460 | 262.3 | 243.7 | 507 | guest-2 → guest-2 |
| ext2_format_shell_more / powermac | 435 | 396.1 | 82.8 | 479 | guest-2 → guest-3 |
| b04_boot_lifetime / powermac | 180 | 101.1 | 101.9 | 204 | guest-3 → guest-3 |
| b04_boot_lifetime / link-sh | 69 | 34.4 | 25.2 | 60 | guest-3 → guest-2 |
| b04_boot_peer / powermac | 84 | 83.5 | 58.9 | 143 | guest-3 → guest-3 |
| ppc_fd_media / powermac | 90 | 21.1 | 11.7 | 33 | build-1 → build-1 |
| ppc_of_loader / core | 900 | 3.9 | 125.0 | 129 | build-11 → build-11 |
| ppc_netcd / link-sh | 300 | 93.8 | 87.7 | 182 | guest-4 → guest-4 |
| ppc_netcd_host / link-sh | 100 | 39.2 | 23.0 | 63 | guest-3 → guest-3 |
| ppc_fd_boot / powermac | 250 | 61.7 | 80.3 | 143 | net-3 → net-3 |

全件 push の検査・構成・必須変異は更新前後で一致。新しい guest-1〜4 の登録重みは順に 871・889・889・182 秒。同じ配置で行別実測を合計すると 515.8・850.4・886.4・181.5 秒。

上の束の名前は 16 束の時点の記録。main 9539d93 (2026-11-30) で PowerPC の束は 18 束に割り直された。同じ日に ppc_fd_boot は前景のキー入力の確認と変異を足し、手元の実測 (正常 133.2 秒・変異 148.6 秒) から重みを 285 秒にした。

### 段 D の構成別重み（2026-12-11）

C-2 の候補 run 48726907302（cec550c1c）は 6 本で 257 秒（trident 72、gf_display 70、pc98_bind 58、cirrus 29、gf_route 19、window 9）。前の run 48711448810 は 298 秒。

重みの標本は run 48729117756 の summary-1（gate main、全件、110 行 PASS、必須変異 880 本 RED）。行実測は正常秒と全変異秒の和で、登録時だけ切り上げる。束は全件 push 計画の配置。「未」は重みの登録がなく単独にした構成を示す。

§6.1 の 2 (a) に該当する未登録行は次の通り。

| 時点 | x86（pc98） | ppc | 合計 |
|---|---|---|---:|
| 設計時 | gfx2_draw_abi、gfx2_session_exit、gfx2_session_handoff、kapi_range、nfd_bios_read、v86_kcg_ports、v86_mouse_pack、v86_mouse_ports、v86_mouse_wiring（9 行） | powermac の gfx2_draw_abi、gfx2_of_pixels、gfx2_of_session と link-sh の input_exec_boundary（4 行） | 13 |
| 標本 run 48729117756 | 設計時と同じ 9 行 | 設計時の 4 行と gfx2_pixel_ops / powermac（5 行） | 14 |
| 同じ標本・新登録 | 0 行 | 0 行 | 0 |

| 検査 / 構成 | 旧登録秒 | 行実測秒 | 新登録秒 | 旧束 | 新束 |
|---|---:|---:|---:|---|---|
| atapi_mount / pc98 | 3 | 2.93 | 3 | x86-checks-4 | x86-checks-9 |
| block_module_pairs / pc98 | 80 | 40.60 | 41 | x86-checks-5 | x86-checks-6 |
| build_identity / pc98 | 177 | 162.39 | 177 | x86-checks-1 | x86-checks-3 |
| build_sources / pc98 | 5 | 6.15 | 5 | x86-checks-5 | x86-checks-8 |
| c_dialect / pc98 | 114 | 177.01 | 178 | x86-checks-4 | x86-checks-2 |
| d88_bios_read / pc98 | 2 | 2.15 | 2 | x86-checks-6 | x86-checks-10 |
| fdc_device / pc98 | 2 | 3.74 | 4 | x86-checks-1 | x86-checks-5 |
| gfx2_candidate_generation / pc98 | 2 | 1.86 | 2 | x86-checks-3 | x86-checks-1 |
| gfx2_candidate_window / pc98 | 2 | 2.85 | 3 | x86-checks-6 | x86-checks-10 |
| gfx2_cirrus_draw / pc98 | 6 | 32.37 | 33 | x86-checks-2 | x86-checks-2 |
| gfx2_draw_abi / pc98 | 未 | 460.51 | 461 | x86-checks-7 | x86-checks-11 |
| gfx2_draw_abi / powermac | 未 | 129.04 | 130 | ppc-build-4 | ppc-build-1 |
| gfx2_draw_l0 / pc98 | 2 | 5.62 | 6 | x86-checks-1 | x86-checks-7 |
| gfx2_endpoint_restore / pc98 | 2 | 3.80 | 4 | x86-checks-2 | x86-checks-6 |
| gfx2_fault_refresh / pc98 | 2 | 2.07 | 2 | x86-checks-3 | x86-checks-2 |
| gfx2_fault_submit / pc98 | 9 | 17.87 | 18 | x86-checks-2 | x86-checks-7 |
| gfx2_gf_display / pc98 | 55 | 80.36 | 81 | x86-checks-3 | x86-checks-9 |
| gfx2_gf_route / pc98 | 34 | 15.50 | 16 | x86-checks-6 | x86-checks-5 |
| gfx2_gf_transfer / pc98 | 3 | 20.25 | 21 | x86-checks-5 | x86-checks-3 |
| gfx2_layer_completion / pc98 | 2 | 2.00 | 2 | x86-checks-4 | x86-checks-4 |
| gfx2_layer_dac / pc98 | 2 | 3.50 | 4 | x86-checks-5 | x86-checks-9 |
| gfx2_layer_deadline / pc98 | 2 | 2.57 | 2 | x86-checks-6 | x86-checks-5 |
| gfx2_layer_issue / pc98 | 2 | 10.77 | 11 | x86-checks-1 | x86-checks-9 |
| gfx2_layer_module_inputs / pc98 | 8 | 12.37 | 13 | x86-checks-6 | x86-checks-10 |
| gfx2_layer_park / pc98 | 14 | 19.72 | 20 | x86-checks-6 | x86-checks-4 |
| gfx2_layer_revoke / pc98 | 2 | 3.31 | 4 | x86-checks-2 | x86-checks-4 |
| gfx2_mpeg_export / pc98 | 30 | 49.96 | 50 | x86-checks-3 | x86-checks-1 |
| gfx2_mpeg_prefix / pc98 | 8 | 82.87 | 83 | x86-checks-3 | x86-checks-10 |
| gfx2_mpeg_wait / pc98 | 2 | 2.37 | 2 | x86-checks-3 | x86-checks-6 |
| gfx2_of_pixels / powermac | 未 | 4.21 | 5 | ppc-build-5 | ppc-build-2 |
| gfx2_of_session / powermac | 未 | 29.42 | 30 | ppc-build-6 | ppc-build-1 |
| gfx2_overlap_save / pc98 | 3 | 11.39 | 12 | x86-checks-1 | x86-checks-1 |
| gfx2_packed_core / pc98 | 45 | 374.51 | 375 | x86-checks-1 | x86-checks-12 |
| gfx2_packed_lease / pc98 | 2 | 2.63 | 3 | x86-checks-4 | x86-checks-1 |
| gfx2_packed_prefix / pc98 | 2 | 2.40 | 2 | x86-checks-5 | x86-checks-7 |
| gfx2_packed_recovery / pc98 | 2 | 1.52 | 2 | x86-checks-6 | x86-checks-8 |
| gfx2_packed_sw / pc98 | 1 | 1.28 | 1 | x86-checks-4 | x86-checks-5 |
| gfx2_pc98_bind / pc98 | 12 | 63.35 | 64 | x86-checks-2 | x86-checks-5 |
| gfx2_pc98_pixels / pc98 | 12 | 77.48 | 78 | x86-checks-3 | x86-checks-7 |
| gfx2_pc98_window / pc98 | 12 | 11.03 | 12 | x86-checks-4 | x86-checks-2 |
| gfx2_pegc_draw / pc98 | 6 | 38.29 | 39 | x86-checks-6 | x86-checks-5 |
| gfx2_pixel_ops / pc98 | 3 | 35.87 | 36 | x86-checks-2 | x86-checks-4 |
| gfx2_pixel_ops / powermac | 未 | 4.12 | 5 | ppc-build-7 | ppc-build-1 |
| gfx2_plan_actual / pc98 | 8 | 15.73 | 16 | x86-checks-4 | x86-checks-6 |
| gfx2_planar_budget / pc98 | 2 | 3.87 | 4 | x86-checks-1 | x86-checks-3 |
| gfx2_planar_landing / pc98 | 2 | 6.29 | 7 | x86-checks-2 | x86-checks-8 |
| gfx2_planar_parent / pc98 | 2 | 2.91 | 3 | x86-checks-3 | x86-checks-2 |
| gfx2_planar_reserve / pc98 | 2 | 3.93 | 4 | x86-checks-4 | x86-checks-5 |
| gfx2_poll_order / pc98 | 1 | 0.66 | 1 | x86-checks-5 | x86-checks-6 |
| gfx2_reserved_status / pc98 | 2 | 4.82 | 5 | x86-checks-5 | x86-checks-10 |
| gfx2_session_exit / pc98 | 未 | 5.67 | 6 | x86-checks-8 | x86-checks-4 |
| gfx2_session_handoff / pc98 | 未 | 4.79 | 5 | x86-checks-9 | x86-checks-1 |
| gfx2_session_switch / pc98 | 25 | 157.46 | 158 | x86-checks-5 | x86-checks-5 |
| gfx2_submit_fault / pc98 | 5 | 13.35 | 14 | x86-checks-1 | x86-checks-8 |
| gfx2_tmds_budget / pc98 | 2 | 2.99 | 3 | x86-checks-6 | x86-checks-4 |
| gfx2_trident_draw / pc98 | 30 | 83.15 | 84 | x86-checks-4 | x86-checks-10 |
| gfx2_upload_copy / pc98 | 1 | 2.32 | 3 | x86-checks-4 | x86-checks-7 |
| gfx2_user_color / pc98 | 1 | 1.53 | 2 | x86-checks-5 | x86-checks-3 |
| gfx2_video_order / pc98 | 4 | 49.95 | 50 | x86-checks-3 | x86-checks-9 |
| gfx_provider_boundary / pc98 | 2 | 73.15 | 74 | x86-checks-1 | x86-checks-6 |
| gfx_provider_boundary / powermac | 1 | 18.43 | 19 | ppc-build-1 | ppc-build-2 |
| gshell_excl / pc98 | 4 | 5.04 | 4 | x86-checks-4 | x86-checks-6 |
| hal_contracts / pc98 | 4 | 5.79 | 6 | x86-checks-2 | x86-checks-3 |
| ime_input_ops / pc98 | 1 | 1.32 | 2 | x86-checks-6 | x86-checks-10 |
| include_layers / pc98 | 90 | 131.51 | 132 | x86-checks-6 | x86-checks-8 |
| input_exec_boundary / link-sh | 未 | 8.45 | 9 | ppc-build-8 | ppc-build-2 |
| input_exec_boundary / pc98 | 38 | 51.04 | 52 | x86-checks-5 | x86-checks-2 |
| input_exec_capture / pc98 | 23 | 32.65 | 33 | x86-checks-2 | x86-checks-9 |
| input_exec_command / pc98 | 112 | 158.64 | 159 | x86-checks-5 | x86-checks-4 |
| input_exec_entry / pc98 | 35 | 49.67 | 50 | x86-checks-2 | x86-checks-8 |
| input_focus / pc98 | 32 | 33.47 | 32 | x86-checks-1 | x86-checks-10 |
| input_kbd_diag / pc98 | 7 | 9.33 | 10 | x86-checks-5 | x86-checks-9 |
| input_measure / pc98 | 1 | 0.47 | 1 | x86-checks-1 | x86-checks-7 |
| input_policy_abi / pc98 | 87 | 144.88 | 145 | x86-checks-6 | x86-checks-7 |
| input_policy_wrapper / pc98 | 1 | 0.87 | 1 | x86-checks-2 | x86-checks-8 |
| input_shell_policy / pc98 | 2 | 1.99 | 2 | x86-checks-2 | x86-checks-1 |
| input_shell_prompt / pc98 | 4 | 5.58 | 6 | x86-checks-6 | x86-checks-7 |
| input_work_context / pc98 | 17 | 23.80 | 24 | x86-checks-5 | x86-checks-3 |
| input_work_hid / pc98 | 36 | 44.36 | 36 | x86-checks-4 | x86-checks-7 |
| input_work_viewer / pc98 | 7 | 7.68 | 7 | x86-checks-1 | x86-checks-5 |
| install_replace / pc98 | 19 | 57.55 | 58 | x86-checks-1 | x86-checks-3 |
| irq12_delivery / pc98 | 80 | 83.44 | 80 | x86-checks-4 | x86-checks-8 |
| kapi_range / pc98 | 未 | 7.94 | 8 | x86-checks-10 | x86-checks-10 |
| kselftest_slack / pc98 | 1 | 3.65 | 4 | x86-checks-3 | x86-checks-8 |
| link_layers / pc98 | 146 | 145.45 | 146 | x86-checks-2 | x86-checks-6 |
| nfd_bios_read / pc98 | 未 | 8.50 | 9 | x86-checks-11 | x86-checks-1 |
| opna_kernel_link / pc98 | 43 | 62.93 | 63 | x86-checks-3 | x86-checks-10 |
| pc98_loop_mount / pc98 | 52 | 98.71 | 99 | x86-checks-2 | x86-checks-9 |
| ring3_instructions / pc98 | 132 | 178.21 | 179 | x86-checks-3 | x86-checks-1 |
| shell_switch_gate / pc98 | 3 | 4.15 | 5 | x86-checks-4 | x86-checks-2 |
| v86_clock_guest / pc98 | 44 | 63.13 | 64 | x86-checks-6 | x86-checks-4 |
| v86_kcg_ports / pc98 | 未 | 1.10 | 2 | x86-checks-12 | x86-checks-2 |
| v86_mouse_pack / pc98 | 未 | 33.12 | 34 | x86-checks-13 | x86-checks-1 |
| v86_mouse_ports / pc98 | 未 | 2.79 | 3 | x86-checks-14 | x86-checks-3 |
| v86_mouse_wiring / pc98 | 未 | 6.97 | 7 | x86-checks-15 | x86-checks-6 |
| v86_sound_pic / pc98 | 3 | 3.77 | 3 | x86-checks-5 | x86-checks-9 |
| v86_timeout_image / pc98 | 1 | 0.73 | 1 | x86-checks-4 | x86-checks-9 |
| vfs_mount_route / pc98 | 4 | 9.00 | 9 | x86-checks-3 | x86-checks-2 |
| vfs_mount_route / powermac | 4 | 7.85 | 8 | ppc-build-2 | ppc-build-2 |
| x86_media_build / pc98 | 2 | 1.68 | 2 | x86-checks-3 | x86-checks-4 |

束の登録和はその束に入る行の登録秒を足した値。旧実測は標本の `durations`、候補実測は段 D の成功 run 48740172890 attempt 1（628b89af3、全件 110 行 PASS・882 本 RED、run 25.4 分）の `durations`。weight_warnings は budget bundle-host 1,441 秒の 1 件だけ（F-2 で消す）。

| 束 | 旧登録和（秒） | 旧実測（秒） | 新登録和（秒） | 候補実測（秒） |
|---|---:|---:|---:|---:|
| host | — | 1304.87 | — | 1441 |
| ppc-build-1 | 1 | 18.43 | 165 | 141 |
| ppc-build-2 | 4 | 7.85 | 41 | 44 |
| ppc-build-4 | 未 | 129.04 | — | |
| ppc-build-5 | 未 | 4.21 | — | |
| ppc-build-6 | 未 | 29.42 | — | |
| ppc-build-7 | 未 | 4.12 | — | |
| ppc-build-8 | 未 | 8.45 | — | |
| x86-checks-1 | 299 | 757.97 | 296 | 361 |
| x86-checks-2 | 299 | 497.98 | 296 | 350 |
| x86-checks-3 | 299 | 605.31 | 295 | 266 |
| x86-checks-4 | 299 | 439.75 | 296 | 236 |
| x86-checks-5 | 298 | 483.97 | 295 | 235 |
| x86-checks-6 | 298 | 444.38 | 295 | 334 |
| x86-checks-7 | 未 | 460.51 | 295 | 306 |
| x86-checks-8 | 未 | 5.67 | 295 | 368 |
| x86-checks-9 | 未 | 4.79 | 295 | 235 |
| x86-checks-10 | 未 | 7.94 | 295 | 247 |
| x86-checks-11 | 未 | 8.50 | 461 | 471 |
| x86-checks-12 | 未 | 1.10 | 375 | 539 |
| x86-checks-13 | 未 | 33.12 | — | |
| x86-checks-14 | 未 | 2.79 | — | |
| x86-checks-15 | 未 | 6.97 | — | |

collect は要約末尾と `summary.json` の `weight_warnings` に同じ知らせを出す。x86・ppc の PASS 行の実測が 60 秒以上かつ登録の 3 倍超なら `over`、DEFERRED 以外で未登録なら `unmeasured`、host を含む束の所要に対する知らせを `budget` とする。知らせは終了コードに影響しない。

### 段 D-2 の構成別重み

標本は A-2 の候補 run 48760717647 の summary-1（116 行 PASS、必須変異 897 本 RED）。§6.1 の 2 (a) は x86・ppc 各 3 行から各 0 行になった。秒は小数第 2 位まで表示し、登録は丸める前の和を切り上げた。束は登録後の全件 push 計画による。

| 検査 / 構成 | 正常秒 | 変異秒 | 登録秒 | 束 |
|---|---:|---:|---:|---|
| gfx2_ext2d_entry / pc98 | 37.16 | 8.26 | 46 | x86-checks-2 |
| gfx2_ext2d_entry / powermac | 45.09 | 0.00 | 46 | ppc-build-1 |
| gfx2_composite / pc98 | 2.32 | 11.91 | 15 | x86-checks-6 |
| gfx2_composite / powermac | 2.54 | 0.00 | 3 | ppc-build-2 |
| gfx2_masked_rop / pc98 | 3.88 | 20.77 | 25 | x86-checks-5 |
| gfx2_masked_rop / powermac | 2.78 | 0.00 | 3 | ppc-build-1 |

### 段 F-2 の collection_contract 手元実測（2026-12-12）

基点 `1c8c6f429` に依存グラフ照会と働き手の待合せの修正を加え、既定（8 並列）と直列を交互に 2 回ずつ実行した。main ゲートの全件計画は修正前後でバイト一致した。

| §9.4 の条件 | 確認結果 |
|---|---|
| 1 書込み先 | fixture と一時 Git リポジトリは各回の一時ディレクトリ内。verify の出力先も各作業木内（`verify_fixed_plans`、`ci.verify`）。Make の照会は SQLite の準備を含め `BUILD_OUT` を一時コピー内の構成別出力先に固定し、`CCACHE=` で ccache を無効にする。 |
| 2 固定資源 | socket と QEMU の前提は模擬。像の依存関係を読む Make は一時コピーで `-j1 -kBnp`（`ownership_images.observe`）。 |
| 3 時間による判定 | 変異の秒は偽時計で判定し、Barrier は実時間の期限を設けず、働き手 2 人の到着を待つ（`verify_mutation_workers`）。 |
| 4 変異ごとの結果 | 4 回とも登録順の同じ 46 本が全部 RED。変異の壁時計（直列 → 既定）は 1 回目 1,092.97 → 311.13 秒（3.51 倍）、2 回目 1,090.66 → 303.05 秒（3.60 倍）。 |
| 5 正常対照 | 同じ木で verify が 2 回続けて成功。 |

正常 verify 1 回目の壁時計は 62.884 秒。各行は子の呼出しを含み、`verify_link` は 3 回の合計。

| 関数 | 秒 |
|---|---:|
| `verify_selection` | 62.597 |
| `verify_fixed_plans`（selection の内数） | 43.677 |
| `verify_deleted_paths`（selection の内数） | 1.809 |
| `verify_candidate_registry`（selection の内数） | 0.106 |
| `verify_mutation_workers` | 0.062 |
| `verify_link` | 0.007 |
| `verify_plan_files` | 0.008 |
| `verify_weight_warnings` | 0.001 |
| `verify_placement` | 0.001 未満 |

2026-12-16 C2: x86 の先発を 7 → 12 枠に。登録し直した x86_seconds は stage2 46・gfx2_overlay 68・gfx2_wm_bind 159・gfx2_wm_commit 150・gfx2_wm_lease 96・gfx2_mpeg_export 182 (各 1 標本、run 49680303908・49689554685 など。取り込み後の最初の成功 run で見直す)。模擬の終わりは約 12 分 16 秒 (推定)。

## §7 旧経路の停止と撤去

P3 の移動で check・build・sep・selfhost-probe の起動を止める。新 CI は新登録だけを実行する。

切り替えの前後の数字。所要は §6 の定義 (run の作成から最後の必須ジョブの完了まで) で測った。

| 指標 | 旧 CI | 新 CI に切り替えた直後 (2026-11-27) |
|---|---|---|
| 成功した全件の統合 push | 5 回、中央値 1,984 秒 (約 33 分) | run 45864031551・45878003338・45906841847 の 3 回で約 23・24・41 分 |
| 登録した検査 | 814 本 | 23 本、構成に展開して 54 行 |
| 変異 | 総数は不明 | 52 件 |

検査は切り替えの後に順次書き直したので、この件数の差から検出範囲の増減は言えない。

PC-98 と PowerMac のビルド環境は build-setup と ppc-setup が用意する。land_gate.py と ci_fetch は restructure-build の結果を読む。

build-setup の時間切れや apt キャッシュのミスが続き始めたら、PM が `gh workflow run cache-warm --ref main` を実行する。手動起動は workflow が既定枝の main に入ってから使える。保存先は実行した ref の範囲なので、候補枝 `wt/int-*` から再利用するには main を指定する。既定では `ubuntu-24.04` と `ubuntu-latest` の apt と、24.04 で構築する i386 を準備する。`-f warm_ppc=true` を付けると、独立したジョブで PPC のコンパイラも準備する。

cache-warm は、道具と apt を `actions/cache/save` の段で直に保存する。入れ子の composite の後始末 (`Post job cleanup`) は、`Input required and not supplied: path` の警告だけを出して保存しない事がある。成功の表示だけで保存を判断せず、`gh api repos/<所有者>/<名>/actions/caches` の一覧で新しいキーを確かめる。

各 runner の `Cache saved with key:` に出た `apt-debs-v1-…` のキー全体を控える。既にヒットしていた場合は `Cache apt archives` の `Cache restored from key:` でキーを確認する。次の候補 CI で、対応する runner の `Cache apt archives` に同じキーの `Cache restored from key:` が出ることを確認する。apt のキーは ImageVersion を含む。

## §8 取り込み SHA の固定

旧 land_gate.py の `--via V S` は、V の全件に S の文書差分と static-check の成功を足せば通る。新しい関門は文書だけでも S 自身を検査する。§1・§4 の対象外の行の実行時間は 0 分。媒体を作る取り込み候補にはビルドと §10 で必要な起動受入も要る。新 CI の文書変更の所要は未実測。pc98emu の記録待ちは別に計る。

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

## P6-2〜P6-4 の取り込み手順

統合用の wt/int-* に候補 SHA を push する。plan・checks・collect は候補の登録を
使い、collect の結果は summary-<attempt> に残る。実行器が選ぶ通常失敗・変異 UNDETECTED / ERROR の構成別ログは
checks-<attempt>-<束> にある。全件集計の欠け・失敗・別 attempt は取り込みを止める。
この段では全件を同じ attempt で回すため、再試行は全ジョブを指定する。
ふだんは像のバイト比較も `Sep-Changes:` の宣言も求めない。問題が起きた時に `tools/build_compare.sh` などで調べる。
媒体のビルド ID は従来どおり。起動記録は計画で媒体を作る機種について採る。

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
