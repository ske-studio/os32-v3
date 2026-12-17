# PC-98 の旧描画機能をユーザーランドに残す設計

> 出所: ~/os32-tmp/run/pc98-legacy/DESIGN.final.md (astra 起草、sol 3 回、PM 確定、2026-12-16)
> 状態: **現行 (2026-12-16)** — PC-98 の旧描画機能を専用ライブラリと専用 KAPI で残す。実装は L1・L2 で行う。

## r2→final の変更

- P2-1　GUI 親は D1 §2.1 の通常復元1回で DP=1/WP=0 とする。
- P2-2　開始前の束の失敗は呼び手が要求を組み直す。通常提示の途中失敗だけ残る dirty を再試行する。
- P2-3　作業面の借用、今回矩形の入力、直接 KAPI の配置と寿命を確定し、公開入口で1画素を検査する。
- P3-1　2ページを保証する提供構成と宣言先を指定した。
- P3-2　画面 present・palette の拒否前に積んだ RAM 処理の未実行を検査する。
- P3-3　L1 のファイル割当と L2 の PowerMac での直接呼出しを追加した。

2026-12-16、main ade3cf7bd。採用は A の新設案。PC-98 の全画面アプリが明示的にリンクする libos32pc98.a に裏描きの更新管理、循環原点、行別色表を移す。ポート操作と走査同期は既存の表示 HAL の提供者に残す。旧 ABI は D8 通り全廃する。以下の §1 は調査結果、§2 以降は未実装の設計と受入計画。

## 1　何が失われるか

D8 は docs/decisions/gui/GFX_LIB2_D8_DESIGN.md。§3 の直接参照から代表例を抜粋した。右端は D8 の計画を含む。番号は基点 ade3cf7bd の sdk/kapi.json の添字 (R1-2 の並べ替えで変わる。今の位置は名前で引く)。ハード欄は標準 16 色での動作。共通の名前を持つ口にも機種固有の動作がある。

|位置と機能|実体|呼び手の例|GX 等の後継と差|
|---|---|---|---|
|0 init、1 init_200、2 shutdown|標準 640×400/200 の開始・終了。開始時に表示0、描画1。200行は GDC CSRFORM で倍走査。描画命令なし|libos32gfx_core.c の libos32gfx_init/shutdown、gfx200_test、gfx_demo200|enter、close/leave、gfx2_draw_enter_200。論理200行の拡縮では実モード指定を満たさない|
|3 present、83 present_rect|全面・矩形を backend_pc98.c の pc98_present_rect で dirty に加え92へ|pegcchk、dispprb、bench_scale2x、gfx_demo200|present(NULL/矩形)。部分反転は失う|
|90 get_framebuffer、91 add_dirty_rect|CPU 用の裏バッファと変更範囲。物理 VRAM 窓の貸出なし、I/O なし|gfx_refresh、gfx_copy_rect、wm.rs の queue_present|screen、本人面の lock/put/get、書込み時の自動記録。旧4面配置の直接利用は移植要|
|92 present_dirty、93 present_nosync|反転有効時は今回と前回の変更を裏へ CPU 転送し A4h/A6h を交換。両方空なら交換なし。両口ともこの枝は帰線待ちなし、GDC 命令なし|wm.rs の flush_present、tilemap_present、SDK hello、93 は gfx200_test と dispprb|同期 present。全面反転は残るが部分は表へ書く|
|82 hardware_scroll|行差を高さで循環。A2h に SCROLL 70h、A0h で帰線待ち後同ポートに SAD/SL 2区間。表示ページを SAD に加算、200行は SL 倍。画素移動なし|tilemap_bg.c の tilemap_scroll_hw、hwscroll_probe、dispprb|重複対応 copy と露出行再描画。物理原点変更なし|
|88 set_palette、89 get_palette、174 lease_palette|16色 RGB444。DAC 書込みは A8h 番号、AAh/ ACh/ AEh 緑赤青。論理表の取得・貸出管理は独立したハード機能を要しない。GDC 命令なし|wm.rs、gfx_dump.c、tilemap_set_palette、lease.rs の apply|draw_palette（各成分×17）、palette_get、WM op7 と palette_replace|
|94 present_raster|今回または前回の dirty があれば反転後、走査に合わせ同じ DAC を更新。only も前回分で反転し得る。with_raster は全面を指定。GDC 描画命令なし|gfx_raster.c の gfx_present_raster_only と gfx_present_with_raster、dispprb|行別の画像合成。番号面は最寄り色になるため物理色替えは再現できない|
|168 screen_info、173 stats、192 screen_owner、242 surface_lease|情報（標準機のテキスト重ね表示能力を含む。backend_pc98.c の pc98_query）、計測、所有・共有。専用ポートなし|gfx_refresh、handler.rs、fullscreen.rs、surfprob|session_info・desc・mode_get、gfxdiag/kdebug、譲渡、本人面・borrow_display|
|169 hw_fill_rect、170 hw_blit、261 hw_submit、262 hw_get|装置一般の加速・転送要求。標準4面で EGC/GRCG/GDC 描画を公開する口ではない|hal_test、gfx_cmd.c の gfx_flush/gfx_cmd_get|fill、copy、submit と fence、同期 get|
|257 osri_show|画像表示。PC-98 内部で4面・物理色替えを使えるが専用制御の公開なし|dispprb|358 osri_show が同じ kapi_osri_show を使う|

### 旧 archive と実装の境界

- userland/lib/gfx/draw/gfx_raster.c の gfx_raster_clear/add は RAM 上の表操作。上記2種の提示と合わせて移す候補。gfx_dump.c の gfx_screenshot/load_vdp は VDP1 の 32000 B×4、RAW/PackBits 等を扱うファイル互換機能。両組の上位呼出しは今回検索した userland 内に見当たらない。D8 に同形式の直接後継は見当たらず、今回の物理操作には含めない。
- text/gfx_kcg.c の kcg_draw_ank/kanji/utf8 と kcg_set_scale は diag・filer の文字描画。字形取得は別の kcg_read_* 経由で旧23口の対象外。D8 M2c-4 の gfx2_draw_kcg_* へ。4面用の画素処理・ASM は RAM の並びへの依存。sprite・文字は M2c-3/4、図形や lconsole 等の未使用機能は D8 の整理を維持する。
- sys/platform/pc98/pc98.h の GVRAM_PLANE_B/R/G/I は A8000h、B0000h、B8000h、E0000h 各32 KiB。gfx_init.c の pc98_start_selected_mode、video/gfx_vram.c の gfx_planar_present_dirty・_flip_page・gfx_planar_present_raster、gfx_scroll.c の display_scroll が根拠。SCROLL と CSRFORM は表示設定で [HW1] の描画コマンドに該当しない。
- sys/hal/gfx/gfx_scroll.c の gfx_hardware_scroll と gfx_present.c の gfx_present_raster は gfx2_planar_bound() なら戻る。旧口を残すだけでは GX と併用できない。video/splash_raster.c の pc98_splash_raster_table は動的再生可否、割込み、行間隔等に条件があり、旧提示は同期失敗時に静止画が残り得る。
- sys/hal/gfx/v2/draw_dirty.c の gfx2_commit_bound と video/planar_present.c の pc98_native_present では全面が実際に確定対象のときだけ裏へ全転送、帰線待ち、反転。部分は A6h を一時的に表へ向ける。公開 gfx2_flip（並べ替え前の 283）は旧23口の対象外。/home/hight/os32-tmp/run/flip-hw/REPORT.md §2–3 によると標準4面では INVAL または NOSYS。REPORT §3 の番号は schema の api 配列で訂正。並べ替え前の 285 は gfx2_palette。両者の扱いは変えない。
- PACK の「許可表も無く」は訂正。sys/arch/x86/kernel/exec_entry.c の uflags は IOPL=0、tss.c は tss_iomap_select(1) と tss_iomap_deny_all() で初期化。sys/platform/pc98/legacy/v86_io.c に tss_iomap_allow の利用がある。通常の描画アプリに当該ポートの許可はない。

### 第2回レビューで再照合した現状

- gfx_core.c の gfx_leave_for は GUI 子を gfx2_session_stop に渡し、CUI は gfx_core_shutdown.inc の shutdown_display に直行する。stop_display は raster reset が先、shutdown_display は binding invalidate が先。backend_pc98.c の pc98_shutdown はページ0へ戻して表示を止める。
- userland/lib/gfx/v2/context.c の gx_close は display_leave 成功または IO で closed を立てる。その後の retire_candidates でも戻り得る。専用面の解放処理はまだない。
- exec_syscall.inc は kapi_argptr に従い先頭を検査する。sdk/gen_kapi.py の input_guard_c・out_guard_c も不正範囲を ring3_fault_kill に送る。
- pc98_splash_raster_begin は測定前に checked を立てる。同期失敗でも測定値が対象外でも dynamic_ok は0で、pc98_splash_raster_state は checked が立つと再測定しない。

## 2　置き場の比較（推定）

行数は既存の転送・再生器を再利用した手書き C とヘッダの追加・変更量。生成物・試験・移植先アプリを除く。単一前景でも譲渡や子の終了をまたぐ装置状態は残る。

|案|規模と境界|所有と競合|PowerMac|
|---|---|---|---|
|A 新設（採用）|約600〜1000行。lib 150〜250、KAPI・HAL・所有確認 200〜350、機種側 250〜400。HAL 経由で [HW1] の範囲を固定。ioctl でも可能だが別途 open/close と表示所有の照合が要る|本人の全画面 binding に限定し、専用期間中は通常 present を拒否。下記参照|専用 lib はリンクせず同じ KAPI 位置は NOSYS|
|A 旧位置維持|約300〜600行に旧依存の維持費。82/92/93/94 だけでも旧 BB・91・初期化に依存。void の失敗表現と bound 時の拒否を解く必要あり。HAL・HW1 は従来通り|旧 raw 全画面に限定すると GX 親からの譲渡・復元に旧枝が必要。R1 の23件一括引退を崩す|旧 void は無操作、NOSYS 化には型の破断が必要|
|B ポート限定許可|約650〜1100行。TSS 切替・V86 との復元、VRAM の別途マップ、同期処理。A2h の命令値や A0h の読書方向を許可表で限定できず [HW1] を保証できない。HAL を迂回、CPL3 で再生器の割込み制御もできない|全画面所有中だけ許可し通常提示停止。子起動・終了・切替前に回収必須。誤書込みでも HAL の記録と実機がずれる|リンクなし、許可要求は NOSYS|
|C GX 拡張|約500〜850行。GX の能力照会・queue・確定規則と提供者を拡張。HAL と [HW1] には整合するが共通 SDK に専用状態が増える|所有 GX の専用提示として直列化。窓・WM・借用面は禁止、通常提示への復帰に再同期|共通入口をリンク、能力なし・NOSYS|

## 3　A 新設の契約

### 所有と開始

userland/lib/pc98/ の pc98_begin、pc98_present、pc98_scroll、pc98_raster、pc98_end を libos32pc98.a に収める。sdk/kapi.json 末尾の pc98_display は操作、画面 ID、操作別の固定幅引数を受け、共通 HAL で所有を照合し任意の提供者へ渡す。物理番地・ポート・任意命令は渡さない。sys/platform/pc98/video/ に物理操作を閉じる。PowerMac、PEGC、外付け、2ページの使えない構成は NOSYS。対象は標準640×H、H は実200か400。提供者で gfx_backend_pc98 選択中、head 0、planar_mode.c の pc98_native_ops で bind 済み、pc98_native_mode の実寸一致を確認する。主対象の標準 PC-9821 の2ページは機種構成の前提として提供者が明示し、保証のない構成では提供しない。常に真の pc98_probe や bind 時に無効になる実行状態 PAGE_FLIP から推定しない。

SDK は GX_OWNER に限定。kernel は appslot.c の appslot_gfx_claim・handoff_consume と v2/session.c の gfx2_session_start で成立した現在の所有者・head・実 binding・本人画面を毎回照合。CUI の全画面本人か、WM の reserve → flush・quiesce → handoff_arm を消費して取得済みの子に限る。session_info だけで許可しない。WM 自身、窓、借用、予約のみ、他人、二重開始、専用状態のない操作は BUSY。

1. 呼び手はカーソルを隠し overlay を解除する。表示中の層があれば begin は BUSY。非表示カーソルの設定は維持し、end 後も明示的に show するまで隠す。
2. 専用 lib の pc98_begin の前半で内部宣言を使い、context.c の gx_quiesce（本人・借用の lock 解消と同期）、通常 GX の全 dirty の提示、完了待ちを順に行う。各段の失敗はそのエラーを返し KAPI の begin（op 1）を呼ばない。必要な要求を組み直した後、呼び手は同じ pc98_begin を呼び直せる。gx_quiesce → gx_sync → queue.c の flush_queue は submit 失敗でも束の件数・バイト数を0にする。呼び手が必要な描画要求を組み直す。SDK に束の再送は足さない。通常提示（gfx2_commit_bound）の途中失敗に限り、提示済み run を戻さず残る dirty を再試行する。完了待ち失敗時も完了確認まで開始しない。
3. KAPI の begin 自体は未確定分、lock、未完了処理があれば BUSY。lib の事前検査後に作業面を確保し、kernel で条件を再確認し出力範囲を検査する。確保失敗は NOSPC、失敗時は部分確保を解放。KAPI の begin 内で flush しない。準備成功後の確保失敗では準備完了時、KAPI の begin 失敗ではその呼出し直前の画面・dirty・履歴・所有を保つ。
4. pc98_planar_ctx の saved を保持し、開始時の表示ページ P と GX の静止16色を記録。saved を作業面と両 VRAM ページへ複写し、表示 P、アクセス P xor 1、原点0（下記の専用 PRAM 式で Q=P、Y=0）、前回矩形なしで開始。復元用の全面バッファは増やさない。

### 公開 SDK と直接 KAPI

公開関数はすべて int を返す（成功0、失敗は OS32 エラー）。g は所有 GX。pc98_begin は成功時だけ out に PC98View（unsigned char *pixels、u32 width、u32 height の順）を返す。実寸は現在の DRAW 面から得て提供者と照合する。pixels は読み書きできる借用 RAM で、呼び手は解放しない。end 成功、所有 GX の closed、プロセス終了のいずれかで借用終了。失敗して専用状態が続く間は有効。present は今回列を入力として借り、成功時だけ lib が要素を複写して前回列を置き換える。初回は前回0件。呼び手は復帰後に列を再利用できる。

直接呼出しは pc98_display(op, sid, addr, bytes)。sid は context.c が screen_surface で現在の head の GFX2_ROLE_DRAW を指定して得る g->screen->desc.sid。全操作で同じ本人画面を使う。下表の記述子は各欄を左からネイティブ順の符号なし32ビット整数（u32）で隙間なく並べる。先頭オフセット0、以降4バイト刻み。面・列・表はユーザー先頭アドレス、面長と bytes はバイト数、件数は要素数。

|op|SDK|addr が指す記述子の順・bytes|入出力と寿命|
|---|---|---|---|
|1|pc98_begin(GX *g, PC98View *out)|面、面長、幅、高さ（16）|直接側は本人 DRAW 実寸を入力し、用意した面に初期像を受ける。SDK は面と実寸を返す|
|2|pc98_present(GX *g, const PC98Rect *rects, u32 count)|面、面長、今回列、今回件数、前回列、前回件数（24）|全て入力。直接側は直前の成功分を自分で保持する|
|3|pc98_scroll(GX *g, int delta)|絶対原点 Y（4）|SDK の符号付き行差を変換。直接側は絶対値を入力|
|4|pc98_raster(GX *g, const PC98Row *rows, u32 count)|行色表、件数（8）|入力のみ|
|5|pc98_end(GX *g)|記述子なし、addr=0、bytes=0|SDK の借用終了。直接側の RAM は呼び手所有のまま、専用面としての使用は終了|

PC98Rect は x,y,width,height の u32 4個（位置0,4,8,12、16バイト）。PC98Row は物理行、色番号、R,G,B の u32 5個（位置0,4,8,12,16、20バイト）。列は各固定長で連続。記述子長、実寸、面長の不一致は INVAL、出力不変。kernel はユーザーアドレスを保存しない。直接側も専用期間中は同じ内容の面を維持し、終了時に自分で回収する。SDK と直接操作の履歴は共有しないため、開始から終了まで一方に統一する。

### 画素と原点

begin は lib の連続領域へ出力し、present は同じ形式を入力する。B/R/G/I の順に各80×H バイト、上から行優先、左端 bit7、全長320×H バイトちょうど。座標は原点移動前の RAM 上。lib は今回と前回の矩形列を別々に渡す。各0〜64件とし、超過は分割提示せず INVAL。各矩形は x,y 非負、幅高さ正、幅≦640−x、高さ≦H−y。開始点も先に範囲検査する。

pc98_display の引数は op、画面 ID、記述子のユーザーアドレス、記述子長の4個の u32。生成側では通常の引数列の取得だけを通し、全引数で ptrmask ビットなし、in/out 指定なし。生成器は変更しない。target は操作ごとの固定長を照合し、記述子全体の読取可否を調べてから内容を読む。内部アドレスも u32 とし、begin の面は書込み、present の面と両列、raster 表は読取りを要求する。target と提供者で操作、件数、長さ、方向別のユーザー領域全体、全要素を検査してから転送・I/O に入る。記述子不要の end を除き空列だけ NULL 可。件数上限を乗算より先に検査し、アドレス末尾の桁あふれ、出力と引数の重なりも拒む。誤引数は INVAL。呼出し中だけ参照する。

前回分は現在の表から行ごとに最大80バイトずつ読み、A6h を裏に戻して裏へ補う。次に今回分だけ作業面から裏へ書く。双方とも planar_present.c の pc98_native_present と同じ左右マスクを使い、同一バイトなら積を取り、対象外は裏の既存値を残す。前回分に重なる未指定の RAM 変更は漏れない。両列が空なら I/O なし。前回だけでも1回交換する。成功時だけ今回列を次の前回列とする。拒否時は前回列を維持し、呼び手が今回列を訂正して再試行できる。

scroll は lib で行差を H で剰余化してから現在値に足し、0〜H−1 に正規化。kernel も絶対原点 Y を検査。scroll は現ページ、反転は新ページ Q を使う。gfx_scroll.c の display_scroll の設定処理を共有し、70h 発行、帰線待ち、A4h=Q、SAD/SL の2区間を A0h に送出、A6h=Q xor 1 の順で gfx_display_page と原点を確定する。区間 (SAD, SL) は (40Y, (H−Y)×400/H)、(0, Y×400/H)。ページ分を加算せず、反転時も非ゼロの原点を保つ。単独の _flip_page では済ませない。帰線内に収まるかは実測事項。

各面の1ページは 32768 B で、A4h が表示ページを選ぶ。旧式のページ1への加算で読み始めが画像の直後になり、req318 の200行の黒画面と400行の折返し後の横ずれを説明できると推定する。
L2 のゲストで200・400行それぞれの両ページについて原点0と折返しを確かめる。

### 表示経路と終了

begin 成功時に所有 GX に作業面と専用状態を持たせる。借用側も owner を参照する。userland/lib/gfx/v2/transfer.c 等の入口で転送元・先のいずれかが専用画面なら gx_sync・queue.c の gx_enqueue より前に BUSY を返し、既存の束を保つ。直呼びは sys/hal/gfx/v2/submit.c の gfx2_submit が全件を計画する段階で同じ対象を調べ、混在時も RAM 分を含め実行前に束全体を拒む。

専用中は binding に対する次の変更を副作用前に BUSY とする。独立 RAM 面の計算と照会は許す。

- GX の画面 lock・描画・submit・present から draw_dirty.c の gfx2_commit_bound、pc98_native_present に至る経路、flip・mode 切替・パレット変更・再譲渡を止める。借用経由も同じ対象判定にする。
- display.c の gfx2_cursor_image/move/show、gfx2_overlay_command と層の再評価を止める。cursor_layer.c の apply → layer_set → layer_present.c の front_row → pc98_front_row による再合成も発生させない。
- R1-1 まで旧初期化・提示・スクロール・色・直接転送も同じ所有判定で拒否し、void は無操作。旧 shutdown で専用状態を破棄させない。gfx_osri_show・osri_show は gfx_osri_view の gfx2_planar_bound 拒否を維持。
- gfx_core.c の enter_display 冒頭で旧 init と GX enter を gfx_kapi_claim → appslot_gfx_claim より前に拒否する。gfx_enter_for の APP_ID_SHELL 直通枝にも start_display 前に同じ判定を置く。CUI の同期起動でも owner 更新・表示開始を許さず、画面を取らない子の起動は制限しない。park/yield 中も所有を維持し WM は描画停止を続ける。

end は saved を両ページに強制転送し、通常 GX 用に display_scroll(0,H,0,0) 相当の PRAM（SAD1=SAD2=0、SL1=400、SL2=0）を設定する。原点0、A4h と gfx_display_page は P、A6h は P xor 1 とし、静止16色を DAC に戻す。通常 present は呼ばない。GX の draw・saved・空の dirty は変えず、専用状態・履歴を解除して lib が面を解放。次の通常部分提示は P に直書きする。

leave、通常退出、異常終了、park 後の STOP では GUI の stop_display と CUI の shutdown_display の両方で、所有確認・経路選択後、最初の invalidate と raster reset の双方より前に共通の解除処理を呼ぶ。専用中だけ履歴と専用状態を破棄し、原点を通常 PRAM・論理0に戻す。子の再転送と開始時 DP/DAC への書戻しは省く。GUI は D1 §2.1 通り gfx_resume_parent → restore_parent で binding 付き親を1回復元。start_display の DP=0/WP=1 から全面確定1回で DP=1/WP=0、親の画素・静止色・原点0を得る。譲渡前の DP を戻す処理は追加しない。CUI は通常 shutdown のページ0・表示停止に進み、色は専用再生が復元済みの静止色を保ち、以降はコンソールに従う。停止後の gfx_exit_stop で再解除しない。

SDK は手動 end 成功時、または gx_close が所有 GX の closed を立てる時点で作業面を解放し、ポインタを消す。借用 close は解放しない。leave 未成立なら保持して close を再試行し、成立後の候補面回収で戻った場合は再試行時に leave・作業面解放を繰り返さない。SDK を通らない退出時はプロセス回収に任せる。

### 行色

静止色は begin 時の16色に固定。変更は end 後に GX で行う。pc98_raster は矩形履歴・ページに触れない。旧 with_raster 相当は全面 present 成功後に再生し、失敗時は再生だけ再試行する。

splash_raster.c の既存上限200件（GFX_RASTER_MAX_ENTRIES） までの1件以上、物理行0〜399、昇順で 2行（SPLASH_RASTER_MIN_GAP）以上、番号・RGB 各0〜15 を全件検査。専用初回は pc98_splash_raster_begin の測定完了時だけ checked を確定する。既存状態で checked でも dynamic_ok=0 かつ NO_SYNC なら未測定として扱う。測定中の NO_SYNC は IO で未測定に戻し、次回再測定。測定完了で OK かつ dynamic_ok=0 の時だけ走査条件非対応の NOSYS。適用中の失敗は有効な測定値を維持する。pc98_splash_raster_table の内部処理に任意の結果出力を設け、今回の capture_fall 取りこぼし、未適用・破棄の有無だけを知らせる。時刻と late は既存診断に限る。既存 OSRI 呼出しは出力なしで従来の戻り値を維持する。

専用再生は帰線開始時に静止色をロードしてから行0を適用する。同期失敗、捕捉漏れ、未適用・破棄は IO とし、途中適用でも直ちに静止色を全復元して返す。遅延だけで全件適用できた場合は成功。成功時も次の帰線開始まで待ち静止色を復元して返す。末尾色を翌フレームに残さない。この待ちの失敗も同じ IO 扱い。連続再生のフレーム間隔は未測定。
復元は既存の wait_bit で VSYNC の high を待ち、既に high なら直ちに行う。割込みなどで帰線全体をまたぐ遅延は前提外とし、その場合は表示に末尾色が1フレーム残り得るが次の提示で戻る。

## 4　D8 §4〜6 への差込み

D8 の段の表で R1-1 の直前に L1 → L2 を挿入する。以下は実装時の作業と受入条件。

### L1 の担当（POLICY_DEV §2）

|ファイル（追加先を含む）|関数・状態・共通部分|
|---|---|
|sdk/include/os32/pc98.h、pc98_display_abi.h（同ディレクトリ）|C89 の5関数と借用型、後者に op・記述子・要素の共通定義。sdk/kapi.json が末尾入口の生成元|
|userland/lib/pc98/display.c、userland/lib/gfx/v2/context.c|前者で5関数と前回列・原点を管理。所有 GX に面と状態を置き、後者で closed 時に回収。共通 GX から専用 archive へのリンク依存を作らない|
|userland/lib/gfx/v2/exclusive.c、transfer.c、surface.c|owner をたどる共通判定を新規ファイルに置き、各入口は同期・投入前に呼ぶ|
|sys/hal/gfx/pc98_display.c、gfx_core.c、v2/submit.c|固定幅 target、範囲検査、所有・専用状態、共通解除を先頭ファイルに置く。既存側は取得・停止・束計画の判定を接続|
|sys/platform/pc98/video/backend_pc98.c、legacy_display.c（同階層）|前者で提供を宣言。後者が開始 P・静止色・原点を管理し転送・反転・復元を担当。planar_present.c の端マスク、gfx_scroll.c の表示設定、splash_raster.c の測定・再生を共有|
|sys/hal/gfx/pc98_display.c、userland/system/gfxdiag_legacy_nosys.c|PowerMac は提供者なし。共通 target は所有検査・出力書込み前に NOSYS。後者は診断用の非対応実装|
|userland/system/gfxdiag_legacy.c、gfxdiag.c、tests/support/fixtures/gfx2/pc98_legacy.c|PC-98 の診断列、共通コマンドと文言、host の画素・I/O・失敗注入を順に担当。診断の実リンクと試験登録は L2|

L1 で build/targets/x86-pc98.mk の標準 PC-9821 構成（標準4面、640×200/400、VRAM 2ページ）を提供対象とする。backend_pc98.c の gfx_backend_pc98 にこの構成でのみ専用操作表を登録する。2ページ保証のない構成は未登録。実行時は §3 の binding 条件も必要。pc98_native_mode は実寸確認に使い、対象外個体のページ数検出は行わない。

### 段の表

|段|作業と受入|
|---|---|
|M2c-6/7 前の旧経路|PC-98 の呼び手は `63acaa840^` の hwscroll_probe（82・92）、gfx200_test（93・92）、gfx_demo200（92）。dispprb は PowerMac 用。req318（版 A `d15cc36e4`、pc98emu の `~/art/req318/A/`）で採取済み。診断と gfx_vram.c、gfx_scroll.c、splash_raster.c から入力列、期待ページ、I/O 順と色を試験データに固定し、観測値と区別する。94 present_raster は PC-98 の呼び手も記録もなく、前回分を含め L2 のゲストで確認する|
|L1（M2c-7 と詳細4〜6 のゲスト受入の後）|HAL と停止処理 → 末尾 KAPI・両 CPU の生成物 → lib の順。機能版は直前＋1、ABI 世代維持。build/sdk.mk で C89 公開ヘッダと x86 専用 archive を SDK に配布。旧公開名・旧型への依存を避け、再生上限・表型は内部共有定義へ分離し、公開済み GFX_RasterPalTable のサイズ・各フィールドの配置は維持。[HW1] の旧提示名を通常 GX と専用 HAL の提示入口に更新。両機種 make clean → make all|
|L2|userland/system/gfxdiag.c に共通の gfxdiag legacy を追加。build/programs.mk の gfxdiag には gfxdiag_legacy.o と専用 lib を接続し、build/ppc-user.mk の gfxdiag.elf に NOSYS 提供者の .o を依存追加し実リンクの filter %.o に通す。build/targets/ppc-powermac.mk の KB_GFXDIAG_BIN は像への投入先。main は通常の GX 取得前に legacy を分岐し、PowerMac は OF のフレームバッファで GX を取得し、pc98_display が NOSYS を返した後に GX を閉じて終了値 1、PC-98 は GX 取得成功後なら非対応・失敗時も close してから共通表示。通常の hwscroll_probe・dispprb・WM・tilemap は D8 の共通 GX 移植を維持。両機種を再ビルドし PM が両ゲストに配備、同じコマンドを実行。`gfxdiag legacy step` は停止点ごとに期待のページ・SAD/SL を 1 行出してキーを待つ (ゲストの採取用、既定は待たない)。行色が NOSYS の高さは「raster NOSYS」を 1 行出して end・部分提示・次の高さへ進み、OK・終了 0 とする (受入は行の有無で全機能対応を判定)|
|R1-1|D8 §4・§5 の着手条件と旧23口の参照検査に従い、両機種の既存の利用者で受け入れる|
|R1-2|旧23口と旧 lib を削除し、残る関数を分野順に詰める。KAPI-Break: の記録を同一コミットにまとめる。行の形と再構築・検査は [D8](GFX_LIB2_D8_DESIGN.md) §4・§5 の R1-2 に従う|
|R1-3|L1・L2 込みの候補で参照を調べ、未参照の旧内部実体だけを外す。起動・OSRI・新提供者の内部処理を残す|
|R1-4|raw 親枝を削除し、専用状態から binding 付き WM への復帰を追加検査|

POLICY_DEV §1・2・10 に沿って通常の描画・スクロール・行色合成は両機種共通 GX とする。シェル・GUI は共通のまま、開発者が任意に選ぶ物理機能だけを分ける。L2 は PC-98 で pc98_begin の出力実寸を確認し、借用 pixels の B 面先頭の bit7 だけ反転、PC98Rect {0,0,1,1} を pc98_present に1件渡し、左上1画素だけの変化と部分反転を確認。続いて 循環原点 → 行色 → end → GX 部分提示を実行。step では帯4本と目印を描き直して全面提示し、同じ絵で原点0のままページが反転することを確認する。非対応表示と PowerMac はともに「gfxdiag legacy NOSYS」と表示し終了値1を返す。L2 の PowerMac では共通文言の試験と別に、生成された追加 KAPI を実際に呼ぶ（op=1、sid=0、640×400、128000 バイトの既知値入り出力面、記述子長16）。OF のフレームバッファで GX を取得してから pc98_display の NOSYS と出力全バイト不変を照合し、GX を閉じる。PM に NP21/W で譲渡・復帰、実機で A4h の反映時点、裂け、原点との整合、走査タイミングの確認を依頼する。

新規 host 検査を登録し、各変異を独立に --mutate で検出する。

|期待|落とす変異|
|---|---|
|模様から開始し同一バイトの1画素だけ更新。隣に未指定変更を置き、次回も両ページを比較|初期像の引継ぎ省略、端マスク省略、前回分を RAM から再読|
|離れた矩形を交互に3回更新、空を2回。末尾の不正矩形・短い面・範囲外の表は I/O ゼロで訂正後に再試行可能|前回列破棄、A6h 表固定、全件検査前の転送、失敗時の履歴更新|
|独立 RAM の束で gx_quiesce 時に gfx2_work_reserve を失敗させる。エラー返却、束は空、未描画、KAPI の begin 呼出し0回。呼び手が再投入して同じ pc98_begin を呼び直し、同期・提示・待ち成功後だけ開始|失敗を無視して開始、SDK の自動再送|
|各 op の bytes 不一致、実寸違い、面長過不足で INVAL、出力・I/O 不変。正しい DRAW sid で再試行|固定長照合省略、scanout_sid を採用|
|dirty を残して直接 begin は BUSY、未確定分保持|暗黙の確定、dirty 判定削除|
|事前確定成功後に確保失敗を注入し NOSPC、確定後の像・空 dirty・所有・履歴不変。通常提示の複数 run の途中失敗では KAPI の begin 未到達、済んだ分を保持し残る dirty だけ再試行|確保前の暗黙 flush、失敗後の開始|
|有効な先頭から末尾越えの begin 出力と present 入力を各 INVAL、転送・I/O・履歴変更なし、同じプロセスで訂正成功|先頭だけ検査、生成 guard による強制終了|
|CUI の同期子は非描画なら完走、描画なら GX enter は BUSY、旧 init は無操作、親の owner・binding・両ページ不変|claim 後に拒否|
|所有・借用とも RAM 更新を積んで画面 fill・present・palette を個別に試す。各 BUSY 時点で flush 0回、束保持、RAM 未変更。明示同期で RAM 更新を1回確定し leave 成功。直接の混在束は全件不実行|present・palette で同期後に拒否、flush 時だけ拒否、先頭 RAM 分を先行実行|
|予約・窓・他人・表示層ありを拒否。専用中の cursor show/move、overlay、旧口、mode 切替で層・表・DAC 不変|所有照合省略、カーソル拒否省略（隠れた位置の変更も検出）、旧色変更を許可|
|P=0/1 各200/400行で負差・折返し後に非ゼロ原点で連続2反転。空 dirty で end 直後に通常 PRAM、部分直書き後も P、次の全面で P xor 1。両面・A4h/A6h・SAD/SL・DAC を照合|ページ加算の混入、反転時の SAD 更新省略、SL 倍率削除、強制転送省略、end にページ付き SAD を残す、通常部分も反転|
|初回同期失敗は IO → 次回再測定成功、測定済み非対応は NOSYS、適用失敗後は測定値再利用|NO_SYNC を非対応で固定、毎回再測定|
|行0・399、間隔違反、行0後の捕捉漏れ、遅延のみ、終端未適用、翌フレームの DAC と画像・履歴不変、OSRI 従来結果|間隔検査削除、遅延のみで失敗、捕捉漏れを成功扱い、色復元削除、再生時に再反転|
|手動 end 後の退出、CUI leave → 同一プロセスで再取得・begin → 退出、end なし退出・異常終了、park → STOP で各取得につき停止・解除・面回収各1回。GUI 親は譲渡前 DP=0/1 の両方で親の画素・静止色・原点0、復帰後 DP=1/WP=0、復帰1回、CUI は表示・アクセスともページ0・原点0・静止色で停止|譲渡前 DP を再設定、親を二重提示、shutdown 側解除削除、解除を invalidate 後に移動、原点復元削除|
|close の leave 前失敗で面保持、成立後の回収失敗で面解放済み、再試行しても解放計1回|先行解放、二重解放|
|両 CPU の予約口・世代・リンク、PowerMac と PC-98 非対象 backend 各々の NOSYS・共通表示|旧位置を1件戻す、非対応を成功扱い|

## 5　判断と未確認事項

### ユーザーに聞く事

追加の質問なし。A 新設で部分反転・循環原点・行色再生の3機能を残す。VDP ファイル互換は別範囲。旧バイナリ互換は D8 通り対象外。

今回は設計票・レビュー・ソースの読み合わせのみ。規模は推定。ビルド、変異、ゲスト、実機、外部 apps/game の呼出しは未確認。git 書込みなし。

### 前提で扱わない場合

- 並行呼出しや途中の別所有者による横取り。
- 悪意で壊した入力。
- 到達しない識別番号の一周。
- 装置故障からの復旧。

## 確定

- 第1回　sol の r0 レビューを受け、r1 で初期像、表示排他、反転と原点、停止、行色、診断を具体化した。
- 第2回　sol の r1 レビューを受け、r2 で通常 GX 復帰、CUI の終了と子起動、束、引数検査、初回測定を修正した。
- 第3回　2026-12-16、PM が sol の r2 レビューの推奨を採用し、以下を反映して往復を終了した。

- P2-1　親の通常復元を1回とし、譲渡前 DP の復元案を除外。
- P2-2　quiesce 失敗時の要求再構築を呼び手に割当。
- P2-3　公開5操作と固定幅 ABI、借用期間、1画素の受入を確定。
- P3-1　PC-9821 の2ページ提供宣言を backend_pc98.c に指定。
- P3-2　SDK 拒否時の RAM 束保持を検査対象に追加。
- P3-3　担当表と PowerMac の追加 KAPI 実呼出し・出力不変を追加。
