# GUI 親子の表示引き継ぎ

> 出所: 2026-12-20 の gui-handoff/DESIGN.final.md（基点 bec02f687）、gh-gap1/ADDENDUM.final.md・ADDENDUM2.final.md、gh-rebind/ADDENDUM3.final.md、gh-rebind2/ADDENDUM3b.final.md（照合基点 708672134、gh-s2-fix1 までの PM 決定を含む）。 追記4 は gh-gfclear/DESIGN.final.md（基点 dceb49193）。
> 状態: **現行 (2026-12-20)** — GUI の親から全画面の子への交代と親の表示の復元を定める。

描く先は明示的に切り替えるまで維持する。親子の交代で外部画面と98を往復しない。
前景は1本、協調切替。U71・U79 に従い、装置故障への備えや追加の待ちを設けない。

## 1　ユーザー決定と適用範囲

- 2026-12-20「書き先を逐次戻す処理がすべて要らないです。あるとすればcuiに戻る時ぐらいです。」
- 2026-12-20「親のモードのまま」。子が明示した時だけ替える。
- 2027-01-02 (U229): 譲渡の後、`gfx2_draw_enter(0, …)` は保存した GFXMODE が今の行と違えば切り替えを試す。GUI も同じ保存値で始まるので、GUI の中で設定を変えた時だけ親と違う画面になる。
- 2026-12-20「結び直すだけに変える」。対象は親の退避から子の初回公開まで。親へ戻る時は保存モードで初期化する。
- 別の段（2026-12-20「共通の口を直接色に広げる」）では gfx-direct 段 1a で reusable_format の制限を外す。固定 CLIENT が INDEX8 の GeForce の直接色継承は段 1b に持ち越し、引き続き従来の道に送る。

以下、共通部の基準は sys/hal/gfx/。C は gfx_core.c、I は gfx_core_init.inc の gfx_init_mode、S は v2/session.c。装置は PC が sys/platform/pc98/、その他は sys/dev/video/ を基準とする。

### 要求の読み方

- アプリの gfx_enter に当たる入口は userland/lib/gfx/v2/context.c の gfx2_draw_enter → display_enter、C の gfx_enter_for → enter_display。BUILTIN を除いた 2 は planar 200 行、1 は通常の400行。0 と1は現行どおり同じ通常要求に変換する。I まで要求を渡す。
- ユーザーの装置設定は userland/shell/cmd_sys.c の cmd_gfxmode（次回起動用）。解像度はここから推定しない。個別のモード指定は userland/lib/gfx/v2/context.c の gfx2_draw_mode(id) → sys/hal/gfx/v2/modeset.c の gfx2_mode_set。適用済みの設定は各 head の実モードを正とし、同じ装置の packed 再利用で既定値に戻さない。
- C の reuse_mode は packed なら現在値、planar なら sys/include/gfx_hal.h の gfx_mode_pick で行数から選ぶ。gfx_select_mode は gfx_mode_pick の結果を select_checked に渡し、検証と選択を共用する。

## 2　初回の分岐と結び直し

親の控えが完成した時点で、カード上の窓を空の主記憶の面に差し替える。確保できなければその窓はカードに残す。

C の enter_display から S の gfx2_session_start に入り、C の capture_parent で backend、legacy200（高さ由来）、hw_mode、各 head の mode_id・conn_mask・scan 参照、DRAW を持つ head の draw_pitch と色を 1 頁に保存する。packed・4 プレーンとも gfx2_draw_wait の後に layer を park する。CLIENT・DRAW の画素と dirty_queue は保存しない（[大きい画面の設計](BIGFB_DESIGN.md) §1）。保存失敗なら止めない。

v2/session.h の操作表の末尾に rebind(mode) を必須とし、C の session_ops に rebind_child を登録する。初回だけ capture 成功後に呼ぶ。0 は公開成功、1 は変更前の不一致で stop → start_child、負値は失敗。再入は start_child に直接進む。

C の inherit_draw が次の条件を一度に判定する。継承フラグも key の再照合も要らない。

- BUILTIN なら DISPLAY_FALLBACK_BACKEND、それ以外なら g_backend が行先。現装置と同じで reusable_format が真（gfx_format_desc が扱う PLANAR4・INDEX8）、reuse_mode が現モードと一致すること。標準 planar（200/400 行一致）と PowerMac の OF も含む。
- 有効な全 head に binding.alias があり、保留 flip がないこと。固定 CLIENT が INDEX8 なら各 head の mode_id を gfx2_mode_find で調べ、全て INDEX8 であること。DRAW 未取得、混在、単頭の直接色を含め、一つでも外れればセッション全体を stop → start に送る。固定面そのものが RGB565・XRGB8888 の親は従来どおり装置を止めて選び直し、子は既定で始める。

### 一致時の順序

1. appslot_gfx_access(0) → display_provider_raster_reset → gfx_reset_dirty → gfx_reinit_surface_roles(0,0) → v1_bridge_retire。ledger の貸出、GX の CLIENT・DISPLAY lock を交換前に取り消す。
2. palette_shadow_reset → gfx2_pal_reset16（v2/palette_state.c、16 以降は黒）→ g_backend->child_defaults()。旧モードの装置資源が有効なうちに一度だけ行い、planar の saved 採取に先行させる。
3. binding.alias のある全 head で現 mode_id を解決し、gfx2_binding_invalidate → gfx2_binding_release → gfx2_bind_draw。v2/draw_bind.c で旧 layer・SID・dirty を退役し native_release 一回で binding をゼロ化する。commit で再解放しない。通常の prepare・abort・commit と二重取得拒否は保つ。
4. gfx_reinit_surface_roles(1,0) 内で gfx_bind_client と v1_bridge_rebind を行い、別名の世代と scan_sid を更新して publish_display(appslot_gfx_owner())。CLIENT・DRAW の SID は新しくする。全 head のモード・接続・scan 実体は保つ。

stop_display・start_display、装置 init・enter、head detach、mode_apply、scan の交換、追加の palette_update や共通 present は行わない。子用の退避や親像のコピーも不要。

cirrus/cirrus_draw.c の bind_screen は private_vram が使用中なら NOSPC。解放後に同じ front + CIRRUS_DRAW_OFF を全消去して取り直す。ポインタでは新旧を区別できない。backing なしの wait は何もせず、fill/copy は同期するので待ちを足さない。GeForce も同じ順で VRAM backing を一時に 2 枚持たずに済む。

### 取消と失敗処理

- v2/v1_bridge.c の revoke_alias の別 PD への切替を共用する。結び直しと stop_display の両方で全 head の解放前に alias と通常 SID の lock を取り消す。alias は二重取消しない。layers のない現在・保留の通常 scan の直接 map も RO/RW とも対象。staging は転送せず map・staging を解放して IDLE にし、scan 参照と通常 SID を保つ。旧 unlock は INVAL、復帰後は再 lock できる。
- 停止時の取消失敗は retire の rc にまとめ、停止を再帰させない。結び直し時の KEEP・取消失敗、gfx_reinit_surface_roles の 1、child_defaults の失敗は IO。枠取得前なら旧枠は空で途中分は既存 cleanup、取得後なら新 binding だけが所有する。旧枠を局所的に結び直さない。
- 結び直しの負値（部分交換・公開失敗を含む）は stop_session_display 一回で回収し、通常の子開始失敗と同じく親を復元する。停止・復元失敗は S の console・drop。復元成功なら drop 後は終了通知だけを残す。C の enter_display の fresh 判定と I の失敗処理を保つ。

## 3　子の初期値

sys/include/gfx_hal.h の GfxBackend の layers の後に `int (*child_defaults)(void);` を置く。六つの表で必須、成功 0、失敗は負。KAPI と退避面は増やさない。各 backend の static 関数が装置へ一巡だけ書く。初回の部分描画では更新矩形外に各装置の初回値を保ち、余白・保護領域の境界を守る。

- PC/video/backend_pc98.c の pc98_child_defaults。PC/gfx_init.c の pc98_start_selected_mode と同じく bb の4面を各 GFX_BPL × gfx_current_height バイトだけゼロ。200行も面間隔は400行。sys/hal/gfx/palette.c の palette_init で既定16色を4bitで書く。gfx_clear_planar_pages(plane_bytes) で両ページの使用行をゼロにする。表示ページを替えず、PC/video/planar_mode.c の pc98_native_bind で front^1 に戻して flip を切る。ゼロの front から saved を作る。部分描画後も同一バイトの隣接ビットはゼロ。
- PC/video/backend_pegc.c の pegc_child_defaults。bb_base の pitch × height をゼロ。pegc_palette_init がシステム16色、6³色、灰24色を8bitで装置と gfx2_pal に書く。表示窓 P2V_IO(s_window_base) も同じ長さだけゼロにし、pegc_tvram_clear(0, PEGC_TEXT_ROWS_480) も共用する。
- cirrus/backend_cirrus.c の cirrus_child_defaults。CIRRUS_VIS_OFF、CIRRUS_CLIENT_OFF の順に wab_cirrus_fill（色 0）を同じ pitch・幅・高さで実行、失敗は IO。cirrus_palette_init の DAC 6bit（立方体は 0,12,25,38,50,63）と実効色の反映を再利用。
- trident/lifecycle.c が resources.c の regen 後にも client.bytes 全域をゼロにする。RAM 再利用も LFB 共有も消去。trident.h に int tri_clear_client(struct trident_device *d); を宣言。client_init の消去と RAM 時だけの全域 trident_present を一緒に抽出し、両経路から呼ぶ。成功は TRI_OK、失敗は既存の TRI エラーを返し、HAL 境界で IO にする。両配置とも表示はゼロ。
- trident/backend_trident.c の trident_child_defaults。上の消去後、lifecycle.c と同じ palette.c の tri_palette_load_default(&device) を一度実行。失敗なら IO。INDEX8 の16色・立方体・灰を DAC 6bit で作り、init の (v*255+31)/63 による shadow 公開ループを共用。
- geforce/backend_geforce.c の geforce_child_defaults。親退避後に固定 CLIENT をゼロにする。OS32_GEFORCE_MODULE では各 INDEX8 head の現在の front を色番号 0 で消し、全頭の完了後に geforce_palette_init で既定256色（16色×17・立方体・灰）を作る。旧画素に子の既定色を適用しない。モジュール外でも既定色を生成する。
- geforce/gf_v2_display.c の palette_write から RGB バイト列を有効な各 INDEX8 head に一度ずつ適用し pal と pal_set を更新する部分を共用化。gf_v2.h に int gf_v2_child_palette(const u8 *rgb); を宣言。initial_palette を256色分渡し、成功時 gf_v2_enter_palette で gfx2_pal を同期。失敗は IO。モジュール用参照は既存の OS32_GEFORCE_MODULE 内に置く。
- of_fb/backend_of_fb.c の of_fb_child_defaults。of_fb_enter_frame の直前に kmemset(fb.shadow, 0, fb.shadow_pitch * fb.height) を一度実行し、RAM の行末を含む CLIENT shadow を消す。of_fb_enter_frame をそのまま一度呼び、firmware RGB 256色、先頭16色の (v+8)/17、scan_index[i]=i、remapped=0 を再現。CLUT なしは共通初期値。同関数末尾の of_fb_reset_frame で external_scanout=0、origin=0、gfx_scroll_reset_origin()、saved 全域ゼロ、全域 transfer の順。保護行・OSRI 除外を守り、書ける表示面は index 0。以後の非整列部分描画で端の語の隣も saved の 0 から再現する。
- 新 DRAW は gfx2_bind_draw の既存のゼロ化を使う。GeForce の初回部分転送の外も index 0。両機種とも v1 の CLIENT から後で転送しても親の画素は再び現れない。

### 追記4　子へ渡す表示面の消去

2026-12-20 の決定「GeForce も消して揃える」を結び直しに適用する。直接色混在、未結合、保留中など従来の stop/start と親の enter には加えない。

1. sys/dev/video/geforce/backend_geforce.c の geforce_child_defaults はモジュール分岐の外で bb_base から bb_pitch × GF_HEIGHT バイトを kmemset 一回で消す。bb_pitch は GF_WIDTH と同じ640。head の数や front の寸法に依存しない。
2. 同ファイルの geforce_clear_fronts は gf_v2_disp から ctx と state を得る。GF4_HEADS のうち enabled の head が sys/hal/gfx/gfx_core.c の inherit_draw が結び直す DRAW を持つ head と一致する。各 head で display_deadline を取得し、現在の front に gf3_fill を一回、原点から幅×高さ、色 0、GF_GXCOPY、全プレーンで発行する。
3. sys/dev/video/geforce/accel_surface.c の gf3_surface_check が予約・範囲・形式を調べ、同ディレクトリの accel_fill.c の gf3_fill が fence を待つ。各行 y の off + y × pitch から width バイトだけを書く。行末、予約の前後、非表示面、無効 head 専用面、カーソル領域は保持する。モード、表示開始位置、pitch、結合を変えず、作業面確保や flip は行わない。
4. 全頭成功後に §3 の gf_v2_child_palette を一度だけ呼ぶ。表示情報欠落、期限取得・fill・完了待ち・色設定の失敗は OS32_ERR_IO、成功は 0。途中で失敗したら後続処理を打ち切り、子を公開せず、参照を保持して §2 の stop_session_display 一回を通す。sys/dev/video/geforce/gf_v2_life.c の gf_v2_stop と §4 の親復元に任せ、停止・復元失敗時は従来の console・drop に従う。
5. sys/dev/video/of_fb/backend_of_fb.c の of_fb_present の転送元は saved とは別の RAM である。§3 の消去は確保余りや物理面には及ばない。物理面には既存の reset・transfer だけで反映し、保護行と OSRI 除外を維持する。

## 4　停止・再入・親の復元

描く面が一度でもカードにあった場合、復元後の全面合成に続いて全窓のつなぎを外す。各アプリが次の poll で面を作り直し、全面を描き直す。

- C の stop_session_display は Trident・Cirrus・GeForce・PEGC の対応形式で stop_display による論理停止だけを行う。権限失効、v1 退役、started 解除、v2 stop、binding 解放、head 切離しを行い、key と物理出力を保つ。DISPLAY_FALLBACK_BACKEND（標準 planar・OF）と未対応形式は stop_for_switch と通常の選択を使う。
- S の gfx2_session_stop が子の leave の結果を記憶し、gfx_resume_parent は未停止なら止める。key 保持で gfx_started=0 になるのは交代中と leave から終了まで。起動準備は従来どおりで直後の BUILTIN 要求はない。
- C の begin_display は内部開始を保ち、再要求では mode と寸法を検証し同じ pref・mode なら早期成功 1。変更時は稼働中なら論理停止し、行先が異なる時だけ停止済みでも finish_switch（leave_on_switch なら leave、他は shutdown、次に key 解放）を一度通して選択する。途中で CUI は始めない。
- gfx_select_and_init_backend は停止中で現在の key が一致し only が無いか現 backend なら provider の再選択・probe を省き、reuse_mode と select_checked を通す。内部開始の選択・probe は保つ。gshell 終了・Start→CUI は gfx_core_shutdown.inc の shutdown_display、失敗時は stop_for_switch と既存の失効・通知を使う。
- C の restore_parent は保存 backend 限定で legacy200 を渡す。同じ装置なら start_display 前に parent_display の mode_hw（1 語）を modes から引き selected_mode に置く。別装置からの INDEX8 復元では probe 後、CLIENT 結合前に選んだ装置の表で保存 ID を引いて select_checked を通す。非 active の provisional にも適用し、見つからなければ復元失敗。直接色は従来の道を保つ。
- trident/backend_trident.c の init は active 時に close せず trident_sync_unbind → last_rc・failed_step・screen_ready をクリア → trident_backend_prepare。active で selected_mode があれば screen_init 前に tri_modes[hw_mode - 1] を device.mode.selected に置く。装置自身の ID に範囲検査は足さない。trident/lifecycle.c の trident_screen_init は非 active 時だけ TRI_STEP_SAVE で 98/VGA を保存。arm 判定・sync 再結合・色公開・失敗処理と通常終了の close を保つ。
- 親の backend・bb_size・adapter を照合し、packed は restore_packed_parent 内で保存 scan と各 head のモード・接続を戻す。色を戻し、元の寸法で DRAW を持っていた head を結び直す。dirty_queue を空にして unpark し、公開する。drop_parent で参照を返す。親には child_defaults を呼ばない。
- gshell の restore_screen は GX を再取得し、可視領域を更新する。composite_full はデスクトップ・枠・メニューの合成後に各窓の可視断片を copy_window で DRAW に写し、全面を 1 回 present する。その後に after_restore が世代の変わった結合を外す。写せない断片は他の窓の復帰を妨げず、従来の全面 Paint 要求で補う。復元失敗時は CUI へ戻る。
- GeForce は子開始時に親の head 1 を停止しない。親復帰時だけ restore_single を設定し、親に head 1 の scan がなく装置側で有効なら geforce/backend_geforce.c で dp_screen と cursor を非表示にして止める。待ち・再試行・失敗分岐は足さない。
- GeForce の子の通常面は現在・保留とも論理停止中も scan 参照を保ち、quarantine で子の資源回収を越す。親の両 head の適用完了時または子だけの head の停止時に残る参照を返して隔離を解く。装置変更や復元失敗で CUI に戻る時は物理停止の後に返す。

## 5　実装順と受入

1. 段1は host 試験だけを先に追加。GUI 安定後を起点に親→子→親の各境界を記録し、現行の不一致を装置別に残す。
   tests/support/fixtures/gfx2/gfx2_session_switch.c 約+100行、tests/gfx/gfx2_session_switch.py 約+25行、tests/registry.toml 約+25行。
   装置別の実装を別々にリンクし、必要な I/O 代替は同 fixture ディレクトリの gfx2_handoff_devices.c に集約（約+180行、host 限定）。
   ポート・MMIO・PCI 設定の読書きと VRAM マップをメモリで代替し、状態読出しは正常完了を返す。実際の stop・init、選択・退避・復元、scan 参照の着脱を通し、呼出順と回数、最終 CUI の復元値を記録する。装置全体の模擬が重い場合は Trident と GeForce の head 1 併用に絞り、残りは未確認と記す。
2. 段2で共通部と装置を変更し、段1の記録と照合する。見込みと違えば装置と呼出履歴を示して再判断する。結び直しの変更は次の順に一ファイルずつ進め、中間段は取り込み単位にしない。

- sys/include/gfx_hal.h → tools/hwdev_layout.json の GfxBackend inventory（名前順で blit と cursor_image の間に child_defaults）→ tools/gen_hwdev_contract.py で sys/dev/hwdev/generated/ の hwdev_contract.h・hwdev_layout.txt・契約 CRC 差分時の hwdev_imports.json を layout CRC・契約 CRC とともに再生成。追記3b の見積りは sizeof 184 → 188。全モジュールを同時再構築する。
- trident/trident.h → trident/lifecycle.c → geforce/gf_v2.h → geforce/gf_v2_display.c → §3 の backend 六つ。Cirrus・GeForce・Trident の各 *_module.c の関数ポインタ範囲検査にも child_defaults を加える。
- v2/v1_bridge.c → v2/session.h → v2/session.c → gfx_core.c。各試験は tests/support/fixtures/gfx2/ の同名 .c → 抽出・入力を変える tests/gfx/ の同名 .py → 最後に tests/registry.toml。

### 境界ごとの受入と独立変異

- gfx2_session_switch、gfx2_handoff_devices で親公開直後から§2 の条件を満たすの子公開まで stop_display/start_display、v2 stop/init、mode_apply、98 往復が各 0。旧経路に戻す変異と head 再適用を挿す変異を検出する。
- 子の新 DRAW・CLIENT SID、親の貸出失効、全 head の mode・接続・scan 実体不変を確認。結合省略、head 0 限定、貸出更新省略を各々検出。第 2 head の確保失敗でも親復帰・参照回収は一度。
- 子で画素・色を変え、親復帰後の各 DRAW の結合、色、空の dirty と部分 present 後の隣接画素を照合。gfx2_wm_resume は停止中の窓、重なる窓、メニューを初回 present で照合。§2 の条件を満たす外部同装置は親復帰まで 98 往復 0。
- tests/support/fixtures/gfx2/gfx2_handoff_devices.c の GF 累計は子開始 0/0、親復帰 stop/start 各 1、CUI で stop 計 2、98 へ 1 回。親単頭なら子追加 head を一度停止、双頭なら停止せず元の SID。skip・both・detach 変異を維持。
- gfx2_of_session、gfx2_pc98_bind、gfx2_planar_parent は同寸法と 200↔400 を分ける。判定を常時真にして別装置・別寸法で検出。gfx2_trident_draw は 1→6→再入6→親1 と直接色 CASE=2 を維持し形式判定削除を検出。
- 親が CLIENT・DISPLAY を貸出中のまま子が始まる → 結び直しが成功し親の貸出が失効する。子の開始時の色が既定。変異: (0)/(1) の呼び出しを消す、色を戻す処理を消す。
- gfx2_cirrus_draw は実 bind で親→子→再取得、旧 SID 拒否、同一アドレス全域ゼロ、使用中 NOSPC、解放後成功を確認。早期退役省略・旧 release 再実行・消去省略を個別変異。既存 occupied_bind、retain_slot を残す。同 ID で退役後・枠取得前に alias 確保を失敗させ、旧 release 一回、新 release ゼロ、枠が空で再取得可能と確認。
- gfx2_session_switch は第1 head 取得後の第2 head 確保失敗と公開失敗を別々に起こし、部分成功分の stop・解放各一回を検査。gfx2_handoff_devices は取得前と取得後の両失敗を session 経由で通し、親の色・結合・参照・park の復元一回を検査する。実 Cirrus に第2 head は仮定しない。
- gfx2_pc98_bind、gfx2_planar_parent、gfx2_pegc_draw、gfx2_cirrus_draw、gfx2_trident_draw、gfx2_gf_palette、gfx2_gf_display、gfx2_of_session で親の画素と色を汚し、子公開直前に§3の全バイト・境界番兵、装置と両 shadow、書込回数を照合。GF 双頭、Trident 両配置、OF 非標準 CLUT と remap を含む。消去反転、16色打切り、丸め変更、二重公開、OF 対応残留を独立に落とす。 各装置で初回公開時と非整列の小矩形更新後の内外を照合。planar の消去後回し、GF 表示消去の省略、GF と OF の CLIENT 消去の省略、OF の saved 消去・全域転送・原点復帰・external_scanout 解除の各省略を検出する。
- ledger 貸出中と GX の CLIENT・DISPLAY 各 lock 中に切り替え、取消の省略と交換後への移動を検出する。装置故障による待ち失敗・DAC 書込み失敗は注入しない。
- 受入と変異: 結び直しと従来の停止 (別のモード・別の装置の子、子が通常 scan を lock したまま親へ戻る) の両方で、RO/RW の lock 中の切替 → 旧 unlock が INVAL、map・staging が解放され IDLE、親へ戻った後に再 lock できる。変異: 各経路の取消を省く。
- 受入と変異: 単頭の直接色、混在の両向き (head 0 直接色・head 1 INDEX8 とその逆)、全頭 INDEX8 で stop/start の回数と親の復元。変異: 全 head を見ずに head 0 だけ見る。
- 受入と変異: 通常 scan で DRAW 無しの head (両向き)・保留中の flip がある時は従来の道 (stop/start が従来の回数) で親の scan が戻る。通常 scan の直接 map の lock 中の切替で map が外れ IDLE、旧 unlock INVAL、再 lock 可。変異: 条件の各項を外す、取消を省く。
- GeForce の受入: 通常の子の終了で単頭・双頭、回収中の面の生存、親の両 SID・寸法、最後の子の参照と隔離の解消。変異: 早く detach する、片方の head だけ保つ。
- Trident の受入: 両配置で CLIENT と DRAW に違う値を置き、復帰後の部分転送で矩形の外が変わらない事を確かめる。
- 別装置からの復元 の受入: 既定でない INDEX8 の親から builtin の子を起動し、戻りの初回 init の ID と寸法。変異: 既定の選択に戻す。
- GeForce の親単頭なら head 1 停止書込み 1 回、hold・有効・SID は 0。双頭なら停止 0、元の SID と寸法。いずれも経路変更 0、再 init 後の selected_mode と head 0 の scan の mode・幅・高さ・pitch・format を照合する。
- Trident は親 1（scan 両欄 0）→ 子 INDEX8 6 → 再入 6（256000）→ 親 1（307200）。寸法・色が一致し dirty は空、98 復帰 0。init の選択反映を消す変異を検出。親 RGB565 の TRI_PARENT_CASE=2 は従来の期待を保つ。
- 外部の一致時は親復帰まで finish・key 解放・provider 再選択 0。論理停止を stop_for_switch に戻す変異を検出。Trident は初回 save・enable 各 1、往復で close・再 arm・再 enable・再 save 各 0。Cirrus は glue 起動・リレー変化 0、init 内 probe は残す。PEGC は shutdown 0、タイミング設定中の表示停止と出力切替を区別する。OF は復帰時の shim_stop と保存記述子からの再 bind、shadow・sync 公開、世代・権限を確認する。

|受入条件|検出する変異（各行独立）|
|---|---|
|同じ外部装置の親の only 指定でも再 probe なし|再利用条件を !only に戻す|
|400→200→400 で親の bb_size・色が一致し dirty は空|mode 選択を legacy200 時だけにする|
|明示のモードを指定した子のモードが引き継ぎで変わらない（planar 200 行、packed は既定と異なる選択を再利用後も照合）|reuse_mode の packed 分岐で gfx_mode_pick(be, 0) を返す|
|子の後に GUI のモードと画面の大きさが元に戻る（親200→子400→親200、packed も交代前後の各 head の mode_id・幅・高さを照合）|C の restore_parent の image->legacy200 を 0 に固定する|
|外部→BUILTIN→外部で旧装置終了→key 解放→選択を各方向1回|停止済みなら finish_switch を省く|
|Trident の初回 enable は1、往復で追加0|active 時の close を戻す|
|Trident の往復で save 0、最終 CUI で初回の98/VGA 退避値を復元|trident/lifecycle.c の trident_screen_init の save の条件を外す|
|GeForce の head 1 に子の参照が残らず、保存済みの親の両 head が復元される|detach を head 0 に限る|
|明示 leave と終了で子停止は計1、最終 CUI で外部から98へ1回|記憶済みの停止結果を無視する|
|退役失敗で旧 key を解放、公開失敗で既存の後始末を通る|C の stop_display の退役失敗時の終了処理を削る|

### 追記4 の受入と変異

- tests/support/fixtures/gfx2/gfx2_handoff_devices.c で単頭・双頭の front に異なる値を置く。非ゼロ offset、幅を超える pitch、無効頭を含め、子取得時の全行と境界番兵、固定 bb 全域、mode・scan 不変、stop/start 増分 0 を照合する。gfx2_gf_display.c の M2MF を維持し、gfx2_gf_preflight.c と SURFACE2D・GDI の解釈を共用する。各矩形の宛先・寸法・色、消去後の各 LUT 一回、256色と両 shadow を確認する。消去省略・片頭・最終行漏れ・色変更・順序逆転・LUT 省略を個別に検出する。
- v2 で x=8 の一画素だけ更新し、左右と他頭は 0。v1 では親の bb の x=9 に 0x52 を置き、子は x=8 だけ変更し二画素を転送する。右隣は 0。隣への書込み、CLIENT 消去の省略を検出する。
- HANDOFF_CASE の 10・11 では親の両頭に別の画素を commit し、第1頭・第2頭の DRAW 取得で NOSPC を起こす。子の公開なし、stop/start 各一回、通常終了と同様に両頭の DRAW の結合と色・参照が戻り、dirty は空になる。片頭の DRAW の結合省略を検出する。raw・pending の 0x39 と混在時の停止回数も維持する。
- 同ディレクトリの gfx2_of_session.c で非標準 CLUT・remap 後の shadow 全域、隣を含む v1 転送、v2 非整列転送、保護行・OSRI、親の CLIENT と表示を照合する。shadow・saved の消去と転送の省略を検出する。

## 6　実施条件と既存の固定
- ビルド規則と出力　GNU11、製品のソース集合は不変。make all と make ARCH=ppc PLATFORM=powermac all で両 kernel・プログラム・起動像を作る。
- 検査の関門と所要（見積り）　host・変異15〜30分、両ビルドと変更入力の通常検査、src_owner・build_sources・include_layers・link_layers・ppc_common_compile で30〜60分。最終変更後に完走。週次は PM。
- pc98emu（PM、15〜30分）　停止中に候補を配備し Cirrus の一時 ini で起動。CUI→GUI→gxfull→終了→親で窓操作→CUI。停止後に一時設定を破棄。
  wab_relay の全変化と画面を保存。GUI 開始で0→1、gxfull 起動・終了とも変化0で1を維持、最後に1→0。履歴なしなら回数は未確認。Ra266 の Trident・GeForce は後日実機で確認。
- 基点と同条件で両 kernel の text＋rodata 差を記録（累計 +4 KiB 以内が目安）。各像の上限を守る。gh-s2f/RESULT.md の text＋rodata は PC-98 768323（段2前比 +1280）、PowerMac 1259652（+1644）バイト。累計4 KiB 目安の残りは2816、2452。追記3込みで各 +2 KiB 以内を見込む（装置処理共用、表は各4バイト増、外部モジュール別計上）。未測定。gh-s2/before-size.log と gh-s2f/size.log の両方に対して実測する。
- tests/support/fixtures/gfx2/gfx2_session_switch.c で論理停止と物理終了を別計数し、別装置の順序、SID・grant・失敗注入を維持。tests/registry.toml の restore_preference・early_release・unpark・退役・rollback・builtin_leak・stop の置換と失敗理由、gfx2_trident_route の was_active と初回 enable、tri_initial_colors の256色公開を保つ。
- tests/gfx/ の gfx2_session_switch.py・gfx2_session_exit.py・gfx2_planar_parent.py・gfx2_gf_heat.py の抽出範囲、gfx2_r1_retired.py の include、gfx_provider_boundary.py のリンク、fixture の gfx2_exec_exit.c・gfx2_planar_parent.c の操作表順を照合する。
- gfx2_session_exit・gfx2_session_handoff・gfx2_packed_core・gfx2_gf_display・gfx2_layer_module_inputs と lint を回帰確認。os32-touched-checks で登録を引き直す。実装後は fixture・抽出スクリプト・生成差分を含む最終変更一覧から間接入力も含めて登録を再抽出し、全該当 ID と各変異の対象・old の一致数を照合する。共用化で移動・重複した置換元は関数の前後を含め一意に直し、元の検出目的を保つ。通常構成で全件完走し、変更検査は --mutate で各変異が所定の理由で落ちること。週次専用分は PM に一覧を渡す。

### 追記4 の検査と実機受入

- tests/registry.toml の gfx2_handoff_devices・gfx2_of_session・gfx2_of_pixels・gfx2_gf_display・gfx2_transfer_edges を変異付きで確認する。tests/gfx/gfx2_handoff_devices.py の抽出と単頭・双頭の構成を保ち、gfx2_child_gf_clear は消去省略を検出する。既存の twice・lut、貸出・取消・再利用条件・停止順、OF の transfer・saved・origin・reset の固定を保つ。
- gfx2_gf_transfer・gfx2_gf_display・gfx2_gf_route・gfx2_gf_palette、gfx2_transfer_edges・gfx2_video_caps の両機種、gfx2_of_pixels・gfx2_video_alloc・gfx2_endpoint_restore・gfx2_sdk_golden・gfx2_video_sdk の該当構成と §6 の回帰検査を行う。週次専用の gfx2_gf_scan・kdebug_display・gfx2_gf_preflight は PC-98 の通常・変異行を PM に渡す。両 kernel と build/out/geforce/geforce.elf の text＋rodata は基点比で各 +1 KiB 未満を見込む。常設画素バッファは増やさない。
- PowerMac の OF で GUI から部分だけ描く子を起動し、保護行以外の未描画部が色番号 0 相当となることを確認する。終了後は親の色・窓が戻り、移動で再描画できることを確かめる。
- Ra266 では GeForce の実寸・形式・モードを記録し、窓と背景模様を置く。GUI から hello_gfx と gxfull を個別に起動し、起動前・初回描画後・終了後を撮影する。帯や矩形の外から旧背景・窓・タスクバーが消え、既定色 0 相当となり、モードは変わらない。番号は host の全バイト比較で裏付ける。各終了後に親の色・窓と移動時の再描画を確認する。

## 送り項目

- GeForce で gxfull の矩形が桃色に見える原因の切り分けと、hello_gfx が640×400しか描かない件は別件。

- Trident の LFB 共有時も親の画素の書き戻しは廃止した。

## 経緯

以下はすべて 2026-12-20 の決定。

- 追記1 — 親の hw_mode と Trident の選択を復元し、GeForce の子だけの head 1 は親復帰時に止める。稼働中の一律停止は採らない。
- 追記2 — fallback の停止を従来どおりとし、子を要求か既定で始める案を取り消して親モード継承に変更。直接色は段2の対象から外した。
- 追記3 — 一致時は fallback も含め子の再初期化を結び直しに変更。子への image 渡しと head 再適用、任意の rebind、key 再照合、色初期化の省略を取り消した。
- 追記3b — 装置別の初期値を確定。固定枠だけの先行解放を全結合 head に広げ、専用の lock 取消関数、planar の追加処理、inventory の末尾追加、検査 ID の全列挙を取り消した。
- gh-s2h — 通常 scan の DIRECT lock を旧 layer 解放前に取り消すと決めた。
- gh-s2i — 従来の停止でも取消が欠けていたため、結び直しと停止の両方に適用した。
- gh-s2j — 固定 CLIENT だけでの形式判定を改め、全 head の直接色を調べると決めた。
- gh-s2k — DRAW 未取得・保留 flip は結び直しから除き、直接 map も取消対象とし、role 更新の 1 を IO とした。
- gh-s2-fix1 — 回収前の一律 detach を取り消し、GeForce の隔離解除時点、Trident 共有時の復元順、別装置からの probe 後のモード再選択を確定した。
- 追記4 — GF の表示と固定 CLIENT、OF の CLIENT を保持する案を撤回。行別の RAM 消去、対象なしの追加分岐、故障注入、fence 完了記録、offset・pitch・二重適用の追加変異を取り消した。
