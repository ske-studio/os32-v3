# 詳細1　第6稿　PC-98 の4面を gfx2 の専有 DRAW として提供する

> 出所: gfx-lib2 の d1/DESIGN.final.md（2026-12-05、fable reviewer 全体承認、P1 0件）。
> 状態: **現行 (2026-12-06)** — 2026-12-05 の版が確定 (fixture 先行) (境目の表 SHARED v4 に合わせた r6、sol の確かめ CHECK.r6、PM が末尾の行を反映)。 2026-12-06 にユーザー指示でシングルタスクの棚卸しをして本文を書き換えた（末尾の節）。承認と確定は 2026-12-05 の版に対する物。この版は sol のレビュー r1〜r4（要修正）の直しと 2026-12-06 のユーザー決定 3 件を反映した所で、確定は再レビューの後。

基点 main 3e9748338。

## r5→r6 の変更

1. 列挙・実面入口・再送・退出・窓 COPY の仕様を [境目の表 v4](GFX_LIB2_SHARED.md) の行に合わせた。
2. 専有親の退避記録を session に置き、子の mode_set 後の leave を R で照合する。
3. 最初の実装段を順序の host fixture と変異に限定し、現行コードの直しは台帳候補に挙げた。

[段0](GFX_LIB2_DESIGN.md) 第8稿 A/B/C、PLAN_DETAILS 詳細1、USER_DECISIONS Q1 に従う。対象は 05・06・08 の4面分。完了条件は、公開入口から400行・200行の各モードで16番号が往復し、部分確定で指定外が変化せず、両物理ページと CUI 復帰、失効 sid を §5 で照合できること。

## 1　実物の確認

以下の短いパスでは v2/ は sys/hal/gfx/v2/、pc98/ は sys/platform/pc98/、SDK は sdk/include/os32/os32_gfx2.h を指す。

|基点の実物|設計で使う性質・現行との差|
|---|---|
|sys/include/display_provider.h（gfx_provider）、sys/platform/pc98/gfx_selector.c（g_backend_list・display_provider_register_selected）、sys/platform/powermac/display_provider.c（display_provider_for）|現状は4面にも v1 shim を登録する。4面の native 表と provider の組を登録する場所は PC-98 のこの1行。of_fb は別の登録。|
|sys/platform/pc98/video/backend_pc98.c（PC98_LEASE_MASK・pc98_modes・gfx_backend_pc98）、sdk/include/os32/os32_gfx2.h（GFX2_HeadInfo・GFX2_ModeInfo）、sys/hal/gfx/v2/enum.c（gfx2_mode_count・gfx2_mode_get・gfx2_v1_enum_head・gfx2_v1_enum_mode）、sys/hal/gfx/v2/modeset.c（mode_find・gfx2_mode_set）|機種表の内部番号は400行が0、200行が1。現行は fmt0 を入口で拒み、両 ID とも公開されない。この検査だけを外すと v1 算式では双方が1になる。現行の探索は1から始まる。|
|sdk/include/os32/os32_gfx2.h（GFX2_OP_FILL・GFX2_POOL_SYSMEM・GFX2_ROLE_DISPLAY・GFX2_ROLE_CLIENT・GFX2_FMT_PLANAR4・GFX2_Op・GFX2_SurfaceDesc）、sys/hal/gfx/v2/gfx2_int.h（gfx2_rect・gfx2_alias_desc・gfx2_surf）、sys/hal/gfx/v2/gfx2_sw.h（gfx2_exec・int）|80B 命令、role、形式、矩形、alias 記述、解決済み exec は既存。dirty は現在1個の外接矩形。段0 A の DRAW/実面照会/確定口、B の native_ops/native_screen/native_changes は新設。|
|sys/hal/gfx/v2/backend_reg.c（be_check・gfx2_adapter_register・detach_stopped_heads・gfx2_adapter_unregister）、sys/hal/gfx/v2/surface.c（gfx2_surf_get・surf_alias_shape・gfx2_surf_destroy・gfx2_scan_ref_get・gfx2_closing_sweep・gfx2_screen_surface）、sys/hal/gfx/v2/v1_bridge.c（alias・v1_bridge_rebind）、sys/hal/gfx/v2/lock.c（gfx2_lock）|現行 alias は DISPLAY/CLIENT。通常面の寿命と owner 解決は再利用。現行 lookup は失効 sid に STALE、生きた別 owner に INVAL を返す。実面の判定は [境目の表 v4](GFX_LIB2_SHARED.md) の S-C-1・S-R-1。
|sys/hal/gfx/v2/format.c（gfx2_fmt_info）、sys/hal/gfx/v2/check_op.c（check・gfx2_check_exec・gfx2_check_op）、sys/hal/gfx/v2/submit.c（range・fields・intersect・check_one・run_one・gfx2_submit）|通常 fmt の情報は INDEX8 から。src/dst 解決・clip・使用フィールドを再利用する。転送幅、HOW、実行先、HW fence の計数に専有面の分岐が必要。|
|sys/hal/gfx/v2/display.c（context・gfx2_head_detach・gfx2_flip・gfx2_palette・gfx2_present・gfx2_head_restore_v1）、sys/hal/gfx/v2/fence.c（gfx2_fence_wait_k・gfx2_fence_wait）、sys/hal/gfx/v2/caps.c（gfx2_caps_from_v1・gfx2_caps）、sys/hal/gfx/v2/palette_state.c（gfx2_pal_reset16）|既存の排他、待ち、raw present と色表の入口。新設 DRAW の確定は dirty の厳密な交差を受け持つ。|
|sys/hal/gfx/gfx_core_framebuffer.inc（gfx_bind_client）、sys/platform/pc98/gfx_init.c（display_planar_plane・pc98_start_selected_mode）、sys/platform/pc98/video/gfx_vram.c（_flush_dirty_queue・_flip_page・gfx_planar_present_dirty）|既存の client plane は割当済み面の offset を参照する。旧転送は描画側のワードを丸ごと写し、前回 dirty とページ反転を扱う。この単位は専有 DRAW の部分確定に使えない。|
|sys/platform/pc98/gfx_init.c（display_text_hide・display_planar16・display_planar_start・display_flip_pages・gfx_clear_planar_pages・pc98_start_selected_mode）、sys/hal/gfx/gfx_scroll.c（gfx_scroll_init）、sys/platform/pc98/gfx_scroll.c（display_scroll）|起動は文字を隠し、4面/行数を設定、両ページを消去、表示0・アクセス1、色・原点を初期化。200行はハードで各行を倍表示。VRAM へ二重に書かない。|
|sys/platform/pc98/pc98.h（GDC_DISP_PAGE・GDC_ACCESS_PAGE・PAL_IDX_PORT・PAL_B_PORT・GVRAM_PLANE_B・GVRAM_PLANE_I・GVRAM_PLANE_SIZE）、sys/platform/pc98/display.c（display_restore_98・display_palette4_write）、sys/platform/pc98/video/backend_pc98.c（pc98_shutdown・pc98_set_palette）|DP=A4h、WP=A6h、B/R/G/I の窓は A8000h/B0000h/B8000h/E0000h、各32KiB。DAC は索引 A8h、G/R/B は AAh/ACh/AEh。文字復帰にはグラフィック停止・文字開始・ページ0・色初期化の既存順がある。|
|sys/hal/gfx/v2/sw_mono.c（gfx2_sw_mono）、sys/hal/gfx/v2/sw_ckey.c（gfx2_sw_ckey）、sys/hal/gfx/v2/submit.c（fields・run_one）|MONO の左端は MSB、透明背景は書かない。COPY の src key は範囲内を飛ばし、dst key は範囲内だけ書く。ROP と pattern の適合も実面判定に含める。|

**[HW3] の適用範囲。** NEC『PC-9800シリーズ テクニカルデータブック HARDWARE』1993年版 pp.162–163 は VRAM 構成、pp.178–179 は表示ページ A4h と CPU アクセスページ A6h の選択、pp.179–180 は表示プレーンとパレット選択の根拠。p.160、pp.350–351 の通常モードの帰線タイミングから DP ラッチの時点は特定できない。取得記録は /home/hight/os32-tmp/refs/pc98-databook/NOTES.md。§2.3 の帰線後の判定は PC-9821Ra266 標準4面の実装仮定とし、§5 H の実機観測を受入条件にする。
FreeBSD releng/10.4 sys/pc98/cbus/gdc.c:775–805 は GDC 再設定側で slave 設定→graphics START/STOP→3帰線→text STOP/START、else 側で master 帰線→text STOP/START→slave 帰線→graphics START/STOP。OS32 の起動は文字 VRAM を隠して16色選択→行倍率→graphics START→両ページ消去→DP/WP→色・原点。文字復帰は graphics STOP→標準モード/原点→text START→DP/WP=0→文字用色。既存の BIOS 設定・文字コンソールを引き継ぐため sys/platform/pc98/gfx_init.c（pc98_start_selected_mode）、sys/platform/pc98/display.c（display_restore_98） の順を使う。
BSD 同:830–856 の非 VESA は16色選択→複製→帰線→index,R,G,B（上位4bit）。OS32 は16色選択済み、実効値を最近接4bitへ丸め、index,G,R,B を独立ポートへ出す（sys/platform/pc98/display.c（platform_display_kcg_code・display_palette4_write））。色更新の完了条件は全 DAC 書込みであり、フレーム境界での一斉切替は要求されないので既存の帰線待ちなしの列を使う。同:1065–1069 の1面1bit 行幅を参照。新規 GRCG/EGC・DMA 能力は報告しない。[FreeBSD の該当版](https://github.com/freebsd/freebsd-src/blob/releng/10.4/sys/pc98/cbus/gdc.c#L775)

## 2　提供者と HAL の境目

### 2.1　列挙、bind、寿命

段0 B の6欄をそのまま実装する。以下の pc98_native_* と pc98_planar_ctx は新設。標準の呼出し元は表の各欄を使う。

```c
/* 新設、pc98/video/planar_native.h。物理ページは共有の機種資源。 */
struct pc98_planar_ctx {
    u8 *draw[4], *saved[4];   /* 各面の byte pitch は80 */
    u16 height;
    u8 front, access;
};
/* planar_native.h で宣言。実体は K1a-統合で planar_mode.c に定義する。 */
extern const struct native_ops pc98_native_ops;
/* 既存 GfxBackend (sys/include/gfx_hal.h) の末尾に追加する欄。全提供者で共通 (境目の表 S-R-5) */
const struct native_ops *native_ops; void *native_provider;
void (*native_release)(void *ctx); /* bind_screen が作った ctx を返す */
/* 既存 struct gfx_provider (sys/include/display_provider.h) に追加する欄 */
int (*apply_palette)(void *provider,u32 first,u32 count,const u32 *effective_rgb);
/* gfx_backend_pc98 の初期化子に .native_ops・.native_release、g_backend_list[] の PC98 行に .apply_palette */
 /* gfx_backend_pc98: .native_ops = &pc98_native_ops, .native_provider = NULL, .native_release = planar_release
    g_backend_list[] の PC98 行: .apply_palette = planar_apply_palette */
/* planar_mode.c */
const struct native_ops pc98_native_ops = {
    .native_mode=pc98_native_mode, .bind_screen=pc98_native_bind,
    .check_native=pc98_native_check, .run_native=pc98_native_run,
    .rows=pc98_native_rows, .present=pc98_native_present
};
```

- native_mode(provider,head,fmt,index,out) は head=0、fmt=0、index=0/1 に限り、id=1/2、w=640、h=400/200、fmt=0、scan_pool=0（mode_set には現 head の表示 sid を渡す）を返す。out をゼロ初期化した一時値から成功時だけ写す。未知のタイミング値は0。preferred は id=1 で、enter(0) の解決の事（既存の sys/hal/gfx/gfx_core.c（gfx_enter_for）が 400 行を選ぶ）。公開の ConnectorInfo の preferred_mode_id は今の値のまま変えない。内部 hw_mode はこの添字で機種表から引く。末尾は INVAL で、count はそこで終わる。
- HAL の count/get、mode_find、head/connector の形式列は [境目の表 v4](GFX_LIB2_SHARED.md) の S-H-1。専有列の探索は index=0 から始め、一致した info.id を使う。末尾 INVAL は未発見。HAL が native_mode を呼ぶのは fmt=0 の時だけで、native_ops が NULL の提供者の fmt=0 は今の INVAL。fmt が 1 以上の count/get/mode_find は既存の enum_mode のまま。head_info の fmt_scanout の bit0 は、native_ops が非 NULL で native_mode(provider,head,0,0,&tmp) が 0 を返す head にだけ立てる。Caps には立てず、v2/caps.c は変えない。
- 実面照会・submit の入口は [境目の表 v4](GFX_LIB2_SHARED.md) の S-C-1・S-R-1。列挙は非 active 登録の列も照会できる。
- bind_screen(provider,head,mode,out) は、まず新 mode の DRAW と saved（各 4×80×h）を確保する。確保できなければ物理を変えずに NOSPC を返し、旧 binding はそのまま残る。その後は 2 通り。要求の mode が今動いている mode と同じ時は、物理を変えない。DP の bank の 4 面を saved に読み（VRAM の読出しだけ）、WP を front の反対にして、DRAW=0 の ctx を返す。画面は前のまま残る。mode が違う時は、既存の起動の列（sys/platform/pc98/gfx_init.c（pc98_start_selected_mode））を実行する。文字を隠す→16色→行数→graphics START→両ページ消去→DP=0/WP=1→色・原点0。この列は OUT と VRAM の store だけで、途中の失敗が無い。DRAW/saved=0、front=0/access=1 の ctx を返す。
- **bind する時点は 3 つだけ。** (a) owner が screen_surface(a,head,DRAW) を最初に呼んだ時。旧 gfx_init・gfx_init_200 の owner と、DRAW を取らない v98 の owner は binding を持たず、今の raw の経路（K0b）のまま動く。enter は bind しない。enter の失敗の出口を増やさず、raw の owner に DRAW と saved の 250 KiB を払わせないため。(b) binding を持つ head への公開 mode_set。(c) binding を持っていた親の復帰（restore_parent の中、grant を開く publish_display の前）。
- **bind の後の画面（ユーザー決定 2026-12-06「最初の present まで残す」）。** DRAW は 0 で始まり、dirty は空。bind は front に触らない。画面は、owner が最初に present_draw を呼ぶまで前のままで、その時も dirty の画素だけが変わる。mode の切替を伴う bind は、起動の列が画面を消す（切替そのものの結果）。
- **(a)(b) の HAL（K1c）の順。** ①物理を変える前に次を確かめる。raw の DISPLAY の ledger 面に v1 の lease が残っていれば BUSY（既存の lease_count。owner が先に返す）。raw の DISPLAY/CLIENT の alias に map か lock が残っていれば BUSY（専有の間は直接の書込みを閉じるので（§2.3）、owner が先に unlock する。HAL から強制の解除はしない）。raw の alias に解除の失敗の印（GFX2_SF_KEEP）があれば IO。KEEP の面は role が 0 になり map も残っているので、role で引かずに head の raw の alias の枠を直に見て、map の BUSY より先に判定する。既存の gfx2_flip_poll を 1 回呼び、head の pending が残っていれば BUSY。初めての bind で、原点が 0 でない時（vram_scroll_y が非 0）は BUSY（enter の直後の状態で取る）。同じ所で、旧 scroll が非 0 の SAD の base を残している時も BUSY。条件は、gfx_flip_enabled が有効で gfx_scroll_page が非 0（§2.3 の base=flip ? page*h*40 : 0 が非 0 になる時）。旧 present で DP=1 になった後に旧 scroll(0) を呼ぶと、原点は 0 のまま既存の gfx_hardware_scroll（sys/hal/gfx/gfx_scroll.c）が gfx_scroll_page=1 を記録して SAD1=SAD2=h×40 を出す。同じ mode の bind は物理を変えないので、この SAD が残ると専有の SAD=0 と行の配置（§2.3）が崩れる。bind の中で SAD を出し直す手は足さない。旧 present だけの後（SAD は起動の列の 0 のまま、gfx_scroll_page=0）は通る。enter と親の復帰の start_display の後は gfx_scroll_page=0 なので、(c) はこの条件に掛からない。旧 flip の有効（gfx_flip_enabled）は条件にしない。既存の起動の列が必ず有効にするので、条件にすると最初の bind が必ず BUSY になる。flip は bind の成功の後に機種が 0 に揃える（下）。②HAL の分を確保する。dirty（80×h B）と DRAW の alias の枠。足りなければ NOSPC。③mode が変わる時だけ、raw の 2 role の v1 の lease を、既存の取消の相（sys/hal/gfx/gfx_core_surface.inc（gfx_reinit_surface_roles）の finish=0）で取り消す。取消が失敗した時は、同じ関数の再生成の相（finish=1）を旧 mode のまま呼んで IO を返す。今の取消の相は lease_cancel_surface の戻りを捨てているので、K1c が戻りを返す形に直す。④bind_screen を呼ぶ。確保の失敗は NOSPC で、HAL は②を返し、③を行っていれば再生成の相を旧 mode のまま呼ぶ（取り消した lease は owner が取り直す）。ここまで物理・旧 DRAW/dirty は不変。⑤旧 binding があれば共通の解放（下）で返す。mode が変わった時は、再生成の相で raw の 2 role を新しい寸法で作り直す。再生成の相が失敗した時（面の regen の失敗が 1 つでもある、または既存の v1_bridge_rebind の負 rc）は、物理を変えた後なので、gfx2_adapter_lost で LOST にして IO を返す。今の再生成の相は regen の失敗を数えるだけなので、K1c が gfx_reinit_surface_roles の戻りに入れ、bind の経路だけがそれを見る。既存の呼び手（enter の起動など）が使う gfx_reinit_surfaces の戻りは今のままで、enter に新しい失敗の出口を作らない。この出口では、④の新しい ctx を返却の規則のとおりに扱う（LOST_HELD でなければその場で native_release、LOST_HELD なら残す）。②の dirty と alias の枠は返す。取消の失敗（③、物理の前、旧のまま IO）とは別の出口。⑥空の dirty と DRAW の sid を公開する。⑥は確保済みの物を結ぶだけ。切替は 1 回の呼出しの中で終わり、ほかの口はその間に呼ばれない。だから予約の tx、仮切替の状態、checked 版の revoke/regen、切替用の期限は持たない。HAL の bind は draw_bind.c の 1 本で、分け目は mode の fmt。fmt=0（専有4面）は、物理を bind_screen が変えるので、(b) でも提供者の GfxBackendV2 の mode_set を呼ばず、この①〜⑥で終える。fmt が 1 以上は詳細2 §2.1 の順（③の lease の取消と⑤の再生成は無く、(b) では bind_screen の後に提供者の mode_set）。bind_screen に渡す mode は、(b) では要求の mode、(a)(c) では head の今の mode の欄から既存の mode_find で引いた物（欄の入れ直しは詳細2 §2.1）。(a) で欄が 0 で引けない head の screen_surface(DRAW) は NOSYS。screen_surface(DRAW) の順は次の 1 本。(i) 既存の入口の確かめ（引数の INVAL、非 ACTIVE の NOSYS、別 owner の BUSY）。(ii) adapter が OK でなければ STALE。binding が無い head でも、binding の世代が古い head でも、native 表の有無に依らず同じで、bind しない（回復は詳細2 §2.4）。(iii) binding があれば、binding を引く関数の戻りのとおり（世代が今の物ならその sid、古ければ STALE）。(iv) binding が無く、提供者の native_ops が NULL の head（K1b の結線の前の packed と of_fb）は、mode が引けても NOSYS（bind を提供しない）。(v) head の今の mode の欄が 0 で引けなければ NOSYS。(vi) ①以降の bind。今の「役の alias が見つからない」INVAL は DRAW には残らない。fmt=0 の (b) が成功した時は、HAL が head の mode_id・conn_mask を新 mode に更新する（packed は既存の gfx2_mode_set の更新のまま）。K1c が gfx2_mode_set に入れる分け目は、mode_find が返した mode の fmt が 0 の時だけ（既存の SCANOUT の usage・寸法・pitch の比較の前）。fmt が 1 以上の mode は今のコードのまま進む。binding を持たない head への fmt=0 の mode_set は、adapter が OK で、今と同じ固定 scan の要求（connector_mask・mode_id・公開 DISPLAY sid が今の値と一致）なら詳細2 §2.5 の早い 0 を先に返し、shim も bind も呼ばない。LOST の時は同じ要求でも詳細2 §2.5 のとおり既存の停止確認・回復の経路へ進む。入力の検査を通った別 mode への要求は既存の経路のままで、shim に届けば今の NOSYS を返す（物理を変えるのは bind_screen で、binding の無い head では呼ばない）。
- 専有の間の WP は front の反対（§2.3）。既存の pc98_session_read_scan（sys/platform/pc98/gfx_init.c）は読んだ後に WP を 0 へ戻すので、binding を持つ間は呼ばない。VRAM を読むのは、同じ mode の bind_screen が saved を作る 1 回だけ。
- 専有の間は、v1 の DISPLAY の lease の取得口を閉じる。4面の DISPLAY の束の lease は RW で（sys/kern/exec/lease.c（surface_lease_bundle））、token を持つ owner は WP を変えた後も VRAM に直に書けるため。exec_surface_bridge_begin（sys/kern/exec/exec_surface.h）を K1c が int に直し、DISPLAY の role で head 0 が専有4面の binding を持つ時だけ BUSY を返す（draw_bind.c の 1 口で見る）。既存の v1_bridge_begin（sys/hal/gfx/v2/v1_bridge.c）は変えず、その戻りは今のとおり捨てる（lock 中や lease が残っている時の今の動きを変えない）。呼び手の 2 か所（sys/kern/exec/lease.c の surface_lease と surface_lease_bundle）は、負ならその rc を返して lease を作らない。新しい BUSY は、surface_lease_bundle の既存の入力の検査（backend と refs）の後に返す（今は bridge を検査の前に呼んでいるので、呼ぶ位置を検査の後へ動かす）。surface の無い構成の stub（sys/kern/exec/absent/exec_surface.c）の同名の関数も int に合わせる。CLIENT の lease は今のまま（RAM で、WP に依らない）。
- binding の解放は 2 手で、どちらも v2/draw_bind.c に置く。**失効**は、DRAW の sid を失効させ（以後 STALE）、dirty を返す（CPU だけの物で、失敗しない）。DRAW の lock は READONLY も含めて全部 NOSYS（K1c-bind が v2/lock.c の汎用の ALIAS の分岐の前で role=DRAW を分ける。DRAW を lock する呼び手は SDK に無く、読むのは READBACK の rows）なので、解く map は無い。どちらの手も、binding が無い head では何もせずに 0 を返す。**返却**は、ctx を native_release で返す（DRAW の backing もここで返る）。返却は、装置の停止を確かめた後にだけ呼ぶ。adapter が OK の間、DRAW 宛の命令は同期で終わっている（§2.2）ので、失効の後すぐ返せる。adapter が LOST_HELD（装置の停止を確かめられない。GF の私有 V の DRAW を装置がまだ触り得る）の間は呼ばず、ctx と backing を残す（既存の scan の参照と同じ扱い。後で返し直す道は持たない）。この規則に例外は無い。呼ぶ所は 5 つ。(1) session の stop_display（sys/hal/gfx/gfx_core.c）。失効を既存の v1_bridge_retire の隣で呼び、返却を既存の停止（be->stop）の成功の後に呼ぶ。停止の失敗は今のとおり LOST_HELD と IO で、返却は呼ばない（sid の失効と dirty の返却は済んでいる）。(2) CUI の leave の gfx_shutdown（sys/hal/gfx/gfx_core_shutdown.inc）。USER の門の後で、その時の active の adapter を局所の a0 に取る（今 else の枝にある gfx2_active の呼出しを上へ動かすだけ）。失効は今のまま、面の取消（gfx_reinit_surfaces(0)）の前に a0 で呼ぶ。dirty はここで必ず返る。返却は、v1 の leave・shutdown の直後では決めない。既存の v2 の停止の判定（sys/hal/gfx/v2/backend_reg.c（detach_stopped_heads））が a0 に済んだ後の 1 点で決める。その 1 点は rebind の合流で、面の再生成（gfx_reinit_surfaces(1)）の前。98 へ戻る枝で登録が失敗して早く戻る所は、失効の前に binding があった時だけ、返却を呼ばずに IO を返す（v2 の停止の判定が a0 に済んだかどうかをこの枝では決められないので、a0 が OK に見えても停止の確かめの代わりにしない。ctx と backing は残し、失効は済んでいる）。console が scanout を持っていて rebind へ直行する枝は、v1 の停止を呼ばず a0 は OK のままなので、OK の間の規則（DRAW 宛の命令は同期で終わっている）で返却する。判定は a0 の state を見る。LOST_HELD なら返却を呼ばず IO、そうでなければ a0 の返却を呼ぶ。この IO は解放に伴う物で、失効の前に a0 に binding があった時だけ返す（失効を呼ぶ前に、a0 の head に binding があるかを局所の値に取る。失効の手の戻りは変えず、新しい欄も足さない）。binding が無かった leave は、a0 が LOST_HELD でも今のとおり 0 を返す。DRAW を持たない raw の owner の CUI の leave で装置の停止だけが失敗した時の戻りを変えないため（K1c の間の packed は今の動きのまま）。raw の停止の失敗を公開の leave の IO にするかどうかは、K1b-核が決める（詳細2 §4）。98 へ切り替わった後も、その時の active ではなく必ず a0 を見る。括った static の関数の戻りはこの IO で、gfx_leave_for への渡し方は詳細1 §2.4 の②のまま。新しい状態・欄、be->stop の呼び直し、GF の私有の記録を HAL から読む口、後で返し直す道は足さない。(3) 部品の解除の gfx2_adapter_unregister（sys/hal/gfx/v2/backend_reg.c）。部品の提供者が binding を持つのは K1b からなので、(3) を入れるのは K1b-核で、K1c は unregister を触らない（void のまま）。既存の gfx2_adapter_lost が停止を試みた後に失効を呼び、LOST_HELD でなければ返却を呼ぶ。LOST_HELD の時は ctx と backing を残し、unregister は IO を返す（今は void なので、K1b-核が int に直す。本体と宣言のほか、代替の定義の sys/hal/gfx/v2/a0_weak.c と tests/support/fixtures/gfx2/trident_sync_fake.c も合わせる）。既に解除済みの adapter（be が lost の表）への 2 回目の呼出しの早い戻りは、LOST_HELD なら IO、そうでなければ 0。登録されていない提供者（adapter が見つからない）への呼出しは、片付ける物が無いので 0（GF の detach は今のとおり先へ進む。登録の前かどうかを detach の側で区別しない）。この戻りを見るのは GF の detach（sys/dev/video/geforce/geforce_module.c（geforce_detach））だけで、負なら解除を拒否して text を保つ（資源の残りで拒否する今の枝と同じ戻り）。Cirrus と Trident の detach は、選択中の間は今のとおり先に拒否するので、binding を持ったまま unregister に届かない。K1b-核はこの 2 つの detach を触らない。Trident の v1 の shutdown は既に unregister を呼ぶので、(2) の中で返却が 2 回呼ばれ得るが、2 回目は binding が無く何もしない。(4) 再 bind。失効を呼び、返却はほかの所と同じ規則で、LOST_HELD なら呼ばずに残す（既存の mode の設定が LOST_HELD の停止を確かめる）。(5) start_display（sys/hal/gfx/gfx_core.c）の先頭。binding を持つ owner がもう一度 enter した時（公開の enter も start_display を呼ぶ）。失効を呼び、返却は同じ規則（直前の故障で LOST_HELD のままの再 enter では、呼ばずに残す）。enter の戻りは増やさず、DRAW は owner が取り直す。
- 帰線待ちは既存の gfx_vsync_wait（sys/platform/pc98/gfx_scroll.c）、原点と PRAM は既存の display_scroll（同）の列をそのまま使う。期限、poll の上限、FIFO の途中再開の記録を新しく足さない（根拠は §2.3 の手順4）。先行 fence の待ちは既存の gfx2_surf_quiesce と GFX2_MODESET_DL（sys/hal/gfx/v2/modeset.c）のまま。
- bind 出力の draw のうち adapter・head・role は、HAL が bind_screen の成功の後に自分の値（adapter の番号、要求の head、DRAW）で上書きする。提供者は自分の adapter の番号を知らないので、この 3 欄を入れなくてよい（全提供者で同じ）。
- bind 出力は draw={adapter,w=640,h,fmt=0,pool=SYSMEM,head=0,role=DRAW,pitch=80,bytes=4*80*h,gpu_off=0,kva=NULL}、display_fmt=0、transfer_fmt=INDEX8、ctx=機種側。pitch は1 plane の行幅。番号転送の pitch は呼出側が別に渡す。専有 DRAW は線形 lock 非対応 (NOSYS)、借用 sid は free 不可。生 DISPLAY/CLIENT からこの印を合成しない。
- HAL は専有印と (provider,adapter_gen,head,mode_id,ctx) を sid に結ぶ。公開 mode_set は[境目の表 v4](GFX_LIB2_SHARED.md) の S-R-1 に合わせて sid・装置・owner/grant・head/conn・mode を検査し、通常の SCANOUT usage・packed pitch 検査の直前で分岐する。mode_set に渡す sid は、binding の有無に依らず、head_info の scanout_sid（公開の DISPLAY の sid）。固定 packed と同じ 1 つの規則で、実装済みの SDK（userland/lib/gfx/v2/context.c）が渡している値。HAL は sid が現 head の表示 sid である事を見た後、head が binding を持てば (b) に入る。DRAW の sid を mode_set・flip に渡すと INVAL。新 mode の高さと**旧** sid の高さの一致を要求しない。生きた別 owner は BUSY、別 head/通常面の組合せは INVAL、失効 sid/gen は STALE。
- mode_set・leave・全画面の譲渡は、GX の flush と unlock の後に呼ばれる。物理を変えた後は旧 sid が失効する。
- 親の退避と復帰は K0b の session（sys/hal/gfx/v2/session.h（gfx2_session_ops））が持つ。像の持ち主は session の 1 か所で、子の mode_set では動かない。binding を持たない親（raw。今の WM）は実装済みの capture_parent・restore_parent（sys/hal/gfx/gfx_core.c）で、復帰は §2.3 の旧原点の行対応で両ページ・SAD/SL・DP/WP・色・CLIENT・dirty_queue を戻す。
- binding を持つ親（DRAW を取った WM、M2 の後）。WM は子に譲る直前に自分の描画を全部確定する（詳細8 §2.2、ユーザー決定 2026-12-06「譲る前に全部確定」）。だから capture の時点で front と DRAW は同じで、dirty は空。K1c が capture_parent・restore_parent に次を足す。capture は session_read_scan を呼ばず、親の DRAW を rows(read) で番号の帯 640×h として像に写す。保持する像はこの 1 枚。CLIENT・dirty_queue・色・高さ（legacy200）は既存のまま写す。restore は、既存の start_display の後に、raw 親のための確定画素・原点・表示ページの復元（gfx_present_restore、display_scroll、display_flip_pages と、その前の gfx_display_page・gfx_scroll_page の代入）を行わず（専有の間は原点0）、保存した色を適用し、bind し（start_display が同じ mode を起動済みなので、bind_screen は物理を変えない）、像を rows(write) で DRAW に戻し、全面を present で確定し、CLIENT と dirty_queue を既存のとおり戻してから publish_display を呼ぶ。途中の失敗は、作った binding を共通の解放で返してから IO を返し、session が既存の console の枝（gfx_display_failed）に入る。grant は開かない。復帰の後の画面は譲る前の画面と同じで、dirty は空。4面の復帰の直後は DP=1/WP=0。start_display の DP=0/WP=1 から、全面の確定（§2.3 の手順 3）が 1 回反転する。譲る前の DP は戻さない（表示の画素は全面の確定が作る）。binding を持つ親が raw の present で出した画素は退避しない（M2 の後の WM は DRAW だけで描く）。確定画素を別に退避する像は持たない。
- bind と restore の後、機種は selected_mode を機種表から設定し、gfx_current_height、vram_scroll_y=0、gfx_flip_enabled=0、gfx_display_page、ctx の front/access を揃える。CLIENT は幅640・pitch 80・高さ h、plane_offset[i]=i*80*400（sys/platform/pc98/gfx_surfaces.c（gfx_sf））、DISPLAY は従来の各面の backing を保つ。全面 flip の成功時は ctx と gfx_display_page を同時に更新する。

|切替結果|復帰と公開、返す rc|
|---|---|
|①の BUSY・IO、②④の確保の失敗、③の取消の失敗|物理・旧 DRAW の sid・旧 grant・旧 DRAW/dirty は不変。BUSY、IO、または NOSPC。③を行った後の出口（③の取消の失敗、④の NOSPC）では、再生成の相が raw の alias（DISPLAY・CLIENT）の sid を作り直し得るので、raw の sid は変わり得る（owner が取り直す）。|
|同じ mode の bind の成功（初めての screen_surface(DRAW)、親の復帰）|物理は不変で、画面は前のまま。saved は front の写し、DRAW は 0、dirty は空。WP は front の反対。新 sid を公開、0。|
|mode の切替を伴う bind の成功|新 ctx の DP=0/WP=1、原点0、色、両ページ0。新 sid を公開、旧 3 sid は STALE、0。|
|親の復帰の中の失敗|作った binding を返してから restore_parent が IO。session が既存の console の枝に入り、grant は開かない。|

- host 対は §5 の M/B/R。切替後に旧 sid を新 ctx へ付け替える変異を検出する。

### 2.2　描画番号の転送と発行

```c
/* 新設 pc98_native_rows の1画素。bit番号 b=0,1,2,3 は B,R,G,I。 */
off = y * 80 + (x >> 3);
mask = 0x80u >> (x & 7);
index |= !!(draw[b][off] & mask) << b;             /* read: 初期値0 */
draw[b][off] = (draw[b][off] & ~mask) |
               ((index & (1u << b)) ? mask : 0);   /* write */
```

- rows(ctx,write,r,p,pitch) はクリップ済み非空の面座標を受け、行 j の番号列は p+j*pitch、幅は r.w バイト。read=0 は DRAW から読み、write=1 は DRAW だけを書き換える。行末 padding 不変。全行の有効番号を**最初の書込み前**に検査し、16以上は INVAL。機種提供者から USER VA を再解決しない。
- HAL は命令の形式、owner/gen、実 sid、範囲を確認し、cpp/packed 形式検査へ入る前に専有 operand を識別。HOSTDATA/READBACK は INDEX8 の cpp=1 で元の幅・高さに対し pitch、(h−1)*pitch+w の桁あふれ、VA の向きと長さを確認。HOSTDATA の clip 左上差分を p に反映。MONO は元の bit 原点と ceil(dw/8) を維持。入力は同期取り込みし、番号検査と実行は同じ内容を用いる。範囲外・不正長は INVAL、副作用前。READBACK は描画中の番号を返す。
- check_op は形状だけを見る。存在する src/dst operand の fmt0 は HOW_NOSUPPORT。FILL 等の未使用 sfmt=0 は許す。check_actual の入口と submit の不適合判定は [境目の表 v4](GFX_LIB2_SHARED.md) の S-R-1。専有実面について check_native(ctx,ex,how) へ渡す。
- 実面の照会（check_actual、KAPI 361）と submit は同じ planner を呼ぶ。K1c の planner は、既存の走査1 の 1 命令の検査（sys/hal/gfx/v2/submit.c（check_one））で、K1c-発行がそこに専有面の枝を足す。引数と gfx2_caller の 3 欄は今のまま。入力の範囲の確かめも今の位置（面を解決した後）のままで、入力を別の型に包んで渡す事はしない。361 の実体は、入口の確かめ（[境目の表 v4](GFX_LIB2_SHARED.md) の S-R-1）の後に、スタックの exec と空の柄でこの検査を 1 回呼び、how を返す。入口の確かめは既存の sys/hal/gfx/v2/extended.c（adapter_status）。今の check_one の末尾にある「NOSUPPORT を NOSYS にする」所は submit の側へ動かし、361 は how をそのまま受ける。361 は束の static の柄を書き換えない（SET_PATTERN の単発照会は柄を写さず、検査だけする）。割当・発行・fence・dirty は変えない。planner を別の関数に分けて型（plan・planemask・入力の view）を足すのは詳細3 の段 B（詳細3 §2.3・§4）で、K1c は足さない。入力の行は、範囲を確かめた VA（S-C-1）を直に読む。READBACK の出力先は範囲を確かめた書込先として扱う。
- 面の持ち主が違う時の BUSY（S-C-1）は、K1c-発行が submit.c の surface の 1 か所で、gfx2_surf_get の INVAL（持ち主の不一致と、画面の alias で呼び手が画面の owner でない時にだけ出る）を BUSY に読み替える。gfx2_surf_get の本体と、ほかの口（free・desc・lock など）の戻りは変えない。
- 柄は今の形のまま。束に 1 個の static の柄（sys/hal/gfx/v2/submit.c）を全命令の ex.pat が指し、走査2 が SET_PATTERN の実行の順に USER の柄を直に読んでそこへ写す（詳細3 §2.3）。SET_PATTERN ごとの別スロットは持たない。361 の単発照会は空の柄で検査し、先行 PAT が必要なら INVAL。HOW_NOSUPPORT を NOSYS にするのは submit のみ。
- submit は既存の 2 走査（sys/hal/gfx/v2/submit.c（gfx2_submit））に専有面の枝を足す。走査1で全命令の形・範囲・番号（16以上は INVAL）と適合を確かめ、1 件でも拒否なら何も書かずに done=0 で返す（fence の出力は adapter の最新の発行済み f で、4面の adapter は発行を持たないので 0）。走査2で実行する。専有面のために入力の複製と NOSPC の経路を新しく足さない（既存の走査が持つ複製はそのまま使う）。呼出しの間アプリは走らないので、検査と実行で同じ VA を 2 回読んでよい。束の中で READBACK の出力先のメモリが後の命令の入力（HOSTDATA・MONO・ROP4 の mask の data と、SET_PATTERN の柄）のメモリと重なる時は、走査1が INVAL で拒む（詳細3 §2.3）。重なりを許すために入力を写し取る仕組みは持たない。
- 機種 SW の適合表は次の通り。各行で通常の命令 field 検査と clip を先に行う。色番号の検証対象は実際に使う色。照会で不正が分かれば負 rc を返す。WRITE の書込み区間を通知するのは成功時だけ。

|実面と命令|入力条件と実行、dirty|
|---|---|
|D ← FILL|PATCOPY、単色0..15、pattern 無し。clip 内を塗り、非空矩形1件。|
|D ← D の COPY|同じ binding、等寸、SRCCOPY、pattern 無し。src/dst key は範囲比較を生の番号に適用。重複時は下へ移動なら下行から、各行の src を最大640B の帯に読み切ってから dst を更新。横重複・鍵判定もコピー前の入力で決まる。|
|D ← MONO|MSB-first の bitmap、fg と不透明な bg は0..15。透明背景指定時の0 bit は元の dirty を保つ。疎な出力は実際に書いた各行の連続区間を通知、全透過は0件。SRCKEY/DSTKEY 指定は fields で INVAL。|
|D ← HOSTDATA、D → READBACK|HOW_SW。この 2 つの op で DRAW が相手の時は、HAL は check_native・run_native を呼ばず、how を SW と決めて rows だけを呼ぶ（全提供者で同じ）。HAL が検証済み番号を clip し、SRCKEY の閉区間内を飛ばす。各行で残った連続区間だけ対応する p と rows(write=1) に渡し、その区間だけ dirty に OR。鍵なしは矩形を1回で渡せる。READBACK は rows(write=0)、通知0件。|
|通常 S ↔ D、上表以外の正当な画素演算|native は HOW_NOSUPPORT。GX が実面照会後に帯で必要な GET、整数演算、書いた連続区間だけ PUT。PUT/GET は直結 rows で再帰しない。通常 S ↔ S は packed planner を使う。|

- run_native(ctx,ex,changed) は戻る時に完了。changed->rect(changed->ctx,&r) の寿命は呼出し内で閉じ、各 r は宛先の実書込みと一致させる。同色を上書きした画素も含む。dirty は bind 時に確保した行別ビット集合（640 bit/行）、通知の OR、確定した交差の AND-NOT。行ごとに (w+7)/8 バイトで、画素 x は byte x/8 の bit 7−(x%8)（左が MSB）。確保・返却と、矩形を OR する 1 口は K1c-bind が v2/draw_dirty.c に置き、K1c-発行はその口を呼ぶ。K1c-確定は同じファイルに列挙と AND-NOT を足す。PC-98 は入力/範囲の拒否をすべて書込み前に済ませ、以後は RAM のみで必ず0を返すため、通知を直接 OR する。範囲不明の IO の経路を持たない。
- 4面の adapter は HW の発行を持たず、fence は常に0。束の fence・再送の規則（[境目の表 v4](GFX_LIB2_SHARED.md) の S-F-1〜5・S-Q-2）は、HW を持つ提供者で詳細3が確かめる。PC-98 の T は帯ごとの GET→整数演算→PUT。

### 2.3　部分確定と全面 flip

saved は機種所有の確定済み4面、DRAW は未確定分を含む RAM。専有中は origin=0。DP が物理表示 bank、WP が CPU 窓の bank を選ぶ。専有時 PRAM は flip=0 で SAD1=SAD2=0、SL1=400、SL2=0、DP の変更で SAD を変更しない。CPU 行 offset は y*80+x/8。旧 raw 親を復元する時だけ旧 scroll の式（sys/platform/pc98/gfx_scroll.c（display_scroll））を使う。base=flip ? page*h*40 : 0 (page は旧親が SAD を最後に設定した時の DP。flip で DP が変わっても SAD は変わらないので、復帰では旧 DP ではなくこのページを使う、2026-12-06 Opus レビュー R3-3)、SAD1=base+origin*40、SAD2=base、SL1=(h−origin)*(400/h)、SL2=origin*(400/h)。旧 DP/WP と flip を戻す。論理行 y の転送先は WP で選んだ bank の ((y+origin)%h)*80+x/8、SAD の base を加算しない。旧非0原点では行別に転送する。
- 専有中の物理書込みは §2.3 の機種確定処理だけが行う。raw CLIENT は旧 client backing、DISPLAY は旧表示 role のまま、いずれも DRAW と別 sid。owner/grant 付き CLIENT の従来描画を許可。旧 gfx_present_dirty 系は CLIENT の旧 dirty 範囲を入力にして同じ端 bit 保存処理で front と saved を更新し、DRAW/dirty は変更しない。旧 present のページ反転を呼ばない。gfx2_present は DISPLAY role の確定口。標準4面には DISPLAY の shadow push がなく、直接書込みも専有中閉じるので owner 検証後は従来通り0・表示不変（sys/hal/gfx/v2/display.c（gfx2_present））。別 owner は BUSY。DISPLAY の取得・desc は旧 role を返し、bank を固定できない直接 map/lock・書込、独立した raw flip/scan の差替えは専有中 BUSY（gfx2_flip の確かめの順は詳細2 §2.5。head に scan の面を持たない 4面は、既存の INVAL が先に返る）。専有開始前に既存 mapping/lock を解消できなければ BUSY。旧 scroll の非0変更は専有中 BUSY（void 口は無変更）、0 の再設定は無操作。旧 init/leave は同じ譲渡/復帰口を通る。旧 raw 単独時は従来の role/スクロール/flip を使う。
- gfx_present_raster(table) は sys/hal/gfx/gfx_present.c（gfx_present_raster） の入口で専有中を判定し void のまま無変更で戻る。同 owner も dirty 転送・_flip_page・DAC 再生に到達しない。旧 raw 単独時は従来の再生。ラスタ色の後継 API は詳細8 の1対1棚卸しに送る。

1. present_draw は current owner/grant/head と DRAW を照合し、要求と画面と dirty の交差を求める。入口の順は、raw の present と同じ既存の確かめ（sys/hal/gfx/v2/display.c（context）を owner の照合つきで通す）の後に、binding を引く（無い・世代が違うは STALE）。context の順は、引数の INVAL、非 ACTIVE の NOSYS、K1c が足す LOST の IO、既存の owner と grant の BUSY。LOST の 1 行は、既存の owner と grant の条件（1 つの if）の前に置く。機種の grant の判定は adapter の OK を条件に含む事があり（PowerMac の display_provider_present_ok）、後ろに置くと正しい owner でも LOST の間は BUSY になるため。条件を owner と grant に割る事はしない。別の owner が LOST の間に呼んだ時も IO。context の呼び手は gfx2_caller_get が返す物で、WM の欄22 の thunk からは固定の WM の呼び手になる（§2.4 の 356 の段と同じ。画面の owner が WM の時、owner の照合は APP_ID_SHELL で通る）。だから adapter が LOST の間の present_draw は IO で、STALE は binding を持たない head への呼出しの値。解決済み DRAW binding と要求矩形を §2.4 の gfx2_commit_bound に渡し、同口が交差を列挙する。空なら I/O なし。交差の全画素が密なら1矩形、それ以外は行の連続区間。HAL は各交差を native present(ctx,&r) に渡し、0 が返った交差だけを消す。最初の負 rc でそこで止め、その交差と残りは dirty に残して、その rc を返す。INVAL・NOSYS・BUSY・NOSPC 以外の負 rc は装置の故障で、HAL が gfx2_adapter_lost を呼ぶ（提供者からは呼べない。mode_set の負 rc の 2 分けと同じ規則、詳細2 §2.5）。色の更新で提供者の口が返す負 rc も同じ規則。
2. 部分確定は DP を固定し、WP を front に設定して4面を書く。各 byte の mask は [x,x+w) に入る bit の OR。中央は FFh、端は部分 mask、1 byte 内なら左右両条件の積。物理 byte は (旧物理 & ~mask)|(DRAW & mask)、saved byte も同じ式で旧 saved に適用する。指定外に古い dirty があっても転送しない。WP を元へ戻し、物理書込み完了後に saved の更新を確定する。
3. native に渡った交差が面全体の場合だけ、WP=front^1、4本の有効 80*h byte を DRAW から全部同期転送する。過去の裏ページ履歴は信用しない。これで裏全面と今回の確定元が一致した状態を作る。帰線の立上がりを既存の gfx_vsync_wait（sys/platform/pc98/gfx_scroll.c）で待つ。この関数は VSYNC が落ちるのを待ってから立つのを待つので、呼んだ時が帰線の中でも次の立上がりまで待つ。水準だけを見る display_wait_vsync は使わない。続いて既存の DP → WP 順で反転し、front と saved 全面を更新して成功を返す。全画面要求でも dirty が疎なら手順2。全 dirty を外接で全面扱いしない。
4. 4面の present は、検証の後は OUT と VRAM の store だけで進む。途中の失敗・TIMEOUT・巻戻し・復元用の予約を持たない。帰線の待ちに上限は付けない。GDC は graphics START の後 VSYNC を出し続ける（実機の仕様）。出なくなった時は装置の故障で、そこで止まる（[POLICY_DEV](../../POLICY_DEV.md) §10）。present は GDC にコマンドを出さない（A4h・A6h の OUT と VRAM の store だけ）ので、FIFO の受入と空の確かめは要らない。GDC のコマンドを出すのは起動の列と旧 raw 親の原点の復帰（既存の display_scroll）だけで、どちらも実機で使っている今の列のまま。DP が次の帰線で着地する事は §5 H の実機観測で確かめる。

### 2.4　別 owner の窓、色、文字画面

- 窓の本人照合・交差の選択・確定は [境目の表 v4](GFX_LIB2_SHARED.md) の S-C-1・S-C-2。copy_window は B の4引数から等寸の dst={dx,dy,src.w,src.h} を作り、src/dst の範囲外は INVAL（全提供者で同じ。clip はしない。WM が visible で切ってから呼ぶ）。宛先は head 0 の binding の DRAW で、台帳の行にも引数にも head は持たない。
```c
int gfx2_copy_window(u32 window, GXRect src, int dx, int dy); /* B の thunk 先 */
int gfx2_copy_bound_rect(struct gfx2_surf *s, GXRect src, struct gfx2_binding *draw, GXRect dst);
int gfx2_commit_bound(struct gfx2_binding *draw, GXRect dst); /* 新設、§2.3 の同期確定 */
int gfx2_bind_window(u32 win,u32 a,u32 ag,u32 sid,u32 sg,u32 w,u32 h);
int gfx2_unbind_window(u32 win);
```
- BIND 台帳は、窓 ID から保持した S（sid・面世代・装置世代・寸法・形式）を引く表で、kernel の window_copy.c が持つ。bind_window・copy_window・unbind_window を呼べるのは WM の表（WmGfx）だけ。kernel は呼出しの時点の op や USER frame を照合しない。kernel の gui_call（sys/kern/gui.c）は呼び手の owner を WM の handler に渡す（既存）。WM の op 4・82 の handler は、copy_window を呼ぶ前に、要求の窓の持ち主がその owner である事を既存の owned_index（userland/gshell/src/handler.rs）で 1 回照合する。違えば BUSY を返し、copy_window を呼ばない（転送0）。
- BIND 台帳の「保持」は、行に値を控える事で、参照は数えない。行は窓 ID・sid・面世代・装置世代（a/ag）・寸法・形式。表は窓 ID の添字で引く固定長で、行の数は GUI_MAX_WINDOWS（sdk/include/os32/os32_gui_shared.h）。S の寿命は本人の物のままで、scan_ref は使わない。bind 中の S の free は、bind の無い S と同じに通る（CLOSING にして残さない）。
- bind_window は S の生存・世代・寸法・形式を確かめ、通れば行を上書きする。形式の確かめは、S の fmt が head 0 の binding の transfer_fmt と同じ事で、違えば INVAL。head 0 に binding が無い時は STALE（binding を引く関数の戻り）。kernel は形式を変換しない。空の行でも、既にある行でも同じで、失敗時は行を変えない。26 と 19 の区別は WM が窓ごとの bound で見る（26 は bound=0 の窓だけで bound=1 は BUSY、19 は bound=1 の窓だけで bound=0 は STALE）。kernel は区別しない。S は sid から gfx2_surfs の欄を直接引き、sid の一致と state を見る。sys/hal/gfx/v2/surface.c（gfx2_surf_get）の owner の照合は通さず、S の持ち主を呼び手とも窓の持ち主とも比べない。窓の持ち主の照合は WM の owned_index の 1 回で足りる（詳細8 §2.4）。copy_window は呼ばれる度に行の sid から面を引き直し、行が無い時と、面が生きていない時（sid の不一致、FREE・CLOSING・QUAR・LOST）、S の fmt が今の DRAW の transfer_fmt と違う時に STALE を返す。unbind_window は行を空にするだけで、行が無い窓でも 0。19 の交換と 17 で、kernel が返す物は無い。持ち主の終了で、kernel は台帳に触らない。S は本人の終了の回収で消え、行は WM の reclaim_owner（userland/gshell/src/wm.rs）が窓を破棄する時に unbind_window で除く。それまで残る行は sid が失効していて、copy_window が STALE を返すだけ。同じ装置世代の全画面往復では台帳を保ち、親の復帰の後に WM が全面 PAINT を配る。復帰の時に S の生存を確かめ直す事はしない。S の失効は、その後で最初に copy_window（欄29）を呼ぶ COMMIT の STALE で分かる。可視の issued との交差が 0 件の COMMIT は欄29 を呼ばないので、検出せず bound=1 のまま。欄29 が STALE を返した時、WM が unbind_window で行を除き、以後 27 が bound=0 を返す（詳細8 §2.4）。
- 欄29の PC-98 実体は、台帳の S から交差の番号を帯に読み（16以上は INVAL、書込み前）、等寸の帯を rows で DRAW に書き、書いた範囲を dirty にして戻る。後続の slot 362 が gfx2_commit_bound で §2.3 の確定を行う。
- 色は session に16件（表は adapter に 1 つ）、lease_mask=0xFF7E、lease_first=count=0。初期値は初期 DAC×17。palette_get(a,0,0,NULL)=16。新設の WM 内部 int wm_lease_check(u32 window,u32 first,u32 count) は窓 owner・範囲・全件の mask を検証（0/7 を含めば拒否）。WM は旧 lease を元色に戻し新 focus の要求を重ねて最終16件を作り、B の palette_replace(a,16,rgb) へ渡す。0/7 も現 session の正しい値を含む。全表の適用には窓用 mask を掛けない。
- KAPI 356 gfx2_palette_get は読み取りだけで、357 と同じく画面の owner を照合しない。KAPI の宣言（sdk/kapi.json）は変えない。USER の呼出しは、本体の前に既存の生成 wrapper（sys/kapi/kapi_generated.c（wrap_gfx2_palette_get））を通る。wrapper は count が 256 を超えれば INVAL を返し、長さが非 0 の出力先（count×4 B）が書けなければ呼び手を kill する（既存の出力の番、戻らない）。count=0 は rgb が NULL でも通る。この 2 つは adapter の状態より先なので、LOST や非 ACTIVE の間でも count=257 は INVAL、count=1 で rgb=NULL は kill。本体の順はその後に続く。①既存の context（sys/hal/gfx/v2/display.c）を owner の照合なしで通す（adapter の INVAL、非 ACTIVE の NOSYS、LOST の IO。順は §2.3 の手順 1）。②first<=N かつ count<=N−first（外は INVAL で出力不変）。③count=0 は rgb に触らずに N を返す。④count が 1 以上で rgb が NULL なら INVAL（WM の thunk の呼出しのための 1 行。USER は wrapper が先に止めている）。⑤実効の表を rgb に直に写して 0（USER の範囲は wrapper が済ませていて、WM は TRUSTED）。context は呼び手を既存の gfx2_caller_get で得る。USER の保存 frame を読むか、WM の thunk が置いた固定の呼び手（[境目の表 v4](GFX_LIB2_SHARED.md) の S-C-1、詳細8 §2.3）を返すかの分け目は gfx2_caller_get の 1 か所（K1c-登録が入れる）で、context の判定は呼び手の出所を見ない。だから WM の表の欄19（palette_get）と欄22（present_draw）は、USER の frame が無くても thunk から同じ context を通る。context を USER 用と WM 用の 2 本に分けず、呼び手を引数に取る版も足さない。
- 新設 int gfx2_palette_apply(u32 a,u32 first,u32 count,const u32 *rgb) は有効 owner/grant と全範囲/XRGB を検証、q=(c*15+127)/255 の全適用後だけ実効値17*qを公開。raw gfx2_palette が同口へ、所有者の旧 gfx_set_palette（RGB444×17）は提供者の apply_palette が非 NULL の時だけ同口へ（NULL の間は下の「今のコードのまま」）、WM の全表の thunk（欄31）は、固定の WM の呼び手で first=0 の同口を呼ぶだけ（grant と範囲の確かめは apply の 1 回）。旧 gfx_lease_palette(first,count,rgb) は現 grant と従来の全範囲 lease_mask 検証後、提供者の apply_palette が非 NULL の時だけ、RGB444×17 で同じ apply に接続（sys/hal/gfx/gfx_core_api.inc（gfx_lease_palette））。WM からの窓要求は wm_lease_check 経由。旧 gfx_get_palette は同じ表の実効成分の最寄りの 4bit（成分ごとに (c+8)/17）。4面の実効値は 17 の倍数なので今と同じ値。packed で 8bit の値を書いた番号（K1c の間は要求値が影に入る）も、切捨てではなく最寄り。旧 void 更新の失敗は旧値を保って戻るだけ（kernel は通知を送らない）。量子化するのは display_fmt=0（4面、M=15）だけ。ほかの形式は、K1c の間は今の gfx2_palette と同じく要求値をそのまま提供者の口に渡し、影にも要求値を入れる。shim で登録される packed の提供者は、今の shim の RGB444 への変換を通る（影は要求値のままで、今と同じずれ）。初期 256 色を取り込むまで、影の 16 番以降は書いた番号だけが実 DAC と一致する。M=63・255 の丸めと初期 256 色の取り込みは K1b の各提供者の段（詳細2 §2.6）。kernel の session が持つのは実効の表・N・貸せる範囲の 3 欄だけで、lease 前の元色と有効な lease は WM が持つ（詳細8 §2.5）。通常更新で予約色を書けるのは画面所有者。RGB→番号は実効 RGB との整数二乗距離、同点は小さい番号。
- PC-98 DAC は検証後の OUT が最後まで進み途中 status はない。WM は全表成功の後にだけ有効 lease・元色を交換し、palette イベント/必要な PAINT を配る。
- 組込 gfx_provider の追加欄 int (*apply_palette)(void *provider,u32 first,u32 count,const u32 *effective_rgb) は検証・量子化済み XRGB888 を受け、PC-98 は各成分/17 を DAC へ書く。成功後 HAL が session の表 → gfx2_pal_set(first,count,effective_rgb) → palette_shadow_set(index,(r+8)/17,(g+8)/17,(b+8)/17) の順で同期する（旧 shadow も旧 gfx_get_palette と同じ最寄りの丸め）。kernel は通知を送らない。成功の通知は、欄31 が 0 で戻った後に WM が送る既存の GUI_EV_PALETTE（詳細8 §2.5）。apply_palette が NULL の提供者（K1a-統合と K1b の結線の前）は、入口ごとに今の書込みの口のまま。v2 の更新口（gfx2_palette・欄31・binding を持つ親の復帰）は、今の GfxBackendV2 の palette の口に同じ値を渡す。旧口（旧 gfx_set_palette・gfx_lease_palette）は今のコードのまま（display_provider_set_palette に RGB444 で書き、gfx2_pal_set_v1 で同じ影を更新する。影が session の実効の表なので、表は今のとおり揃う）。分けるのは旧口の中の 1 か所（apply_palette が NULL かどうか）で、提供者が apply_palette を結線した時から同口を通る。of_fb は v2 の palette が NOSYS（sys/dev/video/of_fb/of_fb_v2.c（shim_palette））なので、K1b の of_fb の段まで v2 の更新口は今の NOSYS、旧口は今のとおり通る（詳細2 §4）。照会の 356 は影を読むだけなので、of_fb でも上の 356 の段の順で通る。raw 親の復帰の色は既存の display_provider_restore_palette のまま（詳細2 §2.1）。mode/親復元も旧実効全色を適用して同順に同期した後に grant を開く。
- leave の文字画面への復帰は、K0b の実装済みの経路（sys/hal/gfx/gfx_core.c（gfx_leave_for）→ gfx2_session_stop、CUI は gfx_shutdown、失敗時は gfx_display_failed）を使う。文字復帰列は §1 の通り。GUI 親は §2.1 の restore 経由、WM は sid を取り直す。試験 R。
- Ra266 の route の切替は既存の pc98_route_to_98（sys/platform/pc98/video/pc98_route.c）を使い、K1a が 2 点を直す。①route の読戻しが成功しても cell の確かめ（pc98_route_cell_check）が失敗した時は、pc98_console_set_safe(0) にしてから失敗を返す。今のコードは失敗を返すが console を開いたままにする。以後の文字 VRAM への出力は、既存の門（sys/platform/pc98/console.c（con_backend_safe）、sys/platform/pc98/display.c（display_text_start・display_restore_98）の先頭）が止める。②CUI の leave（gfx_leave_for）は、停止と解放の結果と、機種の 1 口の両方を見る。gfx_shutdown の本体を static int の 1 関数に括り、公開の void の gfx_shutdown はそれを呼んで戻りを捨てる包みにする。戻りは、失効の前に binding があって、LOST_HELD で返却を残した時の IO（返却を決める点と、見る adapter は §2.1 の (2)。元の adapter の state で決める）。binding が無かった時は 0。gfx_leave_for の CUI の枝は static の方を呼び、戻りが負の時と、文字画面に戻れていない時に IO を返す。口は sys/platform/pc98/platform_display_fallback.h と sys/platform/powermac/platform_display_fallback.h に static inline で 1 つ足す（display_provider_console_failed）。PC-98 は con_backend_safe の否定を返す。GeForce は開始の時に console を閉じ（sys/dev/video/geforce/backend_geforce.c）、pc98_route_to_98 が成功した時だけ開くので、leave の後の値が復帰の成否になる。GeForce を使わない構成では常に 0。PowerMac は常に 0（文字画面が起動の時から無い構成の戻りを変えない）。公開の gfx_shutdown の署名は void のまま。
- 旧 gfx_shutdown の入口は、専有 session では上の leave と同じ経路に委ねる。checked 版の revoke/regen と、失敗時に参照を保持して隔離する経路を新しく足さない。

## 3　大きさの見積もり

|対象|増分の見積もりと寿命|
|---|---|
|PC-98 カーネルのテキスト|列挙/bind・rows・draw・present・復帰で約4–7KiB、共通境界約3–5KiB。PPC は共通分のみ。新しい実行ファイルは不要。FD/MINIMAL への増分はカーネル圧縮後の実寸。実装段で make all の FD 残量64KiB 下限を確認する（[docs/08_build.md](../../08_build.md)（起動 FD と MINIMAL））。kdebug.bin に製品処理を置かない。|
|機種 RAM|1 binding の DRAW と saved は各 4×80×h、合計250KiB/125KiB（400/200行）。binding は DRAW を取った owner だけが持つ。既存 client は raw role の寿命が別なのでこの見積もりから差し引かない。mode 切替の間だけ旧新の ctx が並び、400行同士で合計500KiB。binding を持つ親からの enter では親の DRAW の番号の帯 640×h を leave まで像に持つ。前景の帯640Bを共用。|
|HAL RAM|dirty は1 binding あたり80×h（400行31.25KiB）。通知の仮保存は持たない。物理2ページは既存 VRAM。|

## 4　ファイルごとの変更と段

**K1c の範囲（2026-12-06 に絞った）。** K1c は共通の核と標準4面だけを持つ。共通の核は、登録（GfxBackend の 3 欄、fmt=0 の列挙、固定 scan の head_info、357、WM の表の thunk、head の今の mode の欄）、bind の枠（draw_bind.c の fmt=0 の順①〜⑥、binding を引く関数、解放の 2 手、DRAW の lock の NOSYS）、dirty、発行（専有面の枝と 361）、確定（present_draw、356、session の色、BIND 台帳と copy_window、WM の表の欄 28〜31）、context の LOST の 1 行。packed の提供者（PEGC・Cirrus・Trident・GF・of_fb）の bind、packed の mode の切替（固定 scan の判定、packed の早い 0、提供者の負 rc の 2 分け）、raw の sid の失効、head ごとの親の退避と復帰、2 つ目の head、部品の解除の時の解放は、K1b の最初の段（K1b-核、詳細2 §4）が入れる。K1c の間の packed は今の動きのまま。native 表を持たないので screen_surface(DRAW) は NOSYS（adapter が OK でない間は STALE）で、DRAW は取れず、binding は作られない。親は raw の経路で、公開 mode_set・flip・色の更新・部品の解除は今のコードのまま（fmt が 1 以上の mode への gfx2_mode_set に K1c は手を入れない）。packed に見える違いは、共通の 5 つだけ。context の LOST の IO、357・356 の実体、WM の表の thunk、scan の面を持たない head の head_info が返す scanout_sid（DISPLAY の alias の sid）、旧 gfx_get_palette と旧 shadow の最寄りの丸め。この文書の本文で packed に触れる所（fmt が 1 以上の順、GF・of_fb の枝、部品の解除）は K1b-核の設計として残し、K1c の実装者は fmt=0 の所だけを組む。K1c の受入は §5 の表（4面）で、詳細2 §5 の表は K1b の受入。

K0 の共通 API は段0担当。K1c は詳細2と一度だけ実装する。各行の括弧は差分行の概算。K1a の新設 .c は作る段で build/sources/order.mk（C_ORDER_LEGACY） の PC-98 video 群と build/sources/ownership.mk（OWN_DIRECTORY・OWN_COMPILE） の所有/コンパイル宣言に登録する。K1c の新設 .c も同段で共通 gfx2 source set と所有を登録し両像でリンクする。

|段・依存|ファイルと担当機能|
|---|---|
|fixture 先行（詳細1の最初の段、実装済み）|R 専有親の順序を host の fixture と変異で作った（gfx2_planar_parent）。予約・期限・着地の fixture は 2026-12-06 の棚卸しで設計から外した（末尾）。|
|K1c-登録（K0 の後）|sys/include/gfx_hal.h の GfxBackend の末尾に native_ops・native_provider・native_release（S-R-5）、sys/include/display_provider.h に §2.4 の色適用口、新設 v2/draw_bind.h に段0 B の 3 型と binding（詳細2 §2.1。v2/gfx2_int.h は include するだけ）、v2/enum.c (+35) に列挙と、固定 scan の head の head_info が既存の DISPLAY の alias の sid を scanout_sid に返す接続（詳細8 §2.3）、v2/caps.c は変えない（§2.1）。KAPI 357 gfx2_session_info の実体を v2/session.c に置き（v2/extended.c の NOSYS の stub を外す。値の出所で使う v2/modeset.c の mode_find を session.c・enum.c から呼べる共有の宣言もこの段）、WM の表の予約の欄 2〜22 を同名の公開の関数への thunk に差し替える（sys/kern/exec/shell_service.c。thunk の形と、gfx2_caller_get・gfx2_lock・gfx2_submit の WM の呼び手の扱いは詳細8 §2.3 の「WM の表の欄の担当」。357 の中身は段0 A）。登録は既存の gfx2_adapter_register のままで、HAL は device->v1 の欄を読む。|
|K1c-bind（登録後）|新設 v2/draw_bind.c に bind・公開・解放（§2.1 の (a)(b) の順）、新設 v2/draw_dirty.c に dirty の確保・返却と矩形を OR する 1 口（§2.2）、v2/modeset.c (+25) に、fmt=0 の mode への公開 mode_set の分け目（binding を持つ head の再 bind と、同じ mode の早い 0。fmt が 1 以上の mode の経路は触らない）、v2/surface.c (+40) に専有 stamp と alias 取得（screen_surface(DRAW) の最初の呼出しで bind）、v2/lock.c (+4) に DRAW の lock の NOSYS（READONLY も）。stamp は bind 成功経路のみ。sys/hal/gfx/gfx_core.c の capture_parent・restore_parent に binding を持つ親の退避と復帰、stop_display・sys/hal/gfx/gfx_core_shutdown.inc の gfx_shutdown と start_display の先頭に binding の解放（§2.1 の (1)(2)(4)(5)。(3) の部品の解除の gfx2_adapter_unregister の int 化と GF の detach の確かめは K1b-核）。binding を持つ親は head 0 の 4面だけで、head ごとの退避と復帰（詳細2 §2.1）は K1b-核。start_display・stop_display に head の今の mode の欄の入れ直し（詳細2 §2.1）。sys/hal/gfx/gfx_core_surface.inc の取消の相が lease_cancel_surface の戻りを、再生成の相が regen の失敗を返す直し（§2.1 の③⑤）。sys/kern/exec/exec_surface.h・sys/kern/exec/lease.c に、専有の間の DISPLAY の lease の BUSY（v1_bridge_begin は変えない）。gfx_core_shutdown.inc の本体を static int に括り、gfx_leave_for の CUI の枝がその戻りの負を IO で返す（負になるのは、失効の前に binding があって返却を残した時だけ。binding の無い leave の戻りは今のまま。console_failed の条件は K1a-統合が足す）。|
|K1c-発行（bind後）|v2/check_op.c (+20) に形状/実面、v2/submit.c (+45) に既存2走査との接続。新設 v2/native_submit.c (~100) に同期発行と rows の検証。KAPI 361 の実体（v2/extended.c の stub を外す）と、submit.c の surface の BUSY の読み替え（§2.2）。planner の型は足さず、packed_sw（詳細2 §2.4）は作らない。|
|K1c-確定（bind後、発行と並行可）|v2/draw_dirty.c (~90) に区間列挙と AND-NOT、v2/display.c (+35) に確定1件ずつの同期、詳細1が v2/session_palette.c を新設し v2/palette_state.c (+25) に session の色更新接続、KAPI 356 gfx2_palette_get の実体（v2/extended.c の stub を外す）。新設 v2/window_copy.c (~80) に BIND 台帳（B の bind_window/unbind_window）と copy_window 本体、WM の表の欄 28〜31 を window_copy.c の 3 口と gfx2_palette_apply への thunk に差し替える（詳細8 §2.3 の表）。詳細8 が WIN_BIND/RESIZE/DESTROY と WM の交差/issued をこの台帳に結線。旧 palette.c/旧 KAPI の色口を session 更新へ接続（旧口の中に、提供者の apply_palette が非 NULL の時だけ同口を通る分け目を 1 か所。NULL の間は今のコードのまま、§2.4）。|
|K1a-mode（登録/bind後）|新設 pc98/video/planar_native.h (~20) に内部宣言、planar_mode.c (~80、同じディレクトリ) に列挙/bind/解放。|
|K1a-rows → draw|新設 pc98/video/planar_rows.c (~65) に番号の双方向転送、planar_draw.c (~110) に適合/同じ入力条件での発行。|
|K1a-present（rows と並行可）|新設 pc98/video/planar_present.c (~70) に部分/全面と raw 確定。gfx_present.c、gfx_scroll.c の旧入口で §2.3 の専有条件を適用。旧ラスタ入口の遮断を接続。|
|K1a-統合|6欄がリンクできたこの段で planar_mode.c に extern 表の定義、sys/platform/pc98/video/backend_pc98.c の gfx_backend_pc98 の初期化子に表、pc98/gfx_selector.c の PC98 行に apply_palette を結線。§2.4 の route の 2 点（pc98_route.c、gfx_core.c の gfx_leave_for と両機種の platform_display_fallback.h の 1 口）。tests/support/fixtures/gfx2/ に native binding、planar rows/present、別 owner COMMIT の host fixture を機能別に新設。tests/gfx/ の runner と tests/registry.toml に sources・basis・変異を同段登録。|

各段は半日〜1日。mode の表から未実装欄を呼ぶ中間像を作らない。機種部品を単体リンク/fixture で先に成立させ、6欄が揃った段で selector を結線する。K1c と K1a の組合せを通してから詳細3が実面/T、詳細5が saved、詳細8が窓を接続する。

## 5　順序 + host の fixture の試験、変異と受入

製品結線後は実装を入力・期待値で検査する。統合時の host は実際の HAL planner と provider をリンクし、差し替えるのは page-select の I/O、4面×2 bank と owner の取得。PC-98 の RAM/DAC store に失敗状態を追加しない。期待値は番号配列の独立モデル。機種側変換コードを期待値に使わない。各行を独立に変異させ、行に記した観測で落ちることを要求する。

|項目|入力の順序と合格条件|変異|
|---|---|---|
|A 値渡し（K0先頭）|C/Rust 間で PC-98 は静的/shlib、PowerMac は静的 で GXRect の異なる符号・寸法、GXColor、copy_window 後続引数を往復し照合。失敗した境界は PM から段0レビューへ返す。|構造体の2欄入替。|
|M 列挙|提供者あり/なし→head/caps→count/get→preferred→ID探索。4面だけ1/2、2件、末尾 INVAL/out 不変。形式 mask は [境目の表 v4](GFX_LIB2_SHARED.md) の S-H-1 と照合し、未使用 sfmt=0 の FILL は照会可能。|両 mode に1、または通常 create へ bit0 を追加。|
|M 照会|未発見 ID は INVAL。失効 gen は STALE。正常な S→D COPY は照会0/HOW_NOSUPPORT、submit NOSYS・0/0。SET_PATTERN 照会後の単発 PAT は INVAL。各照会前後で pattern・dirty が不変。|照会で共有 pattern に保存。|
|M USER 入力|不正 USER VA の SET_PATTERN と HOSTDATA を check_actual で INVAL、dirty 不変。|範囲の確かめを外す。|
|B bind|DRAW を取らない enter では binding が無く、DRAW と saved の確保0。enter の後に旧 present で画面に C を出す→screen_surface(DRAW)。OUT は WP（A6h）の切替だけで（front の bank を読む時と、front の反対に戻す時）、DP と GDC への OUT は 0。画面は C のまま、saved は C、DRAW の GET は 0、dirty は空。1 画素を PUT して present_draw→その画素だけ変わる。raw の DISPLAY を lock したまま、原点を 1 にしたまま、の screen_surface(DRAW) はどちらも BUSY で物理不変。別走行で raw の enter→dirty のある旧 present（DP=1）→旧 scroll(0)（原点 0、gfx_scroll_page=1、SAD の base は h×40）→初めての screen_surface(DRAW) は BUSY で、OUT 0・DRAW と saved の確保0・SAD と DP/WP は前のまま。旧 present の直後（旧 scroll を呼ばず SAD=0）の screen_surface(DRAW) は、上のとおり成功。400行の DISPLAY/CLIENT/DRAW を個別に取得→200行の mode_set→3個それぞれ desc が STALE、新しい各 role の高さ200、両ページ0→400行へ戻す。別走行で dirty の確保、新 DRAW の確保、v1 の lease の取消をそれぞれ失敗させ、NOSPC・NOSPC・IO、物理の OUT 0・旧 DRAW と dirty が有効なまま。raw の DISPLAY の束の lease を持ったままの screen_surface(DRAW) は BUSY。専有の間の DISPLAY の束の lease の取得は BUSY・token 0、CLIENT の lease は成功。mode の切替の後の再生成を失敗させると IO・adapter は LOST。生きた別 owner の通常 S は BUSY、解放後の同じ番号は STALE。native_ops が NULL の提供者の head の screen_surface(DRAW) は NOSYS で、確保0・物理不変。CUI の leave の後、ctx の解放は1回。停止を失敗させた stop_display は、sid の失効・dirty の返却1回・native_release 0回（部品の解除の時の解放は K1b-核の受入、詳細2 §5）。|enter で bind する。同じ mode の bind で画面を消す。saved を 0 のままにする。bind 成功時に旧 DRAW sid を新 ctx へ付け替える。旧 CLIENT/DISPLAY の一方を残す。確保・取消の前に物理を変える。新寸法を旧 sid の高さと比較する。CUI の leave で ctx を返さない。DISPLAY の lease を見ずに bind する。SAD の base（gfx_scroll_page）を見ずに原点 0 だけで bind する。専有の間に DISPLAY の lease を通す。LOST_HELD で ctx を返す。|
|T rows|両高さで x=0,7,8,639、y=0,h−1、全16番号を PUT→未確定 GET、異なる pitch と padding 番兵。末行の16、短い pitch、範囲外 VA を拒否し DRAW/dirty 不変。|左右 bit 反転、番号を15でマスク、pitch を幅に固定。|
|T 束入力|正常 FILL→末行の番号16を含む PUT は INVAL、done=0（4面の adapter は発行を持たないので fence も 0）、DRAW・dirty・両 bank とも開始時の値。READBACK の出力先を後続の HOSTDATA の入力に重ねた束は INVAL、書込み0。|走査2で初めて値を検査。重なりの拒否を外す。|
|T pattern|同一束 SET_PATTERN(A)→通常 PAT 演算→SET_PATTERN(B)→通常 PAT 演算。異なる kind・fg/bg・payload の独立期待値を両矩形で照合。|2 回目の SET_PATTERN の写しを飛ばす。|
|D 疎な通知|透明 MONO、色鍵 COPY、SRCKEY 付き HOSTDATA の各々で同一行に2区間、外側に別の未確定1画素。先に2区間だけ確定、穴と隣の端 bit は旧色、外側は次の確定で初めて変わる。鍵/透明で飛ばした画素の DRAW・既存 dirty は不変、全透過後は通知0。MONO+SRCKEY は INVAL。重複 COPY は上下左右で元画像からの期待値と一致。|HOSTDATA の鍵を無視、透明 bg を書く、外接矩形を通知、または前向きに重複を上書き。|
|P 部分確定|各高さで DP=0/1、端 bit の隣に別番号を配置。1bit・7から8をまたぐ2bit・右端を順に確定。2 bank×4 plane を全比較。部分確定中 DP 書込み0回、WP 復元。|端を1 byte 丸写し、裏 bank に書く。|
|P 旧入口|同 owner が CLIENT へ C を描き旧 present、raw DISPLAY present、旧 scroll(+1)、直接 DISPLAY 書込みを順に試す。CLIENT と DRAW は別 sid/内容、前者の確定 C は saved/front にだけ反映、raw present は0、直接書込は BUSY、原点・bank 不変。続いて DRAW の隣1bit のみ確定し C と既存 dirty を照合。別 owner の gfx2_present/gfx2_present_draw は BUSY、旧 void present は無変更。|旧 present を旧 flip に直結、raw DISPLAY を CLIENT/DRAW に取り違える。|
|P 旧 geometry/ラスタ|200行への切替直後、旧 CLIENT desc/画面照会は640×200、原点0。行199と200を dirty 登録し旧 present、199だけ表示、200の番兵不変。旧ラスタ再生後に専有を取得し同 owner で gfx_present_raster を呼ぶ。DP・全 DAC・可視画素・saved・dirty の前後一致、旧再生呼出0。|旧高さを400に残す、旧ラスタを _flip_page/DAC 再生へ通す。|
|H 全面 flip|部分→別矩形→全面を全画素書込み。裏ページの中央には旧表示と異なる値を置く。DP 出力時点で裏の全有効 byte が今回の確定元と一致。逆向きにも繰返し、200行の有効範囲外の番兵を保存。|部分 dirty で反転、裏を1行転送する前に DP を発行。|
|W 窓 COPY（[境目の表 v4](GFX_LIB2_SHARED.md) の S-C-2）|実 gui_call(26) で S を登録。実 op 4・82 の handler から各交差の欄29出口と slot 362 出口で DRAW・dirty・front・issued を採取し、確定行と照合。|欄29内で確定、rows 成功だけで issued 消去。|
|W 交換|本人の RESIZE を新 S 検証で失敗させ旧寸法・sid・issued・台帳の行は不変。可視の issued を残したまま、unlock と完了が済んだ bind 中の S を本人が free すると 0 で面はその場で消え、最初に欄29 を呼ぶ COMMIT（この交差の COMMIT）が STALE で、WM が登録を外し、次の27は bound=0（この走行はここまで）。別走行で、S を生かしたまま同世代の子 enter/leave 後に27で bound=1、同じ S に全面 PAINT→COMMIT 成功。別 client が生きている他人の窓 ID を指定した COMMIT は、WM の owned_index の照合で BUSY・copy_window の呼出し0・転送0。|交換前に旧 S を解放、往復で有効 BIND を破棄、窓の持ち主の照合を外す、bind で参照を数えて free を CLOSING に残す。|
|C 色|初期16件と mask→RGB 成分8/9、246/247、255 を更新→実効0/17、238/255、255 を取得。画素番号不変、物理色一致。範囲跨ぎ・貸出不可番号は全件無変更。|下位4bit切捨て、0/7を貸出、範囲検査前に1色書く。|
|C 色表と通知|旧 set/get RGB444 と raw palette_get の×17を突合。窓が0/7を要求すると全拒否、WM が予約色を維持した16色 replace は成功。入力拒否では DAC/表/lease 不変・通知0。成功時だけ lease 交換後にイベント/PAINT。|全表に lease_mask を掛ける、成功前に新色を公開/通知。|
|C 通常 INDEX8|旧 set、WM replace、親復元の各直後に同じ番号の通常 INDEX8 S を1×1の最近傍 STRETCH で XRGB8888 S へ SW 変換（sys/hal/gfx/v2/sw_stretch.c（sample・gfx2_sw_stretch））。3経路の色を異なる実効 RGB に設定し、session 実効色・DAC×17・旧 shadow×17 と一致。|gfx2_pal 同期を省く。|
|R binding を持つ親（[境目の表 v4](GFX_LIB2_SHARED.md) の S-O-4）|親が DRAW に画面を描いて全部確定する（dirty は空）→子 enter→子が DRAW を取り mode_set で色と DP/WP を変更→leave。親の高さ・色が戻り、復帰の直後は DP=1/WP=0（譲る前の DP が 0 でも 1 でも同じ。start_display の DP=0/WP=1 から全面の確定 1 回の反転）、gfx_display_page と ctx の front は 1。表示（DP の bank）の画素と新 sid の GET は譲る前の画面と同じ、dirty は空。退避の間の session_read_scan の呼出しは 0 回。raw の CLIENT の内容と dirty_queue は譲る前のまま。親の復帰の bind を失敗させると（dirty の確保か bind_screen の NOSPC）、ctx は作られていないので解放0回・IO・grant なし・console の枝。bind の後の全面の確定を、装置の故障でない負 rc で失敗させると、sid の失効・dirty の返却・ctx の解放が各1回・IO・grant なし・console の枝。色の適用を失敗させると IO・grant なし・console の枝（binding はまだ無い）。|親 DRAW の退避を外す、復帰で全面を確定しない、色を全面の確定の後に適用する、binding を持つ親で session_read_scan を呼ぶ（呼出しの数で検出）、復帰の後に raw 親の DP/WP の復元を通す（DP が譲る前の値に戻り、表示が全面の確定の前のページになる）、bind より先に grant を開く、失敗の時に binding を残す。|
|R 一部だけ描いた親|初めての bind の後、DRAW の一部だけに描いて確定する→子 enter→leave。復帰の画面は DRAW の像（描いていない所は 0）で、dirty は空。kernel は front を像に足さない。譲る前と同じ画面にするのは、WM が空の DRAW を得た時に全面を書く順（詳細8 §2.2）。|復帰で dirty の画素だけを確定する、front を読んで像に足す。|
|R Ra266 の route|GeForce の開始で console が閉じた状態から、route の読戻しは成功、cell の確かめだけ失敗にして CUI の leave。leave は IO、console は閉じたまま、失敗の判定の後の文字 VRAM への通常の出力は0（cell の確かめ自身の書込みは数えない）。成功の時は console 返却1回・leave は 0。PowerMac で文字画面が無い構成の leave は 0。binding を持ったままの CUI の leave は、DRAW の sid が STALE・dirty の返却1回・native_release 1回で、leave は 0。|cell の失敗で console_safe を落とさない、leave が 0 を返す、leave の前後の値の差で判定する（開始の時に既に閉じているので 0 になる）、leave で binding の解放を呼ばない。|
|R 旧親/文字経路（実装済み、gfx2_session_switch）|旧 raw 親だけ origin=h−1 とし、2行の色が物理 h−1,0 に折り返す設定で子の leave。SAD/SL・旧 DP/WP・可視2行を照合。CUI への復帰は成功時に console 返却1回。|旧原点を0に丸める。|
|R 次の旧 present（実装済み、gfx2_session_switch）|旧 WP≠DP、非0原点、prev_dirty 内に未登録の CLIENT 値 X、旧 dirty_queue の別ワードに Y。復元後の両 bank 一致と prev_dirty 空を確認。次の旧 present で Y だけ表示、X は旧確定値。|旧 prev_dirty を再利用、子の dirty_queue を戻す。|
|R 旧 shutdown|旧 shutdown と新 leave を別々に同条件で呼び、物理復元各1回・追加 DP/WP 列0。同一 USER から CUI 復帰後の旧 framebuffer 取得は空・lease なし。GUI 親復元後は子と退避前の親の token/gen が失効、新しい親の lease だけで描画可。|旧 shutdown の物理列も通す。|

**ゲストと実機の観測手順。** PM が同じ SDK の owner から次の順に呼ぶ。各採取点で rc・mode ID・sid と画面写真/外部キャプチャを対応させる。host は同じ図柄で DP/WP と両 bank 全 byte を比較する。

1. PC-98 標準4面で count/get→enter(preferred=400行)→screen(DRAW)。16番号の図柄を PUT/GET。部分 present 直前/直後に画面を採取し x=7/8 の端、左右の番兵、要求外の未確定番号を P と照合。
2. 全画素にページ識別図柄 A を書き全面 present（0→1）、次は全画素を異なる図柄 B にし全面 present（1→0）。各呼出し直後と次の安定フレームで図柄の四隅と中央を採取、H の DP 発行時の全転送と対応させる。
3. 現 sid で mode_set(ID=2)→旧 sid の実面照会/PUT は STALE→新 screen は640×200。最終行199と16番号を含め P と A/B 両方向の H を反復。mode_set(ID=1) で再び旧200行 sid を拒否。palette_get→leave→シェルで文字を入力して R を観測。
4. Ra266 実機は標準4面、実際の水平同期設定を記録し、両高さ・両方向で戻り時点をフレームに対応づけて外部表示を採取する。次の帰線通過で期待図柄が見えること、後続フレームでも安定することを確認する。DP/WP のソフト値や NP21/W の成功だけでは実機着地の受入を閉じない。別周波数・機種へ広げる時は同条件で再観測する。
5. PowerMac は（K1b の of_fb の段の後）同じ列挙・enter/screen・PUT/GET・部分/全面 present・leave の入口で of_fb が公開した寸法/形式を使い、指定外の保存、通常 fmt0 拒否、文字復帰を照合する。3D は段0の NOSYS。

## 6　触る既存の検査と固定

|段|主な既存 ID と入力の固定、追従内容|
|---|---|
|登録/列挙|gfx2_enum_bounds（tests/registry.toml（gfx2_enum_bounds）、fixture tests/support/fixtures/gfx2/gfx2_enum_bounds.c（main） の packed ID=7、末尾 out 不変を保持）、gfx2_format_id (tests/registry.toml（gfx2_format_id）、通常 fmt0 拒否を保持)、gfx2_caps_size、gfx2_register_twice (tests/registry.toml（gfx2_register_twice）、重複登録)。専有表を持つ head の場合を追加。|
|bind/回収|gfx2_alias_update (tests/registry.toml（gfx2_alias_update）)、gfx2_alias_owner、gfx2_rebind、gfx2_modeset_failure、gfx2_scan_release、gfx2_detach_failure、gfx2_quarantine_owner (tests/registry.toml（gfx2_quarantine_owner）)。既存 role の寿命、確保失敗・停止不能で参照を早く解放しない固定に DRAW を追加。|
|実面/発行|gfx2_batch_snapshot (tests/registry.toml（gfx2_batch_snapshot）)、gfx2_submit_scan (tests/registry.toml（gfx2_submit_scan）)、gfx2_how (tests/registry.toml（gfx2_how）)、gfx2_unsupported (tests/registry.toml（gfx2_unsupported）)、gfx2_fence_order (tests/registry.toml（gfx2_fence_order）)。束の期待は [境目の表 v4](GFX_LIB2_SHARED.md) の S-F-1〜5・S-Q-2。HOW_SW を汎用 packed 関数へ無条件に送る固定は専有経路を別入力にする。|
|確定/機種|gfx2_present_retry、gfx2_shim (tests/registry.toml（gfx2_shim）)、gfx_provider_boundary (tests/registry.toml（gfx_provider_boundary）、tests/gfx/gfx_provider_boundary.py（verify） の機種境界・起動順/clear 長)。raw present の再試行と旧 shim の入力を保ち、新しい2 bank fixture は別の DRAW のみを操作。|
|全段|変更したファイルが tests/registry.toml の sources に入る検査も実行（特に共通 gfx2_int.h は SW・GART・GF の host fixture にも入る）。変更/追加した検査は --mutate。src_owner、build_sources、include_layers、link_layers、共通変更は ppc_common_compile、該当像の make all。最後の変更後に完走したログを実装報告に添える。|

## 既存の直し (台帳の候補)

- v1 shim の head 列挙は現 mode の形式しか返さない。[境目の表 v4](GFX_LIB2_SHARED.md) の S-H-1 を Trident の INDEX8 起動から RGB565 の ID 解決で検査する。

本稿は設計のみ。host fixture・変異、像の容量、ゲストと実機の物理着地は未検証。

## 段 0 への問い

0件。

## SHARED への問い

0件。

## 確定時の PM の反映 (sol の CHECK.r6 より)
- S-O-4 の専有親の所有先は §2.1 と §5 R に反映済み。

**ユーザーの選択の反映 (2026-12-05)**　Ra266 は現在使用可能。§5 H の実機観測を受入条件とし、操作は ROLES §6 の個別承認を得て行う。

## シングルタスクの棚卸し (2026-12-06)
ユーザー指示 (2026-12-06)「設計書のシングルタスクで過剰な部分を訂正」による。本文は書き換え済み。

| 節 | 削った物 | 代わりに足りる物 |
|---|---|---|
| §2.1 | native_ops の version/size と登録時の版・size・全欄の確認 | 部品の読み込み時の module ABI の世代の照合。組込は同じリンク |
| §2.1 | 切替の tx（gfx2_switch）、next/recovery の予約、prepare・restore・release・set_pending・drop_parent・stop_until の口 | bind_screen の 3 手（確保→既存の起動の列→ctx）。確保の失敗は物理を変える前の NOSPC |
| §2.1 | 入口の期限 land_us/end_us（100/200 ms）、行ごとの期限の確かめ、100 万 poll、gfx2_fence_wait_until・gfx2_adapter_lost_until・v1_bridge_rebind_until | 既存の gfx_vsync_wait と GFX2_MODESET_DL。4面は OUT と store だけで失敗しない。GDC は VSYNC を出し続ける |
| §2.1 | GDC の FIFO の途中再開の記録（fifo_pending、未送信位置の保存） | 既存の display_scroll の列 |
| §2.1 | 親の退避像の所有の移管（tx の captured → 親 session → 借用）、専有親の ctx の保持、未確定の画素を未確定のまま戻すための確定画像の退避 | K0b の session が像を 1 か所で持つ。WM が譲る前に全部確定するので、binding を持つ親の像は DRAW の 1 枚 |
| §2.1・§2.4 | checked 版の revoke/regen、unmap 失敗の隔離、emergency CUI、pc98_restore_text_checked | K0b の実装済みの leave と gfx_reinit_surfaces |
| §2.2 | 束の入力の kernel への複製と NOSPC、通知の仮保存、範囲不明の IO の隔離と復旧 | 入口の範囲の確かめ 1 回。READBACK の出力と後続の入力が重なる束は INVAL。4面は書込みで失敗しない |
| §2.2・§5 F | 4面での束内 fence・公開再送の試験 | 4面は HW の発行が無く fence は 0。詳細3 が HW の提供者で確かめる |
| §2.3 | 仮切替中の旧 lease・旧入口の BUSY | 切替は 1 回の呼出しの中で終わり、その間ほかの口は呼ばれない |
| §2.3 | 全面 flip の recovery の予約、2 回目の帰線の確認、DP 後の巻戻し、TIMEOUT | 既存の gfx_vsync_wait→DP/WP。上限は付けない。着地は §5 H の実機観測 |
| §2.4 | gfx2_dispatch_client（gui_call の実 op の記録と USER frame の照合、非局所退出での解除） | gui_call が渡す owner と、WM の既存の owned_index の 1 回の照合 |
| §5 | B 予約・B 最終設定と期限・F の 5 行・P の仮切替の部分 | 上の各行のとおり |

### 埋めた欠け
- §2.1: 切替の口の持ち主。設計は tx と 7 つの提供者の口を求めたが、実装済みの K0b は session の 6 欄で、合う宣言が無かった。bind_screen の 3 手と native_release の 1 欄に決めた。
- §2.1: binding を持つ親の退避と復帰の手順と持ち主（K1c の停止 1・2 件目と同じ型）。bind する時点を 3 つに決め、K1c が capture_parent・restore_parent に足す順を書いた。確定画素の読戻しは持たない（4面の読戻しは WP を 0 に戻すため）。
- §2.2: 束の入力の読み方。既存の 2 走査のまま、直に読むと決めた。
- §2.4: BIND 台帳の持ち主（kernel の window_copy.c）と、窓の持ち主の照合の持ち主（WM の owned_index、copy_window の前に 1 回）。
- §2.4: leave の文字画面への復帰の持ち主。K0b の実装済みの経路と決めた。Ra266 の cell の確かめが失敗した時に console を開かない事と、CUI の leave が IO を返す事は、既存の 2 か所の直しと機種の 1 口として残した（実機の経路の安全のため）。
- §2.1・§2.3: 物理を変える前に揃える物（raw の map と旧 DRAW の lock の BUSY、解除の失敗の印の IO、flip の pending の BUSY、dirty と alias の枠、v1 の lease の取消、DRAW と saved）の順と、帰線の待ちに使う関数（gfx_vsync_wait）と上限を付けない根拠。
- §2.1・§2.2・§2.4・§4（sol の照合 r1 の直し 2026-12-06）: bind に渡す mode は (b) が要求・(a)(c) が今の mode、fmt=0 の切替の後の head の欄の更新、KEEP を map より先に見る、取消の後の出口で raw の sid が変わり得る事、lease の BUSY を入力の検査の後に、再 bind・再 enter の返却は LOST_HELD の規則、98 の登録失敗の早い戻りは返却しない、unregister の代替の定義と 2 回目の戻り、361 は how をそのまま受けて柄を書き換えない、親の復帰は色を bind の前に。
- §2.1〜§2.4・§4・§5（K1c の総点検 2026-12-06。4 段を実物のコードと照らした）: 初めての bind の BUSY から旧 flip を外した、fmt=0 と packed の順の分け目と提供者の mode_set を呼ばない事、bind に渡す mode の出所、再生成の失敗を見るのは bind の経路だけ、専有の間の lease の BUSY は exec_surface_bridge_begin で見る、draw の adapter・head・role は HAL が入れる、native_mode を呼ぶのは fmt=0 だけで caps は変えない、preferred は enter(0) の解決、K1c の planner は既存の check_one で 361 の実体と BUSY の読み替えを発行が持つ、柄は今の static の 1 個、HOSTDATA・READBACK は rows 直結、dirty の bit の並びと OR の口の段、present の負 rc の規則、copy_window の範囲外と宛先の head と形式、欄31 の thunk は確かめない、kernel は色の通知を送らない、apply_palette が NULL の時の口、量子化は 4面だけ、DRAW の lock は全部 NOSYS、解放は 5 か所。
- §2.4（K1c の停止 2026-12-06 の直し）: bind_window が S を引く方法（sid から直接、owner の照合なし）。窓の持ち主は kernel に渡さない。BIND 台帳の「保持」の実体（行に sid を控えるだけで参照は数えない、copy_window が毎回引き直す）、26 と 19 の区別の持ち主（WM の bound）、持ち主の終了の行の片付け（WM の reclaim_owner）。
- §2.1・§2.4（sol のレビュー r5 の直し、fable reviewer の方向 2026-12-06）: CUI の leave の返却は、v1 の停止の直後ではなく、既存の v2 の停止の判定が元の adapter（a0）に済んだ後の 1 点で、a0 の state で決める。
- §2.1・§4（sol のレビュー r4 の直し）: 返却は停止を確かめた後だけで、部品の解除も同じ（止まっていなければ ctx と backing を残して detach を拒否）。dirty は失効で必ず返す。固定 scan の head_info が DISPLAY の alias の sid を返す接続（K1c-登録）。
- §2.1・§2.4・§4（sol のレビュー r3 の直し）: 専有の間の v1 の DISPLAY の lease（初回は BUSY、専有の間は取得口を閉じる）、再生成の失敗は LOST、解放の 2 手（失効と返却）の順と rc と LOST_HELD の扱い、CUI の leave へ結果を渡す形、mode_set に渡す sid（表示 sid の 1 つの規則）、357 と WM の表の欄2・4 の担当（K1c-登録）。
- §2.1・§2.4・§4（sol の照合の P1 の直し 2026-12-06）: CUI の leave の解放の IO は、失効の前に binding があった時だけ。DRAW を持たない raw の owner の leave は、元の adapter が LOST_HELD でも今のとおり 0（K1c の間の packed の動きを変えない）。raw の停止の失敗を leave の IO にするかどうかは K1b-核が決める。
- §2.1・§2.3・§4・§5（K1c の範囲を絞った 2026-12-06、8 回目の停止）: K1c は共通の核と標準4面だけ。packed の bind・mode の切替・raw の失効・head ごとの復帰・部品の解除は K1b-核へ移し、K1c の間の packed は今の動きのまま（§4 の冒頭）。gfx2_mode_set の分け目は fmt=0 の mode だけ。context の LOST の IO は owner と grant の BUSY より前（1 行、条件は割らない）。受入 B から部品の解除を外した。
- §2.1・§2.3・§2.4（sol の照合の直し 2026-12-06）: 356 は KAPI を変えず、生成 wrapper の先の INVAL（count>256）と kill（書けない出力先）を明記して本体の順をその後に続けた。WM の欄19・22 が context を通れる理由（呼び手の分け目は gfx2_caller_get の 1 か所）を書いた。screen_surface(DRAW) は、入口の確かめ → 非 OK は STALE → native 表が無ければ NOSYS の順。
- §2.1・§2.3・§2.4（同じ回の見直し）: present_draw の入口の順（context が先なので LOST の間は IO）、adapter が OK でない間の screen_surface(DRAW) は bind せず STALE、KAPI 356 の入口（呼び手は照合しない、LOST は IO、count=0 は N）。
- §2.1・§2.4・§5（K1c の停止 2026-12-06（7 回目）の 11 件の直し）: native 表の無い head の screen_surface(DRAW) は NOSYS。未登録の提供者への unregister は 0。旧 gfx_get_palette と旧 shadow の丸めは最寄り（(c+8)/17）。apply_palette が NULL の間、旧口は今のコードのまま（of_fb の旧口を止めない）。W 交換の受入を、S を free する走行と、S を生かした往復の走行に分けた。of_fb の分は詳細2 §4 の「K1c の間の of_fb」。
- §2.1・§5（sol の照合の P1 の直し 2026-12-06）: 旧 present（DP=1）の後の旧 scroll(0) が残す非 0 の SAD の base を、初めての bind の原点の確かめが通していた → 同じ確かめで BUSY（gfx_flip_enabled が有効で gfx_scroll_page が非 0）。B にこの順の BUSY・物理不変を足した。
- §2.1・§5（K1c の停止 2026-12-06（4 回目）の直し）: 本文と受入の食い違い。binding を持つ親の復帰の直後は、本文の順（start_display → 同じ mode の bind → 全面の確定 1 回）のとおり DP=1/WP=0 で、受入 R の DP=0/WP=1 を本文に揃えた。本文にもこの値と、raw 親の表示ページの復元を通さない事を書いた。R の bind の失敗は ctx の解放0回（作られていない）に、解放1回は bind の後の確定の失敗に分けた。B の同じ mode の bind の OUT は「WP の 1 回」ではなく WP の切替だけ（読む時と戻す時）。
- §2.1: bind の後の画面（最初の present まで残す。同じ mode の bind は saved を front から読む）、binding の解放を呼ぶ 4 か所、親の復帰の失敗の時に binding を返す順。

### 後で削る候補（実装済みの試験）
- sys/hal/gfx/gfx_core.c の capture_parent・restore_parent の、binding を持たない親の枝（確定画素の退避の session_read_scan、旧原点・SAD の復帰）と、その試験（tests/registry.toml の gfx2_session_switch の原点・未確定 2 画素の場合）。M2 の後は親が常に binding を持つ WM で、譲る前に全部確定するので要らなくなる。外すのは M2 の受入の後。
- docs/tasks/DEFERRED_TESTS.md の GFX2-D12-FIXTURE-MODEL と GFX2-K0B-SCAN-PROVIDER（packed の分）。設計から外した仕組み（alias の期限、候補表、DRAW と確定画素の別々の退避）を名指ししている。PM が持越しを今の設計に書き換えるか閉じる。
- tests/registry.toml の gfx2_planar_reserve・gfx2_planar_landing・gfx2_planar_budget のうち、予約の tx・仮切替・期限の停止再開という順序に固有の期待だけ。旧表示・色・参照（sid の失効、DP/WP、両 bank の画素）の観測は残す。
