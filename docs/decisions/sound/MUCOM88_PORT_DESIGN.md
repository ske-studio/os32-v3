# MUCOM88 の移植 (MML のコンパイラとドライバ、Rust)

> 状態: **設計中 (2026-11-29)** — 設計は確定 (起草 astra r1〜r3、レビュー sol 3 回、r3 で「確定してよい」、PM が P2・P3 を下の §PM の最終反映 に入れた)。実装を待つ。ユーザー決定は DECISIONS U38 (fmgen と同じ扱い)・U39 (移植に進む、リズムの 6 音は当面フリーの波形で代用しユーザーが最終の WAV を用意)、言語はユーザーの提案「rustで書いては？」(2026-11-29) で Rust。


## r2 → r3 の変更点

2026-11-29 の提案に従い、コンパイラとドライバを lib/mucom88 の no_std Rust に移す。CLI と sndl 接続は薄い C 層とし、ホストの参照比較、両ターゲットの最終リンク、386 命令検査と配布サイズの測定を段に組み込む。r2 のレビュー10件を反映した曲形式・演奏時刻・G4 出力・素材・受入条件を引き継ぐ。

PC-98 と PowerMac G4 は同じ Rust で .muc をコンパイルし、同じドライバで演奏する。
基準は onitama/mucom88 の 2c8adbed5（2026-09-12）。pc8801src/README.md によれば ver1.2 は MUSIC LALF 1.2 / MUCOM88 Ver.1.7。Windows 側の参照コンパイラも 1.7 を選ぶ。

## 移植元と境界

| 上流の場所・ラベル | 同じ Rust を両 CPU で使う部分 |
|---|---|
| ver1.2/muc88.asm の COMPIL、CSTART、MACPRC、FMCOMP、COMTBL | CP932 の行を走査し、トラック、マクロ、音符、コマンドを原順で展開。BASIC の行リンクと画面位置はファイル内の行・バイト位置に置換する。 |
| ver1.2/msub.asm の REDATA、STTONE、STLIZM、MWRIT2、ERROR | 数値、音高、音長と付点、出力位置、診断。Z80 の符号・幅・桁上がりが結果に効く演算を明示する。 |
| muc88.asm の SETLPS、SETRJP、SETLPE、TBLSET、VOICECONV1 | 反復・脱出とループ先の後埋め、チャンネル表、voice.dat と曲中定義からの使用音色の抽出。common/expand.asm の変換と common/ssgdat.asm の表は呼出元から対応付ける。 |
| ver1.2/music.asm の MSTART、WORKINIT、ENBL→STTMB、PLSET1/2→DRIVE→FDOUT→TSC、FMENT、SSGENT、MSTOP | 曲と11パートの状態を初期化し、Timer B 満了ごとに原順で進め、終了時に消音。A–C と H–J は FM、D–F は SSG、G はリズム、K は ADPCM。 |
| 同 FMCOM、PSGCOM、REPSTF、REPENF、PLLFO、SOFEV7、OTODRM、OTOPCM、PLAY | 命令、反復、LFO、包絡、各音源の発音・消音を含める。PSGOUT と PCMOUT を bank/reg/value 出力へ接続する。 |
| src/mucomvm.cpp の LoadPcmFromMem | 同梱 .bin の表と RAM イメージの正典。common/pcmldr.asm の R_MAIN は別のディスク形式を扱う。BIOS、ディスク操作、割込みベクタは移さない。 |

タグ・コメントの CP932 バイト、CRLF/LF を受ける。ソース中の命令表を仕様とし、Windows 専用拡張に依存する曲は対象命令を示して停止する。原版 1.7 の BASIC レコード生成には Windows 版 src/cmucom.cpp の SJIS 前処理も移植する。その他の Windows 側コードはファイル外形と参照結果の確認に使う。Z80 VM、Windows DLL、mucomdotnet と同梱 AMD98 は製品に含めない。

## クレート、ABI とビルド

lib/os32_opna の fmgen 移植と同様に、移植元・改変・原文をクレートに併置する。lib/mucom88 は本体を no_std とし、ホスト試験は rlib、ゲストの C リンクは staticlib で同じ実装を使う。compiler、mub、driver は借用スライス・呼出元の作業域・整数だけで動く。Z80 の剰余演算は wrapping 系、区画や作業域の計算は checked 系とし、不正入力・容量不足をエラーで返す。浮動小数点は使わない。
gshell は独立した Rust staticlib を CRT とリンクし、edit_gui は userland/rust のワークスペースで同じ方式と GUI stub を使う（各 Cargo.toml、build/programs.mk）。G4 にも build/ppc-user.mk の gshell リンク例がある。本コマンドでは両機種にある C の argv・ファイル・子起動・sndl.h をそのまま使えるため、userland/cmds/mucom/ に C の入口を2本置く。常駐シェルの配置・GUI 依存は引き継がない。
lib/mucom88 の非公開ヘッダと src/ffi.rs の extern "C" がコンパイル、ドライバ初期化、期限までのイベント取得を公開する。C が入力・出力・整列済み状態領域を所有し、サイズと整列は Rust が返す。状態が参照する曲は終了まで保持する。ポインタと長さの検査・スライス化は FFI に限定し、診断は整数コードと行・バイト位置で返す。出力バッチには時刻、bank/reg/value と継続位置を持たせる。再生子専用の C ファイルが sdk/include/os32/sndl.h を include し、バッチを SND2_RegW に詰めて送る。C/Rust の共有レコードは固定幅・repr(C) とし、両 ABI で sizeof・整列・欄位置を照合する。
rust-toolchain.toml の nightly-2026-04-29 と rust-src を固定し、release・panic=abort で sdk/rust/{i686-os32-none,powerpc-os32-none}.json ごとに core と compiler_builtins を再構築する。ホストの test harness とゲスト専用 panic handler は構成を分ける。PC-98 は依存も target-cpu=i386、atomic RMW は使わず、LLVM が bswap を生成する箇所は必要に応じて -march=i386 の外部関数に隔離する。docs/tasks/v3/RUST_VS_C11.md §7 に従い、各配布版・nightly 更新時に両コマンドと変更した音部品の PC-98 最終 ELF を tools/check_isa386.py に通す。取り込まれたランタイムも対象とし、移植処理の逆アセンブルで浮動小数点命令も検査する。
大きさは実装前の概算。既存の Rust アプリ about と filer の配布物が約13 KB と42 KB（同文書 §1-2）であることを目安に、コンパイラと表を持つ mucom は数十～100 KiB、.muc も処理する mucomplay は数十～150 KiB を仮置きする。各 CPU の同じ release 設定でリンク map と size -A から text/rodata/data/bss・共通処理の重複を確認し、実際に像に入る2本、共有音部品、曲・PCM・6 WAV・表示文書を個別に計量する。各像の収録前後の使用量差とともに記録し、初回の単音版と全命令対応時に見積りを更新する。

## ファイルと入出力

compile は ver1.2 の曲本体（先頭情報、チャンネル開始・ループ位置、命令列、音色表）を Windows の MUB8 コンテナへ格納する。play は同じローダでこのプロファイルの .mub を読み、.muc の場合もメモリ上で同じ曲本体を経由する。
src/cmucom.h の MUBHED を LE で読み書きする。DATA・タグ・PCM の区画はファイル先頭基準。長さ、重なり、音色数、ジャンプ情報、PC88/YM2608 と11パートを検査する。DATA[0] は MUSICNUM（元番地 C200h）、音色表は DATA[1:3] の LE 値を DATA 先頭に足す。MU_TOP は DATA+5。テンポ直後の11組の開始・ループおよび次曲参照は MU_TOP 基準、ループ値0は未指定。反復命令の相対変位は各命令の原版の読取位置を基準に検査する。
MUB8 は容器の版。ext_player=0 は予約値。タグを ext_flags の SJIS/UTF8 に従い復号し、タグ区画がある時はその長さ内の末尾 NUL を確認する。出力は SJIS、CRLF、末尾 NUL。#driver mucom88 は原版1.7、欠落は同プロファイルと仮定し全参照・命令を検査して受理する。無印の別版に同一表現があれば識別不能。mucom88e/em・未知値・矛盾する指定、MUC8 は診断して停止。#mucom88 1.5 は曲のタグとして保存する。
#voice と #pcm は曲のディレクトリから解決し、標準名は配布データの場所も探す。compile は明示 #pcm の解決済みファイルをそのまま埋め込み、指定ファイル欠損はエラー、無指定では位置・長さ0。PCM 内包の MUB8 はその区画を優先する。外部 PCM は K の発音に必要な場合に読む。入力エラー時は完成前の .mub を出力先に残さない。

## sndl への出口と時刻

> **見直し対象 (2026-11-30、DECISIONS U47・U50)**: この節の「player が OPNA クロックから Timer B の期限を求める」「soft はフレーム指定の入口・経過チップクロックから発音位置を求める」形は取り下げ。本家と同じく Timer B ごとにドライバを回し、レジスタを音源に直接当て、タイマは音源が合成したサンプル数で進める (U50)。HW の経路の書き方を含め、U50 の設計で置き換える (それまで実装の根拠にしない)。

/bin/mucom は音部品にリンクしない。compile は直接処理し、play だけが正式な子プログラム実行の入口で音依存付き /bin/mucomplay を同期起動する。パスは引数として渡し、ロード失敗と子の演奏エラーを区別し、終了値を伝える。両機種の公開コマンド・診断は共通。部品欠損時は compile が完走し、play は「mucom: sound component unavailable」で非ゼロ終了する。
現行 libos32sndl.a は共有部品の stub。G4 は exec_shlib が absent で PCM 出力も未提供。先に PPC の音部品ロード・呼出 ABI と sndl_init、G4 PCM の open/submit/空き照会/drain/reset、SOFT 能力を供給する。両機種で同一の play 入口から単音を合成し出力完了を確認してから曲を統合する。
opna のステレオ出力は s16le。chip.c の混合前に各2バイトを LE 復号・符号拡張し、混合後の PCM 契約境界で s16le に格納する。装置固有のバイト順変換は出力側で1回だけ行う。両 CPU で L=+1、R=−514（01 00 FE FD）と左右を逆にしたフレームを使い、混合値と提出バイトを照合する。
sndl_init 後、直接指定 y を含めて必要な能力とパート数を申告。通常の要求は pol={SOFT,FAIL,END} とし、完全対応 HW を先に試す。sampl1 は PREFER_SOFT も指定し、戻りの backend=SOFT・lost_flags=0 と全要求の成立を検査する。HW 固定では FAIL のみとし、不足時は「mucom: hardware lacks ADPCM RAM」等を返す。
1 回の書込みを SND2_RegW にし、同時刻の列を順序どおり最大256件ずつ渡す。HW と事前転送は sndl_chip_write(handle, w, n, at_us)、soft 演奏は後述のフレーム指定入口を使う。正の短い戻りは未送信分から続け、進捗ゼロか負の値なら中止・消音・close。既送信のキーオンを繰り返さない。
Timer B は前景のドライバが OPNA クロックから整数で期限を求める。通常分周の周期は 1152 × (256 − reg26) チップクロック。分周設定、reg27 の起動・停止・再ロード順、演奏中のテンポ変更を原版に合わせる。前期限から加算し、μs に換算した余りを次回に持ち越す。
HW は sys_time_now の期限到来時に即時送信する。soft は sndl の供給契約を拡張する。PCM 初期化後の曲開始を frame 0 とし、経過チップクロック C の発音位置を floor(C × 出力レート / チップクロック周波数) とする。整数の商と余りを累積し、時刻の μs 丸めをフレームへ再変換しない。既存 at_us の経路とは別に、soft 用の順序付きフレーム指定書込みと供給可能な終端を sndl に追加する。
pump が空き容量から求めた区間 [F,E) に対し、ドライバが E 未満のイベントをすべて供給してから合成を許可する。E 上のイベントは次区間の先頭で適用。満杯なら進めず、部分提出なら未提出 PCM を保持し再合成しない。fmv_render_part の実時間按分をこの経路で使わない。44.1 kHz で1 ms の発音は frame 44。pump 間隔2/10 ms、空き512/分割/0で同じ発音位置・PCM になることを検査する。
前景は10 ms以内に pump し、時計下位32 bit の一周を越えるループも64 bit の経過量で検査する。Esc・エラーは供給停止→先行イベントと未提出 PCM の破棄→提出済み装置キューの RESET→消音・解放。通常 close の暗黙 drain を通らない中断入口を追加する。自然終端は最終 tick の消音を適用し、そのフレームまでの PCM を提出・DRAIN してから解放する。未提出分が残れば AGAIN を返し、前景は Esc を調べて ABORT または yield 後に再試行する。提出と played がともに 100 ms 進まなければ ABORT して TIMEOUT を返す。
曲は1本、チップハンドルは1個。常駐サービス、バックグラウンド再生、別スレッド、ロック、カーネルの曲タイマは設けない。レジスタ記録はホスト試験の出力先で採る。

## 内部標本の時計と提出

U50（SOFTSND_CLOCK_DESIGN r4 第一の取り込み）で上の時刻指定を置き換える。MUCOM SOFT は 44,100 Hz の内部標本ごとに 7,987,200 Hz の原振を余り付きで計上する。区間は A/B または ADPCM 終端の標本までで、共通 IRQ の立上りの原因に B があれば次の標本の前に一拍を同期適用する。標準分周の Timer B は HW の期限計算と SOFT の双方で暫定 2304 × (256 − NB) 原振。SOFT の初回 LOAD には停止中も進む B の 16 分周位相が効く。

PCM の提出単位は両レートとも 256 出力フレーム。22,050 Hz の間引き位相は区間をまたいで保持する。部分受理で進めるのは受理済みの完全フレーム数だけで、FULL 中は時計を止めて譲る。曲末は仮想装置が最後のバッファの残りをゼロで埋め、256 フレームまで提出して DRAIN する。同期 close 中の Esc は受入の対象外とする。中断と送信失敗では残りを捨てて ABORT する。

## ADPCM とリズムの成立条件

mucompcm.bin の先頭 0x400 は32件×32バイト。先頭文字0は空欄。使用項目の +26 の値、+28 の開始、+30 のバイト長を LE で読み、原版の終端値は開始＋(長さ >> 2)。開始×4と長さがペイロード内、終端が16 bit 内、全ペイロードが256 KiB以内かを加算前に検査する。
bank 1 の 00=01 で停止、01=00 でリニア RAM、02/03=0000、04/05 と 0c/0d=ffff（下位から設定）、00=60 のメモリ書込モードで 08 にバイト列を転送する。アドレス単位は4バイト。HW は各分割の直後に bank 1 status を読む。soft は設定後の bank 1 status 読みで保留書込みを反映してから、関数表末尾の `sndl_adpcm_write` でデータを同期転送する。プレイヤーは 4 KiB ごとに Esc を調べ、押されていたら書込モードを止めて ABORT する。転送中は合成フレームを進めない。最後に 00=01 で停止して通常の再生設定に戻し、状態反映後に曲を開始する。空き PCM がゼロでも進むこと、RAM 全体の転送結果・空欄・上限ちょうどと超過・誤モード・先頭末尾の発音列を検査する。
PC-98 実 OPNA は G・K のうち RHYTHM を申告し、 ADPCM RAM 能力・容量を返さない（opn_chip.c）。soft は bank 1 と256 KiB RAM を持つ。両機種の sampl1 は次の6音を結線した soft で G と K を同じチップに送り、両パートのキーオン・PCM 出力を確認する。実 OPNA は要求能力が足りる曲に使う。
両像の /sys/share/mucom88/rhythm/ で同名ファイルを置換し、次回 play で反映する。OPNA bit 0→5 は 2608_BD.WAV（バス）、2608_SD.WAV（スネア）、2608_TOP.WAV（シンバル）、2608_HH.WAV（ハイハット）、2608_TOM.WAV（タム）、2608_RIM.WAV（リム）。各 RIFF/WAVE は mono、PCM 形式1、16-bit LE、正のサンプルレート、空でない data とする。
G 必須の soft open でプレイヤーが6個の読取記述子を渡せる入口を sndl に追加し、fmv_new が全ファイルを同期読込・コピーする。復帰時に呼出元がファイルを閉じ、波形はチップが close まで所有する。6音の登録完了後に限り RHYTHM を申告。失敗は部分確保を解放し「mucom: missing rhythm sample: <path>」または「mucom: invalid rhythm WAV: <path>」。G 不使用の曲は波形なしで再生できる。
素材担当は作者自身の録音配布元や CC0 の音源庫で6音を個別に探し、各素材ページと同梱条件を突き合わせて録音自体の加工・再配布が許されることを確認する。作者、原題、URL、取得日、ライセンス名・原文、変換内容、採用 WAV のハッシュを台帳に残す。条件不明の転載や ROM 抽出物は採らず、確認できた代用品を収録する。最終 WAV はユーザー提供時に同じ6ファイル名で置換し台帳も更新する。


## 配布と表示

U38 と lib/os32_opna/README.OS32 の前例に従い、移植コード・表・データを lib/mucom88/ に集める。userland/cmds/mucom/ は CLI とファイル操作を担当する。両 CPU のユーザーランド用に個別にリンクし、カーネル、共通 SDK、MIT の sndl には上流由来の断片を入れない。
README.OS32 に上流 URL（https://github.com/onitama/mucom88 ）、固定版、対応ファイルとラベル、古代祐三氏と Windows 版 ONION software/onitama、OS32 側の変更（Z80→Rust、ファイル入力・時間・出力・両 CPU 対応）を記す。移植物の表示は CC BY-NC-SA 4.0、条件へのリンクは https://creativecommons.org/licenses/by-nc-sa/4.0/ とする。
LICENSES/mucom88/license.txt に package/license.txt をバイト単位で無改変添付し、package/readme.txt も同梱する。英語原文には NoDerivatives と SA の表記が混在するため、原文を修正せず、U38 の採用条件と該当箇所を README.OS32 に明記する。
THIRD_PARTY.md に移植台帳を索引し、像の /sys/licenses/mucom88/ に原文・README.OS32・波形別の条件を収録する。独自 CLI のソース表示を移植ライブラリの表示と分け、リンク済み配布物に原条件を添付する。像の共通収録表に /bin/mucomplay、/bin/mucom、共有データディレクトリの voice.dat、mucompcm.bin、sampl1–3.muc、README.OS32 と原文書を一組で登録する。サンプルごとに「sampl1.muc / Copyright(C) by Yuzo Koshiro」（2・3も同形）を文書と再生表示に載せ、作曲者・作者タグを維持する。付属データの提供元も記す。利用者自身の曲の権利はその作者に属する。
商用配布で作者の合意がない場合、この収録組、リンク済み実行物・移植ライブラリ、ソース配布内の移植物、サンプル由来の .mub・試験データを外す。fmgen 由来のソフト OPNA は既存の別条件に従い個別に合意取得または除外する。商用除外組には代用・差替え WAV と対応台帳も含め、別用途への再配布は各素材の条件で判断する。

## 両機種の操作と受入

| 操作 | PC-98 | PowerMac G4 |
|---|---|---|
| テキストを再生 | mucom play file.muc | 同左 |
| 保存・再生 | mucom compile file.muc -o file.mub → mucom play file.mub | 同左 |
| 終了 | 通常曲は曲末、ループ曲は停止キー Esc | 同左 |
| 失敗 | 非ゼロ終了。例：mucom: song.muc:12:8: invalid note、mucom: missing PCM: drums.bin、mucom: invalid rhythm WAV: <path> | 同じ原因なら同じ文言 |

音声機器のない場合も compile を可能にする。PM の受入では上記の入口から sampl3（SSG）、sampl2、sampl1（リズム・PCM を含む）を実行し、両機種でコンパイル結果・曲順・ループと停止後の消音を確認する。

## 同値性の検査と段の分け方

固定版 Windows ビルドの実行物ハッシュ・ビルド設定・入力の生バイトと voice.dat、PCM のハッシュを記録し、-f mucom88 でコンパイルする。元の #mucom88 1.5 は保存。MUBHED を解釈して DATA 全体（音色表を含む）と内包 PCM はバイト一致、ヘッダは各区画の実位置・長さとジャンプ・音色番号を検査する。タグは終端・文字コードを先に検査し、同一文字列に復号して順序と値を比較する。#mmlhash は参照が MD5 に渡した入力バイトから検算、#mucver は各生成器の固定版を照合、任意 #uuid は参照採取時に無効にする。タグ長差による PCM 開始位置の差は位置と内容を別々に検査する。
ドライバ参照は ver1.2/music.asm と include のハッシュ、アセンブラの版・引数・ロード番地、生成物ハッシュを採取レシピに固定する。同一 DATA・初期 RAM・クロックで Z80 を開始し Timer B 割込みを送り、アドレス／データ I/O の対を (tick, bank, reg, value) に復元する。ENBL から停止・ループ折返しまでの比較範囲を記録する。Windows 内蔵 bin_17/bin_music2.h（4399バイト）の代用にはバイナリ一致、または差分と比較可能範囲の明示が必要。VM と Windows 実行物は参照採取に限る。
照合器は先頭の不一致を曲・tick・列番号・期待値・実値で示す。Rust 本体はホストの cargo test --manifest-path lib/mucom88/Cargo.toml で採取済み区画・レジスタ列と照合する。C 境界のホスト32は共有の -nostdlib fixture と qemu、ゲストは newlib。ゲスト両 CPU で同じ入力から .mub のハッシュが一致することも確認する。

実装の手書き行数は試験・登録を含め各段350行以内とし、超える前に命令群・ABI 操作・機種で分割する。段0の後、A（参照採取）、B（コンパイラ）、D（ドライバ）は並列に着手できる。B と D は最小の手書き DATA と期待列で進め、参照との差を A 完了後に確定する。E はこの3系統から独立する。
各契約の設計節を正典に置き、tests/registry.toml の [[check]] と tests/sound/<id>.py を組にする。spec・sources・arch・environment・expect・limits・gates・mutations を登録し、コンパイラ比較とドライバ比較の各 runner は対応する cargo test をホスト target で実行する。変異ごとに変更後のクレートを再ビルドし、指定した差で失敗することを確認する。登録 lint と python3 -B -m tests.infra.ci run --check <id> --mutate、既存の関連検査を実行する。

|段・依存|対象と結線先|概算行／検査・変異|
|---|---|---|
|0 独立|crate・最小 DATA・tick 列の形式、両 ABI の空呼出と両 CPU のリンク|各150／欄位置・386 禁止命令|
|A 0|参照採取レシピ・比較器→tests/sound|各180／入力・参照列の1 byte 差|
|B 0|行走査・単音→DATA、以降 muc88/msub を1命令群ずつ|各180–320／音長・音高・反復先±1・音色交換|
|C B|MUB8 書出→固定版区画、その後別段で読込→DATA|各180／LE 逆転・区画切断・別 driver|
|D 0|既知 DATA→music 初期化・単音 FM 列、以降1命令群・音源ずつ|各180–320／キーオフ欠落・同拍順序|
|E 独立|PPC exec 共有部品→sndl stub、別段で PCM 装置→sndl_open/pump|各契約200–320／build_sources・pcm_route、部品なし・空き0・reset|
|F E|chip.c 混合と装置出力→両 CPU 単音 PCM|160／sndl_soft_feed・両ゲストで LE 誤読・左右交換|
|G F|fmvoice.c/pump.c→フレーム期限、別段で中断と drain|各240／sndl_soft_feed、pump 分割・時計一周・短い書込みの重複・停止後の残音|
|H D,G|PCM 表→chip_write/read→RAM|240／終端±1・status 同期欠落・誤モード|
|I F|6 WAV 読取→fmv_new→完全対応 soft open|230／各1本欠落・形式不正・順序交換|
|J A–I|独立 CLI と再生子→公開コマンド、共通データ・ライセンス→PC-98 像、次いで G4 像|各150–280／src_owner・build_sources、子欠落・表示漏れ・両像の収録検査|

PM は両像で音部品なしの compile/失敗する play、波形なしの sampl3、6波形付きの sampl1–3 を .muc と保存した .mub の双方から検査する。sampl1 は G/K 単独の参照と同時演奏で各音源の寄与を確認し、PC-98 は追加で HW 固定の適合曲と sampl1 の能力不足を確認する。全命令の対応表と基準列が揃って ver1.2 互換と判定する。

## 決定事項と残る判断

2026-11-29 決定に従い、88 ソースの移植を実施し、その旨をライセンス文書に記載する。リズムは許諾確認済みの代用品で開始し、最終 WAV はユーザーが用意する。この2件の再承認は不要。G4 の共有音部品・PCM 基盤が既承認範囲外の場合だけ、PM が依存作業の追加範囲を提示して判断を求める。

## PM の最終反映 (r3 のレビューの P2・P3)


- **P2-1「ファイルと入出力」「同値性の検査と段の分け方」 — PCM 内包の参照条件を揃える。** 上流 `src/cmucom.cpp` のコンパイル末尾は K の総カウントが 0 のとき埋め込みを抑え、`SaveMusic` は指定ファイルの読込みに失敗すると PCM 区画を作らない。r3 は明示 #pcm を常に埋め込み、欠損をエラーとする。K 使用・ファイル有りのケースで内包区画のバイト一致を判定し、K 未使用・欠損のケースでは確定版で選ぶ動作を別に検査する。DATA の比較は継続できる。参照レシピには `-c -f mucom88`、出力パス、素材の作業ディレクトリ、タグのビルド設定まで固定する。上流の `LoadOriginal` は内蔵コンパイラを使うので、固定 Windows ビルドとの一致と ver1.2 Z80 ソースとの対応は、代表命令を抽出して別々に確認する。
- **P2-2「sndl への出口と時刻」 — 新しいフレーム供給口の進捗とタイマの責任を記述する。** `pump.c` の既存 window と `fmvoice.c` の実時間キューに合成許可を追加するだけでは、作曲側の 256 件境界や同じ frame の書込みの途中で PCM を確定しうる。C が取得する上限 E の単位・供給済みカーソル・E の確定条件を公開関数に割り当て、同一 frame に複数 tick が丸まる場合も全列を順番に適用する。終端が window の途中または境界に来た場合も、消音イベントの適用と drain の最終フレームを明示する。既存 Timer A/CSM は `fmv_render_part`／`advance` が扱うため、新経路でも y による A/CSM と 27h のモードが正しいフレームで効くことを小さい列で確認する。ADPCM の bank 1 status は `fmv_status` で待ち列を全適用するため、その同期は曲開始前の転送に限定する。HW の期限待ちと SOFT の PCM pump の間隔は別に決める。7987200 Hz、reg26=255 の B 周期は約144 µsなので、10 ms を HW 待ちの粒度にすると発音がまとまる。
- **P2-3「sndl への出口と時刻」「同値性の検査と段の分け方」 — G4 の先行条件と受入を確定版に結びつける。** 現行 `build/os32snd.mk` の共有像は NASM・elf_i386・x86 用 OPNA target に依存する。gshell の PPC リンク例は MUCOM コマンドの静的リンクの根拠となる。共有音部品は SNDL_LOAD_DESIGN §7 の PPC32 像、表の byte order、呼出し規約、ページ保護と I-cache 同期を先行票の受入に入れる。G4 PCM は QuickSilver の実装対象と codec を、既存 `docs/ppc/audio.md` の未確認事項を踏まえて先行票で特定する。E を共有像の生成／読込・呼出／実機 PCM の出力・停止等に切り、結線済みの両機種単音を F の開始条件にする。F で合成した試験列は HAL への提出バイトと装置側の変換を別々に確かめる。PPC 基盤が未承認なら、PM が追加範囲を提示してユーザー判断を得る。MUCOM の独立した段は既存の承認範囲で進められる。
- **P2-4「sndl への出口と時刻」「両機種の操作と受入」 — 公開コマンドで同じ診断を確認する。** x86 の `exec_launch.inc` は音部品取得失敗で CLI に戻る前に診断を出す。音部品なしの受入では実際に出る全行と終了値を揃え、子の非ゼロ終了や子本体欠損と区別する。子へ渡すパスは `exec_run` の文字列引数と `exec_argv.inc` の引用規約を使い、空白・引用符を含むパスを両機種で通す。新しい sndl 入口は既存の表番号を保って末尾に追加し、必要な表長を stub で確認する。現行 `sndl_chip_open` は最後に失敗を NOSYS に畳む。波形欠損・形式不正のパス付き診断は C のオープンと新入口の返す失敗位置で表現し、全能力を満たす HW で済む曲に WAV を要求しない。
- **P2-5「クレート、ABI とビルド」「決定事項と残る判断」 — Rust 採用と段0の成果物を固定する。** 純粋計算＋薄い C 境界は既存 OPNA に近い。RUST_VS_C11 §3-1 のユーザーランド移植の既定と U39 の C 表記を踏まえ、今回の Z80→Rust のユーザー提案と採用を確定版・決定記録に反映する。ユーザーランド専用クレートを `lib/mucom88` に置くなら、同文書 §3-2 の提案する `userland/rust/` との差を明記する。非公開 C ヘッダを ABI 正典とし、状態領域と曲の所有・非重複・寿命、ゼロ長入力とバッチの必要量／進捗、panic の子プロセス終了と音資源回収を定義する。段0で C→Rust→C の実リンクを両 CPU で通し、最終 ELF で runtime の未解決シンボル、386、共有レコードのレイアウトを検査する。固定 nightly、依存込み i386、浮動小数点を避ける方針は妥当。最終 ELF 検査への登録と失敗変異は段0から入れる。

### P3 (送り項目)

- **P3-1「配布と表示」「同値性の検査と段の分け方」 — fmgen 前例と同じ収録検査を明記する。** U38 の表示、原条件、原文、改変の明記、MIT の sndl からの分離と商用除外組は揃う。上流のライセンス英語部に ND の表記が混在することも確認した。配布像から license.txt と readme.txt を読み戻し固定元のハッシュと比較する。参照 VM、Windows 実行物と採取道具は製品像から外す。サンプルから得た DATA・レジスタ列を試験資材として配布する場合の由来・条件も台帳に含める。代用 WAV は出所・加工と再配布の条件・ハッシュが揃った物を収録する。最終６音はユーザー提供時に同じファイル名で差し替える。
- **P3-2「クレート、ABI とビルド」「同値性の検査と段の分け方」 — 実測を配布物と実行時に分けて記録する。** 数十〜150 KiB の想定は初期の見積りとして扱う。両コマンドへのコンパイラの重複と両像の増分に加え、親が同期起動中に保持する領域、子の作業域、OPNA の 256 KiB RAM、波形領域のピークを両機種で計量する。B/D の命令群や E の依存は 350 行以内の各受入に切り、既存 `sndl_soft_feed` の従来経路と新しいフレーム経路の両方を回す。

## 照合結果

- Z80 の記載ラベル、11 パートとその順、`MU_TOP` と音色表の基準を照合した。演奏データを保持して MUB8 を外包みに使う採用案は妥当。起動時の列は `MSTART` の `INT57` 中にある音源初期化と `TO_NML` も含むため、定常列と分けて採取範囲に明記する。
- 同梱 PCM の 0x400 バイト表、+26/+28/+30、終端式は `LoadPcmFromMem` と一致。同梱ファイルのペイロードは 62616 バイトで、使用16件は r3 の範囲条件を満たす。書込みモードと4バイト単位は `lib/os32_opna/src/adpcm.rs` に合う。物理 OPNA のリズムと soft の RAM・６ WAV の使い分け、WAV の音色順も実装・上流に合う。
- 前景一曲／一ハンドルで成立する。新規の常駐処理・並行実行の仕組みは不要。下位32 bit の µs は約71分35秒で回るため、実際に到達するループの検査を残す。秒や時刻を模擬する変異は製品経路に計測を足さずに実行できる。
- U39 により、移植着手と仮 WAV の再承認は不要。独立した G4 基盤の追加範囲だけが条件付きの判断事項となる。
