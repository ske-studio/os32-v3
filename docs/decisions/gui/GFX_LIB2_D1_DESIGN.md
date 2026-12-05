# 詳細1　第6稿　PC-98 の4面を gfx2 の専有 DRAW として提供する

> 出所: gfx-lib2 の d1/DESIGN.final.md（2026-12-05、fable reviewer 全体承認、P1 0件）。
> 状態: **現行 (2026-12-05)** — 確定 (fixture 先行) (2026-12-05、境目の表 SHARED v4 に合わせた r6、sol の確かめ CHECK.r6、PM が末尾の行を反映)。実装の最初の段は host の fixture と変異だけ。

基点 main 3e9748338。

## r5→r6 の変更

1. 列挙・実面入口・再送・退出・窓 COPY の仕様を [境目の表 v4](GFX_LIB2_SHARED.md) の行に合わせた。末尾の「確定」を含む。
2. 新旧予約の失敗と revoke 後の安全な失敗を分け、旧 lease と3役の世代を B で照合する。
3. 専有親の退避記録を session に移管し、子の mode_set 後の leave を R で照合する。
4. 仮切替中の旧 lease 入口と期限付き停止の登録口を P・B・F に加えた。
5. 最初の実装段を順序の host fixture と変異に限定し、現行コードの直しは台帳候補に挙げた。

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
    struct pc98_planar_provider *provider; /* 全面 present 中の pending を参照 */
    u8 front, access;
};
/* planar_native.h で宣言。実体は K1a-統合で定義する。 */
extern const struct native_ops pc98_native_ops;
struct pc98_planar_provider { struct gfx2_switch *pending; };
extern struct pc98_planar_provider pc98_planar_provider;
/* selector の g_backend_list[] の PC98 行に追加する指定初期化子 */
 /* .native_ops = &pc98_native_ops, .native_provider = &pc98_planar_provider,
    .prepare = planar_prepare, .restore = planar_restore, .release = planar_release,
    .stop_until = planar_stop_until, .drop_parent = planar_drop_parent, .set_pending = planar_set_pending, .apply_palette = planar_apply_palette */
/* planar_mode.c */
const struct native_ops pc98_native_ops = {
    .version=1, .size=sizeof(struct native_ops),
    .native_mode=pc98_native_mode, .bind_screen=pc98_native_bind,
    .check_native=pc98_native_check, .run_native=pc98_native_run,
    .rows=pc98_native_rows, .present=pc98_native_present
};
```

- native_mode(provider,head,fmt,index,out) は head=0、fmt=0、index=0/1 に限り、id=1/2、w=640、h=400/200、fmt=0、scan_pool=0（現 head の専有 sid を使用）を返す。out をゼロ初期化した一時値から成功時だけ写す。未知のタイミング値は0。preferred は1、enter(0) は preferred 解決。内部 hw_mode はこの添字で機種表から引く。末尾は INVAL、故障は IO。count は末尾の INVAL のみ終端扱い。
- HAL の count/get、mode_find、head/connector の形式列は [境目の表 v4](GFX_LIB2_SHARED.md) の S-H-1。専有列の探索は index=0 から始め、一致した info.id を使う。末尾 INVAL は未発見、途中 IO は mode_set/enter へ伝える。
- 実面照会・submit の入口は [境目の表 v4](GFX_LIB2_SHARED.md) の S-C-1・S-R-1。画面操作で明示 gen がない場合は session/alias の stamp を照合する。列挙は非 active 登録の列も照会できる。
- HAL は旧 session を保持し、新 alias slot・dirty・新 backing を予約する。PC-98 登録の provider 実体は静的1個（登録→drain/detach まで有効）。HAL が選んだ a->index を仮切替記録に渡し、bind はその番号を draw.adapter に設定する。B の6欄・out の成功時限定を保つ。
- 下記は K1c と組込 PC-98 の切替内部口（新設、公開 ABI に追加しない）。tx は前景の切替1件。HAL 所有の tx に adapter 番号、旧 session、仮 slot/dirty、新 ctx、changed を置き、提供者の pending はその tx を prepare から release まで借りる。prepare は割当と旧状態捕捉、bind_screen は準備した ctx を使う。out は alias の予約後に構築し、成功まで caller に写さない。
```c
/* 新設、sys/include/display_provider.h。旧 session と仮予約の中身は HAL 所有。 */
struct gfx2_parent_image; /* 新設、不透明。提供者の私有型。所有の移管は下記 R */
struct gfx2_switch {
    u32 adapter; struct gfx2_session *old; struct gfx2_reservation *next, *recovery;
    void *new_ctx, *private; /* private は prepare で機種が確保、release で未移管分を返却 */
    struct gfx2_parent_image *captured; const struct gfx2_parent_image *restore_from; /* 移管前の所有 / 復元中の借用 */
    unsigned long long land_us, end_us; /* 絶対期限 */
    enum { GFX2_SWITCH_BIND, GFX2_SWITCH_PRESENT } purpose; bool changed, dp_issued, fifo_pending;
};
/* 同ヘッダの既存 struct gfx_provider に追加するメンバー */
const struct native_ops *native_ops; void *native_provider;
int (*prepare)(void *provider, struct gfx2_switch *tx);
int (*restore)(struct gfx2_switch *tx);
void (*drop_parent)(void *provider, struct gfx2_parent_image *image); /* 解放可能な退避親のみ */
void (*release)(void *provider, struct gfx2_switch *tx);
void (*set_pending)(void *provider, struct gfx2_switch *tx); /* 全面 present の入口/出口、NULL で解除 */
int (*stop_until)(void *ctx,unsigned long long end_us); /* 組込 provider の期限付き停止 */
int (*apply_palette)(void *provider,u32 first,u32 count,const u32 *effective_rgb);
/* 以下は機種内部の実装宣言。publish_switch だけは HAL 内部。 */
int planar_prepare(void *provider, struct gfx2_switch *tx);
void planar_begin_change(struct gfx2_switch *tx); /* 最初の物理変更の直前 */
int planar_origin(struct gfx2_switch *tx, unsigned h, unsigned y, unsigned flip, unsigned page, unsigned long long deadline_us);
int planar_restore(struct gfx2_switch *tx); /* 保持した旧画面を再設定 */
void gfx2_publish_switch(struct gfx2_switch *tx, const struct native_screen *s);
void planar_release(void *provider, struct gfx2_switch *tx);
```
- B の予約・復帰順の根拠は [境目の表 v4](GFX_LIB2_SHARED.md) の S-O-4。flush/unlock→旧受付を閉鎖→drain→prepare で next と recovery の slot・dirty・backing、親退避の容量と参照をすべて確保→旧状態捕捉→checked revoke→物理 bind。準備中は tx を pending に置く。どちらの予約失敗でも仮資源だけ返し、旧受付を再開して NOSPC。元の CLIENT token/PTE に触れる段は revoke から。
- 全予約（旧 role の再公開分も含む）の後、旧 raw 親では旧 DP/WP を控え、WP=旧 DP で §2.3 の行対応を逆にたどり4面を保存し、直ちに WP=旧 WP に戻す。DP・原点・公開 stamp はこの読み取りでは変えない。受付閉鎖中に旧 shadow の RGB444 全16色を親の基準色として保存。display_provider_raster_reset() は再生 RAM だけを消す（sys/platform/pc98/video/splash_raster.c（pc98_splash_raster_reset・color・pc98_splash_raster_table））。停止後に begin_change を立て、専有公開前に必ず基準色を DAC に全適用し、bind の色初期化後もこの表を子の初期実効色として §2.4 の3表と同期する。巻戻し・親 leave でも保存した基準色を全適用し、旧再生は停止したまま戻す。
- 公開 mode_set／present_draw の入口（窓経由でも slot 362 の入口）で t を一度読み、land_us=t+100ms、end_us=t+200ms。flush/unlock、受付閉鎖・drain、先行 fence、転送、帰線は land_us、物理復元・緊急復帰は end_us を引き回す。相対値を取る口へは各待ちの直前に deadline−now を渡す。残り0以下では待ちを開始しない。表示の期限切れで旧表示が確保された場合は TIMEOUT、fence 待ちの期限切れ・復元不能は IO。sys/hal/gfx/v2/modeset.c（GFX2_MODESET_DL・gfx2_mode_set） の1秒待ちを専有経路から外し、sys/hal/gfx/v2/fence.c（gfx2_surf_quiesce） の last_write 後に再読して last_read の残りを求める。全面転送・退避・復元は各行の前後で期限を確認。部分確定は期限内に着手できる1区間ずつ WP 復元まで完走する。時計逆行/読出失敗・各相100万 poll でも IO、停止を確認できない参照は隔離する。 新設の内部口 gfx2_fence_wait_until(a,f,wait_us,end_us) は refresh/待ちの故障を含む新しい故障を [境目の表 v4](GFX_LIB2_SHARED.md) の S-F-2・S-F-4 に従って扱い、gfx2_adapter_lost_until(a,end_us) に接続する。停止は pc98/gfx_selector.c の g_backend_list の標準4面行で登録した a->provider->stop_until(a->ctx,end_us) を残時間がある時だけ呼ぶ。GfxBackendV2 の必須 stop は既存の module ABI の欄。欠如・停止失敗・期限切れは LOST_HELD として scan/DMA/backing/AS を隔離し IO。期限なし stop や GF の独自1秒待ちを呼ばない（sys/hal/gfx/v2/fence.c（gfx2_adapter_lost・gfx2_fence_wait_k）、sys/dev/video/geforce/gf_v2_life.c（gf_v2_stop））。v1_bridge_rebind_until(deadline_us,end_us) は各 alias の read/write に同じ相期限を渡し、timeout/更新失敗を返す（sys/hal/gfx/v2/v1_bridge.c（GFX2_REBIND_DL・v1_bridge_rebind））。着地側の再公開は land_us、巻戻し側は end_us 内で完了した時だけ grant を開く。
- bind は新 DRAW/saved=0・dirty 空。begin_change は旧画面を書き換える最初の OUT/消去の直前。起動末尾は planar_origin(tx,h,0,0,0,land_us)。slave 帰線 low→high、FIFO の受入確認、SCROLL、計算済み PRAM 前半4 byte、FIFO empty、後半4 byte、FIFO empty、最終 DP/WP と PRAM の後に改めて low→high を確認して bind 成功。帰線待ち中には未送信パラメータを作らない。
- FreeBSD releng/10.4 sys/pc98/cbus/gdc.c:660–688,775–792（LINE30）に従い、SCROLL と各 byte の直前に FIFO 非 full、各4 byte 後に empty を確認。機種 private に8 byte、次の未送信位置、待機中の empty 境界を保存し、OUT 後だけ位置を進める。途中停止時は fifo_pending とし、end_us 内で未完の empty／未送信 byte から再開、末尾 empty の後だけ旧設定の先頭へ進む。確認不能なら GDC 命令も emergency text も出さず隔離。
- bind 出力は draw={adapter,w=640,h,fmt=0,pool=SYSMEM,head=0,role=DRAW,pitch=80,bytes=4*80*h,gpu_off=0,kva=NULL}、display_fmt=0、transfer_fmt=INDEX8、ctx=機種側。pitch は1 plane の行幅。番号転送の pitch は呼出側が別に渡す。専有 DRAW は線形 lock 非対応 (NOSYS)、借用 sid は free 不可。生 DISPLAY/CLIENT からこの印を合成しない。
- HAL は専有印と (provider,adapter_gen,head,mode_id,ctx) を sid に結ぶ。公開 mode_set は[境目の表 v4](GFX_LIB2_SHARED.md) の S-R-1 に合わせて sid・装置・owner/grant・head/conn・mode を検査し lock/先行 fence を確認し、通常の SCANOUT usage・packed pitch 検査の直前で分岐する。今の head の専有 sid だけが新しい専有 mode を指定可能。新 mode の高さと**旧** sid の高さの一致を要求しない。生きた別 owner は BUSY、別 head/通常面の組合せは INVAL、失効 sid/gen は STALE。
- mode/leave/全画面譲渡は flush/unlock →受付閉鎖→drain→切替。結果は次表。物理変更後は旧 sid が失効し、閉鎖中は画面を公開しない。publish は予約済み slot に mode/色/scan/DRAW と owner/grant を一括設定する。release は scan 停止・参照解除済みの不要 ctx だけを解放。detach も同じ順。
- R の退避寿命は [境目の表 v4](GFX_LIB2_SHARED.md) の S-O-4。pc98 の私有 gfx2_parent_image は親種別と色・mode・DP/WP・原点を持つ。raw の枝には確定4面・固定 CLIENT の退避コピー・dirty_queue・flip、専有の枝には親 ctx（独立 DRAW と saved）と HAL の dirty 保持参照を置く。prepare で tx->captured が所有し、enter の公開時に専有親では親 session の退避欄 {ops,provider,image} へ、raw 親では従来の子 session の parent 欄へ移して captured=NULL としてから tx を release する。
- 子の mode_set が交換するのは表示 binding。leave は tx->restore_from に専有親なら親 session の退避像、raw 親なら子の parent.image を借り、退避元の ops->restore(tx) で saved・色・mode・DP/WP を戻す。専有親の新 binding に親 ctx と dirty の保持を渡し、raw 親は CLIENT・dirty_queue を復元する。再公開後に借用を終えて drop_parent を1回呼ぶ。enter 失敗は tx が未移管分を返し、復元失敗の退出は [境目の表 v4](GFX_LIB2_SHARED.md) の S-O-2・S-O-3。
- bind/restore の最終帰線成功後、HAL に戻る直前の受付閉鎖中に機種が selected_mode を機種表から設定し gfx_current_height、vram_scroll_y、gfx_flip_enabled、gfx_display_page、ctx の front/access を確定値に揃える（専有は原点0・旧自動 flip 無効）。復元・bind の物理確定後、checked regen が kernel CR3 で対象 ledger を ledger_surface_regen(sid,&geom) により新 gen/ready にする。CLIENT は幅640・pitch 80・高さ h、plane_offset[i]=i*80*400（sys/platform/pc98/gfx_surfaces.c（gfx_sf））、DISPLAY は従来の各面の backing を保つ。gfx_bind_client で bb[] と backend を同じ ledger に結び、期限付き v1 bridge と新 DISPLAY/CLIENT/DRAW を構成。全 role の再生成成功後に gfx_started=1、policy 再評価、最後に grant を開く（sys/hal/gfx/gfx_core_surface.inc（gfx_selected_source・gfx_surface_source・gfx_reinit_surface_roles）、sys/hal/gfx/gfx_core_framebuffer.inc（gfx_bind_client）、sys/hal/gfx/gfx_core_bridge.inc（gfx_framebuffer_bridge））。失敗なら閉鎖・隔離。親復元は旧 geometry/backing を使う。全面 flip 成功時は走査確認後に ctx と gfx_display_page を同時更新。

|切替結果|復帰と公開、返す rc|
|---|---|
|物理変更前（changed=0）の安全な失敗|予約時は B の順。revoke 済みなら閉鎖中に元 ledger の ready を戻し、保持した旧3 alias のまま started・policy・旧 grant を再開して元 rc。regen/rebind は呼ばず、解除済み token は本人が再取得する。drain/revoke の安全を確認できない出口は [境目の表 v4](GFX_LIB2_SHARED.md) の S-O-2・S-O-3。|
|bind 成功|新 ctx の DP=0/WP=1、原点0、色、両ページ0の設定と最終帰線の確認後に新 sid を公開、旧を退役、0。|
|changed=1 で bind 失敗|初回 bind の消去を再実行せず planar_restore。旧 mode・原点→WP=旧 front で旧 saved を全面転送→旧色→旧 DP/WP→有限帰線で走査確認。旧 DRAW/dirty は保持した RAM のまま新 sid で再公開、元 rc。旧 raw 親は §2.3 の行対応で表裏に旧確定像を復元し、旧 CLIENT と未確定 dirty を保持してprev_dirty.count=0 として再開（両 bank は同じ確定像）、CUI は §2.4 の文字復帰後に grant なし。|
|復元失敗|旧新 alias を失効、受付閉鎖、scan/backing を隔離・保持し IO。revoke が成功し FIFO 完了と残時間を確認できる安全な経路で emergency CUI を試み、失敗時にも GUI 成功を公開しない。|

- host 対は §5 の M/B/R。切替後に旧 sid を新 ctx へ付け替える変異、予約失敗前に旧 grant を消す変異を別々に検出する。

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
- 新設 planner の型は下記。[境目の表 v4](GFX_LIB2_SHARED.md) の S-C-1 で得た caller を使い、検証・lookup・planner に同じ caller を渡す。input の行は元 VA の向き・範囲検証済み。照会は検証した caller から行単位の固定帯で値を読み、保持/割当なし。submit は走査1で所有する不変な複製を読む。READBACK の出力先は caller を伴う検証済み書込先として扱う。
```c
/* sys/hal/gfx/v2/gfx2_int.h（gfx2_caller） の既存型を拡張。従来の3欄を同じ caller から設定する。 */
struct gfx2_caller { int app_id; struct addrspace *as; u32 owner; enum { GFX2_USER, GFX2_RESIDENT } kind; struct caller_access access; };
struct gfx2_input_view { const u8 *read; u8 *write; u32 pitch, row_bytes, rows; bool snapshot; };
int gfx2_plan_actual(struct gfx2_adapter *a, const GFX2_Op *op,
    const struct gfx2_caller *caller, const struct gfx2_input_view *input,
    const struct gfx2_pattern *active_pat, struct gfx2_exec *ex, u32 *how);
```
- SET_PATTERN ごとに束所有の別スロットへ kind・mono/color・fg/bg を解決し、後続 ex.pat はその const struct gfx2_pattern を指す（sys/hal/gfx/v2/gfx2_sw.h（gfx2_pattern・gfx2_exec））。全スロットは走査2の同期利用/emit 取込まで保持。束開始時の active_pat は空、単発照会は stack の一時値を捨て、先行 PAT が必要なら INVAL。HOW_NOSUPPORT を NOSYS にするのは submit のみ。
- submit は有効な出力先を確認すると done/fence の返却値を0から集計する。走査1で全命令を複製し、全 read 入力（HOSTDATA の全有効番号、MONO/ROP4 の有効行、SET_PATTERN の固定長）を kernel 所有の領域に行ごとに複製。行末 padding は読まず snapshot の pitch は有効行幅にする。総長の加算・行番地を検証、確保不能は NOSPC。READBACK は書込可能範囲だけを検査。元の pitch による範囲検査と snapshot 上の clip offset は別に計算する。全入力の実値（鍵で飛ばす番号も含む）と全命令の適合を検査してから走査2を開始。走査2は SET_PATTERN を含め元の入力 VA を再読しない。READBACK が後続入力を上書きしても走査1の値を使う。同期利用または emit の入力取込完了まで保持。
- 機種 SW の適合表は次の通り。各行で通常の命令 field 検査と clip を先に行う。色番号の検証対象は実際に使う色。照会で不正が分かれば負 rc を返す。WRITE の書込み区間を通知するのは成功時だけ。

|実面と命令|入力条件と実行、dirty|
|---|---|
|D ← FILL|PATCOPY、単色0..15、pattern 無し。clip 内を塗り、非空矩形1件。|
|D ← D の COPY|同じ binding、等寸、SRCCOPY、pattern 無し。src/dst key は範囲比較を生の番号に適用。重複時は下へ移動なら下行から、各行の src を最大640B の帯に読み切ってから dst を更新。横重複・鍵判定もコピー前の入力で決まる。|
|D ← MONO|MSB-first の bitmap、fg と不透明な bg は0..15。透明背景指定時の0 bit は元の dirty を保つ。疎な出力は実際に書いた各行の連続区間を通知、全透過は0件。SRCKEY/DSTKEY 指定は fields で INVAL。|
|D ← HOSTDATA、D → READBACK|HOW_SW。HAL が検証済み番号を clip し、SRCKEY の閉区間内を飛ばす。各行で残った連続区間だけ対応する p と rows(write=1) に渡し、その区間だけ dirty に OR。鍵なしは矩形を1回で渡せる。READBACK は rows(write=0)、通知0件。|
|通常 S ↔ D、上表以外の正当な画素演算|native は HOW_NOSUPPORT。GX が実面照会後に帯で必要な GET、整数演算、書いた連続区間だけ PUT。PUT/GET は直結 rows で再帰しない。通常 S ↔ S は packed planner を使う。|

- run_native(ctx,ex,changed) は戻る時に完了。changed->rect(changed->ctx,&r) の寿命は呼出し内で閉じ、各 r は宛先の実書込みと一致させる。同色を上書きした画素も含む。HAL は結果0だけ採用する。dirty は予約済みの行別ビット集合（640 bit/行）、通知の OR、確定した交差の AND-NOT。PC-98 は入力/範囲の拒否をすべて書込み前に済ませ、以後は RAM のみで必ず0を返すため通知を直接 OR する。途中で失敗し得る提供者だけ呼出し内に通知を仮保存し、成功時に採用する。範囲不明 IO はこの DRAW を隔離し、present と T 再送を閉じる。復旧は信頼できる saved を新 DRAW に複製し dirty を空にして §2.1 の消去なしの復元口で物理状態を戻し、旧 sid を失効させ、再描画を要求する。
- 束の発行結果・故障・再送は [境目の表 v4](GFX_LIB2_SHARED.md) の S-F-1・S-F-2・S-F-3・S-F-4・S-F-5 および S-Q-2。PC-98 の T は帯ごとの GET→整数演算→PUT。CPU begin を経ない rows の転送前に S-F-3 を適用する。前束と別 backing を使う試験を §5 F に置く。

### 2.3　部分確定と全面 flip

saved は機種所有の確定済み4面、DRAW は未確定分を含む RAM。専有中は origin=0。DP が物理表示 bank、WP が CPU 窓の bank を選ぶ。専有時 PRAM は flip=0 で SAD1=SAD2=0、SL1=400、SL2=0、DP の変更で SAD を変更しない。CPU 行 offset は y*80+x/8。旧 raw 親を復元する時だけ旧 scroll の式（sys/platform/pc98/gfx_scroll.c（display_scroll））を使う。base=flip ? page*h*40 : 0 (page は旧親が SAD を最後に設定した時の DP。flip で DP が変わっても SAD は変わらないので、復帰では旧 DP ではなくこのページを使う、2026-12-06 Opus レビュー R3-3)、SAD1=base+origin*40、SAD2=base、SL1=(h−origin)*(400/h)、SL2=origin*(400/h)。旧 DP/WP と flip を戻す。論理行 y の転送先は WP で選んだ bank の ((y+origin)%h)*80+x/8、SAD の base を加算しない。旧非0原点では行別に転送する。
- 専有中の物理書込みは §2.3 の機種確定処理だけが行う。raw CLIENT は旧 client backing、DISPLAY は旧表示 role のまま、いずれも DRAW と別 sid。owner/grant 付き CLIENT の従来描画を許可。旧 gfx_present_dirty 系は CLIENT の旧 dirty 範囲を入力にして同じ端 bit 保存処理で front と saved を更新し、DRAW/dirty は変更しない。旧 present のページ反転を呼ばない。gfx2_present は DISPLAY role の確定口。標準4面には DISPLAY の shadow push がなく、直接書込みも専有中閉じるので owner 検証後は従来通り0・表示不変（sys/hal/gfx/v2/display.c（gfx2_present））。別 owner は BUSY。DISPLAY の取得・desc は旧 role を返し、bank を固定できない直接 map/lock・書込、独立した raw flip/scan の差替えは専有中 BUSY。専有開始前に既存 mapping/lock を解消できなければ BUSY。旧 scroll の非0変更は専有中 BUSY（void 口は無変更）、0 の再設定は無操作。旧 init/leave は同じ譲渡/復帰口を通る。旧 raw 単独時は従来の role/スクロール/flip を使う。
- 旧単面・束の USER 入口では引数（role・access・refs/count・出力先）と本人を検証し、切替対象は tx に保持した旧 ledger の sid/gen と照合する。失効 ref は STALE。有効な ref の仮切替判定は gfx_policy_blocks_map と公開 source の取得より先に行い、両 role に BUSY を返す。旧 framebuffer は同じ位置で空を返す。安定時は source→現 gen・grant 照合→bridge_begin/lease_acquire。専有中の DISPLAY は query のみ、CLIENT は現 grant の本人が取得できる。
- gfx_present_raster(table) は sys/hal/gfx/gfx_present.c（gfx_present_raster） の入口で専有/仮切替中を判定し void のまま無変更で戻る。同 owner も dirty 転送・_flip_page・DAC 再生に到達しない。旧 raw 単独時は従来の再生。ラスタ色の後継 API は詳細8 の1対1棚卸しに送る。

1. present_draw は current owner/grant/head と DRAW を照合、入口の land_us の残時間で先行 fence を同期、要求と画面と dirty の交差を求める。解決済み DRAW binding・要求矩形・入口の2期限を §2.4 の gfx2_commit_bound に渡し、同口が交差を列挙する。空なら I/O なし。交差の全画素が密なら1矩形、それ以外は行の連続区間。HAL は各交差を native present(ctx,&r) に渡し、0 が返った交差だけを消す。
2. 部分確定は DP を固定し、WP を front に設定して4面を書く。各 byte の mask は [x,x+w) に入る bit の OR。中央は FFh、端は部分 mask、1 byte 内なら左右両条件の積。物理 byte は (旧物理 & ~mask)|(DRAW & mask)、saved byte も同じ式で旧 saved に適用する。指定外に古い dirty があっても転送しない。WP を元へ戻し、物理書込み完了後に saved の更新を確定する。
3. native に渡った交差が面全体の場合だけ、WP=front^1、4本の有効 80*h byte を DRAW から全部同期転送する。過去の裏ページ履歴は信用しない。これで裏全面と今回の確定元が一致した状態を作る。帰線の立上がりを期限付きで待ち、既存の DP → WP 順で反転する。書いた側の変数だけで成功にせず、次の帰線立上がりまで有限待ちして1走査境界の通過を確認し、 front 更新・saved 全面更新・成功返却。全画面要求でも dirty が疎なら手順2。全 dirty を外接で全面扱いしない。
   全面交差では最初の WP/転送より前に HAL 共通の確定口で recovery の3 role を予約→tx を prepare（用途は全面 present、新 ctx の割当不要）→set_pending。旧 session/ctx・DRAW/dirty・saved は保持参照、mode・実効全色・DP/WP・原点は値で保存し、走査確認まで旧 saved を上書きしない。prepare 失敗は予約と保持を返し出力0、資源不足は NOSPC。機種は DP の OUT 直後に tx->dp_issued=true。部分交差は復元 slot 不要。
4. DP 前の期限切れは WP を元へ戻し TIMEOUT、同 sid、旧 front/saved、元の dirty。DP 後に次の立上がりが得られなければ受付閉鎖・旧 sid 失効。mode/原点0を再設定し、旧 front bank に旧 saved 全面を戻す→旧 DAC 全色→旧 DP/WP→有限の新しい帰線。全手順が完了した場合だけ既知の DRAW/dirty を引き継いだ新 sid と旧 grant を公開し、期限切れの present は TIMEOUT。復帰側も期限切れなら両 sid 無効、受付閉鎖、参照保持、IO。未知の DRAW 書込みの §2.2 の復旧とは区別する。部分確定の VRAM store には途中 rc がなく、検証後は WP 復元・saved 更新まで完走する。試験 P/H/F。
   HAL は present の rc と tx->dp_issued を読む。成功/DP 前失敗は予約を返し、DP 後の着地失敗 は全 role を失効し grant 閉鎖→checked revoke 成功→組込 restore→checked regen の順で復元する。unmap 失敗は §2.4 の隔離出口。成功時だけ recovery に同一 DRAW/backing・dirty と新 stamp を設定し grant を再公開。復元失敗は HAL が参照を隔離し slot を非公開に保つ。復元に使う値は prepare の記録から取り、成功・失敗とも隔離対象を移管してから set_pending(provider,NULL) と release で貸出を終える。機種は sid・grant・dirty 台帳を操作しない。

### 2.4　別 owner の窓、色、文字画面

- 窓の本人照合・交差の選択・確定は [境目の表 v4](GFX_LIB2_SHARED.md) の S-C-1・S-C-2（末尾「確定」を含む）。PC-98 は B の4引数から等寸の dst={dx,dy,src.w,src.h} を作り、src/dst の範囲外は INVAL。
```c
int gfx2_copy_window(u32 window, GXRect src, int dx, int dy); /* B の thunk 先 */
int gfx2_bound_source(u32 window, const struct caller_access *client, GXRect src, struct gfx2_surf **s); /* 照合して保持 */
int gfx2_copy_bound_rect(struct gfx2_surf *s, GXRect src, struct gfx2_binding *draw, GXRect dst, unsigned long long land_us, unsigned long long end_us);
int gfx2_commit_bound(struct gfx2_binding *draw, GXRect dst, unsigned long long land_us, unsigned long long end_us); /* 新設、§2.3 の同期確定 */
int gfx2_dispatch_client(u32 expected_op, struct caller_access *out); /* 新設。本人一致は0、不一致は BUSY */
int gfx2_bind_window(u32 win,u32 a,u32 ag,u32 sid,u32 sg,u32 w,u32 h);
int gfx2_unbind_window(u32 win);
/* B の thunk 内の順（擬似コード） */
require_dispatch_for_thunk(win, &client); match_window_owner(win, client); /* 下記の固定 op だけ照合 */
candidate = validate_and_hold_source(client, a, ag, sid, sg, w, h);
old = exchange_binding_after_validation(win, candidate); drop_ref(old);
```
- sys/kern/gui.c（gui_call） の gui_call が外部 handler 呼出し中だけ実 op を記録。bind_window は 26（新規）または19（交換）を個別に expected_op として照合し、unbind_window は17、copy_window の許可 op は [境目の表 v4](GFX_LIB2_SHARED.md) の S-C-2 で照合する。gfx2_dispatch_client は op 一致と caller_access_get_user による現 USER frame・owner/AS/gen の検証を両方要求（sys/kern/exec/redir_access.c（caller_access_leave・caller_access_get_user））。通常 return と非局所退出の ring3_context_clear（sys/kern/exec/exec.c（ring3_context_clear））で op=無効。内部回収と syscall 前ポンプの handler は外部 op を継承しない（外部 handler 内から内部回収する場合は op を退避→無効→正常復帰で戻す）。syscall 入口の既存 frame/WM 深さ処理は保持し、同じ op の重複リセットは置かない。
- 26 は空台帳だけ、19 は有効な旧対応だけ。WM が先に寸法/枠と必要領域を準備し、kernel の照合・新 S 保持→台帳交換→旧参照解放が成功してから寸法交換・旧 issued 破棄・PAINT（交換後に失敗する割当なし）。失敗時は仮参照だけ外し、client が新面を返す。17 は本人検証→台帳除去→旧参照解放→窓破棄。内部 owner 回収は kernel が該当 owner だけを解く。同世代の全画面往復は親再公開後に保存した本人 S/寸法を再検証、有効なら保持して全面 PAINT、失効なら参照解放し未 bind、27→26 まで COMMIT を閉じる。
- 欄29では入口でコピー用の期限を取り、PC-98 実体は S を保持し、先行書込みを待ち、交差の全番号を検査して gfx2_copy_bound_rect に渡す。等寸の帯を rows で描画し、実書込みを通知して S の参照を返す。後続の slot 362 が gfx2_commit_bound で §2.3 の確定を行う。窓の COPY IO 後の op 別の処理は [境目の表 v4](GFX_LIB2_SHARED.md) の S-C-2 の確定行。
- 色は session/head に16件、lease_mask=0xFF7E、lease_first=count=0。初期値は初期 DAC×17。palette_get(a,0,0,NULL)=16。新設の WM 内部 int wm_lease_check(u32 window,u32 first,u32 count) は窓 owner・範囲・全件の mask を検証（0/7 を含めば拒否）。WM は旧 lease を元色に戻し新 focus の要求を重ねて最終16件を作り、B の palette_replace(a,16,rgb) へ渡す。0/7 も現 session の正しい値を含む。全表の適用には窓用 mask を掛けない。
- 新設 int gfx2_palette_apply(u32 a,u32 first,u32 count,const u32 *rgb) は有効 owner/grant と全範囲/XRGB を検証、q=(c*15+127)/255 の全適用後だけ実効値17*qを公開。raw gfx2_palette と所有者の旧 gfx_set_palette（RGB444×17）が同口へ、WM 全表 thunk は resident grant と count=16 を確認して同口へ。旧 gfx_lease_palette(first,count,rgb) は現 grant と従来の全範囲 lease_mask 検証後、RGB444×17 で同じ apply に接続（sys/hal/gfx/gfx_core_api.inc（gfx_lease_palette））。WM からの窓要求は wm_lease_check 経由。旧 gfx_get_palette は同じ表の実効成分/17。旧 void 更新の失敗は旧値保持・故障通知。通常更新で予約色を書けるのは画面所有者。RGB→番号は実効 RGB との整数二乗距離、同点は小さい番号。
- PC-98 DAC は検証後の OUT が最後まで進み途中 status はない。WM は全表成功の後にだけ有効 lease・元色を交換し、palette イベント/必要な PAINT を配る。
- 組込 gfx_provider の追加欄 int (*apply_palette)(void *provider,u32 first,u32 count,const u32 *effective_rgb) は検証・量子化済み XRGB888 を受け、PC-98 は各成分/17 を DAC へ書く。成功後 HAL が session/head → gfx2_pal_set(first,count,effective_rgb) → palette_shadow_set(index,r/17,g/17,b/17) の順で同期してから通知。mode/親復元も旧実効全色を適用して同順に同期した後に grant を開く。
- leave の CUI 復帰は K0 の kernel が新設 int pc98_restore_text_checked(void) を1回呼ぶ。閉鎖・drain 後、Ra266 経路構成では pc98_route_to_98（sys/platform/pc98/video/pc98_route.c（pc98_route_select_98・pc98_route_to_98））のみを呼ぶ。同口の route readback/安全判定→内包する display_restore_98→cell check の成功を必要とする。成功後に旧 GUI geometry の退避戻しを終了して高さ400・flip無効・page0を台帳に反映。他構成は既存 pc98_console_safe が存在して偽なら OUT 前に IO、許可時だけ display_restore_98 の物理列を1回完走。文字復帰列は §1 の通り。失敗時は GUI grant/alias 失効、scan/backing を隔離保持、故障を返す。文字復元と下記 checked regen の両方が成功した時に参照を外し console を返す。GUI 親は §2.1 の restore 経由、WM は sid を取り直す。試験 C/R。
- sys/hal/gfx/gfx_core_shutdown.inc（gfx_shutdown） の入口で native session またはその親復帰を要する場合、display_leave と同じ checked 寿命処理に委譲して戻る。旧 alias 操作・backend shutdown・別の DP/WP 出力に落とさない。旧 void 呼出しは負 rc を故障台帳に残す。raw 単独の旧 shutdown は従来通り。pc98_route_to_98 の cell 検査が失敗した出口で pc98_console_set_safe(0) を先に実行し IO、以後の sys/platform/pc98/console.c（con_backend_safe） の描画を遮断する。 新設 int gfx_roles_revoke_checked(void) は全対象を非公開・unready にし kernel CR3 で切替対象の全 sid の lease_revoke_surface 戻り値と残 lease_count を確認。閉鎖中の最終 DISPLAY unlease は exec_surface_restore_on_leave の独立復帰を抑え、tx が物理復元を担当する（sys/kern/exec/lease.c（lease_release））。int gfx_roles_regen_checked(const struct ledger_surface *geometry_by_sid,unsigned long long deadline_us,unsigned long long end_us) は対象ごとに ledger_surface_regen の成功を集計し bind_client と期限付き再 bind まで検査する。旧 void の finish 経由で自動再公開しない（sys/hal/gfx/gfx_core_surface.inc（gfx_reinit_surface_roles・gfx_reinit_surfaces））。checked 出口は本人確認→全 grant 閉鎖→started=0/policy→checked revoke→物理復元と CLIENT コピー→checked regen の順。unmap 失敗の出口は [境目の表 v4](GFX_LIB2_SHARED.md) の S-O-2・S-O-3。regen 部分失敗は IO・全 role 非公開・参照保持。全成功後だけ CUI は console を返し、GUI 親は started=1→policy→新 grant。

## 3　大きさの見積もり

|対象|増分の見積もりと寿命|
|---|---|
|PC-98 カーネルのテキスト|列挙/bind・rows・draw・present・復帰で約4–7KiB、共通境界約3–5KiB。PPC は共通分のみ。新しい実行ファイルは不要。FD/MINIMAL への増分はカーネル圧縮後の実寸。実装段で make all の FD 残量64KiB 下限を確認する（[docs/08_build.md](../../08_build.md)（起動 FD と MINIMAL））。kdebug.bin に製品処理を置かない。|
|機種 RAM|1 binding の DRAW と saved は各 4×80×h、合計250KiB/125KiB（400/200行）。既存 client は raw role の寿命が別なのでこの見積もりから差し引かない。旧新400行の専有 ctx は合計500KiB。旧 raw 親からの enter では子 ctx に加え親の確定像4×80×h と CLIENT 全125KiB、dirty_queue の値を leave まで保持する。前景の帯640Bを共用。|
|HAL RAM|dirty は1 binding あたり80×h（400行31.25KiB）。入替時は旧新分を保持。PC-98 用の仮通知 bitmap は0B。束入力 snapshot は有効行のバイト総数と pattern 定数分、padding 分は不要。GX の通常束の入力は8KiB、raw submit は検証した実長を確保し、失敗は発行前 NOSPC。物理2ページは既存 VRAM。|

## 4　ファイルごとの変更と段

K0 の共通 API は段0担当。K1c は詳細2と一度だけ実装する。各行の括弧は差分行の概算。K1a の新設 .c は作る段で build/sources/order.mk（C_ORDER_LEGACY） の PC-98 video 群と build/sources/ownership.mk（OWN_DIRECTORY・OWN_COMPILE） の所有/コンパイル宣言に登録する。K1c の新設 .c も同段で共通 gfx2 source set と所有を登録し両像でリンクする。

|段・依存|ファイルと担当機能|
|---|---|
|fixture 先行（詳細1の最初の段）|§5 の B 予約・R 専有親・P 仮切替・B/F 期限の順序を host の fixture と変異だけで作る。既存の入口と試験用 provider・イベント記録で順序を照合し、穴が見つかれば該当行を直す。製品コードの段はこの後。|
|K1c-登録（fixture 先行段と K0 の後）|sys/include/display_provider.h  に native 表/実体と§2.1 の tx/切替口・stop_until・set_pending・§2.4 の色適用口、v2/gfx2_int.h (+20) に binding、v2/backend_reg.c (+30) に32B表の版/サイズ/全6欄確認と drain。v2/enum.c (+35) に列挙、v2/caps.c  に capability 整合。|
|K1c-bind（登録後）|v2/modeset.c (+45) に専有再 bind、v2/v1_bridge.c (+20) に role 寿命、v2/surface.c (+40) に専有 stamp と alias 取得、v2/lock.c (+4) に線形アクセス拒否。stamp は bind 成功経路のみ。 gfx_core_surface.inc／gfx_core_shutdown.inc に checked revoke/regen・期限付き再 bind と checked 寿命の結線。|
|K1c-発行（bind後）|v2/check_op.c (+20) に形状/実面、v2/submit.c (+45) に既存2走査との接続。新設 v2/native_submit.c (~100) に同期発行と rows の検証、v2/fence.c (+10) に期限付き wait/stop・隔離と GX 再送時の先行待ち結果。|
|K1c-確定（bind後、発行と並行可）|新設 v2/draw_dirty.c (~90) に bitmap と区間列挙、v2/display.c (+35) に確定1件ずつの同期、詳細1が v2/session_palette.c を新設し v2/palette_state.c (+25) に session の色更新接続。新設 v2/window_copy.c (~80) に BIND 台帳（B の bind_window/unbind_window）・照合と copy_window 本体、詳細8 が WIN_BIND/RESIZE/DESTROY と WM の交差/issued をこの台帳に結線。旧 palette.c/旧 KAPI の色口を session 更新へ接続。 sys/kern/gui.c に dispatch_client と op の有効化・通常退出の解除、sys/kern/exec/exec.c に非局所退出での解除を同段で結線。|
|K1a-mode（登録/bind後）|新設 pc98/video/planar_native.h (~24) に内部宣言、planar_mode.c (~100、同じディレクトリ) に provider 実体・列挙/bind、planar_restore.c (~75) に rollback/CUI 用の保持・復元、pc98/display.c と video/pc98_route.c に文字復帰結果の接続。 pc98/gfx_scroll.c と splash_raster.c の有限帰線・FIFO・planar_origin をこの段で宣言/定義し mode/restore と実リンク。gfx_core_shutdown.inc の checked 委譲も同段。|
|K1a-rows → draw|新設 pc98/video/planar_rows.c (~65) に番号の双方向転送、planar_draw.c (~110) に適合/同じ入力条件での発行。|
|K1a-present（rows と並行可）|新設 pc98/video/planar_present.c (~90) に部分/全面と raw 確定。gfx_present.c、gfx_scroll.c、v1_bridge.c、lock.c の旧入口と exec/lease.c・surface_query.c の旧 lease 入口で §2.3 の専有条件を適用。旧ラスタ入口の遮断と全面 flip の tx 記録を接続。|
|K1a-統合|6欄がリンクできたこの段で planar_mode.c に extern 表の定義、pc98/gfx_selector.c (+2) の PC98 行に表/実体を結線。tests/support/fixtures/gfx2/ に native binding、planar rows/present、別 owner COMMIT の host fixture を機能別に新設。tests/gfx/ の runner と tests/registry.toml に sources・basis・変異を同段登録。|

各段は半日〜1日。mode の表から未実装欄を呼ぶ中間像を作らない。機種部品を単体リンク/fixture で先に成立させ、6欄が揃った段で selector を結線する。K1c と K1a の組合せを通してから詳細3が実面/T、詳細5が saved、詳細8が窓を接続する。

## 5　順序 + host の fixture の試験、変異と受入

fixture 先行段では試験側の切替手順に変異を入れる。製品結線後は同じ入力・期待値で実装を検査する。統合時の host は実際の HAL planner と provider をリンクし、差し替えるのは page-select の I/O、4面×2 bank、時計/故障入力と owner の取得。PC-98 の RAM/DAC store に失敗状態を追加しない。通知後の IO は host の provider で注入する。期待値は番号配列の独立モデル。機種側変換コードを期待値に使わない。各行を独立に変異させ、行に記した観測で落ちることを要求する。

|項目|入力の順序と合格条件|変異|
|---|---|---|
|A 値渡し（K0先頭）|C/Rust 間で PC-98 は静的/shlib、PowerMac は静的 で GXRect の異なる符号・寸法、GXColor、copy_window 後続引数を往復し照合。失敗した境界は PM から段0レビューへ返す。|構造体の2欄入替。|
|M 列挙|提供者あり/なし→head/caps→count/get→preferred→ID探索。4面だけ1/2、2件、末尾 INVAL/out 不変。形式 mask は [境目の表 v4](GFX_LIB2_SHARED.md) の S-H-1 と照合し、未使用 sfmt=0 の FILL は照会可能。|両 mode に1、または通常 create へ bit0 を追加。|
|M 故障・照会|native_mode の index=1 で IO→count/get/ID=2 の mode_set とも IO、未発見 ID は INVAL。生きた gen で LOST の照会/submit は IO、失効 gen は STALE。正常な S→D COPY は照会0/HOW_NOSUPPORT、submit NOSYS・0/0。SET_PATTERN 照会後の単発 PAT は INVAL。各照会前後で割当数・pattern・dirty・I/O・fence が不変。|探索の全負 rc を INVAL 化、LOST を SW 化、照会で共有 pattern に保存。|
|M USER 入力|不正 USER VA の SET_PATTERN と HOSTDATA を check_actual で INVAL、割当・dirty・fence 不変。resident の正規カーネル帯は成功。|USER 入力を resident として検証。|
|B 予約（[境目の表 v4](GFX_LIB2_SHARED.md) の S-O-4）|生きた CLIENT token/PTE と旧 DISPLAY/CLIENT/DRAW の sid、ledger gen、ready を記録。400→200 の next・recovery・親退避の予約を個別に失敗させ、revoke/OUT 各0、旧 token/PTE・gen・3 sid・grant の一致を照合。別走行で revoke 成功直後かつ物理変更前に失敗させ、regen/rebind 各0、同じ gen・3 sid で ready に戻り CLIENT を再取得できることを照合。成功時は 400→200→400。|revoke を予約前へ移す。changed=0 で checked regen/rebind を呼ぶ。新寸法を旧 sid の高さと比較する。|
|B 成功時の世代|400行の DISPLAY/CLIENT/DRAW を個別に取得→200行 bind→3個それぞれ desc が STALE、新しい各 role の高さ200、旧 info も200。 旧 USER lease の token/gen は失効、本人の CLIENT のみ新 gen で取得可。 旧 CLIENT の unmap を失敗させた bind は IO。token/PTE・backing の番兵と AS 参照が残り、mode OUT 0、全 role 非公開。|bind 成功時に旧 DRAW sid を新 ctx へ付け替える、または旧 CLIENT/DISPLAY の一方を残す。 旧 ledger gen を残す。 revoke エラーを捨てて bind を続ける。|
|B 原点と寿命|400→200で原点の帰線を1回停止。changed 後の期限切れは復元成功で TIMEOUT、復元時は旧400行の表示/色/未確定 DRAW を新 sid で取得、旧 sid は STALE。停止時計・帰線の連続停止で復元も失敗なら IO、公開 sid なし、隔離参照あり。生きた別 owner の通常 S は BUSY、解放後の同じ番号は STALE。|grant 閉鎖中の原点を省略、失敗 out を採用、失効と別 owner を同じ rc にする。|
|B 最終設定と期限|旧 mode は帰線正常。新 mode の帰線→SCROLL→4 byte→empty→4 byte→empty と DP 設定後だけ停止。新 sid 非公開、100ms 内に復元へ移り200ms 内に旧 mode の走査を確認して TIMEOUT。帰線前停止なら SCROLL なし、FIFO 途中停止なら残列完了前の別命令なし、永久停止なら隔離。 実 mode_set で書込 fence が90ms、読取が残り10msを消費したら切替 OUT 0。FIFO は各 byte 前と4/8 byte 後に個別停止→復元枠で解除し、記録した status IN と OUT が期待8 byte 各1回、両 empty、次命令の順と一致。 4 byte 後だけ非 full=真・empty=偽を維持する。IN を反復中は5 byte 目の OUT 0、empty=真の IN 後に初めて5 byte 目を出す。selector の PC98 行から登録された stop_until に入口の end_us が届くことを記録。先行 wait が90msで故障し stop_until が残り110msを消費すると入口から200ms以内に IO・隔離。期限なし backend では stop 呼出0。|設定後の帰線を省く、SCROLL を帰線前に送る、復元で毎回期限を延長。 各 fence に固定100ms、途中再開 byte の重複/飛越、4 byte 境界の empty 省略。 stop に新規1秒を渡す、非 full を empty の代用にする。|
|T rows|両高さで x=0,7,8,639、y=0,h−1、全16番号を PUT→未確定 GET、異なる pitch と padding 番兵。末行の16、短い pitch、範囲外 VA を拒否し DRAW/dirty 不変。|左右 bit 反転、番号を15でマスク、pitch を幅に固定。|
|T 束入力|正常 FILL→末行の番号16を含む PUT は INVAL、done=fence=0、DRAW・dirty・両 bank とも開始時の値。先行 READBACK の出力先を後続 PUT 入力と重ね、出力には GET 値、DRAW には束開始時の PUT 値が残る。|走査2で値を検査、元 VA を再読。|
|T pattern|同一束 SET_PATTERN(A)→通常 PAT 演算→SET_PATTERN(B)→通常 PAT 演算。異なる kind・fg/bg・payload の独立期待値を両矩形で照合。|両 ex.pat を最後の可変スロットに結ぶ。|
|D 疎な通知|透明 MONO、色鍵 COPY、SRCKEY 付き HOSTDATA の各々で同一行に2区間、外側に別の未確定1画素。先に2区間だけ確定、穴と隣の端 bit は旧色、外側は次の確定で初めて変わる。鍵/透明で飛ばした画素の DRAW・既存 dirty は不変、全透過後は通知0。MONO+SRCKEY は INVAL。重複 COPY は上下左右で元画像からの期待値と一致。|HOSTDATA の鍵を無視、透明 bg を書く、外接矩形を通知、または前向きに重複を上書き。|
|P 部分確定|各高さで DP=0/1、端 bit の隣に別番号を配置。1bit・7から8をまたぐ2bit・右端を順に確定。2 bank×4 plane を全比較。部分確定中 DP 書込み0回、WP 復元。|端を1 byte 丸写し、裏 bank に書く。|
|P 旧入口|同 owner が CLIENT へ C を描き旧 present、raw DISPLAY present、旧 scroll(+1)、直接 DISPLAY 書込みを順に試す。CLIENT と DRAW は別 sid/内容、前者の確定 C は saved/front にだけ反映、raw present は0、直接書込は BUSY、原点・bank 不変。続いて DRAW の隣1bit のみ確定し C と既存 dirty を照合。別 owner の gfx2_present/gfx2_present_draw は BUSY、旧 void present は無変更。 実 USER が query した現 gen の DISPLAY 4 refs で RW bundle を申請→BUSY、token/PTE/lease_count 不変。本人 CLIENT は成功、別人は BUSY。仮切替で started=0/旧 source 非公開の間、本人の両 role で単面・正規束を呼び BUSY、失効 gen は STALE、旧 framebuffer は空、新 mapping 0。|旧 present を旧 flip に直結、raw DISPLAY を CLIENT/DRAW に取り違える。 旧 lease の grant 判定を外す、仮切替判定を source 取得後へ移す。|
|P 旧 geometry/ラスタ|200行への切替直後、旧 CLIENT desc/画面照会は640×200、原点0。行199と200を dirty 登録し旧 present、199だけ表示、200の番兵不変。旧ラスタ再生後に専有を取得し同 owner で gfx_present_raster を呼ぶ。DP・全 DAC・可視画素・saved・dirty の前後一致、旧再生呼出0。 実 USER gfx_get_framebuffer の4ポインタ間隔32,000 B と bb[] を照合し、各面で行199に異なる bit、行200に別の番兵を書き、旧 present 後の4面・未表示領域を比較。旧 DAC≠shadow で取得直後、ラスタ入口を再び呼ぶ前に DAC 全16色=旧 shadow。|旧高さを400に残す、旧ラスタを _flip_page/DAC 再生へ通す。 200行幅で面を詰める、gfx_bind_client を飛ばす、reset だけで取得完了。|
|H 全面 flip|部分→別矩形→全面を全画素書込み。裏ページの中央には旧表示と異なる値を置く。DP 出力時点で裏の全有効 byte が今回の確定元と一致。逆向きにも繰返し、200行の有効範囲外の番兵を保存。|部分 dirty で反転、裏を1行転送する前に DP を発行。|
|W 窓 COPY（[境目の表 v4](GFX_LIB2_SHARED.md) の S-C-2）|実 gui_call(26) で S を登録。実 op 4・82 の handler から各交差の欄29出口と slot 362 出口で DRAW・dirty・front・issued を採取し、確定行と照合。2交差目だけ present を失敗させ最初の画素を照合。COPY 範囲不明 IO は同じ DRAW を共有する別 binding でも確定を拒否し、復旧後の op 4 と82のイベント列を別々に照合。|欄29内で確定、rows 成功だけで issued 消去、82 を再送、別 binding で旧 DRAW を確定。|
|W 本人と交換|別 client の COMMIT は BUSY・転送0、本人の RESIZE を新 S 検証で失敗させ旧寸法・sid・issued・参照数不変。同世代の子 enter/leave 後に27で bound=1、同じ S に全面 PAINT→COMMIT 成功。 K1c の実 gui_call(COMMIT) と fixture handler で本人/別人を比較。fixture が op の生値を通常退出直後と fault/park の context_clear 直後（次 syscall・内部入口より前）で読み、各々無効。内部回収・ポンプは入口/handler とも無効、次の USER handler では新 op と当人だけ。26/19・17・4/82 の各 handler で他 thunk は BUSY。|保存 owner だけで通す、交換前に旧 S を解放、往復で有効 BIND を破棄。 非局所退出の op 解除だけを抜く、期待 op の照合を抜く。|
|F 故障と発行順|先行 HW fence 成功/失敗→native rows→present。失敗 fence では後続の読書きなし。範囲不明 IO を注入すると確定/再送なし。saved から復旧した新 sid の GET に未確定画素なし。DP 前の帰線停止は TIMEOUT、旧物理色を維持。|native 完了前に戻る、失敗を NOSYS 扱い、失敗通知を dirty に採用。|
|F 束内 fence（[境目の表 v4](GFX_LIB2_SHARED.md) の S-F-1〜5）|実 submit/fence で HW emit→依存 rows の順と done/fence を記録。同期 readback/rows、先頭 emit の完了前故障、HW prefix 後の INVAL/NOSYS、正常 HW 末尾を別走行にし、返却と kick/wait の位置を [境目の表 v4](GFX_LIB2_SHARED.md) の S-F-1〜5・S-Q-2 に照合。|同期 rows に HW fence を加算、依存 rows を kick/wait 前に開始、commit_fail 後に kick。|
|F 公開再送（[境目の表 v4](GFX_LIB2_SHARED.md) の S-Q-2・S-F-3・S-F-4）|所有 GX で backing A の前束を flush して f0 を未回収にする。別 backing B の次束を走査1で拒否し、公開 submit の 0/0 と実 fence_wait(f0)→T の GET/PUT 各1回を記録。待ち故障なら IO・GET/PUT 各0。B 自身の writer 未完了も別走行で rows 前の quiesce を照合。|今回の返却 f=0 で即再送、B の quiesce だけで T を許す、rows 入口の quiesce を省く。|
|F DP 巻戻し|全面 dirty で旧 saved と DRAW を異なる番号にする。DP 前停止は TIMEOUT、旧 sid/可視 bank/WP/saved/dirty 不変。DP 後だけ停止し復旧時の帰線を再開すると TIMEOUT、新 sid の GET は元 DRAW、旧 sid は STALE、旧 mode/DP/WP/色/saved の表示、再 present で未確定分が現れる。復旧側も止めた場合は IO、sid/grant 無効、参照隔離。 開始 DP=1/WP=0、旧 mode/色を既定と異なる値にし、DRAW 全面確定と実 gui_call(COMMIT)→fixture handler→resident copy_window→slot 362 の全面交差 の双方で実 planar_prepare→DP=0 発行→着地不明→実 planar_restore の列と復元画素を照合。別ケースで先行 fence が100msを使い切ると WP/DP・転送0、IO。 先行 wait 故障時に登録済み stop_until の引数が入口の end_us と等しいことを記録し、停止を遅延させ入口から200ms以内で IO・後続転送0。別走行で DP 後復元の v1 再 bind を t+195ms まで遅らせ、残り5msで alias 待ちが尽きたら IO・全 role 非公開・参照保持。|着地不明を成功扱い、saved で既知 DRAW を上書き、復元完了前に再公開。 旧状態捕捉を省く、COMMIT だけ直に present、先行 fence 後に期限を作り直す。 再 bind に固定1秒を渡す、timeout を成功にする。|
|F 復元予約|全面 dirty で recovery 予約を失敗させ NOSPC・DP/WP 出力0・旧 sid/grant/dirty 有効。|予約を DP の後へ移す。|
|C 色|初期16件と mask→RGB 成分8/9、246/247、255 を更新→実効0/17、238/255、255 を取得。画素番号不変、物理色一致。範囲跨ぎ・貸出不可番号は全件無変更。|下位4bit切捨て、0/7を貸出、範囲検査前に1色書く。|
|C 色表と通知|旧 set/get RGB444 と raw palette_get の×17を突合。窓が0/7を要求すると全拒否、WM が予約色を維持した16色 replace は成功。入力拒否では DAC/表/lease 不変・通知0。成功時だけ lease 交換後にイベント/PAINT。|全表に lease_mask を掛ける、成功前に新色を公開/通知。|
|C 通常 INDEX8|旧 set、WM replace、親復元の各直後に同じ番号の通常 INDEX8 S を1×1の最近傍 STRETCH で XRGB8888 S へ SW 変換（sys/hal/gfx/v2/sw_stretch.c（sample・gfx2_sw_stretch））。3経路の色を異なる実効 RGB に設定し、session 実効色・DAC×17・旧 shadow×17 と一致。|gfx2_pal 同期を省く。|
|R 専有親（[境目の表 v4](GFX_LIB2_SHARED.md) の S-O-4）|親の saved と未確定 DRAW に別番号を置き dirty を記録→子 enter→最初の tx release→子の mode_set で binding を交換し色と DP/WP を変更→leave。子 enter 公開時・tx release 後・子 mode_set 後とも所有先が親 session であること、leave の tx が同じ像を借りたことを照合。親の ops の restore が親像を1回使用し、親 mode・色・DP/WP・確定画像を復元。新 sid の GET は親の未確定番号、記録した dirty の present で初めて表示が変わる。親像の drop は新 binding への保持移管後に1回。|子 session に所有移管、tx release または子 mode_set で親像を解放、親 DRAW の保持を外す、親 dirty の保持を外す。|
|R 旧親/文字経路|旧 raw 親だけ origin=h−1 とし、2行の色が物理 h−1,0 に折り返す設定で子の leave。SAD/SL・旧 DP/WP・可視2行を照合。復元原点で帰線停止なら IO・親 sid 無効・参照保持。CUI では Ra266 の route 安全拒否→物理列0回、cell check 失敗→物理列1回、いずれも IO・隔離。成功時のみ1回・console 返却。|旧原点を0に丸める、void 復帰を成功扱い、route 後に物理復元を二重実行。|
|R 次の旧 present|旧 WP≠DP、非0原点、prev_dirty 内に未登録の CLIENT 値 X、旧 dirty_queue の別ワードに Y。prepare の WP 往復、復元後の両 bank 一致と prev_dirty 空を確認。次の旧 present で Y だけ表示、X は旧確定値。 元の切替 tx 解放後に子の CLIENT/dirty を変更し、子の mode_set 成功で旧 binding を退役させてから leave で親の未確定値と dirty_queue、旧ラスタ前の shadow 全16色が DAC に戻る。|現 WP から保存、旧 prev_dirty を再利用。 子の再 bind で退避親を捨てる、tx release で親像を解放、子の dirty_queue を戻す、一時ラスタ色を親へ再適用。|
|R 旧 shutdown|旧 shutdown と新 leave を別々に同条件で呼び、drain→物理復元各1回・追加 DP/WP 列0。route cell 失敗後に console へ1文字書き、文字 VRAM/描画 OUT の増分0。 同一 USER から CUI 復帰後の旧 framebuffer 取得は空・lease なし。GUI 親復元後は子と退避前の親の token/gen が失効、新しい親の lease だけで描画可。 CUI/旧 raw 親の各 leave で子 CLIENT の unmap 失敗を注入。旧 token/PTE・AS 参照、子の固定 backing と退避像の異なる番兵を保持、親コピー/物理復元/console 返却0、新 grant/alias なし、IO。|旧 shutdown の物理列も通す、cell 失敗で safe を立てたまま返す。 started を残す、revoke/regen を省く。 unmap 失敗後も親 CLIENT を上書きする。|

**ゲストと実機の観測手順。** PM が同じ SDK の owner から次の順に呼ぶ。各採取点で rc・mode ID・sid と画面写真/外部キャプチャを対応させる。host は同じ図柄で DP/WP と両 bank 全 byte を比較する。

1. PC-98 標準4面で count/get→enter(preferred=400行)→screen(DRAW)。16番号の図柄を PUT/GET。部分 present 直前/直後に画面を採取し x=7/8 の端、左右の番兵、要求外の未確定番号を P と照合。
2. 全画素にページ識別図柄 A を書き全面 present（0→1）、次は全画素を異なる図柄 B にし全面 present（1→0）。各呼出し直後と次の安定フレームで図柄の四隅と中央を採取、H の DP 発行時の全転送と対応させる。
3. 現 sid で mode_set(ID=2)→旧 sid の実面照会/PUT は STALE→新 screen は640×200。最終行199と16番号を含め P と A/B 両方向の H を反復。mode_set(ID=1) で再び旧200行 sid を拒否。palette_get→leave→シェルで文字を入力して R を観測。
4. Ra266 実機は標準4面、実際の水平同期設定を記録し、両高さ・両方向で戻り時点をフレームに対応づけて外部表示を採取する。次の帰線通過で期待図柄が見えること、後続フレームでも安定することを確認する。DP/WP のソフト値や NP21/W の成功だけでは実機着地の受入を閉じない。別周波数・機種へ広げる時は同条件で再観測する。
5. PowerMac は同じ列挙・enter/screen・PUT/GET・部分/全面 present・leave の入口で of_fb が公開した寸法/形式を使い、指定外の保存、通常 fmt0 拒否、文字復帰を照合する。3D は段0の NOSYS。

## 6　触る既存の検査と固定

|段|主な既存 ID と入力の固定、追従内容|
|---|---|
|登録/列挙|gfx2_enum_bounds（tests/registry.toml（gfx2_enum_bounds）、fixture tests/support/fixtures/gfx2/gfx2_enum_bounds.c（main） の packed ID=7、末尾 out 不変を保持）、gfx2_format_id (tests/registry.toml（gfx2_format_id）、通常 fmt0 拒否を保持)、gfx2_caps_size、gfx2_register_twice (tests/registry.toml（gfx2_register_twice）、重複登録)。専有表を持つ head の場合を追加。|
|bind/回収|gfx2_alias_update (tests/registry.toml（gfx2_alias_update）)、gfx2_alias_owner、gfx2_rebind、gfx2_modeset_failure、gfx2_scan_release、gfx2_detach_failure、gfx2_quarantine_owner (tests/registry.toml（gfx2_quarantine_owner）)。既存 role の寿命、確保失敗・停止不能で参照を早く解放しない固定に DRAW を追加。|
|実面/発行|gfx2_batch_snapshot (tests/registry.toml（gfx2_batch_snapshot）)、gfx2_submit_scan (tests/registry.toml（gfx2_submit_scan）)、gfx2_how (tests/registry.toml（gfx2_how）)、gfx2_unsupported (tests/registry.toml（gfx2_unsupported）)、gfx2_fence_order (tests/registry.toml（gfx2_fence_order）)。束の期待は [境目の表 v4](GFX_LIB2_SHARED.md) の S-F-1〜5・S-Q-2。HOW_SW を汎用 packed 関数へ無条件に送る固定は専有経路を別入力にする。|
|確定/機種|gfx2_present_retry、gfx2_shim (tests/registry.toml（gfx2_shim）)、gfx_provider_boundary (tests/registry.toml（gfx_provider_boundary）、tests/gfx/gfx_provider_boundary.py（verify） の機種境界・起動順/clear 長)。raw present の再試行と旧 shim の入力を保ち、新しい2 bank fixture は別の DRAW のみを操作。|
|全段|変更したファイルが tests/registry.toml の sources に入る検査も実行（特に共通 gfx2_int.h は SW・GART・GF の host fixture にも入る）。変更/追加した検査は --mutate。src_owner、build_sources、include_layers、link_layers、共通変更は ppc_common_compile、該当像の make all。最後の変更後に完走したログを実装報告に添える。|

## 既存の直し (台帳の候補)

- v2/fence.c の wait は記録済み失敗の判定より refresh が先。[境目の表 v4](GFX_LIB2_SHARED.md) の S-F-1 を既存 wait で検査する。
- v2/fence.c の refresh は rc=0 で新しい failed_upto を受けた当回に成功を返す。[境目の表 v4](GFX_LIB2_SHARED.md) の S-F-2 を故障 backend で検査する。
- v1 shim の head 列挙は現 mode の形式しか返さない。[境目の表 v4](GFX_LIB2_SHARED.md) の S-H-1 を Trident の INDEX8 起動から RGB565 の ID 解決で検査する。

本稿は設計のみ。host fixture・変異、像の容量、ゲストと実機の物理着地は未検証。

## 段 0 への問い

0件。

## SHARED への問い

0件。

## 確定時の PM の反映 (sol の CHECK.r6 より)
- S-O-4 の専有親の所有先と借用の照合は §2.1 と §5 R に反映済み。
- fixture の行の追加・§5 R・子の mode_set 後の leave で親の走査確認を失敗させ、停止未確認の backing と退避像の保持、旧新 grant 非公開を照合し、失敗時に drop_parent を先行させる変異を落とす。

**ユーザーの選択の反映 (2026-12-05)**　Ra266 は現在使用可能。§5 H の実機観測を受入条件とし、操作は ROLES §6 の個別承認を得て行う。
