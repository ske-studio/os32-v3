> 状態: 確定 (2026-12-13、sol 第 3 回の条件 5 点を反映、ユーザー決定)

# Rust 標準ライブラリの再利用設計（46e4956e0）

> 完了の基準　採用する各段で冷温の通常判定・変異の理由・製品出力が一致し、対象全体の壁時間が短くなる。B1 は現計画の39/39件の RED 理由一致が必須。

根拠は /home/hight/os32-tmp/run/rebuild-waste/REPORT.md と下記ソース。今回は読取りのみ。以下の計測は実装段の計画。
ユーザー決定「4 件を入れて確定・B1 から実装」。B1 を先に入れ、B2a は小試験、B3a は独立した予備測定までとし、両案の採否は実測値で決める。いずれもホスト側だけで像の増分は 0 KB。ゲストの ABI・操作・構成は変えない。

## 実物と見積もり

|案|確認した範囲|時間の意味|
|---|---|---|
|B1|tests/gfx/gfx2_draw_abi.py の verify は役名検査後に一時先を作る|通常の fixture 約13秒 × 30 は全件到達時の概算。早期 RED と毎回残す処理がある。30件・1044.7秒は調査時の観測に限る。現 SHA の短縮率は39件で再測定|
|B2|build/os32snd.mk の OPNA_KERNEL_ARCHIVE と build/mucom.mk の MUCOM_LIB で出力先も構成も別|75.89秒は PC-98 の OPNA 6回中後続5回の合計。個々の実行や mucom の短縮量は未確定|
|B3|build/programs.mk の GSHELL_LIB・DEFINE_RUST_PROGRAM・clean-rust の独立 workspace|標準3本の同一バイトを1組確認。約41.4秒は後発工程の推定。PC-98 all 86秒には並行分がある|

## 共通の比較方法

- 同一候補・同一ホスト・同じ並列度、同じ依存展開済み Cargo home と C キャッシュ初期状態で比較。変更前、変更後の空からの一巡、再利用時を区別する。
- 対にした前後を順序交替で各3回。各回値と中央値、外側の鍵待ち、実行壁時間、Cargo 待ち・コンパイル回数、複製時間と容量を記録。
  待ち表示の数から秒数を推定しない。外の鍵待ちは分離し、内部の待ちと準備費は採否の時間に含める。
- Cargo の詳細ログで標準各 crate の Fresh / 実コンパイルと利用側 rustc 起動を照合。キャッシュ有効と表示されただけでは数えない。
- 同じパス・時刻条件で最終配布バイナリを SHA-256 比較。写し間では標準 rlib と刻印、リンク・監査結果も比較。差が説明・解消できなければ採らない。
- 以下は採否の提案値で、実績ではない。各条件3対で固定し、短縮率は 1 − 候補中央値 / 現行中央値。短縮を求める経路は3対中2対以上で勝つこと。
  各段の全条件を満たす時だけ採る。差異・未検出・欠測が1件以上、または閾値未満なら見送る。外の鍵待ち込みの値も併記する。
- 共通の鍵 K は実行時の cwd と PATH で解決した rustc・Cargo（proxy の先の実体、版と内容）、sysroot のホストライブラリと rust-src、
  使用する cross ar/objcopy の実体・版、target JSON 名と内容、全 manifest/lock、依存ソース、build-std 指定、features、profile を含む。
  cwd から祖先と CARGO_HOME の両形式の config、CLI と環境の上書き（encoded flags、target 別 flags、出力先、wrapper 連鎖を含む）、
  OS32_SOURCE_ROOT の実値と manifest との位置関係、SDK target・resident、世代定義・target profile・wrapper と読込先も含める。
  実効フラグが参照するファイルは解決先と内容も K に含める。encoded flags の @path も展開先まで追い、確定不能なら共有しない。
  名前と値を順序固定で SHA-256 化し環境の原文は保存しない。固定工具の内容測定は一巡の不変な実体ごとに1回、写し内の可変入力は毎回照合。
  未対応の外部設定、出力先分離、未知の wrapper 等で確定不能なら共有しない。B1 は従来の一時先、B2 は複製なし、B3 試験は不採用。
- 共通の保全条件 S は成功時の相対名・種別・SHA-256 一覧と実体の全件一致。sdk/rustc_stamp.py の main の出力先にある
  rlib/rmeta/a は対応する .generations.json の存在・現世代・実体 digest を照合し記録自身も一覧に含める。公開コピーは deps の刻印済み原本と
  内容一致を確認。生成物・fingerprint・dep-info・host script も一覧で守り、Cargo のロックは除外。照合不能な成果を再利用しない。
  既存 wrapper、extern 拒否、リンク・世代監査は省略しない。実行中の失敗は元の終了値・診断を伝え、空からの再試行で隠さない。

## B1　変異の写しごとに target を一つ持つ

tests/infra/ci.py の execute・run_mutation で verify 出力は都度破棄される。通常の検証後に tree を複製し、変異は一度に一つの tree を占有する。
通常・単独・媒体作成は現行の一時先のまま。変異の最初の Cargo 到達で初めて温め、他の tree へコピーしない。

```python
# tests/infra/ci.py run_mutation の verify 呼出し直前に新設。共有 env は変更しない
local, call = dict(env), list(cmd)
if row["id"] == "gfx2_draw_abi":
    local["OS32_GFX2_MUT_TARGET"] = str(tree / ".gfx2-mut" / row["id"] / cmd[-1])
    call.append("--gfx2-mut")
proc = verify(tree, call, local, subprocess.PIPE)
```

ci.py の main で外来の OS32_GFX2_MUT_TARGET を除去。execute の cmd 末尾は構成。invoke が phase を追加。
gfx2_draw_abi.py の __main__ で既存の「構成 --guest-media 出力先」を先に処理。通常の「構成 build|verify」も環境値を無視。
専用形は「構成 --gfx2-mut verify」のみ。構成は pc98 / powermac、cwd は ROOT、環境値は ROOT/.gfx2-mut/gfx2_draw_abi/構成 の絶対パスと一致し、解決後も同じこと。不正な専用形は終了2。
確認後に sys.argv[2] を削除し main(build, lambda c: verify(c, mut_target=path)) へ渡す。tests/support/media.py の main には構成と phase だけが届く。
verify(config, media_dir=None, *, mut_target=None) に拡張し prepare_target にも明示して渡す。
OS32_VERIFY_OUT と OUT_DIR、生成物、実行ファイルは共用しない。tree の破棄で寿命が終わる。

- tests/support/fixtures/gfx2_draw_abi/Cargo.toml の [lib] は依存なしの rlib。probe.rs の gfx2・ffi は SDK と gshell の ffi.rs を直接読む。
  verify に新設する prepare_target(config, work, target_spec, mut_target) は Path を返す。通常は work/target。変異では下記の条件で専用先を返す。
- tree・構成別に K を適用。fixture のソースと直接読む SDK/ffi、都度変わる OUT_DIR とその生成物は利用側限定と確認して毎回再生成・再コンパイルで扱う。
  標準側がこれらを参照する場合、依存や build.rs が増えた場合は従来経路へ。manifest 等は K に残す。
- verify で生成後に clean/build 共通の引数と env を1回組む。cwd=ROOT、同じ PATH（i386 または powerpc の cross/bin を先頭）、
  OUT_DIR、SDK・resident、wrapper、manifest、offline、release、-Zjson-target-spec、同一 --target と --target-dir、build-dir は target と同じ。
  build は現行の core と compiler-builtins-mem、clean は -p gfx2-draw-abi だけに限定。リンク入力も選んだ target から取る。
- target の隣に K・S と完了印を置く。直前の成功印と K・S を確認し、使用前に印を外す。欠落・不一致は専用先を空にする。
  温時は cargo clean 後に公開先・deps の rlib/rmeta、.d、fingerprint、刻印、incremental 等 fixture の全残存を調べる。
  S で fixture 専用と特定した残存刻印は明示削除。標準と必要な host 依存だけが S と一致する場合に限り続行。残存・分類不能なら空へ。消去不能や clean コマンド失敗は ERROR。
  Cargo 成功・新規 rlib と S の確認で印を戻す。後段 RED でも保持し、Rust コンパイル失敗時は印なしのまま。
- 保全処理だけを新設 guard(fn) で囲む。鍵・一覧の読書き、clean、消去、印操作、成功後検証の処理失敗は診断を別記し SystemExit(2)。
  既知の不一致からの安全な全消去と、I/O エラー等で確認不能な場合を区別。clean の出力も別捕捉し CalledProcessError を共通 main に渡さない。
  fixture の cargo build と現行検証は guard の外。Failure / CalledProcessError は従来の1、OSError は2。ci.py の run_mutation の RED 式は変更しない。
- generate_exports、shell_service.rs 等の生成、OUT_DIR 更新、wrapper 付き build を到達ごとに行う。fixture は無条件に作り直す。
  C リンク、QEMU、verify_slots、package_probes、loader_probe の順と対象機種は維持。先頭の役名検査も移動しない。
- 受入の分母は両構成の plan が要求する（構成、変異 ID）の集合から得る。現 SHA は PC-98 30件、PowerMac 9件。冷温各走で集合の一致と重複0件を要求。
  比較専用に run_mutation の verify 終了直後、RED 判定前に両側で同じ記録処理を通す。冷側は毎回空の work/target、温側は構成別の専用先。
  一時パスと時間だけを正規化し、構成・ID ごとに実終了値1、登録 fail、工程、実診断と原因（rc・対象シンボル等）を突合。
  別原因・未実行・ERROR は不可。両構成の通常 PASS、変異復元後の温状態 PASS も確認。fixture、SDK、生成ヘッダ、OUT_DIR を個別に変え、
  同時刻への復元を含め再コンパイルを確認。早期 RED は Cargo 未到達のまま。変異全体と通常込みを計測する。
- GitHub でも同じジョブの同じ tree で2回以上到達すれば効く。構成・ワーカー・ジョブをまたがない。

### B1 の観測と採否

- 受入専用に run 内のドライバから execute と同じ写しを作り、同じ local と専用引数で verify → run_mutation（Rust 値変更、後段 RED）
  → finally の復元直後に verify を呼ぶ。両 CPU で PASS → RED → PASS、後ろ2回は標準2本とも Fresh、fixture rustc 各1回。
  別系列で Rust 構文不良 → 復元 → 空から PASS → 温 PASS、役名 RED は Cargo 0回。通常・単独・媒体は専用先の読書き0回。
- 受入用の詳細観測は別走で、写し外に構成・変異 ID ごとの記録先を渡す。Cargo 詳細は専用ファイルへ両ストリームを取り、工程記録も別ファイル。
  判定走は現行どおり stdout と stderr を合成し、親で複写。工程は別記録に残し、冷温とも同じ採取費を壁時間に含める。詳細走で判定を代用しない。パス・時間以外の診断差を人手でも確認。
  両構成で clean 非零・消去失敗・一覧保存失敗を各1回注入し、登録 fail 文字列を出しても6/6 が終了2・ERROR、RED 0件を要求。
  ci.py の collect で対象の成功ログの絶対パスも別出力に列挙し、受入用 restructure-check-bundle.yml の upload-artifact の upload path に追加。
  冷温両方の bundle JSON と両構成の行ログ・別記録を回収。標準・刻印の削除と1バイト破損で再構築、K の各要素変更で再利用0回を確認。
  encoded flags の文字列と @path を固定し、引数ファイル内のコード生成オプションだけを変えて K の更新と再利用0回を確認。
- 冷温39/39 の一致に加え、実変異で標準2本を再利用した到達が1回以上、変異全体と通常込みの両方で10%以上短縮なら採用。

## B2a　一巡内の OPNA だけを試す

- まず通常・週次それぞれの実際の plan.json を ci.py の x86_bundles と照合。gate、bundle、構成、種類、同一 K 別に通常 build の
  Cargo 到達数 n と候補回数 max(0,n−1) を表にし、実ログと突合。pc98 gfx2_draw_abi は461秒で300秒枠を超える単独行、
  pc98 config_sources_current は週次側。別コマンドの75.89秒を足さない。各 gate の実数は未確認。全組 n≦1 なら CI 向け導入を見送る。
- run 内の試験用写し限定。ci.py main で外来 OS32_STD_SEED を除去し、一巡専用の一時親を所有。execute の
  逐次の通常 build だけに渡す。変異・通常 make・他プロセスには渡さず最後の写し終了後に破棄。外部指定、並行書手、永続化なし。
  build/os32snd.mk の OPNA_KERNEL_ARCHIVE の元の Cargo 前後で次の新設試験処理を呼ぶ。製品の出力先は元のまま。
```text
restore(parent, K, empty_target) → 検証済み独立コピーまたは空
archive レシピ で restore 後に元の Cargo → select_current(今回の成果と extern, deps) → 私有の候補一覧
layout.ok レシピ で現行 gen_opna_layout.py 照合 → touch 成功 → 初回のみ save(parent, K, 標準依存一覧)
```
- K に kernel、空の std features、tools/opna_rustc.py の __main__ を含める。写しの根だけ既知の相対位置に対応させ、任意 flags は書き換えない。
  Cargo の実行記録・成果 JSON と rustc 引数から core / compiler_builtins に必要な host script と依存を再帰的に対応付ける。
  各 unit の deps、刻印、dep-info、fingerprint、build 出力と OUT_DIR を相対位置・mtime 保持で複製。製品、.a、layout.ok、ロックは除外。
  不明な依存、旧写しへの参照、未許可の外部パスは不可。パスを含む script 出力や dep-info を修正して通さない。
- 一時先に S 付きで作り rename。採取元を破棄後、別写しの空 target へ私有一時先で K・S と参照先を確認してから配置。
  欠損・破損・配置中断なら種を破棄し、Cargo 前に空を確認できた場合だけ通常構築。hard link 不使用。掃除不能は ERROR。
- 成功後は今回の成果と extern が指す刻印済み標準だけを残し、別名の旧コピーは一覧で特定できたものだけ隔離する。
  tools/gen_opna_layout.py の generate の glob が各1本で今回のものと一致しなければ停止。再コンパイル時は種を無効にし次の写しは空から。
  別ハッシュ発生は隔離成功でも不採用。再構築・隔離時は公開禁止。layout.ok 未要求なら公開0件。
- tools/gen_opna_layout.py の layout・generate・__main__ の target と host の直接 rustc・host objcopy を各2回、各写しで実行。既存ヘッダとの一致が必要。
  Cargo・刻印・照合失敗は元の失敗を返す。親は失敗行の候補を破棄し当該鍵を失効。初回と復元時にヘッダ不一致を注入し、
  2/2 で公開0件、次行相当の別写しは復元0件で空から成功すること。失敗行の再試行はしない。
- 3対とも別写しで標準2/2 Fresh、旧パス参照0、両写しで製品実コンパイル各1回、layout 各1組、冷温の製品・監査一致を要求。
  鍵変更・破損・中断、製品だけの改変、不正 extern 拒否も試す。n≧2 の実 bundle で鍵計算・複製・監査込み総時間が
  5%以上かつ10秒以上短縮した場合だけ B2b の設計に進む。未達なら B2b・B2c とも見送り。今回の範囲は B2a まで。
- 将来の B2c は build/mucom.mk の MUCOM_LIB で guest、static、compiler-builtins-mem、i386 指定と PPC PATH を種類・CPU ごとに分離。
  C と同居する MUCOM_DIR 全体は消さず、Rust 専用先を分離してリンク参照も揃える。途中配置・回収不能時も C の変更0件、
  両 CPU で同じ採否条件を別途満たすまで導入しない。OPNA の結果は流用しない。

## B3　PC-98 の2 workspace で Cargo の出力先を揃える

userland/{gshell,rust}/.cargo/config.toml の標準指定は core、alloc、compiler_builtins と compiler-builtins-mem で一致。
build/ppc-user.mk の PPC_GUI_LIB の PowerPC 専用先は現状維持。PC-98 の build/programs.mk と試験用補助処理で以下を試す。

```make
# 新設。Make とリンクは相対、Cargo は cd 前に絶対化
PC98_CARGO_DIR = $(BUILD_OUT)/pc98-user-cargo/target
PC98_CARGO_ABS = $(abspath $(PC98_CARGO_DIR))
GSHELL_FEATURE_STAMP = $(PC98_CARGO_DIR)/.os32-gshell-features
```

- build/programs.mk の GSHELL_LIB と RUST_TARGET_DIR を上記相対先基準にする。GSHELL_LIB、DEFINE_RUST_PROGRAM、
  SHLIB_GUI_LIB の全 build に --target-dir $(PC98_CARGO_ABS)。直接 Cargo の両既定先とは相互参照しない。
  build-dir も同じ先に固定。各 workspace の設定・wrapper・profile は維持し、同一 unit のみ Cargo が共有、別ハッシュは併存。
### B3a　費用の予備測定
- 独立した試験用写しで上記の出力先・参照変更だけを試す。毎対、新しい写しで生成入力を揃え、下記の all・distribution の冷温と実コンパイル数を測る。
  下記の全経路で標準回数と時間の条件を満たした場合だけ B3b への移行を検討する。1経路でも未達なら終了。予備測定だけで製品には入れない。

### B3b　保全込みの再測定
- 通常の PC-98 Make 入口で本体の依存評価前に生成と無効化を直列化する。通常の make gshell と CI の直接 make の双方に適用する。
  試験用の外側ドライバだけでの成功は受入に数えない。build/kernel.mk の KAPI_GENERATED の全生成元、programs.mk の RUST_KAPI_RS の生成元、
  KAPI_GENERATED 全件と kapi_generated.rs の内容を前回成功記録と比較。初回・差分・欠落時は時刻を問わず次の順で処理する。
  1. 生成完了印を外し、旧 Python バイトコードを使わない空の専用 pycache で sdk/gen_kapi.py → sdk/kapi_rust_gen.py 各1回。失敗なら停止。
  2. sdk/kapi.json の generations 4値・version を基準に os32_generations.py、generations.rs、C ヘッダ、CRT inc、ld の該当値と Rust 宣言を照合。
     生成後は新しい Python プロセス・空の pycache を使用。本体では両 Make 生成規則を検証だけに切替え、二重生成を防ぐ。
  3. 変更時は旧 C/CRT オブジェクト・依存ライブラリ・生成リンクスクリプトの作業用コピーと旧リンク成果を全て無効化してから Make 本体の依存評価を開始。
     再構築要求を保存して生成完了を記録。中断時は次回も初回扱い。別 BUILD_OUT も初回またはその出力先の記録との差分で判定する。
- build/targets/x86-pc98.mk の KAPI_GENERATED の順序依存を維持。新設 pc98-rust-ready は FORCE で一巡に1回、全 Rust ライブラリの通常前提。
  生成後の入力で K・S を検証。生成をやり直した場合は K の一致にかかわらず専用先を空にする。C/CRT と Rust は生成完了後に作り、両方の成功後にリンクする。
- 両 cwd の K と全 Rust ソース、build.rs、SDK 入力、各 package の引数・features をまとめて記録。userland/gshell/build.rs の main の
  os32_gui_shared.h、shell_service.h、os32_kapi_shared.h、remote_control.h、link.h も内容で比較。生成する diag_points.rs、
  shell_service.rs、kapi_err.rs、remote_control.rs は OUT_DIR ごと S に含める。実効入力の差は全体を無効化する。
- 新設の試験用 Python 補助処理で前提時に K・S を検証。初回、未完了、欠落、破損、変更なら専用先を空にして再生成を要求。
  各 Cargo レシピは専用先の外の同じファイルロックで「完了印解除 → Cargo → 刻印と公開物の検証 → S と印の更新」を直列化。
  途中失敗時は同一巡の後続も停止。Fresh 時も検証し、刻印のない成果から一覧を作り直さない。GSHELL_LIB の feature stamp と touch は維持。
- 無効化時に配布先の実パス別に要求を専用 target 外に保存。対象は通常と別 BUILD_OUT の $(RESIDENT_OUT)/gshell.bin、
  DEFINE_RUST_PROGRAM の各 $(2)/$(1).bin、userland/libos32gui.shlib（programs.mk の DEFINE_RUST_PROGRAM・SHLIB_GUI_LIB）。
  共通パスの製品は最後に成功した BUILD_OUT と入力の記録も比較し、切替時は再要求。要求中は Make 本体の依存評価前に該当 ELF・raw・最終物を除去。
  Make 内で初めて S 不一致が判明した場合も漏れないよう、対象限定で ELF → raw → bin / shlib の3規則すべてに FORCE を末尾追加。
  各レシピは要求中・出力なし・通常依存更新時に実行（FORCE を更新判定から除き $< を維持）。リンク監査、objcopy、梱包の順を守る。
  最終物の成功・検証後だけその要求を消す。中間目標・失敗・未選択分は保持。raw と梱包を各系列で個別に失敗させ、再実行で3工程とも更新。
  単独目標後の残りも同様に確認。古い ELF の note や mtime だけで成功させない。
- clean-gshell と clean-rust は同じ専用先全体と stamp を消し、再リンク要求を全件立てる。片方だけでも次回両者が冷える費用を記録。
  clean-programs では共通の削除前提を1回だけ実行し個別の製品掃除は維持。失敗は伝播。直接 Cargo の既定先と PPC は削除しない。
  build/targets/x86-pc98.mk の clean・clean-deps の */target/* 除外内に Cargo の .d を置く。clean-deps 単独で専用先の差分0件、
  make -j clean で親の BUILD_OUT 削除前に共通削除1回、各 clean 後の再構築成功を要求。全削除後の記録欠落は初回扱い。

### B3a・B3b の測定経路と採否
- B1・B2 を混ぜず PC-98 make all -j6 と restructure-build.yml の distribution の distribution を各々空からと直後で比較。
  後者は -j$(nproc) で kernel-r1 build/out/kdebug.bin build/out/hwdev.mod packages に userland 選択時 programs、
  SDK 選択時 all を加えた実計画の両例で準備し、同じ写しで続けて make -j"$(nproc)" deploy-u3 dist-iso NO_PRUNE=1 を実行する。
  両呼出しで CROSS_DIR を揃え、NP21W_DIR と HOSTDRV_DIR は写し内の試験専用先に固定。現行・候補ともこの一組を冷時と直後の温時に実行。
  準備・配布別と合計の壁時間を記録し、programs・packages の再選択、鍵・一覧照合、リンク・監査・梱包込みの合計で採否を判定。
  各組の終了時に FD（D88・生2HD）、ISO、HostDrv 配備物の全相対名と SHA-256 を現行と照合する。
- B3b では両順の単独 build、通常→r1_fixture→通常、各 clean と make -j clean-programs、直接 Cargo build/clean の非干渉、
  各ヘッダ・KAPI・世代の同時刻変更、温状態の刻印削除・1バイト破損を試す。生成・再リンクをログで確認し、
  gshell.bin、全アプリ、共有ライブラリ、配布物を独立先の同条件出力と比較。PowerMac all も比較。
  通常の make gshell と CI の直接 make それぞれで、sdk/kapi.json の kapi_abi だけを同じ mtime で変更し、生成2工程各1回、新値が各世代定義・C/CRT note・Rust 刻印・ELF・
  bin / shlib の世代欄に反映されることを元 JSON から直接照合。旧値残存0件。復元時も同様。空からの結果との一致だけでは不可。
- 一致組の標準3本が各1回、異なる組の欠落0件。全測定経路で内部ロック・照合込み冷時5%以上短縮かつ温時中央値の増加0秒以下
  を両段で要求。B3b では全保全処理込みで再判定し、正しさと時間の全条件達成時だけ採用。1経路でも未達なら見送り。

## 実装順と検査の維持

1. B1 を先行。ci.py と gfx2_draw_abi.py、受入用ログ回収を対象に gfx2_draw_abi、collection_contract、collection_contract_regress の変異を確認。
2. B2a は一巡の写しだけで opna_kernel_link、opna_sample_clock、層検査の該当行を比較。B2b と mucom の実装は含めない。
3. B3a は独立の写しで予備測定まで。B3b の実装は今回の範囲外。各段の追加行数・一時容量・保守対象も実測して PM に報告する。

各段で tests/registry.toml と生成した tests/config_sources.toml を変更前後で照合。新設ファイルを呼出元の入力に加え、
変更ファイルごとに plan と実選択された検査・構成・変異 ID を突合し、脱落0件を要求。B2 の前後処理追加時も
tools/ci/config_sources.py の cargo_inputs・recipe_inputs と tools/ownership_images.py の recipe_edges が生の Cargo と RUSTC_WRAPPER 代入を拾うこと。
選択全構成、変更検査の --mutate、src_owner、build_sources、include_layers、link_layers と対象機種 all を実施。判定・時間枠を維持。
今回の作業は設計のみ。preflight、ビルド、検査、omake、CI は未実施。Fresh、パス移設、成果一致、実選択数、短縮量は未確認。 KAPI 同時刻更新・再リンク・clean の復旧も未確認。PM は実測値と受入条件を照合して次段への移行を判断する。

## REVIEW.r1 対応表

|順|指摘|反映した所|
|---|---|---|
|1 P1|B1 実効条件と消去|共通 K・S、B1 の同一環境と残存確認|
|2 P2|B1 復元後の観測|B1 の観測と採否で同じ写しの3段階と失敗回復を分離|
|3 P2|B1 成功ログ|B1 の観測と採否で artifact と通常・媒体の分離を指定|
|4 P1|B2 別ハッシュ|B2a の select_current と glob 各1本、再構築時の失効|
|5 P2|B2 依存範囲|B2a の unit 対応、元の破棄、B2c の C 保護|
|6 P2|B2 共有寿命|B2a の main 所有と逐次 build 限定|
|7 P2|B2 CI 重複|B2a 冒頭の gate 別集計と実 bundle の数値条件|
|8 P1|B3 Fresh と生成|B3 の共通前提、KAPI・5ヘッダ、S、再リンク要求|
|9 P2|B3 書き手|B3 の Make 専用先、全呼出しと共通削除|
|10 P2|B3 製品経路|B3 の distribution 両例と冷温の閾値|

## REVIEW.r2 対応表

|指摘|反映した所|
|---|---|
|P2-1 専用引数|B1 の call と __main__ で引数順・検証・消費・通常と媒体の分離を指定|
|P1-1 保全失敗|B1 の guard と観測で終了2、判定出力の分離、両構成6件の注入を指定|
|P2-2 公開順|B2a の archive と layout.ok の分担、直接実行、照合失敗後の次行を指定|
|P1-2 世代更新|B3b の生成2工程と C/CRT 無効化、元 JSON から配布物までの照合を指定|
|P2-3 完了点|B3b の配布先別要求、raw を含む3工程、失敗・単独目標後の復旧を指定|
|P2-4 clean|B3 の target 配置と B3b の clean-deps 単独・並列 clean の条件を指定|
|実装前の順序|B1 先行、B2a 限定、独立の B3a で短縮確認後に B3b。各段の数値は採否の提案値|

## REVIEW.r3 対応表

|指摘|反映した所|
|---|---|
|P1-1 全登録の照合|実物と見積もり、B1 受入・採否で計画から分母を算出し、冷温39/39と再測定を指定|
|P2-1 冷側の診断|B1 受入・観測で両側の同位置での採取、計測条件、CI 成功ログと別記録の回収を指定|
|P2-2 フラグ参照先|共通 K と B1 の観測で参照先の内容と同一 @path の変更試験を指定|
|P2-3 通常入口|B3b 冒頭と測定経路で通常 Make・CI の依存評価前の生成と無効化、同時刻変更を指定|
|P2-4 配布全体|B3a・B3b の測定経路で準備と配布の個別時間・合計、写し内の全配備物の一致を指定|
