# 描画ライブラリ詳細設計の境目の表 — v4 (確定)、2026-12-05、書き手 astra

> 出所: gfx-lib2 の SHARED.md（2026-12-05、fable reviewer 全体承認、P1 0件）。
> 状態: **現行 (2026-12-06)** — 2026-12-05 の版が fable reviewer の全体承認版。段の状態は TASK_GFX_LIB2 に記録する。 2026-12-06 にユーザー指示でシングルタスクの棚卸しをして本文を書き換えた（末尾の節）。承認と確定は 2026-12-05 の版に対する物。この版は sol のレビュー r1〜r4（要修正）の直しと 2026-12-06 のユーザー決定 3 件を反映した所で、確定は再レビューの後。

段0は [公開 ABI・内部の表・不変条件](GFX_LIB2_DESIGN.md)。D1〜D8 の確定版は段0冒頭の対応表を参照。R は原稿のレビューを表す。D2 は r4（レビューは r3）、他は設計・レビューとも r5。参照先は確定版の節と境目の行 ID。方向は DIRECTION.d1478.md。実コードは main 3e9748338。V は sys/hal/gfx/v2、G は sys/dev/video/geforce、E は sys/kern/exec、MM は sys/kern/mm、SDK は sdk/include/os32/os32_gfx2.h。新設口に添えた実コードは接続先を示す。
「持主採用」は、段0だけでは二つの版を選べず、実体を持つ詳細の版で決めた行。方向で指定された訂正と一致する版がある場合も、二つの詳細の選択にこの基準を使った行は数える。各行の利用欄は持ち主以外を示す。

## 内部の共有署名

|行|持ち主|使う詳細|中身|根拠・採らなかった記述|
|---|---|---|---|---|
|S-I-1|4（4b）|4・5|Frame の解決は D4 の video_plan_input(a, ag, caller, frame, out) の 1 口。全 plane の形・世代（STALE）・本人（別の持ち主は BUSY）・lock 中（BUSY）を入口で 1 回見る。UPLOAD の入力が、宛先と同じ backing の lock の map と重なれば INVAL。video_hold、access の R/W、hold 同士の排他、own_holds は持たない。口は同期で、呼出しをまたいで残るのは発行済みの fence と scan の参照だけ。|[詳細4](GFX_LIB2_D4_DESIGN.md) §2、[詳細6](GFX_LIB2_D6_DESIGN.md) §2。sys/hal/gfx/v2/lock.c（gfx2_cpu_visible）、sys/hal/gfx/v2/surface.c（gfx2_scan_ref_get）。|
|S-I-2|4（4b）|3・4・5|待ちは既存の gfx2_cpu_begin(s, access, dl)。書込みは last_write と last_read、読取りは last_write を待つ。待ち専用口、resolve の callback、待ちの後の再照合、gfx2_fence_record は持たない。MPEG のソフト復元は本人の gfx2_lock の待ちを使う。|[詳細4](GFX_LIB2_D4_DESIGN.md) §2、[詳細6](GFX_LIB2_D6_DESIGN.md) §2。sys/hal/gfx/v2/fence.c（gfx2_fence_done・gfx2_cpu_begin）。|
|S-I-3|4|3・4・5|待ちの故障は当回 IO で書込み0。adapter は既存の gfx2_adapter_lost で LOST になり、以後は IO か STALE。消費側への stop_lost の通知と video_frame_lost は持たない。|[詳細4](GFX_LIB2_D4_DESIGN.md) §2、[詳細6](GFX_LIB2_D6_DESIGN.md) §2。sys/hal/gfx/v2/fence.c（gfx2_adapter_lost・gfx2_fence_wait_k）。|
|S-I-4|4（4b 動画 snapshot の実体）|5・6|`int video_snapshot(W a,W ag,const struct caller_access *caller,const Frame *f,W layer_owner,struct video_read_view *out)` と `int video_drop_snapshot(struct video_read_view *v)`。layer_owner のページを取り、全行を写して返す（不足は NOSPC）。drop は同じ pfn/n を 1 回返すだけ。pin・返却待ち・再試行は持たない。snapshot の後は元の面に何も保持しない。|[詳細4](GFX_LIB2_D4_DESIGN.md) §2、[詳細5](GFX_LIB2_D5_DESIGN.md) §2.1。sys/kern/mm/pgalloc_owner.inc（pgalloc_free_n_owner）。|
|S-I-5|7（K0 dispatcher、8 が thunk を結線）|3・4・5・6・8|gfx2_extended の担当型は int (const struct gfx2_ext_caller *,struct gfx2_adapter *,const GFX2_ExtHeader *cmd)。入口が header 8B を受け、担当は code・正長を照合して正長を 1 回写す（copy_caller_bytes）。写せない・bytes 不一致は待ち・発行の前に INVAL。gfx2_ext_caps の担当型は int (const struct gfx2_ext_caller *,struct gfx2_adapter *,W code,GFX2_ExtCaps *tmp)、成功時だけ16Bを out へ。入力を読んだ回数は数えない（呼出しの間アプリは走らず、値は変わらない）。今の extended.h の gfx2_ext_command は 4 引数なので、最初に担当を結ぶ段（詳細3 の C）が 3 引数に直し、gfx2_ext_copy を外す。|[詳細7](GFX_LIB2_D7_DESIGN.md) §2.1・§4、[詳細3](GFX_LIB2_D3_DESIGN.md) §2.2。sys/include/redir_access.h（copy_caller_bytes）、sys/hal/gfx/v2/extended.c。|
|S-I-6|5（走査面の判定）|2・3|layer_raw_busy が DRAW 結合中の走査面を識別。lock と gfx2_plan_surface で BUSY。SHADOW の RAM alias は除外。raw present は head の結合で判定。|
|S-I-7|4（4b の V/video.h）|5・6|consumer の登録の表は持たない。利用者は VIDEO_LAYER の 1 つで、owner の終了は gfx2_owner_release が詳細5 の layer の停止口を直に 1 回呼ぶ（宣言は詳細5）。MPEG のソフト復元は kernel に状態を持たない。|[詳細4](GFX_LIB2_D4_DESIGN.md) §2、[詳細5](GFX_LIB2_D5_DESIGN.md) §2.2、[詳細6](GFX_LIB2_D6_DESIGN.md) §4。sys/hal/gfx/v2/owner_release.c（gfx2_owner_release）。|

## 拡張番号と gfx2_extended の長さ

|行|持ち主|使う詳細|中身（header 込み、現役・有効世代）|根拠・採らなかった記述|
|---|---|---|---|---|
|S-L-0|7（K0）|3・4・5・6・8|1〜7 の payload が未定の段だけ8B→NOSYS。他の長さは INVAL。型を公開した段から各行の正長だけを受ける。実行未登録なら正長→NOSYS、誤長（8B を含む）→INVAL。gfx2_extended の未知番号・gfx2_ext_caps 専用細分は INVAL。|段0 A 節、[詳細7](GFX_LIB2_D7_DESIGN.md) §2.1・§4。[詳細7](GFX_LIB2_D7_DESIGN.md) §4 の「K0 の仮枝」は未実行の意味に限る。sdk/include/os32/os32_gfx2.h（GFX2_SurfaceDesc・gfx2_fence_query）。|
|S-L-1|3|7・8|1 MASKED_ROP、92B。詳細3 C で同期実行。|[詳細3](GFX_LIB2_D3_DESIGN.md) §2.2、[詳細7](GFX_LIB2_D7_DESIGN.md) §4。sdk/include/os32/os32_gfx2.h（GFX2_Op）。|
|S-L-2|3|7・8|2 COMPOSITE、68B。詳細3 C で同期実行。|[詳細3](GFX_LIB2_D3_DESIGN.md) §2.2、[詳細7](GFX_LIB2_D7_DESIGN.md) §4。sdk/include/os32/os32_gfx2.h（GFX2_Op）。|
|S-L-3|4|6・7・8|3 VIDEO_UPLOAD、4a の Upload=96B、4c で実行。残部88B。|[詳細4](GFX_LIB2_D4_DESIGN.md) §2・§4、[詳細7](GFX_LIB2_D7_DESIGN.md) §4。sdk/include/os32/os32_gfx2.h（gfx2_check_op・gfx2_submit）。|
|S-L-4|5|4・7・8|4 OVERLAY_SET、5a の SET=88B、残部80B。5a の実gfx2_extendedは正長で check=0/1 とも NOSYS。5c で実行・実面 how。|段0 A 節、[詳細5](GFX_LIB2_D5_DESIGN.md) §4、[詳細7](GFX_LIB2_D7_DESIGN.md) §4。[詳細5](GFX_LIB2_D5_DESIGN.md) §5 の8B→NOSYS・88B→INVAL を退ける。sdk/include/os32/os32_gfx2.h（gfx2_check_op・gfx2_submit）。|
|S-L-5|5|4・7・8|5 OVERLAY_OFF、5a の OFF=16B、残部8B。5a は正長で check=0/1 とも NOSYS。5c で実行・実面 how。|段0 A 節、[詳細5](GFX_LIB2_D5_DESIGN.md) §4、[詳細7](GFX_LIB2_D7_DESIGN.md) §4。[詳細5](GFX_LIB2_D5_DESIGN.md) §5 の8B→NOSYS・16B→INVAL を退ける。sdk/include/os32/os32_gfx2.h（gfx2_check_op・gfx2_submit）。|
|S-L-6|6|4・7・8|単独の 6 は INVAL。MPEG は束の中だけで使い、能力は基本 6 だけ。|[GFX3D_RECORDS §6](GFX3D_RECORDS.md#6-mpeg-6)|
|S-L-7|4|5・6・7・8|7 VIDEO_BLIT、4a の Blit=148B、残部140B。4d で CONVERT/BLIT の実行。|[詳細4](GFX_LIB2_D4_DESIGN.md) §2・§4、[詳細7](GFX_LIB2_D7_DESIGN.md) §4。sdk/include/os32/os32_gfx2.h（gfx2_check_op・gfx2_submit）。|
|S-L-8|7|3・8|8 TILED_SURFACE は照会専用。gfx2_extended は長さによらず INVAL。gfx2_ext_caps は実行時の texture 能力（35）と独立。|段0 A 節、[詳細7](GFX_LIB2_D7_DESIGN.md) §1.2・§2.1、[詳細3](GFX_LIB2_D3_DESIGN.md) §2.2。sys/platform/pc98/gfx_selector.c（g_backend_list・display_provider_for）。|
|S-L-32|7|3・8|32 3D_DRAW。K0 の予約実行は8Bだけ NOSYS、誤長 INVAL。実行枝の追加なし。|段0 A 節、[詳細7](GFX_LIB2_D7_DESIGN.md) §1.1・§2.1、[詳細3](GFX_LIB2_D3_DESIGN.md) §2.2。sys/platform/pc98/gfx_selector.c（g_backend_list・display_provider_for）。|
|S-L-33|7|3・8|33 3D_RASTER。K0 の予約実行は8Bだけ NOSYS、誤長 INVAL。実行枝の追加なし。|段0 A 節、[詳細7](GFX_LIB2_D7_DESIGN.md) §1.1・§2.1、[詳細3](GFX_LIB2_D3_DESIGN.md) §2.2。sys/platform/pc98/gfx_selector.c（g_backend_list・display_provider_for）。|
|S-L-34|7|3・8|34 3D_VERTEX。K0 の予約実行は8Bだけ NOSYS、誤長 INVAL。実行枝の追加なし。|段0 A 節、[詳細7](GFX_LIB2_D7_DESIGN.md) §1.1・§2.1、[詳細3](GFX_LIB2_D3_DESIGN.md) §2.2。sys/platform/pc98/gfx_selector.c（g_backend_list・display_provider_for）。|
|S-L-35|7|3・8|35 3D_TEXTURE。K0 の予約実行は8Bだけ NOSYS、誤長 INVAL。実行枝の追加なし。|段0 A 節、[詳細7](GFX_LIB2_D7_DESIGN.md) §1.1・§2.1、[詳細3](GFX_LIB2_D3_DESIGN.md) §2.2。sys/platform/pc98/gfx_selector.c（g_backend_list・display_provider_for）。|
|S-L-36|7|3・8|36 3D_PROGRAM。K0 の予約実行は8Bだけ NOSYS、誤長 INVAL。実行枝の追加なし。|段0 A 節、[詳細7](GFX_LIB2_D7_DESIGN.md) §1.1・§2.1、[詳細3](GFX_LIB2_D3_DESIGN.md) §2.2。sys/platform/pc98/gfx_selector.c（g_backend_list・display_provider_for）。|
|S-L-37|7|3・8|37 3D_CONSTANT。K0 の予約実行は8Bだけ NOSYS、誤長 INVAL。実行枝の追加なし。|段0 A 節、[詳細7](GFX_LIB2_D7_DESIGN.md) §1.1・§2.1、[詳細3](GFX_LIB2_D3_DESIGN.md) §2.2。sys/platform/pc98/gfx_selector.c（g_backend_list・display_provider_for）。|
|S-L-38|7|3・8|38 3D_TARGET。K0 の予約実行は8Bだけ NOSYS、誤長 INVAL。実行枝の追加なし。|段0 A 節、[詳細7](GFX_LIB2_D7_DESIGN.md) §1.1・§2.1、[詳細3](GFX_LIB2_D3_DESIGN.md) §2.2。sys/platform/pc98/gfx_selector.c（g_backend_list・display_provider_for）。|
|S-L-39|7|3・8|39 3D_CLEAR。K0 の予約実行は8Bだけ NOSYS、誤長 INVAL。実行枝の追加なし。|段0 A 節、[詳細7](GFX_LIB2_D7_DESIGN.md) §1.1・§2.1、[詳細3](GFX_LIB2_D3_DESIGN.md) §2.2。sys/platform/pc98/gfx_selector.c（g_backend_list・display_provider_for）。|
|S-L-40|7|3・8|40 3D_DEPTH_STENCIL。K0 の予約実行は8Bだけ NOSYS、誤長 INVAL。実行枝の追加なし。|段0 A 節、[詳細7](GFX_LIB2_D7_DESIGN.md) §1.1・§2.1、[詳細3](GFX_LIB2_D3_DESIGN.md) §2.2。sys/platform/pc98/gfx_selector.c（g_backend_list・display_provider_for）。|
|S-L-41|7|3・8|41 3D_BLEND。K0 の予約実行は8Bだけ NOSYS、誤長 INVAL。実行枝の追加なし。|段0 A 節、[詳細7](GFX_LIB2_D7_DESIGN.md) §1.1・§2.1、[詳細3](GFX_LIB2_D3_DESIGN.md) §2.2。sys/platform/pc98/gfx_selector.c（g_backend_list・display_provider_for）。|
|S-L-42|7|3・8|42 3D_QUERY。K0 の予約実行は8Bだけ NOSYS、誤長 INVAL。実行枝の追加なし。|段0 A 節、[詳細7](GFX_LIB2_D7_DESIGN.md) §1.1・§2.1、[詳細3](GFX_LIB2_D3_DESIGN.md) §2.2。sys/platform/pc98/gfx_selector.c（g_backend_list・display_provider_for）。|

## 所有の組の走査と終了

|行|持ち主|使う詳細|中身|根拠・採らなかった記述|
|---|---|---|---|---|
|S-O-1|5|4・6・8|VIDEO_LAYER の組は head ごとの現行 1 つと、全画面の子へ譲っている間に親 session が保管する 1 つ。候補・隔離済みの組は持たない。組は SET を呼んだ owner を 1 欄持つ（overlay_state の owner）。owner の終了は、この欄が一致する組を、HW 層の stop→予約の release→snapshot の drop の順で 1 回片付ける。面の owner や snapshot の alloc_owner では引かない。stop の失敗は装置の故障で adapter は LOST。その時は release を呼ばず装置の予約を残し、CPU だけが読む snapshot は drop する。LOST の adapter の組は layer_io を呼ばず drop だけ行う。MPEG のソフト復元は kernel に組を持たない。|[詳細5](GFX_LIB2_D5_DESIGN.md) §2.1・§2.2、[詳細4](GFX_LIB2_D4_DESIGN.md) §2、[詳細6](GFX_LIB2_D6_DESIGN.md) §4。sys/hal/gfx/v2/owner_release.c（gfx2_owner_release）。|
|S-O-2|8|1・2・4・5・6|全出口で gfx_exit_stop→発行済みの命令を既存の fence 待ちで待つ→map・staging・AS の回収 の順。park した子を別の AS の PD の上で kill する時は、id と AS を控え、master PD の最初の入口（通常 finish の master 切替後、CPL0 親への exec_restore_context の master 選択後）で通常の退出を 1 回行う。受付の閉鎖の状態と、退出記録への held の移管は持たない。|[詳細8](GFX_LIB2_D8_DESIGN.md) §2.2。sys/kern/exec/exec_finish.inc（exec_restore_context・exec_finish）、sys/kern/exec/exec_schedule.inc（exec_kill_one）、sys/hal/gfx/v2/session.h（gfx_exit_stop）。|
|S-O-3|8|1・2・4・5|unmap の失敗に回復の経路を持たない。IO を返し、その面・PFN・AS を解放せずに残す。残す印は実装済みの held_as と GFX2_SF_KEEP で、印の付いた面の free・再 map・再利用と、その AS の解放を止める（停止を確認していない backing を次のアプリに渡さないため）。stop の IO と fence の期限切れは装置の故障で、adapter は LOST になる。本人による再解除、master の入口でのやり直し、失敗の数えは持たない。全画面の子は既存の stop を使う。窓だけの子は当人の面に発行済みの命令を既存の fence 待ち（gfx2_surf_quiesce）で待ち、終われば親の scan/grant を保ったまま回収する（PM 決定 2026-12-05）。|[詳細8](GFX_LIB2_D8_DESIGN.md) §2.2。sys/hal/gfx/v2/owner_release.c（gfx2_owner_release・retain_surface）、sys/hal/gfx/v2/lock.c（gfx2_unmap・gfx2_lock_revoke）、sys/hal/gfx/v2/fence.c（gfx2_adapter_lost・gfx2_surf_quiesce）。|
|S-O-4|8（session）、1・2（提供者の予約）|5|親の退避と復帰は K0b の session（gfx2_session_ops の capture・stop・start・restore・drop・console）が持つ。像の持ち主は session の 1 か所で、子の mode_set では動かない。binding を持たない親（raw。今の WM）は実装済みの capture_parent・restore_parent（確定画素・CLIENT・dirty_queue・色・mode・DP/WP・原点）。binding を持つ親（DRAW を取った WM）は同じ 2 関数に足す。head 0 の 4面の親は K1c、下の head ごとの退避と復帰（packed）は K1b-核（詳細2 §4。K1c の間の packed は native 表が無く、binding を持つ親にならない）。WM は子に譲る直前に自分の描画を全部確定する（ユーザー決定 2026-12-06「譲る前に全部確定」。確定に失敗したら子を起動しない、詳細8 §2.2）。保持する像は DRAW の 1 枚。capture は enabled の head ごとに mode_id・conn_mask と scan の種類（通常の面（GF の V、of_fb の S）はその面の参照、固定と home は sid を保存しない、scan の面が無い head は面なし）、binding を持つ head の DRAW の像（rows(read)）を写し、色 256 件（実効の表）は adapter に 1 つを 1 回だけ写す（これは packed の規則で K1b-核から。標準4面の親は今の capture_parent の 16 色の保存を使い、論理色 16〜255 は親の再起動の gfx_init_mode（gfx2_pal_reset16）で 0 になる。詳細1 §2.1）。lease 前の元色と有効な lease は WM が持つ。確定画素は読まない。色の表は adapter に 1 つで、head を選んで色を戻す口は持たない（詳細2 §2.6）。restore は start→head ごとに、保存と違えば mode（通常の面は保存した面、固定と home は復帰の時の今の alias、面なしの head は呼ばない。packed の binding の親の bb_size の照合と CLIENT の写しはこの後、詳細2 §2.1）→全 head の mode の後に、保存した色を adapter に 1 回適用（grant の公開の前なので、公開の門を通さず HAL の内部の適用の関数で当てる。grant の確かめは HAL の公開の入口が持ち、提供者の適用の口は見ない。詳細2 §2.1・§2.6）→binding を持っていた head は bind・DRAW の像の書戻し・全面の dirty の印・全面の present→全部の後に grant の公開。binding を持つ head に raw の present で出した画素は退避しない。bind する時点は 3 つ（screen_surface(DRAW) の最初の呼出し、binding を持つ head の公開 mode_set、binding を持っていた親の復帰の grant の前）で、enter は bind しない。bind は DRAW を 0 で始め、front に触らない。画面は owner の最初の present まで前のまま（ユーザー決定 2026-12-06「最初の present まで残す」）。binding を持つ head の公開 mode_set は、物理を変える前に、map・lock・flip の pending の確認（BUSY）と dirty・alias の枠・新 DRAW の確保（NOSPC）を済ませる。専有4面は bind_screen が確保の後に物理を切り替え、packed は bind_screen（確保だけ）の後に提供者の mode_set を呼ぶ。どちらも確保の失敗は物理を変える前の NOSPC で、表示だけ新 mode になって DRAW が無い結果は無い。提供者の mode_set の負 rc は、INVAL・NOSYS・BUSY・NOSPC が切替の前の拒否、それ以外は装置の故障で LOST。結果ごとの候補の扱いは詳細2 §2.5 の表。binding の解放は失効（sid・dirty）と返却（ctx と backing）の 2 手で、stop_display・CUI の leave の gfx_shutdown・部品の解除・再 bind・2 回目の enter の start_display の 5 か所から呼ぶ（再 bind のほかは adapter の全 head が対象、詳細2 §2.1）。失効は sid・dirty を必ず片付ける。DRAW の lock は READONLY も含めて NOSYS なので、解く map は無い。返却は装置の停止を確かめた後だけで、LOST_HELD の間は ctx と backing を残して IO（公開した binding の ctx の規則。packed の mode_set が負を返した時の公開前の新 ctx は、state に依らずその場で返す。詳細2 §4 の決定④）。部品の解除も同じで、その時は detach を拒否して text を保つ。CUI の leave は解放の IO も返す（失効の前に、どれかの head に binding があった時だけ。binding の無い leave の戻りは今のまま）。CUI の leave の返却は、既存の v2 の停止の判定が元の adapter に済んだ後の 1 点で、98 へ切り替わった後も元の adapter の state で決める（詳細1・詳細2 §2.1 の (2)）。専有4面は、初めての bind で v1 の DISPLAY の lease が残っていれば BUSY、専有の間はその取得口を閉じる（詳細1 §2.1）。WM は空の DRAW を得た時（起動の時と自分の mode_set の後）に全面を塗って合成し、親の復帰では戻された DRAW を引き継ぐので、譲る時の DRAW は WM の全面を持つ（詳細8 §2.2）。親の復帰の中の失敗は、作った binding を返してから IO で既存の console の枝。切替は 1 回の呼出しの中で終わるので、予約の tx・仮切替の状態・切替用の期限・旧表示への巻戻しは持たない。|[詳細1](GFX_LIB2_D1_DESIGN.md) §2.1、[詳細2](GFX_LIB2_D2_DESIGN.md) §2.1・§2.5、[詳細8](GFX_LIB2_D8_DESIGN.md) §2.2・§2.3。sys/hal/gfx/v2/session.h（gfx2_session_ops）、sys/hal/gfx/gfx_core.c（capture_parent・restore_parent・publish_display）。|

## 段ごとの登録

|行|持ち主|使う詳細|中身|根拠・採らなかった記述|
|---|---|---|---|---|
|S-R-1|7|3・4・5・6・8|K0 のgfx2_extended/gfx2_ext_caps は未登録 INVAL→gen 不一致 STALE→LOST/LOST_HELD IO→非 ACTIVE NOSYS の順。基本1〜7 のgfx2_ext_capsは仮の全欄0、細分未登録は INVAL。8 と32〜42 は K0 仮照会から D7a で provider の物理根拠へ接続。確認済み GF は各 (1,0,0,0)、他は全0。gfx2_extended/gfx2_ext_caps の実 dispatcher は K0a の adapter_status が確かめ済みで、D7b は製品の表の行の hw を照合する。予約実行は資源・queue・fence を変えない。gfx2_check_actual/check_actual と submit は同じ実面 planner を呼ぶ（K1c の間は既存の submit.c の 1 命令の検査、詳細1 §2.2）。gfx2_check_actual の入口は gfx2_extended/gfx2_ext_caps と同じ既存の確かめ（sys/hal/gfx/v2/extended.c の adapter_status）で、未登録 INVAL→gen 不一致 STALE→LOST/LOST_HELD IO→非 ACTIVE NOSYS の順（今の gfx2_extended/gfx2_ext_caps は呼び手の取得の失敗の INVAL が adapter_status より先。gfx2_check_actual は adapter_status の後に gfx2_caller_get。取得が失敗するのは USER でも WM でもない呼び手だけなので、順の違いは見えない）。submit の入口は今のまま（番号の不正 INVAL→非 ACTIVE NOSYS→旧世代 STALE、詳細3 §2.3）。どちらもその後に S-C-1 の本人/AS 検査→適合判定。正当な不適合はgfx2_check_actualで成功/how=NOSUPPORT、submit で副作用前 NOSYS。|[詳細7](GFX_LIB2_D7_DESIGN.md) §1.2・§2.1・§4、段0 A 節。sys/hal/gfx/v2/backend_reg.c（gfx2_adapter_activate）、sys/hal/gfx/v2/submit.c（gfx2_submit）。|
|S-R-2|4|5・6・7・8|4b でgfx2_ext_caps の基本3/7 と op=1〜3 の有効細分（補正付き BLIT 込み）を公開し物理 hw を返す。未実装組は now_hw/now_sw/exact=0。4c はgfx2_extended UPLOAD とその組の now/exact、4d はgfx2_extended CONVERT/BLIT とその組の now/exact を各々一緒に結ぶ。基本値は段ごとの登録組から集計。D7 dispatcher のgfx2_ext_caps専用基式は B(op,F,k)=0x10000+(op<<8)+(F<<4)+k。F=1..5 それぞれ (op,k)=(1,0),(2,0),(3,1),(3,2),(3,3)。補正ありは op=2,3 の有効組だけ B+0x1000。S-R-3〜4 と合わせ登録段の有効値に完全一致しない細分は INVAL。物理 hw は S-R-5 の video_hw の query から取り、表が無ければ0。|方向の決定（S-R-2）、[詳細7](GFX_LIB2_D7_DESIGN.md) §4、[詳細4](GFX_LIB2_D4_DESIGN.md) §2・§4 の4c/d まで照会を待つ記述を退ける。sys/hal/gfx/v2/backend_reg.c（gfx2_adapter_register）。|
|S-R-3|5|4・7・8|初期は予約で、SET/OFF の実行は NOSYS、基本gfx2_ext_capsは全0、op=4 細分は INVAL・out 不変。5c が実 SET/OFF と基本・op=4 の15組の照会を同じ初期化で結ぶ。consumer の登録と has_holds は持たない（S-I-7）。5e の装置適合は実装の揃った組だけに反映。番号は S-R-2 の B(4,F,k)、F=1..5、k=1..3 の15値だけ。補正加算なし。基本4は各欄の OR、5は停止の存在照会。|[詳細5](GFX_LIB2_D5_DESIGN.md) §4・§5、[詳細4](GFX_LIB2_D4_DESIGN.md) §2、[詳細7](GFX_LIB2_D7_DESIGN.md) §4。sys/hal/gfx/v2/backend_reg.c（be_check・CHECK_HOOK）。|
|S-R-4|6|4・7・8|単独の 6 は INVAL。MPEG は束の中だけで使い、能力は基本 6 だけ。|[GFX3D_RECORDS §6](GFX3D_RECORDS.md#6-mpeg-6)|
|S-R-5|2（既存 GfxBackend の末尾の欄）|1・4・5・6|提供者が kernel に渡す表は、組込（4面・PEGC・of_fb）も部品（Cirrus・Trident・GF の module）も、既存の GfxBackend（sys/include/gfx_hal.h）の末尾に欄を足して渡す。K1c で const struct native_ops *native_ops、void *native_provider、void (*native_release)(void *ctx)。4b で const struct gfx2_video_hw_ops *video_hw と W video_pci_id。5b で const struct layer_io *layers（HW の層が無ければ NULL で SW）。持たない提供者は NULL/0。HAL は登録済みの提供者の v1 からこの欄を読む。Cirrus・Trident が kernel の gfx2_v1_shim で登録される事は変えない。色の適用口 apply_palette だけは struct gfx_provider に置く。欄は段の取り込みの順に末尾へ足す。offset とバイト数は C の宣言が正で、設計書に固定しない。kernel と部品は同じ木の同じ宣言から組む。宣言の違う部品は、読み込み時の module ABI の世代の照合（module_abi_gen と ops_version）が拒む。世代の入力は各部品の tools/prototypes の *_imports.def の contracts に並べたヘッダの本文で、gfx_hal.h は 3 部品とも入っている。表の型を宣言するヘッダは、その表を渡す部品の contracts と build の *_DEF_SOURCES に、渡す段が足す（K1b: draw_bind.h を Cirrus・Trident・GF。4b: V/video.h を GF。5b: layer_private.h を Trident・GF）。loader と受け手は、表ごとの版・size・全域・callback の番地を確かめない。D4/6 の能力照会は adapter の表から video_hw->query(ctx,video_pci_id,code) を呼ぶ（表なしは hw=0）。D5 は layers を bind 成功時に layer_head.io に渡す。登録と解除は既存の gfx2_adapter_register・gfx2_adapter_unregister のまま。解除は、戻る前に binding の共通の解放を呼ぶ（native_release は部品の text にある）。登録の差し替えを候補で準備して一括で切り替える仕組みは持たない。|[詳細2](GFX_LIB2_D2_DESIGN.md) §2.1・§4、[詳細4](GFX_LIB2_D4_DESIGN.md) §2・§4、[詳細5](GFX_LIB2_D5_DESIGN.md) §2.1・§4、[詳細6](GFX_LIB2_D6_DESIGN.md) §2。sys/include/gfx_hal.h（GfxBackend）、tools/gen_sqlite_imports.py（generate）、sys/kern/module/module_image.c（module_image_header）、sys/hal/gfx/v2/backend_reg.c（gfx2_adapter_register）。|

## Fence の公開戻りと発行

|行|持ち主|使う詳細|中身|根拠・採らなかった記述|
|---|---|---|---|---|
|S-F-1|3|1・2・4・5・6・8|F1。公開 wait(0) は成功。失敗として記録済みの f の wait は STALE（今の gfx2_fence_wait_k のまま）。|段0 A 節、[詳細3](GFX_LIB2_D3_DESIGN.md) §2.3。sys/hal/gfx/v2/fence.c（failed_fence・gfx2_fence_wait_k）。|
|S-F-2|3|1・2・4・5・6・8|F2。有効世代の呼出しが新しい装置故障を検出した回は IO を返し、adapter は LOST になる（世代が進む）。以後の公開 wait は、完了済みの f なら 0、失敗区間の f と未完の f は STALE。query は completed と failed_upto を返す。世代を引数に持つ口は入口で STALE。DRAW を使う口は binding の世代で STALE（詳細2 §2.4）。present_draw だけは raw の present と同じ context が先で、LOST の間は IO（詳細1 §2.3）。adapter が OK でない間の screen_surface(DRAW) は、binding の有無と native 表の有無に依らず STALE。世代を引数に持たない raw の表示の口（present・flip・palette など display.c の context を通る口）は、LOST の間は入口で IO（context の 1 行、K1c。非 ACTIVE の NOSYS の後、既存の owner と grant の BUSY の前に置く。詳細1 §2.3）。wait は今のコードのまま。回復は mode_set の成功。of_fb は別で、stop が mode の列を消すので LOST の後の mode_set は提供者に届かず（今のコードは入口の grant の BUSY が先）、回復は leave→enter（enter の用意と ACTIVE の登録、詳細2 §2.4）。故障の後に続けるための状態（DRAW ごとの隔離、新 DRAW への張り替え、故障の種類ごとの再送）は持たない。|段0 A 節、[詳細3](GFX_LIB2_D3_DESIGN.md) §2.3、[詳細2](GFX_LIB2_D2_DESIGN.md) §2.4。sys/hal/gfx/v2/fence.c（gfx2_adapter_lost・gfx2_fence_query・gfx2_fence_wait_k）。|
|S-F-3|3|1・2・4・5・6・8|F3。公開 query は completed/failed_upto の2出力。GX は同世代・副作用前 NOSYS の未受理命令だけを SW 再送する。同期の辺（CPU が面を読む・書く）の前は既存の gfx2_cpu_begin・gfx2_surf_quiesce で先行の fence を待つ。GX は単発 SW/T の前に保存 f を 1 回待つ。発行前に拒否された束は done=0。|段0 A 節／C 節、[詳細3](GFX_LIB2_D3_DESIGN.md) §2.3。sys/hal/gfx/v2/submit.c（run_one）、sys/hal/gfx/v2/fence.c（gfx2_cpu_begin・gfx2_surf_quiesce）。|
|S-F-4|3|1・2・4・5・6・8|F4。故障の後の f の判定は今の failed_fence のまま。同じ refresh の中の通知の順、未完の宛先の閉鎖、GX の側での完了済み prefix と失敗の区別は置かない。|[詳細3](GFX_LIB2_D3_DESIGN.md) §2.3。sys/hal/gfx/v2/fence.c（failed_fence）、sys/hal/gfx/gfx_hal2.h（GfxBackendV2）。|
|S-F-5|3|2・5|F5。emit の INVAL/NOSYS は何も積まなかった時だけ返り、予約を放棄する。ほかの失敗は gfx2_fence_commit_fail で LOST（今の run_one）。束末の kick の故障は、rc が NOSYS/INVAL でも IO を優先し、最新の発行済み f を失敗として記録する（今の gfx2_submit との違いはこの 1 点。直しは詳細3 の段 D）。submit の fence の出力は、入口の拒否（出力先・adapter・ACTIVE・世代・n と ops の範囲。done・fence を書かない）を除くどの戻りでも最新の発行済み f。束の結果ごとの rc・done・adapter の状態は詳細3 §2.3 の表。同じ束で READBACK の出力が後続の入力と重なっても今のとおり拒まず、後続の命令は READBACK が書いた値を読む（詳細3 §2.3）。開始の出力 started・kicked は置かず、GfxBackendV2 の既存の欄の署名を変えない。|段0 A 節、[詳細3](GFX_LIB2_D3_DESIGN.md) §2.3・§4。sys/hal/gfx/v2/submit.c（run_one・gfx2_submit）、sys/hal/gfx/v2/fence.c（gfx2_fence_commit_fail・gfx2_fence_commit）。|

## GX の queue

|行|持ち主|使う詳細|中身|根拠・採らなかった記述|
|---|---|---|---|---|
|S-Q-1|3（L0）|4・5・6・8|userland/lib/gfx/v2/gx_internal.h に `I gx_flush_prior(GX *owner,W a,W ag,W *unreaped)` と `I gx_wait_prior(GX *owner,W a,W ag,W f)`（L0 で実装済み、queue.c）。所有 GX が保存 f（初期0）を持ち、借用 GX は同じ queue を引く。submit が返した非零の f を保存する。同期は flush→保存 f を 1 回 wait→成功で保存 f を 0。check=1 は flush/wait 0。|[詳細3](GFX_LIB2_D3_DESIGN.md) §2.3・§4、[詳細8](GFX_LIB2_D8_DESIGN.md) §2.3。sdk/include/os32/os32_gfx2.h（gfx2_submit・gfx2_fence_query）。|
|S-Q-2|3|1・4・5・6・8|HW prefix の後の INVAL・IO・STALE は、その rc を返して queue の残りを捨てる。副作用前 NOSYS だけ、保存 f を 1 回待ってから単発 SW/T へ進む。待ち・照会・発行の前後で登録・世代・所属を照合し直さない。kernel の各口が入口で世代を見て STALE を返す 1 回で足りる。空の queue の flush は送信も adapter_gen の呼出しもせず、呼び手の照合（USER は今の gx_live の caller_identity の KAPI 1 回、WM は手元の照合）が通れば 0、通らなければその rc を返す。失効は次に kernel を呼ぶ口の STALE で分かる。STALE の後に query で IO と切り分ける事もしない。GX は自動で再 bind・再送しない。|[詳細3](GFX_LIB2_D3_DESIGN.md) §2.3、[詳細8](GFX_LIB2_D8_DESIGN.md) §2.3。sys/hal/gfx/v2/fence.c（gfx2_fence_query）、sdk/include/os32/os32_gfx2.h（gfx2_submit・gfx2_fence_query）。|

## 製品の包装

|行|持ち主|使う詳細|中身|根拠・採らなかった記述|
|---|---|---|---|---|
|S-P-1|8|2・6・7|順に GUI wire／製品 export 版・最小件数／OS32X ABI・shlib protocol。K0a＝2／2・124／3・2（独立探針は欄0で本人 API を渡す）。M2・6a＝3／3・125／4・3、欄124は借用 init。R1＝3／3・125／5・3。版4・126欄（欄125は gfx2_mpeg_block）は独立探針だけに使う。静的子は protocol=0。PowerMac は各段の静的 SDK の署名を照合する。実行時の照合は既存の各 1 回（exec の読み込み、shlib の登録、client の bind、INIT）で、同じ版・件数を別の層で照合し直さない。|[詳細6](GFX_LIB2_D6_DESIGN.md) §4、[詳細8](GFX_LIB2_D8_DESIGN.md) §2.1・§4。tools/mkshlib.py（main・fix）、sys/kern/exec/exec_image_map.inc（exec_image_reject_reason）。|
|S-P-2|8|2・6|PC-98 の製品表は M2 から 6a まで維持し、R1 で同じ表を再包装する。件数・順序・symbol は包装時に mkshlib で確かめる。実行時は bind が export の版を 1 回見て、欄0 init(api) の成功で表を公開する。|[詳細8](GFX_LIB2_D8_DESIGN.md) §2.1・§4。tools/mkshlib.py（parse_asm_table・check_table・main）、build/programs.mk（userland/libos32gui.shlib）。|
|S-P-3|8（WM 内部表）|1・2・7|段0 B の32欄に末尾追加した欄は 2 つ（K0b、実装済み）。32 `I (*handoff_arm)(W a,W enable)`、33 `I (*head_info)(W a,W head,GFX2_HeadInfo *out)`。M2 は欄を足さない。欄の有無は取得口 gfx_table_get(version, required) の 1 回の照合で決まる。required は使う末尾の欄までのバイト数で、L0 と M2 resident は 144。利用者が欄ごとに size を見直す事はしない。|段0 B、[詳細8](GFX_LIB2_D8_DESIGN.md) §2.2・§2.3・§2.4・§4。sys/kern/exec/shell_service.h（WmGfx・ShellService）。|

## 呼び手の区分と走査形式

|行|持ち主|使う詳細|中身|根拠・採らなかった記述|
|---|---|---|---|---|
|S-C-1|8|1・2・3・4・5・6・7|USER の口は、生成 wrapper の範囲検査と既存の caller_access_get_user で呼び手を決める。身元を決める規則がこの 1 つという意味で、取得の回数の事ではない。今の submit は、入口のほかに、画面の alias を解決するたびに gfx2_surf_get の中で gfx2_caller_get を呼び直す（owner の照合。同じ呼出しの中なので同じ値が返る）。K1c はこの呼び直しを変えず、入口で取った呼び手を alias の解決へ渡す形にも直さない。USER の不正な出力先（と gfx2_check_actual の op・gfx2_extended の cmd・submit の ops の範囲）は、本体の INVAL より先に wrapper が呼び手を kill する（今の動き。段0 A）。WM の表の口は、取得口 gfx_table_get を通れた事で足りる。K1c が足す thunk は固定の WM の呼び手を使い、文脈を確かめ直さない（詳細8 §2.3）。thunk ごとの shell text・service 世代・handler/pump 文脈の確かめと、TRUSTED のコピーの番地の検査は足さない。描画の固定 owner は LEDGER_OWNER_GSHELL。S/V・借用 DRAW は WM、G は本人 USER AS に帰属する。gfx2_check_actual/submit は S-R-1 の共用 planner。面の持ち主が違う時は BUSY（WM 等の別 owner が生存 USER G を指定した場合も）。窓 S の越境は S-C-2 に限る（欄28 の bind と欄29 の COPY）。|段0 C 節、[詳細8](GFX_LIB2_D8_DESIGN.md) §2.1。sys/kern/exec/redir_access.c（caller_range）、sys/kern/exec/shell_service.c（g_shell_service）、sys/kern/mm/pgalloc.h（LEDGER_OWNER_GSHELL）。|
|S-C-2|8（WM 欄29の呼出側。共通本体は S-C-3）|1・2|copy_window は WM が op 4 COMMIT と 82 SCROLL の処理の中で呼ぶ。kernel の gui_call は呼び手の owner を WM の handler に渡す（既存）。WM は copy_window を呼ぶ前に、要求の窓の持ち主がその owner である事を既存の owned_index で 1 回照合し、違えば owned_index の今の戻り（持ち主が違えば INVAL、窓が無ければ STALE）をそのまま返して copy_window を呼ばない（転送0）。kernel の欄29 は BIND 台帳の S を読むだけで、呼出しの時点の op・USER frame・呼び手を照合しない。op 26・19 の bind_window（欄28）も同じ形で、WM が窓の持ち主を owned_index で 1 回照合し、kernel は sid から S を直接引いて、S の持ち主を誰とも比べない。BIND 台帳は行に sid を控えるだけで、参照は数えない。S の寿命は本人の物のままで、copy_window が呼ばれる度に sid から面を引き直す。26 と 19 の区別（WM の bound）と、持ち主の終了の行の片付け（WM の reclaim_owner の unbind_window）は WM が持ち、kernel の終了の経路は台帳に触らない。WM が自分の描画の queue を flush した後、各 op が選んだ交差ごとに、欄29は保持 S→resident grant の DRAW へ同期 COPY（native 不適合なら rows）、成功した実書込みを dirty にして戻る。この時点で front・issued は不変。WM は同じ画面交差を present_draw（WM の表の欄22）で同期確定し、両方成功した矩形だけ issued から除く。op 4 COMMIT に限る決まり: 消費の単位は、issued の要素と今の可視域の交差の 1 つ。要素のうち可視域の外にある部分は、可視域の計算が打ち切られていない窓ではその要素と一緒に落とし（露出は damage → PAINT で描き直す）、打ち切られている窓では dirty に戻す。途中で止まった時の残りを issued の上限（16 件）に収められない組合せは、転送の前に NOSPC で断り、何も写さない（詳細8 §2.4・§2.6）。op 82 SCROLL は NOSPC を返さない。元の計算が容量を超えた時は、複写 0 回で全域を dirty に戻し、戻りは 0（次の PAINT で描き直す）。op 19 のうち、w・h が今の client の寸法と同じ物（同じ面・同じ寸法）は「出し直し」で、欄28 が行を上書きした後、窓の外形・最大化・復元の矩形・提案を保ったまま、issued を空にして全面を dirty にする（ユーザー決定 2026-12-11。NOSPC の後に本人が描画を再開する道。詳細8 §2.4・§2.6）。負 rc が出たらそこで止めてその rc を返す。WM は残りを写さず、確定せず、失敗のための記録も足さない（ユーザー決定 2026-12-06「WMは関与しない」）。アプリが rc を受けて COMMIT を呼び直す（呼び直しが通るのは、装置の故障でない拒否の原因が無くなった時。IO の後は下のとおり LOST）。全画面からの復帰の時に S の生存は確かめ直さない。S だけが失効した窓は copy_window が STALE を返し、WM が登録を外して bound=0 にする（27 はそれまで bound=1）。IO は装置の故障で adapter が LOST になり、以後の口は IO か STALE を返す。隔離した DRAW の張り替えと、op 別の再要求の道は持たない。|段0 B 欄29/C、[詳細1](GFX_LIB2_D1_DESIGN.md) §2.4・§5、[詳細2](GFX_LIB2_D2_DESIGN.md) §2.4・§5、[詳細8](GFX_LIB2_D8_DESIGN.md) §2.4。sys/kern/gui.c（gui_call）、userland/gshell/src/handler.rs（owned_index）。|
|S-H-1|2|1・8|HeadInfo.fmt_scanout はその head が走査できる列挙形式の和。v1 shim は v1->modes の head 対応列を集計。GF は INDEX8/RGB565/XRGB8888 の3 bit、専有登録 head だけ bit0。通常 create(fmt0) は INVAL。USER/WM とも立つ形式の mode_count/get を走査し info.id で選ぶ。Trident の INDEX8 起動から RGB565 の ID が解決できる。|方向の決定（S-H-1）、[詳細2](GFX_LIB2_D2_DESIGN.md) §2.2、[詳細1](GFX_LIB2_D1_DESIGN.md) §2.1・§5、[詳細8](GFX_LIB2_D8_DESIGN.md) §2.3。現 mode だけの mask を退ける。sys/hal/gfx/v2/v1_shim.c（shim_enum_head・shim_enum_mode）、sys/hal/gfx/v2/enum.c（gfx2_v1_enum_head・gfx2_v1_enum_mode）、sys/dev/video/geforce/gf_v2_enum.c（gf_v2_enum_head）。|
|S-H-2|2|1・8|GFX2_ModeInfo の末尾 reserved（offset 36、W）を scan_pool とする。全体は40 B。0 は現 head の表示 sid で固定 scan を選ぶ。fmt=0 は専有4面、packed fmt は PEGC・Cirrus・Trident。どちらも mode_set に渡す sid は head_info の scanout_sid（公開の DISPLAY の sid）で、binding の有無に依らない。adapter が OK の間、DRAW の sid を mode_set・flip に渡すと INVAL（LOST の間は role を見ない既存の経路のまま。詳細1 §2.1）。固定 scan の head の head_info は、head に scan の参照が無い時（scan_sid が 0）に、既存の DISPLAY の alias の sid を scanout_sid に返す（K1c-登録。scan の参照がある head は今の値）。固定 scan の head かどうかは、提供者の登録の印（struct gfx_provider の fixed_scan。標準4面・PEGC・Cirrus・Trident の 4 つに立てる）で見分ける。印の無い GeForce と of_fb は、scan の参照が無ければ DISPLAY の alias があっても今のとおり 0（of_fb で文字コンソールを開かない初回の enter、GeForce の無効 head）。この印を読むのは head_info だけで、scan_pool の値は HAL が提供者の登録の印（struct gfx_provider の scan_pool）から入れる（詳細2 §4 の決定①、2026-12-09。K1b-核が入れる。入る値は決定済みの公開仕様どおりで、基点のコードの GeForce・of_fb の 0 が非零に変わる）。候補面を要する GeForce は V、of_fb は S を返す（PM 決定 2026-12-05）。|段0 A、[詳細8](GFX_LIB2_D8_DESIGN.md) §2.3。|
|S-H-3|2|1・5・8|TIMEOUT（-19）は、提供者の装置の待ち（帰線・GE の idle・DDC など）が既存の上限の中で終わらなかった時に、提供者の rc をそのまま返す値。HAL は旧表示への復元をしない。公開の mode_set は同期。公開の flip は、提供者が期限の中で着地を確認できなければ AGAIN を返し、pending は次の flip・vblank_wait・fence_query の poll で退役する（今の gfx2_flip・gfx2_flip_poll）。binding を持つ head の flip は BUSY（標準4面は scan_sid=0 なので既存の INVAL が先に返る。詳細1 §2.3、詳細2 §2.5）。専有4面の帰線の待ちは既存の gfx_vsync_wait で、上限を付けない。fence の待ちの期限切れは装置故障として IO。|段0 A、[詳細1](GFX_LIB2_D1_DESIGN.md) §2.3、[詳細2](GFX_LIB2_D2_DESIGN.md) §2.5。sys/hal/gfx/v2/display.c（gfx2_flip・gfx2_flip_poll）、sys/platform/pc98/gfx_scroll.c（gfx_vsync_wait）。|
|S-Q-3|3|5|int gfx2_draw_extended(GX *g, GXSurface *dst, GXSurface *src, GXSurface *aux, const GFX2_ExtHeader *cmd); Rust は GX と3面を *mut、cmd を *const とし i32 を返す。不要面は NULL。|[詳細3](GFX_LIB2_D3_DESIGN.md) §2。|
|S-C-3|1（K1c-確定）|2・8|詳細1が window_copy.c と session_palette.c を新設し、palette_state.c・旧色入口への接続を所有する。詳細2は装置側、詳細8は session と WM の呼出側を接続する。|詳細1・2・8 §4。|

## 各詳細が消して行 ID を引く所

消す対象は下記の節のうち共有条件を再掲した箇所。装置固有の手順・画素の期待値・変異は各詳細に残し、期待の出所を対応行にする。範囲は表に実在する行だけを指す。

|詳細|対象節と引く行 ID|
|---|---|
|[詳細1](GFX_LIB2_D1_DESIGN.md)|§2.1・§5 M の形式 mask→S-H-1。§2.2・§5 F の再送・発行戻り→S-F-1〜5、S-Q-2。§2.1・§2.4・§5 の退出と親の退避→S-O-2〜4。窓 COPY→S-C-2、実面入口→S-C-1・S-R-1。|
|[詳細2](GFX_LIB2_D2_DESIGN.md)|§2.2・§5 の形式列→S-H-1。§2.3・§2.5 の発行と失敗の戻り→S-F-1〜5、S-O-2〜4。§2.4 の caller→S-C-1。§4・§5 の両 CPU 包装と ABI 探針→S-P-1〜2。窓 COPY→S-C-2、実面入口→S-R-1、部品が渡す欄→S-R-5。|
|[詳細3](GFX_LIB2_D3_DESIGN.md)|§2.2 のgfx2_extended/gfx2_ext_caps 長さ・コピー・予約番号→S-L-0〜2、S-L-8、S-L-32〜42、S-I-5、S-R-1。§2.3・§4 D/F・§5 の caller・依存・同期 DMA・queue→S-C-1、S-F-1〜5、S-I-2〜3、S-I-6、S-O-3、S-Q-1〜2。|
|[詳細4](GFX_LIB2_D4_DESIGN.md)|§2・§4 4a〜4e・§5 の入力の解決、snapshot、停止、コピー→S-I-1〜5、S-O-1〜3、S-C-1。長さ・照会結線→S-L-0,3,7、S-R-1〜4。待ちと共有 GX→S-F-1〜4、S-Q-1〜2。owner の終了→S-I-7、部品が渡す欄→S-R-5。|
|[詳細5](GFX_LIB2_D5_DESIGN.md)|§2.1・§2.2・§4 5a〜5c・§5 の動画署名・照会・DIRECT の束・退出→S-I-1〜6、S-O-1〜3、S-R-2〜3。正長と実行→S-L-0,4,5。発行、完了、GX、caller→S-F-1〜5、S-Q-1〜2、S-C-1。owner の終了→S-I-7、部品が渡す欄→S-R-5。|
|[詳細6](GFX_LIB2_D6_DESIGN.md)|§2・§4 4b/6a/6e・§5 の共有ヘッダ・コピー・停止→S-I-1〜5、S-O-1〜3、S-C-1。MPEG 長さ・登録→S-L-0,6、S-R-2,4。queue・wait・包装→S-Q-1〜2、S-F-1〜4、S-P-1〜2。|
|[詳細7](GFX_LIB2_D7_DESIGN.md)|§1.2・§2.1・§4・§5 の gfx2_extended/gfx2_ext_caps、長さ、段別の受入→S-L-0〜8、S-L-32〜42、S-R-1〜4、S-I-5。WM 呼出しと両 ABI の包装値→S-C-1、S-P-1。WM 末尾欄→S-P-3。|
|[詳細8](GFX_LIB2_D8_DESIGN.md)|§2.1・§4・§5 K0a/M2/R1 の版・包装→S-P-1〜2。§2.1〜2.3・§4 K0/L0 の caller、終了、ID、共有 queue→S-C-1、S-O-1〜4、S-H-1、S-Q-1〜2。gfx2_extended/gfx2_ext_caps と公開 fence→S-I-5、S-L-0〜8、S-L-32〜42、S-R-1〜4、S-F-1〜4。窓の COPY と確定→S-C-2、WM 末尾欄→S-P-3。|

## fable reviewer への問い

0 件。

## 確定 (2026-12-05、sol 第 3 回「条件付きで可」、PM が反映)
この回の補いは 2026-12-06 の棚卸しで各行の本文に畳んだ。行の本文だけを読めばよい。

**ユーザーの選択の反映 (2026-12-05)**　詳細4〜6の実体・登録は後段。初期の予約口は NOSYS・出力不変。製品 shlib の包装・登録・依存子は PC-98 に限る。

## シングルタスクの棚卸し (2026-12-06)
ユーザー指示 (2026-12-06)「設計書のシングルタスクで過剰な部分を訂正」による。各行の本文は書き換え済み。公開 KAPI v98 と GUI protocol 3 の形は変えていない。

| 行 | 削った物 | 代わりに足りる物 |
|---|---|---|
| S-R-5 | 部品の表ごとの版・size・全域・callback の番地の検証。packed_candidate と packed_set。登録を候補で準備して一括で差し替える仕組み、動画照会の閉鎖、module pin | 部品の読み込み時の module ABI の世代の照合（型のヘッダを部品の contracts に足す）。既存の GfxBackend の末尾の欄と gfx2_adapter_register |
| S-I-1〜S-I-3・S-I-7 | video_hold の R/W の排他と own_holds、待ち専用口と待ちの後の再照合、stop_lost の通知、consumer の登録の表 | 既存の gfx2_cpu_begin と gfx2_adapter_lost。gfx2_owner_release が layer の停止口を直に呼ぶ |
| S-I-4 | snapshot の pin・返却待ち・再試行 | ページの確保と返却を各 1 回 |
| S-I-5 | gfx2_extended の先頭を 1 回だけ取得して再読 0 を数える決まり、4 引数の担当型 | 入口の範囲の確かめと、担当が正長を 1 回写す事 |
| S-I-6 | DIRECT の発行の台帳 | 結合後の走査面への raw 操作は発行前に BUSY。未結合の同期は面の last_read/last_write と scan 参照を使う。|
| S-O-1 | 候補・隔離済みの組の列挙、組ごとの受付の閉鎖と隔離 | 組は現行と親の保管の 2 つ。stop の失敗は adapter の LOST |
| S-O-2・S-O-3 | 受付の閉鎖、退出記録への held の移管、unmap の失敗の後の再解除と master の入口でのやり直し、失敗の数え | IO を返して面・PFN・AS を解放せずに残す（実装済みの held_as・GFX2_SF_KEEP が再利用と AS の解放を止める）。装置の故障は LOST |
| S-O-4 | 切替の予約の tx、仮切替の状態、切替用の期限、leave の tx が退避像を借りる形、旧表示への巻戻し、確定画素を別に退避する像 | K0b の session の 6 欄。切替は 1 回の呼出しの中で終わる。WM が譲る前に全部確定するので、binding を持つ親は DRAW の像 1 枚 |
| S-R-1 | D7b で実 dispatcher をもう一度検査する事 | K0a の adapter_status の 1 回 |
| S-R-3・S-R-4 | VIDEO_LAYER・VIDEO_MPEG の consumer の登録と has_holds | 照会の結線だけ。MPEG のソフト復元は kernel に状態を持たない |
| S-F-1〜S-F-5 | 同じ refresh の中の通知の順、未完の宛先の閉鎖、開始の出力 started・kicked と提供者の署名の変更、故障の位置で返す f を分ける事 | 今の fence.c・submit.c の戻り（IO・LOST・STALE）。違いは束末の kick の故障の 1 点（S-F-5） |
| S-Q-1・S-Q-2 | 待ち・照会・発行の前後の登録と世代の再照合、STALE の後の query での切り分け | kernel の各口の入口の STALE の 1 回 |
| S-P-1・S-P-2 | 同じ版・件数を実行時に別の層で照合し直す事 | 既存の各 1 回と、包装の時の mkshlib の検算 |
| S-P-3 | 欄34〜36（present_wm_writes・bind_status・register_slot_check）、利用者が欄ごとに size を見直す事 | WM の damage の列と present_draw、WM が a/ag を比べる事、取得口の 1 回 |
| S-C-1 | thunk ごとの shell text・service 世代・文脈の確かめ、TRUSTED のコピーの番地の検査 | WM は取得口を通れた事。USER は既存の caller_access_get_user の 1 つの決め方（取得の回数の事ではない。本文） |
| S-C-2 | 呼出しの時点の op・USER frame の照合、IO の後の DRAW の隔離と張り替え、op 別の再要求 | gui_call が渡す owner と WM の owned_index の 1 回の照合。adapter の LOST。失敗した矩形は issued に残る。装置の故障でない拒否は、原因が無くなった後にアプリが呼び直した COMMIT が通る。IO の後は adapter が LOST で世代が進むので、次の COMMIT も IO か STALE（今の gfx2_adapter_lost の世代の失効のまま） |
| 冒頭・末尾 | 版の間の変更の履歴 2 節と、「確定」の補い 6 行（該当行に優先する追記） | 各行の本文に畳んだ |

### 埋めた欠け
- 2026-12-11、詳細8 の M2・R1 の埋め直し（詳細8 の末尾の「今の main への埋め直し (2026-12-11)」）: S-C-2 に、op 4 COMMIT に限る決まりとして、消費の単位（issued の要素と可視域の交差）、可視域の外にある部分の扱い（打ち切りの無い窓は落とす、ある窓は dirty に戻す）、残りが issued の上限に入らない組合せを転送の前に NOSPC で断る事を書き足した。op 82 SCROLL の容量超過は今の戻り（複写 0・戻り 0・次の PAINT）のまま。同じ面・同じ寸法の op 19 は出し直し（外形・最大化・復元の矩形・提案を保ち、issued を空にして全面を dirty）と書き足した（ユーザー決定 2026-12-11）。公開の形（欄29・欄22 の署名、wire）は変えていない。
- 2026-12-08、K1a の実装前の洗い出し 48 件（詳細1 §2.5 と末尾の「K1a の洗い出し 48 件の決定」の表）: 境目の行の中身は変えていない。書き足したのは詳細1 の側で、この表の行との対応は次のとおり。S-R-5 の 3 欄と apply_palette を標準4面に結ぶのは K1a-統合で、PC98 行の software_ops は v1 shim のまま。S-H-2 の scan_pool は GFX2_ModeInfo の末尾の reserved の事で、構造体に同じ名前の欄は無い。S-O-4 の binding の返却（native_release）は、標準4面ではメモリを返すだけで物理に触れない。front の正は既存の gfx_display_page の 1 つ。S-H-3 の専有4面の帰線の待ちは全面 flip の 1 か所。S-C-2 の欄29 → 欄22 の製品の画素の受入は K1a-統合、gui_call と WM の照合は M2a のまま。専有の間の OSRI の表示（gfx_osri_show・osri_show）は BUSY（ユーザー決定 2026-12-08。PowerMac の of_fb との見え方の違いは受け入れ、詳細1 §2.3）。同日の sol の照合 r1 の直し（詳細1 の末尾の「埋めた欠け」）も、境目の行の中身は変えていない。
- 2026-12-06、K1c の再開 26 の停止: S-H-2 の head_info の接続を、提供者の登録の印（fixed_scan）のある固定 scan の head（標準4面・PEGC・Cirrus・Trident）に限った。印の無い GeForce・of_fb は、scan の参照が無ければ今の 0 のまま（PM 決定、今のコードの動きを変えない方）。scan_pool の担当は K1b-核のまま。
- 2026-12-06、K1c の洗い出し 35 件（詳細1 の同じ日の項目と同じ基準）: S-C-1 の「1 回」は身元を決める規則の事で、submit が alias の解決で呼び手を取り直す今の動きは変えない。USER の不正な出力先は wrapper の kill が先。S-C-2 と棚卸しの表の「次の COMMIT が通る」は装置の故障でない拒否に限り、IO の後は LOST の世代の失効のまま。S-H-2 の DRAW の sid の INVAL は adapter が OK の間。
- 2026-12-06 の総点検（今の動きを変えない方）: S-F-5 の READBACK の重なりの INVAL を外した、S-C-2 の他人の窓の戻りは owned_index の今の INVAL、S-R-1 に gfx2_extended/gfx2_ext_caps と gfx2_check_actual の呼び手の取得の順。
- K1c の範囲を絞った 2026-12-06（8 回目の停止）: S-O-4 の binding を持つ親は、head 0 の 4面が K1c、head ごと（packed）が K1b-核。S-F-2 の context の LOST の IO は owner と grant の BUSY より前。of_fb の LOST の間の公開 mode_set は、今のコードでは入口の BUSY が先（事実の直し）。
- S-R-5: 部品が kernel に表を渡す場所が、宣言の無い packed_candidate だった（K1c が止まった 3 件目）→ 全提供者が持つ既存の GfxBackend の末尾の欄に決め、段ごとに足す欄と、世代の入力に足すヘッダを書いた。
- S-O-4: 親の退避像の持ち主と、binding を持つ親で K1c が足す物が行の中で分かれていた → 持ち主は K0b の session、K1c は head ごとの mode・色・DRAW の像を足す、と書いた。bind する時点は 3 つ。
- sol の照合 r1 の直し 2026-12-06: S-O-4 の親の復帰の順（全 head の mode → 色を 1 回 → DRAW → grant）、S-R-1 の gfx2_check_actual の入口の関数名。
- K1c の総点検 2026-12-06: S-O-4 の解放を 5 か所に（2 回目の enter）、失効から map を外した（DRAW の lock は NOSYS）。S-R-1 の gfx2_check_actual の入口を既存の gfx2_extended/gfx2_ext_caps の確かめに揃えた。
- K1c の停止 2026-12-06（3 回目）の直し: S-O-4 に、色の表は adapter に 1 つで、退避は 1 回だけ写す、と書いた。
- K1c の停止 2026-12-06 の直し: S-C-1・S-C-2 に、bind_window（欄28）は S の持ち主を照合せず、窓の持ち主の照合は WM の owned_index の 1 回、と書いた。S-C-2 に、BIND 台帳は参照を数えず sid を毎回引き直す事と、行の片付けの持ち主。
- sol のレビュー r5 の直し（fable reviewer の方向 2026-12-06）: S-O-4 に、CUI の leave の返却を決める点と見る adapter。
- sol のレビュー r4 の直し: S-O-4 の返却は停止を確かめた後だけ（部品の解除も）、全面を塗るのは空の DRAW を得た時だけ。S-H-2 に固定 scan の head_info の接続。S-C-1 に新しい thunk の呼び手。
- sol のレビュー r3 の直し: S-O-4 に解放の 2 手と LOST_HELD の扱い・v1 の DISPLAY の lease・WM の最初の全面の合成。S-H-2 に mode_set に渡す sid の 1 つの規則。S-I-6 に lock の間の submit の BUSY。S-L-6 の世代の照合は gfx2_adapter_gen。
- sol のレビュー r2 の直しとユーザー決定 3 件（2026-12-06）: S-O-4 に「譲る前に全部確定」「最初の present まで残す」、確保を物理の設定の前に済ませる順、提供者の負 rc の 2 分け、binding の解放の 4 か所。S-C-2 に「WMは関与しない」。S-F-2 に LOST の間の raw の表示の口の IO。S-F-5 に入口の拒否が done・fence を書かない事。S-I-6 に locked_surf。S-L-6 に 6e の入口の adapter_gen の照合。S-I-1 に UPLOAD の入力と宛先の map の重なりの INVAL。
- S-P-3: resident が取得口に渡す required の値が無かった → 144。M2 は欄を足さない。
- S-C-2: COPY か確定が失敗した矩形の扱いが op ごとに分かれていた → 止めて rc を返し、issued に残す、の 1 つ。
- S-I-6 は大きい画面の段 3 で走査面への raw 操作を拒否する判定に変更。
- S-F-2・S-F-5・S-H-3: LOST の後の各口の戻り、submit の束の結果ごとの戻り（表は詳細3 §2.3）、flip の AGAIN と TIMEOUT の意味を今のコードに合わせて書いた。
- S-O-1: 層の組を持ち主の終了で探す鍵（SET を呼んだ owner の 1 欄）。
- S-L-6: MPEG 記録と基本 6 の能力は [GFX3D_RECORDS §6](GFX3D_RECORDS.md#6-mpeg-6)。
