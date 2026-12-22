# Trident を CUI から目視診断する案 r2（U82 起草、1a1f7ee97）

> 出所: ~/os32-tmp/run/tri-cui/DESIGN.final.md (U82)
> 状態: **現行 (2026-12-19)** — 段 1〜3 実装済み・実機の受入待ち

2026-12-19。対象は Ra266 の KDEBUG=1。GUI の sh 終了問題は別件。

## r1→r2 の変更
- P1-1　既存 import と追加する内部 import、生成と再リンクを明記。
- P1-2　gfx2_active から v1 の native_ops と解放関数を借りる。
- P2-1　GeForce の CUI 開始・停止を共用し、専用 HAL 口を削除。
- P2-2　②-a の開始済み判定と停止・detach・返却順を固定。
- P2-3　STOP の取得と復帰要求の消費を分離し再実行を検査。
- P2-4　DAC6 で比較し既定の 8 番号を固定。
- P2-5　登録 ID と変異対象を明記し、rows 等の失敗注入を削除。
- P3-1　既存像のヘッダから上限までの残量を算出。
- P3-2　候補②後の実装を三段に分割。

## 1. 実物の確認
以下 TR は sys/dev/video/trident、HAL は sys/hal/gfx/gfx_core.c、D は TR/diag/trident_command_test.c。
|場所|確認したこと|
|---|---|
|userland/shell/cmd_tri.c の shell_cmd_tri|正の十進数を検査し KAPI 78 以降の kdebug_call に渡す。復帰後に二つの rc と件数を表示|
|sys/include/tri_command_contract.h の TRI_OP_COMMAND・struct tri_request|op 19、版 2、MODES=1、MODE=2。入力に GUI/CUI 指定なし|
|sys/platform/pc98/kdebug/kdebug_main.c の recovery_call|trident_command_call へ直送|
|D の trident_command_call・drawable|書式、serial gate、ops の版・長さ・context、drawable の順。最後で実機報告の precheck -10|
|TR/backend_trident.c の trident_backend_prepare・enter、TR/lifecycle.c の client_init・trident_screen_init|仮 configure だけでは描けない。enter 中の確定 configure、screen_ready、同期の接続が要る|
|D の mode・modes・trident_command_call|GUI の modes は対応候補で CPU32 と cursor も回し元 ID に戻す。mode は指定を維持|
|TR/trident.h の TRI_FORMAT_COUNT、TR/mode_640.c の MODE_ROW|ID は 1 + timing × 5 + format。timing 0 のみが 640×480|
|HAL の gfx_enter_for・gfx_leave_for|gfx_enter_for → start_cui → start_display → publish_display。gfx_leave_for → shutdown_display|
|HAL の start_display・shutdown_display|開始時に旧 binding を無効化。停止には bridge 終了、stop、detach がある|
|TR/lifecycle.c の trident_leave・trident_close|leave と close では disable と restore_lock の順が違う。両方を手で呼ばない|
|[TRIDENT_FULL_DESIGN.md](TRIDENT_FULL_DESIGN.md) の F10・F17|F10 の HAL と F17 の診断を分け、公開済みの三形式だけ使う|

背景説明と実物の食い違いは 0 件。補足として現行の巡回には 400 行と 350 行もある。
-10 から個々の偽の項目までは特定できない。active、ready、valid、非復帰中、CLIENT、世代一致を全て再検査する。

## 2. 道の形
候補② devres2b の統合後に実装する。比較の基準は sys/dev/video/geforce/diag/gf_display_test.c の display_cui。GF 固有の session・heat・cleanup は借りない。

|案|開始・停止と結合（P1-1）|描画（P1-2）|判定|
|---|---|---|---|
|既存 CUI 経路|既に import 済みの gfx_init / gfx_shutdown。明示設定と開始後の実体照合が必要|既存 gfx2_active を内部 import し v1 を使用|採用。製品処理の追加 0|
|r1 の専用開始・停止|only で代替を禁じられるが新しい HAL 関数と import が必要|同じ v1 取得が別途必要|削除|

開始停止の共用だけでは描画口は得られない。PC98 kdebug_main.c 内で HAL 型を扱い、D から呼ぶ診断内ヘルパーに閉じる。D の wire・gate・ops 検査後、drawable 判定の直前で MODE/MODES かつ sink 無効の時だけ分岐。GUI と他 test は従来どおり。以下は境界の擬似コード。

```c
if (!allowed_480(q)) return TRI_E_INVAL;  /* modes または mode 1,3,5 */
if (appslot_cur() != APP_ID_SHELL || appslot_gfx_owner() != APP_ID_SHELL ||
    gfx_is_started() || devres_current() || gfx_display_exclusive(0))
    return TRI_E_BUSY;
if (gfx_get_backend_pref() != GFX_PREF_TRIDENT) return TRI_E_STATE;
if (input_display_restore_drain() < 0) return TRI_E_STATE;
if (exec_hwb_abort_take()) goto abort_before_start;
gfx_init();
started = gfx_is_started();
o = checked_ops_again();                   /* D と同じ版・長さ・context */
rc = TRI_E_STATE;
if (started && o && drawable(o->context) && is_640_480(o->context))
    rc = show_480(o, q);                   /* 下記。中断もここから戻る */
if (started) gfx_shutdown();
finish:
restore_rc = input_display_restore_drain();
aborted |= exec_hwb_abort_take();
restore_text_and_cursor();
emit(NULL, "return98", restore_status(restore_rc, gfx_is_started(), devres_current()), false);
```

- abort_before_start は abort を記録し IO で finish へ。開始前の門での拒否はそのまま D の reply へ。開始直前にカーソル保存。TVRAM はその場に残し、kdebug_main.c の recovery_restore・recovery_redraw の START・カーソル復帰のうち通常復帰で済んだ処理は重ねない。表示中は serial のみ。
- gfx_init は start_display(0,NULL) を使う。F3 ID を渡さない。既定の 640×480、明示選択・予約・module の揃った Ra266 が対象。AUTO、BAR、予約量、周波数は変えない。gfx_selector.c の display_provider_select の PC98 代替成功も started。Trident が描画可能でなければ STATE、代替先を停止して戻る。void の開始から個別の選択失敗 rc は推定しない。

## 3. 打ち切りと戻し
- wire 不正・gate・対象外 ID（2、4、6〜15）は件数 0、module 不在は従来の precheck。競合は BUSY -17。相手の表示は閉じない。
- 開始不成立は gfx_core_init.inc の初期化段階に応じた shutdown、cancel、利用権返却に任せる。開始済みなら set_mode 途中の確保失敗や drawable 消失でも started を落とさず、再設定せずに共通出口へ進む。
- ②-a の gfx_core_shutdown.inc に従い、借りた面の解放 → gfx_shutdown → shutdown_display(true) → binding 無効化・surface 整理 → Trident leave・shutdown → fallback 判定 → gfx2_detach_stopped_heads → devres_release → 残った binding 解放・再構成・console_return。未開始取消の false を切替失敗に使わない。診断から個別に停止・返却しない。
- exec_abort.inc の shell 専用フラグを開始直後・各切替前後・各行・保持中に exec_hwb_abort_take() で消費し、真なら局所に記憶して abort、IO。割込み中の停止、longjmp 入口、解除待ちは使わない。input_interrupt.c の drain は owner_exit_if が停止し得るため面の借用中には呼ばない。停止後に drain、末尾の take まで確認し、次回冒頭も残留要求を処理する。
- 各段で初発 rc と要求 ID を残す。gfx_shutdown は void。return98 は drain 失敗・開始状態や利用権の残存なら IO、他は 0 とし内部 rc や発光成功とは区別。初発がなければ中断・復帰エラーを反映し end、reply へ。無効な ops は出力にも使わない。
- 前提外は並行変更、悪意ある入力、世代一周、装置故障。強制リセットや監視機構は足さない。

## 4. シリアルとカメラで見る物
|順・ID|形式と depth/bpp|表示後の保持|識別|
|---|---|---|---|
|1|INDEX8 8/8|5 秒|下端に白い矩形 1 個|
|3|RGB565 16/16|5 秒|同 2 個|
|5|XRGB8888 24/32|5 秒|同 3 個|

- 単独指定は同じ模様で 10 秒。25.175 MHz、水平総数 800、垂直総数 525 と同期極性を既存表から使う。
- INDEX8 は目標 RGB888 各成分を >> 2 で 0/63 にし、現 dac の 256 色と符号付き差の二乗和で比較。同点は若い番号。既定 shadow（HAL palette.c、TR/palette.c の tri_palette_load_default）なら白黄水緑紫赤青黒は 15,14,13,12,11,10,9,0。実際の番号を詳細行に残す。
- 左から白黄水緑紫赤青黒を各 80 列。外周 4 px 白枠、下 48 行は黒地に 32 px 角、左から 48 px 間隔。
- D の mode と同じ set_mode を使い毎回 selected.id、寸法、cpp、drawable を照合。旧 binding は使わない。
- 行バッファは D の cpu_row を u8 * として再利用する。
- 565 は R5 G6 B5、8888 は 0x00RRGGBB。上位バイトを色として数えない。

```c
rc = o->set_mode(id);
if (rc) return rc;
if (!matches_mode_and_drawable(o->context, id)) return TRI_E_STATE;
a = gfx2_active();
b = a ? a->v1 : NULL;
if (!b || b->native_provider != o->context || !b->native_release ||
    !(n = b->native_ops) || !n->bind_screen || !n->rows || !n->present ||
    !o->sync) return TRI_E_STATE;
GFX2_ModeInfo m = {.w=640, .h=480, .fmt=fmt_for(id)};
struct native_screen s = {0};
rc = n->bind_screen(b->native_provider, 0, &m, &s);
if (rc) return rc;
rc = o->sync(o->context);
for (int y=0; !rc && y<480; ++y) {
    if (exec_hwb_abort_take()) { rc = record_abort(); break; }
    make_row(row, y, id);
    struct gfx2_rect r = {.x=0,.y=y,.w=640,.h=1};
    rc = n->rows(s.ctx, 1, &r, row, 640*cpp);
}
struct gfx2_rect all = {.x=0,.y=0,.w=640,.h=480};
if (!rc) rc = n->present(s.ctx, &all);
b->native_release(s.ctx);
if (!rc) rc = visible_and_hold(id, single ? 10 : 5);
return rc;
```

- 各 ID ごとに上の列を繰り返す。§3 の中断点と phase 出力は断片では一部省略。fmt は順に GFX2_FMT_INDEX8、GFX2_FMT_RGB565、GFX2_FMT_XRGB8888。NoAccel でも同じ。CLIENT 直書き、DAC 書換え、CPU32 試験なし。時計は sys_time_now(&lo,&hi) を使い失敗時は中止。
- requested_mode の後に mode、draw、visible、hold_done を記録。visible は転送完了の意味。実際の発光はカメラで判定。
- 単調 us 時計で visible 後から計時。割込みを許し 20 ms 以下の間隔で STOP を見る。回数ループで秒を測らない。
- D の emit_pci の mode/depth/bpp/pitch を残す。phase 行だけ加算し、詳細行を除外。reply_rc と呼出し rc は一致。

## 5. ファイルごとの変更と段分け
1. 候補②完了後、D と TR/diag/trident_command_test.h、sys/platform/pc98/kdebug/kdebug_main.c で CUI の門・開始・復帰を先に host で確認。sys/include/tri_command_contract.h の struct tri_request はコメントのみ。途中段では未描画を成功と報告しない。
2. 同じ D と PC98 側に三形式の模様・保持と上の借用列を追加（計約 180 行）。HAL、TR 製品、cmd_tri.c、PowerMac、KAPI、wire、TridentDiagnosticOps の変更 0。
3. host fixture・登録（約 160 行）と像を確認し PM の受入へ。

sys/kern/module/kdebug_imports.def の末尾に既存関数 con_sink_is_enabled、gfx_is_started、gfx_get_backend_pref、devres_current、gfx_display_exclusive、gfx2_active を FUNC として宣言元付きで追加。appslot_cur、appslot_gfx_owner、gfx_init、gfx_shutdown、trident_diagnostic_ops、sys_time_now、exec_hwb_abort_take、input_display_restore_drain は既存枠。build/kdebug.mk の tools/gen_kdebug_imports.py で generated の表・宣言・stub を再生成。同一候補で kernel、独立リンクの kdebug、共有定義を使う HWDEV を再ビルドし未解決と index ずれ 0 を確認。手編集なし。

## 6. 受入と試験・変異
- host は実 D に偽 HAL、ops、単調時計、STOP、serial を接続。HAL 側も実開始停止に偽 provider を接続する。
- 成功列は acquire 1、init 1、ID 1→3→5、bind と release 各 3、停止 1、返却 1。再実行でも同じ。
- 単独 5、対象外全 ID、他 test、GUI 全 timing と復元、GUI 単独保持、gate、別 owner、未予約を検査。
- 未開始取消、代替成功、2 枚目の切替確保失敗、bind の管理領域・面確保失敗を検査。STOP は開始直後、2 枚目の描画中、最後の保持中。次 ID なし、解放後の停止 1、detach 後の返却 1、drain 後の次回正常を確認。rows 等の常時成功する処理への失敗注入なし。
- 各色の境界と枠、矩形数、行 pitch、保持時間、phase 件数、初発 rc、TVRAM とカーソルを期待値と比較。
- 変異は timing 上限撤去、5→4、赤青交換、保持省略、STOP 無視、失敗時 release または返却削除、GUI への誤適用。
- Ra266 は PM が像 SHA、設定、KDEBUG、serial と録画の時刻を記録。CUI に目印を印字し tri modes を実行。
- 各 visible と動画を対応させ、同期、四辺、色順、矩形数を確認。黒画面は rc=0 でも不合格。
- tri mode 1、3、5 を別々に再試行。5 の保持中に CTRL+STOP。文字・属性・カーソル、入力と再実行を確認。
- GUI の回帰確認は端末 sh が使える環境で別記録。今回の CUI 成功で代替しない。

## 6b. 初稿の 4 欄
|欄|実装時の確認|
|---|---|
|ビルドの規則と出力|F18a の build/kdebug.mk の既存 object を利用。PC98 は make KDEBUG=1 all と通常の make all を別出力で比較。PowerMac は make ARCH=ppc PLATFORM=powermac all|
|検査の関門と所要|変更入力の通常検査、層 4 件、host --mutate、両機種ビルド。所要未測定、各 wall time を記録。実機の正常保持合計 45 秒|
|pc98emu|PM が NP21/W の CUI で modes、mode 5、mode 0、再入力。module 不在時の拒否、usage、文字保持、通常起動を確認。色と切替は実機限定|
|像の予算|tools/module_schema.py の image_max・mem_max・load_span_max。候補② build/out/kdebug.bin の既存像を読み取り、image 137796 / 262144 B（残 124348）、mem 188416 / 262144 B（残 73728）、load span 20480 + 188416 = 208896 / 524288 B（残 315392）。module_image.c の module_image_header の式。再ビルド前の参考値|

- PC98 の増分目標は kdebug.bin 4 KiB 以内、kernel 1 KiB 以内かつ各既存残量内。通常版と PowerMac の診断増分 0。
- 一時 RAM は最大 1,228,800 B の面と 2,560 B の行、管理領域とページ丸め。像へ面を埋め込まない。
- 実装後に bin、BSS、kernel、媒体の使用量と残量を前後で記録。超過時は診断を縮小し上限を動かさない。

## 6c. 触る既存の検査と固定の一覧
- tests/registry.toml に tri_cui（新規、tests/gfx/tri_cui.py と tests/support/fixtures/gfx2/tri_cui.c）を登録。D と PC98 側の実処理に対し §6 の変異と DAC 同点逆転、代替先誤描画、drain 先行を --mutate。既存製品の返却削除は devres_contract 側で扱い、診断側は gfx_shutdown 脱落を検出。
- gfx2_trident_draw（形式・pitch・解放）、gfx2_trident_layer（層）、gfx2_session_switch（切替）、devres_contract（取消・停止・返却）、kdebug_display（表示復帰）、gfx2_layer_module_inputs（生成入力）は既存期待値のまま回帰。変更する検査だけ変異も実行。
- D の trident_command_call、tri_command_contract.h、cmd_tri.c の shell_cmd_tri の構文、op 19、版 2、番号、長さ、件数、PowerMac の拒否文言を固定。既存 import index は不変。tests/registry.config_sources.toml は tools.ci.config_sources から再生成。c_dialect、gfx_provider_boundary、ring3_instructions と変更入力の通常検査を照合。
- src_owner、build_sources、include_layers、link_layers、ppc_common_compile を確認。週次専用は PM へ申告。

## 7. 未決
ユーザー判断 0 件。今回の確認はコードと既存像の読み取りのみ。ビルド・検査・実機操作は未実施。

## 反論
0 件。

## 確定 (2026-12-19、U82: sol のレビュー REVIEW.r1.md → astra の r2 → 4 段目 Opus ~/os32-tmp/run/tri-cui-opus/REVIEW.md、PM が反映。ユーザー 2026-12-19「OK」で描画の道の選び直しを承認。本文と食い違う所はこの節を優先)
- O-1 (ユーザー承認、Opus P2-1): CUI の道の描画は、今の GUI の道と同じく Trident の CLIENT に直に書く (trident_command_test.c の client_rows・cpu32 系の確かめを共用)。ram_fallback の時だけ o->present(d,0,0,640,480) を呼ぶ。set_mode の configure で CLIENT は新しい形式に張り替わる。gfx2_active() と v1->native_ops を借りる形、HAL の内側のヘッダ (gfx2_int.h・draw_bind.h) への依存、bind と release、ID ごとの 1.2 MB の確保と行ごとの 2 回の写し、tri_transfer、bind の確保失敗の試験は削る。表示の開始と停止 (gfx_init()・gfx_shutdown()) は r2 のまま。
- O-2 (Opus P3-2): 冒頭の STOP の取得は、プロンプトで押された残りを捨てるだけにし、中断にしない (exec_abort.inc の g_hwb_abort_pending が残るため)。
- O-3 (Opus P3-1): CUI の道は元の ID に戻さず、停止と次の prepare に任せることを §3 に書く。実機の手順に「mode 5 → mode 1」を合否の項目として足す。
- O-4 (Opus 削る物): 開始前の門の appslot_cur・gfx_owner・devres_current・gfx_display_exclusive・pref の照合、開始前の drain (gfx_init_mode の input_display_restore_lock と重複)、INDEX8 の最近傍探索と同点逆転の変異 (gfx_init がパレットを毎回初期化するので番号 15,14,13,12,11,10,9,0 で固定)、行ごとの STOP の取得 (ID ごとと保持中で足りる)、is_640_480 の開始時の門、return98 の devres_current の照合 (gfx_is_started の照合は残す)。kdebug の import はこれに合わせて減らす。
- O-5 (Opus P3-3): host の試験 tri_cui は D の CUI の分岐だけを見る (gfx_init と gfx_shutdown は偽物で数える)。HAL の開始・停止の順は既存の devres_contract・gfx2_session_switch に任せる。
- 前提外: sys_time_now の失敗で中止、停止・転送の途中の装置の故障、gfx_shutdown が void で停止失敗の rc を推定しない件。
- 実装は DEVICE_RESERVATION 候補 ② の取り込みの後 (r2 の 3 段)。確定稿はその時に docs/decisions/realhw/ へ写す。

## 8. Trident から 98 に戻る時の文字と属性 (2026-12-22)

CUI のアプリと `tri` で同じ復元処理を使う。P1 の直後、経路を開く前に文字と属性を各 80 × 25 升、計 8000 バイトだけ trident.mod の .bss に写す。使用中のモード変更では取り直さない。
通常終了はレジスタ復元 → 経路解除、緊急復帰は逆順で、どちらも両方が済んだ直後に退避済みの時だけ書き戻す。P6 は経路解除直後のままとする。
`tri` の P0 は比較用で、文字表示の STOP と入力排出後の再表示・カーソル復帰は診断側に残す。
描画中に出力した文字は残らず、論理カーソルは進み得る。初期化失敗時は復元後のエラー文が残る。例外時は緊急復帰後に赤い画面を表示する。GUI の通常終了時は従来どおり console の was_gui 分岐で消去する。

- ra266_bwce は経路の開閉で両面の偶数の升を壊し、leave・close・CLIENT 準備失敗から戻った時点で全升を照合する。退避の遅れ、書き戻しの欠落と早過ぎる書き戻しを検出する。
- Ra266 の CUI で mask 0・1・3 の gdi_test、mask 3 の gfx2_ge fill、mask 0 の tri mode 3、CTRL+STOP 中断を試し、開始前の文字と色が残ることを確認する。tri mode 3 は P6 に差があっても P7 の両面の差が 0 ならよい。gdi_test の統計行は判定に使わない。
