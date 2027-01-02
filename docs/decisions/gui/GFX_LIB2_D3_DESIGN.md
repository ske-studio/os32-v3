# gfx2 詳細 3　第 6 稿　2D 画素演算・MASKED_ROP・COMPOSITE

> 出所: gfx-lib2 の d3/DESIGN.final.md（2026-12-05、fable reviewer 全体承認、P1 0件）。
> 状態: **現行 (2026-12-10)** — 2026-12-05 の版が確定 (fixture 先行) (境目の表 SHARED v4 に合わせた r6、sol の確かめ CHECK.r6、PM が末尾の行を反映)。 2026-12-06 にユーザー指示でシングルタスクの棚卸しをして本文を書き換えた（末尾の節）。2026-12-10 に、K1c・K1a・K1b・L0 が入った後の main（d37fa8029）に合わせて埋め直した（末尾の「今の main への埋め直し」）。同じ日に、PM の決定 2 件（未 map の G の辺を外す、Trident の GE の段 E は持越し）と sol の照合 r1 の直し 12 件、照合 r2 の直し（P1 3 件と送り項目 6 件）を反映した。2026-12-11 に、照合 r3 で残した 5 件（F-1a・F-1b の照会と受入、D-d・D-b の受入の各 1 行）を埋めて確定した（sol 照合 4 回、ユーザー決定で 4 回目。末尾の「sol の照合 r3 の直し」）。同じ日に、段 C-3 の実装で見つかった食い違い 1 件（全幅の mask の gfx2_extended の DRAW 宛）を埋めた（末尾の「C-3 の実装で見つかった食い違いの埋め」）。承認と確定は 2026-12-05 の版に対する物。この版は sol のレビュー r1〜r4（要修正）の直しと 2026-12-06 のユーザー決定 3 件、2026-12-10 の埋め直しを反映した所で、確定は再レビューの後。

確定 (2026-12-11、sol 照合 3 回)。依頼に添える物 (sol の照合 r3 の P2): D-c — 「gfx2_extended の DRAW を含む命令も backing の V の HW の判定が先」の共有の判定の対象は MASKED_ROP、密な COMPOSITE は同期の帯へ進む。C-3 — 経路の表の「見えない面を含み HW にならなかった」は `gfx2_plan_route` が rc=0 かつ ROUTE_NONE を返した場合 (負の戻りはそのまま返す)。

## r5→r6 の変更

- P2-1　帯の私有 exec に実転送元とその view を渡す。P2-2　IFC の期待値を実 planner の断片から求める。
- 入口、DIRECT の束の作業域、GX の保存 fence は [境目の表 v4](GFX_LIB2_SHARED.md) の行を参照する。
- 装置の故障の後は、今の sys/hal/gfx/v2/fence.c と sys/hal/gfx/v2/submit.c の振る舞い（adapter が LOST、以後の口は IO か STALE）だけを使う。

基点は main d37fa8029（2026-12-10 に埋め直した。初めの版の基点は 3e9748338）。[段0](GFX_LIB2_DESIGN.md) の A/B/C を前提とする。[境目の表 v4](GFX_LIB2_SHARED.md) の行を参照する。詳細1が4面の番号 rows、詳細2が packed の DRAW と転送を持つ。
完了条件は §5 の各 fixture が実面経路と画素を検証し、対応する変異を検出すること。両 CPU の SDK は同じ入力に同じ結果と rc を返す。

## 1　実物の確認

以下 H は sys/hal/gfx/v2、G は sys/dev/video/geforce、T は sys/dev/video/trident、U は userland/lib/gfx/v2。GX、GXSurface、GFX2_ExtHeader、GFX2_ExtCaps、native_changes、native_ops は main に在る（段0 A/B、K1c、L0）。W・I はこの文書の中だけの記法で、W=unsigned long、I=int（公開ヘッダに同名の typedef は無い）。以下の追加型・関数は新設と明記する。表は 2026-12-10 の main（d37fa8029）の実物。

|今の main の実物|設計で引き継ぐ条件／直す差|
|---|---|
|sdk/include/os32/os32_gfx2.h（GFX2_OP_FILL・GFX2_CX_TRANSPARENT・GFX2_FMT_PLANAR4・GFX2_Op・GFX2_Color・GFX2_SurfaceDesc・GFX2_ExtHeader・GFX2_ExtCaps・GFX2_EXT_MASKED_ROP・GFX2_EXT_COMPOSITE・gfx2_submit・gfx2_extended・gfx2_ext_caps・gfx2_check_actual）、sdk/include/os32/os32_gfx2_draw.h（GX・GXSurface・GXRect・GXColor・gfx2_draw_create）、sdk/rust/os32api/src/gfx2.rs（GFX2_Op・GFX2_ExtHeader・GX・GXSurface）、sdk/rust/os32api/src/lib.rs（gfx2 は pub mod）、sdk/kapi.json（gfx2_extended・gfx2_check_actual）|C の Color と Op（Op の末尾 clip は72..79B）、submit の const 入力、gfx2_extended・gfx2_ext_caps・gfx2_check_actual・gfx2_present_draw の番号、header、GX の型は main に在る。gfx2_extended の生成 wrapper が範囲を確かめるのは cmd の先頭 8 B、gfx2_check_actual は op の 80 B。詳細3 が公開に足すのは payload の 2 型と定数、gfx2_draw_extended の宣言だけ（§2.2）。|
|H/gfx2_int.h（gfx2_adapter・gfx2_surf・gfx2_caller・gfx2_rect）、H/gfx2_sw.h（gfx2_exec・gfx2_view・gfx2_pattern・gfx2_sw_fn・GFX2_SW_ROW_BYTES・gfx2_sw_rowbuf）、H/submit.c（range・fields・intersect・surface・check_one・gfx2_check_one・run_packed・run_draw・run_one・gfx2_submit）、H/check_op.c（check・gfx2_check_exec・gfx2_check_op）、H/extended.c（adapter_status・reserved_command・gfx2_ext_copy・gfx2_extended_for・gfx2_ext_caps_for・gfx2_check_actual）、H/extended.h（gfx2_ext_caller・gfx2_ext_command・gfx2_ext_query）、H/backend_reg.c（gfx2_caller_get・gfx2_wm_enter）|fields は未使用欄、旗、ROP、鍵順を検査。check_one が実面解決と範囲と 4面の番号の検査を持ち、gfx2_check_actualは gfx2_check_one でそれを共用する。走査 1 は SET_PATTERN の形を static の柄へ書き、run_one は実行の時に USER の柄を直に読む。入口で範囲を確かめ済みで、呼出しの間アプリは走らないので、直読みのままにする。gfx2_exec の入力は cpu・cpu_pitch。gfx2_caller は app_id・as・owner。gfx2_extended の dispatcher は 8 B の header だけを受けて予約の番号に NOSYS を返す（K0 の形）。check_op.c の check は backend の非 0 を全部「HW にしない」に畳む。DRAW の HOSTDATA・READBACK は 1 画素 1 B で数える（§2.3 手順1 で直す）。|
|sys/hal/gfx/v2/sw_table.c（gfx2_sw_table）、sys/hal/gfx/v2/sw_fill.c（gfx2_sw_fill）、sys/hal/gfx/v2/sw_copy.c（gfx2_sw_copy）、sys/hal/gfx/v2/sw_rop.c（gfx2_sw_rop）、sys/hal/gfx/v2/sw_rop4.c（gfx2_sw_rop4）、sys/hal/gfx/v2/sw_mono.c（gfx2_sw_mono）、sys/hal/gfx/v2/sw_hostdata.c（gfx2_sw_hostdata）、sys/hal/gfx/v2/sw_readback.c（gfx2_sw_readback）、sys/hal/gfx/v2/sw_stretch.c（gfx2_sw_stretch）、sys/hal/gfx/v2/sw_ckey.c（gfx2_sw_ckey）、sys/hal/gfx/v2/sw_alpha.c（gfx2_sw_alpha）、sys/hal/gfx/v2/sw_line.c（gfx2_sw_line）（全て H）|既存の整数処理を再利用する。外接 touched、src==dst による重複判定、SW の一行バッファ幅への依存を、区間通知、実 backing の交差、横分割に替える。|
|sys/hal/gfx/v2/format.c（gfx2_fmt_info・gfx2_px_read・gfx2_px_write・expand・gfx2_to_argb・gfx2_from_argb・clamp8・gfx2_div255）、H/session.c（gfx2_session_info）、H/palette_state.c（gfx2_pal）、userland/lib/gfx/v2/color.c（gx_pack_n・gfx2_color_pack）、U/surface.c（default_color・gx_palette_read・gx_pack）|画素列は下位バイトから格納。gfx2_to_argb、gfx2_from_argb、gfx2_div255、RGB 二乗距離を利用。HAL の SW は今は大域の gfx2_pal を引き、GX は palette_get（色数 0 の時は default_color の 256 色）を引く。INDEX 宛変換に使う表と色数を 1 つの口で決める（§2.3「色表」）。|
|sys/hal/gfx/v2/fence.c（gfx2_adapter_lost・gfx2_fence_reserve・gfx2_fence_commit_fail・gfx2_fence_commit・gfx2_fence_abandon・gfx2_fence_wait_k・gfx2_cpu_begin・gfx2_cpu_end・gfx2_surf_quiesce・gfx2_fence_wait・gfx2_fence_query）、sys/hal/gfx/gfx_hal2.h（GfxBackendV2）|予約、失敗確定、待ち・照会と emit/kick。sys/hal/gfx/v2/submit.c（run_one） は NOSYS/INVAL で予約を放棄し、それ以外の失敗は gfx2_fence_commit_fail が f を失敗にして adapter を LOST にする。束末の kick は gfx2_submit が HW の発行があった束で 1 回呼ぶ。詳細3はこの形を変えない。|
|H/draw_bind.h（native_ops・native_screen・native_changes・gfx2_binding）、H/draw_bind.c（gfx2_bind_prepare・gfx2_bind_abort・gfx2_bind_commit・gfx2_binding_release）、H/draw_dirty.c（gfx2_dirty_mark・gfx2_commit_bound）、H/packed_sw.c（gfx2_packed_check・gfx2_packed_sw）、H/window_copy.c、H/surface.c（gfx2_surf_new・gfx2_surf_get・gfx2_surf_destroy）、H/caps.c（gfx2_caps_from_v1・gfx2_caps）|DRAW は binding が持ち、native の check_native・run_native・rows・present を通る。packed の DRAW 宛の SW は gfx2_packed_sw（INDEX8 の FILL・MONO・COPY）で、区間を gfx2_dirty_mark に渡す。dirty は 1 bit/画素。通常面の作成は caps の fmt_surface の 1 つの mask で見ていて、提供者の alloc の失敗は NOSPC に畳む。|
|sys/dev/video/geforce/gf_v2_ops.c（caps・supported_surface・check_shape・plan・check・surface・emit・readback）、G/gf_draw_transfer.c（gf_draw_plan・gf_draw_rows・gf_draw_present）、G/gf_draw_bind.c（bind_screen・check_native・run_native・rows・present）、G/accel_transfer.c（transfer_ifc・transfer）、sys/dev/video/geforce/accel_copy.c（gf3_copy_check・gf3_copy_emit）、sys/dev/video/geforce/accel_fill.c（gf3_fill_emit）、sys/dev/video/geforce/accel_rop.c（gf3_rop_set）、sys/dev/video/geforce/accel_scale.c（gf3_scale_emit）|check と emit は static の plan（形の check_shape と、COPY・STRETCH の実面の gf_draw_plan）を共用する。不透明 MONO の画面端の拒否は check_shape と emit の両方に在る。素 FILL/COPY は mask=~0u。gf3_rop_set は INDEX8/565 で有効幅を正規化、32bpp の部分 mask を拒否する。DRAW は RAM でも DIRECT でも S（gfx2_sysmem_alloc）で、native の check_native は常に NOSUPPORT。HOSTDATA・READBACK の IFC と staging の判定は発行の中（transfer）に在る。|
|sys/dev/video/trident/backend_trident.c（publish_mode・tri_hal_fill・tri_hal_blit・optional_components・diagnostics）、sys/dev/video/trident/accel.c（ROP_COUNT・pattern_rop・ge_replicate・ge_poll・tri_sync・tri_clear_sync・ge_rect・tri_copy_direction・tri_fill・tri_copy・tri_pattern_upload・tri_pattern・tri_line）、T/trident_draw.c（bind_screen・check_native・run_native・rows・present）、H/v1_shim.c（shim_check）|旧 hook は GE 有効時の INDEX8 CLIENT。面指定の tri_copy_direction/tri_copy、tri_line_setup/tri_line、tri_pattern_upload/tri_pattern が別にある。複製鍵が全1なら比較を起動しない。DRAW は S で check_native は常に NOSUPPORT、shim の check は常に NOSYS なので、v2 の submit から GE に届く面は無い（段 E は持越し。§4）。|
|U/gx_internal.h（GXSurface・gx_queue・GX・GX_CALL）、U/queue.c（registration・gx_wait_prior・gx_flush_prior・gx_sync・gx_enqueue）、U/transfer.c（gx_rect_valid・transfer・gfx2_draw_put・gfx2_draw_get）、U/surface.c（gfx2_draw_create）|L0 の queue は 64 命令・入力 8192 B。flush・待ち・enqueue の度に registration を呼び、STALE と IO の後に fence_query を呼ぶ（§2.3 手順8 で直す）。how=0 の命令は NOSYS を返す所まで（画素の T は詳細3 が足す）。gfx2_draw_create は REUSE が VRAM（1 画素の PUT・GET の照会つき）、CPU が SYSMEM で、G は作らない。|
|段0 B/C、sys/hal/gfx/v2/display.c（gfx2_dpms・gfx2_present）|画素演算は DRAW を対象とし、確定は別呼出し。全透過の成功、同色上書き、穴のある成功を区別する。|

**HW3 の対応。** Ra266 の 10de:0221 は ~/os32-tmp/refs/geforce6200/INDEX.md:1,7,11,13。NVIDIA 著 xf86-video-nv 8234bce src/nv_hw.c:938,983–1053,1243 が 0220 系の初期化、src/nv_xaa.c:580–586 が線への planemask 設定の手本。NVIDIA open-gpu-doc 9fdf5c4 classes/twod/cl004a.h:149–155 は GDI operation の定義。MIT xf86-video-nouveau 4ee596fb3a3f src/nv04_exa.c:31–85,88–142,170–215,214–269 はROP（mask/pattern を含む）→面形式/pitch/offset→矩形・COPY の列。src/nv40_exa.c:110–178,184–209,421–445,469–494,574–597 は NV44 class 選択、定色、成分マスクの制限、Curie 合成の物理根拠（対応 blend 規則と形式に限定。RGB 成分 mask で src_alpha を使い src_card_op が ZERO 以外なら拒否）。OS32 の2Dでは §2.4 の結線だけ発行する。

Trident 9682 は MIT/X11 xf86-video-trident 1.3.8 src/trident_accel.c:118–181,226–277,280–324,327–360,449–475,509–561 の NO_PLANEMASK、比較色→方向→座標→BLT→同期、線の主副軸、画面原点の mono pattern を照合。1.4.0 src/trident_driver.c:3263–3276 の byte pitch と OS32 sys/dev/video/trident/accel.c（ge_rect） の面制限を併用する。DEST 比較の有効ビット名だけから透過条件を推定しない。新規の GE レジスタ列は不要。 メーカー ProVidia 9682 概要 PDF の所在と取得失敗は [docs/decisions/realhw/TRIDENT_V6_DESIGN.md](../realhw/TRIDENT_V6_DESIGN.md)（1. v5 からの変更点と実物の確認）。GE レジスタ仕様書は未入手。
|列|手本 → OS32 の順と適合の確認|
|---|---|
|GF FILL/COPY|nouveau 同版 nv04_exa.c:118–129,153–157,190–200,214–269 → sys/dev/video/geforce/accel_fill.c（gf3_fill_emit）、sys/dev/video/geforce/accel_copy.c（gf3_copy_emit）。純粋な範囲確認後に ROP、面、描画。色柄の後は mono 選択も設定する (§2.4)。|
|GF scale|同版 nv04_xv_blit.c:74–154、NVIDIA 9fdf5c4 cl0077.h:94–100,117–129（CENTER・補間と元位置） → sys/dev/video/geforce/accel_scale.c（gf3_scale_emit）。元先の検査後、先面→SIFM/DMA→形式/SRCCOPY→clip/出力/倍率→元寸法/pitch/先頭/位相。中心と丸めは §5 の実画素で確認する。|
|Trident|1.3.8 trident_accel.c:226–277,280–324,327–379,449–475,509–561 → sys/dev/video/trident/accel.c（ge_replicate・tri_clear_sync・tri_fill・tri_pattern・tri_line）。COPY は比較→方向/FMIX→元/先→寸法→BLT→ClearSync、軸線は FMIX/色→flag→寸法→先→BLT→Sync、柄は同期 upload→色/flag/PATLOC/FMIX→先/寸法→BLT→Sync。新経路はタイムアウトを IO にし、鍵使用後は idle を確認して OPERMODE を復元する。同期完了と次命令の無鍵状態を保証するための差である。|

## 2　命令と画素の契約

### 2.1　80B の既存命令

半開矩形。元矩形は元面内で正の寸法、先は面と任意 CLIP の交差。空交差は検証済みの成功・書込み0。位置計算は符号付きで行い、clip 後の各画素を元の dx,dy から数える。LINE は端点から生成した列を clip する。各 op の未使用欄は0、fields の不正文法は INVAL。拡張を旧 op の余り欄に入れない。

鍵・柄なしの単色 PATCOPY は、HAL SW の直接書ける面では行ごとに 8 bit を kmemset、16・32 bit を画素幅の書込みで埋める。PowerPC でも画素はリトルエンディアン。PC-98 の 4 面では各面をバイト単位で塗り、端の部分バイトだけ範囲外のビットを残す。同期先の通知・失敗の単位と、他の ROP の処理は変えない。

|op|厳密結果（同じ規則を HAL SW と SDK の帯演算 T で使う）|
|---|---|
|1 FILL|各 bit の ROP3 は bit 番号 4P+2S+D の真理値。P=fg または pattern、S=0。S 依存の ROP は INVAL。0xf0 は単色／pattern をそのまま書く。|
|2 COPY|等寸、S=元の生画素（異形式では鍵比較の後に宛先形式へ変換）、D=旧先、P=fg または pattern。鍵付きは0xccのみ。SRCKEY は閉区間内の S を飛ばし、DSTKEY は閉区間内の D だけ許す。両方なら論理積。同一 RGB の別番号も raw 比較する。 sys/hal/gfx/v2/submit.c（run_one） の素 COPY は同じ転送形式・番号幅、0xcc、鍵/柄なし、安全な重複順の場合だけ sw_copy の生コピーへ渡す。他は raw S,D の鍵比較→S を宛先 raw 幅へ変換→ROP→格納。|
|3 STRETCH|ROP=0xcc。最近傍は軸ごとに floor((2i+1)src/(2dst))。双線形は画素中心の16.16位置から半画素を引き端をクランプ、分率の上位8bitで (a(256−t)+bt+128)>>8 を横→縦。積は64bit。鍵が指定されたら最近傍位置の変換前 S と旧 D で書込み可否を先に決め、補間自体は元の4標本を使う。PAT は設定済み mono・色柄を受理。mono の透明0だけ書かず、不透明 mono・色柄は全セルを通す。0xcc の出力色は元標本から取る。422 元（raw の形式 9・10）の面は初版では作らず、動画の 422 は詳細4 のセルの方式で受けるので、422 元の STRETCH は実面では届かない（詳細4 §2「raw の 422」）。|
|4 MONO|1bpp、行幅 ceil(dw/8)、MSB が左。fg または bg、透明 bg の0 bit は書かない。負 dx でも bit0 の原点を動かさない。|
|5 HOSTDATA／6 READBACK|宛先／元形式の生画素を同期転送。5 の元鍵は raw、4面は0..15。6 は元矩形の有効バイトだけ出力し padding と dirty を保つ。|
|7 ROP4|等寸、S を宛先 raw に一度変換し、P と D も宛先幅に揃え、元/先/柄を ROP3 と同順に評価。MSB-first の1bpp マスクの1は rop 下位8、0は上位8。透明 pattern セルは両方で飛ばす。|
|8 ALPHA|元は最近傍、opacity=fg.x（0..255）。ALPHA_PIXEL 有りは元を premul として使い、無しは元 A=255。M(x,y)=floor((xy+127)/255)。有効 A=M(As,opacity)、各出力=min(255,M(Sc,opacity)+M(Dc,255−有効A))、α成分も同順。一度量子化する。|
|9 LINE|始点を含み終点を除く。長さ0は0画素。major=max(abs(dx),abs(dy))、同値は x 主軸。e=2minor−major、現在点を出し、e>0 の時だけ副軸を進め e−=2major、主軸を進め e+=2minor。P=fg、S=0、宛先 raw に ROP。|
|10 SET_PATTERN|束の先頭で未設定。mono 8B、色は native endian の W×64。各命令を直前の設定に結び、次の設定で過去の内容を書き換えない。位相は宛先面 (x&7,y&7)、色柄は各宛先の raw 幅へ切る。mono の透明0は書かない。PAT の単発で設定なしは INVAL。|

PLANAR4 は専有 DRAW だけ。演算の番号幅4、転送は1番号1B。INDEX8 は8bit。色の展開は sys/hal/gfx/v2/format.c（expand・gfx2_to_argb） の bit 複製、格納はsys/hal/gfx/v2/format.c（gfx2_from_argb） の上位 bit 採用（565、1555、A8、L8、X の強制値を含む）。異形式・合成で番号が要る時は K0 の現在の論理表で RGB 距離最小、同点は小さい番号。番号への量子化候補は session の有効 N 色（4面16、INDEX8 表示256）、TrueColor 時の通常 INDEX8 は K0 の既定論理256色。転送・同形式 COPY は論理 RGB 往復を挟まない。色依存 GX 呼出しはキュー化前に表を取り、色変更前に既存 queue を flush する。表と有効色数の取り方は HAL と GX で 1 つに揃える（§2.3「色表」）。
|面／演算|作成・使用できる形式（番号は SDK の fmt）|
|---|---|
|S|共通 CPU 線形面は1..8。作成の時の形式の確かめを pool 別にする（sys/hal/gfx/v2/surface.c（gfx2_surf_new）。SYSMEM は 1..8、VRAM・GART は提供者の caps の fmt_surface）。公開の caps（sys/hal/gfx/v2/caps.c（gfx2_caps））の fmt_surface は作成可能形式の和（S の 1..8 と提供者の V/G）を示す。提供者が HAL に返す caps は V/G の形式のまま。422 の作成・転送は詳細4の対応分で、詳細4 は 422 を動画のセル（XRGB8888 の面）で受け、raw の形式 9・10 の通常面は初版では作らない（作成はどの pool でも NOSYS。raw の PUT・GET と 422 元の raw STRETCH は面が無いので届かない。[詳細4](GFX_LIB2_D4_DESIGN.md) §2「raw の 422」）。通常 fmt0、未知 fmt、寸法不正は INVAL。|
|V/G|GF は1..4の通常 V/G、G は本人 AS。各提供者の通常面 allocation・転送に実装された組だけを許可する。専有 CLIENT のみの提供者には通常 V/G を追加しない。他の5提供者の通常面は S のみ。既知形式で指定した pool/経路が未提供なら NOSYS、予約不足 NOSPC。scan は別に fmt_scanout、head/mode、scan 用 V 予約で判定する。S/G の作成で scan 可にはならない。|
|D|専有4面は fmt0 の番号 rows。packed は詳細2の binding の transfer_fmt（PEGC/Cirrus/of_fb は INDEX8、Trident/GF は mode の INDEX8/565/XRGB）だけ。D は bind で借用する。|
|op 別|B=通常の1..8または D の転送形式。FILL/MONO/HOSTDATA/LINE は dst∈B、READBACK は src∈B。COPY/ROP4/STRETCH/ALPHA は src,dst∈B、異形式も変換。STRETCH の422元（raw の形式 9・10）は、詳細4 が 422 を動画のセルで受けて raw の形式 9・10 の面を初版で作らないので、実面では届かない（判定と SW の採色は今のまま残す。raw 鍵を定義できない422元＋SRCKEY は INVAL）。SET_PATTERN は面なし。MASKED_ROP は §2.2 の同形式制限、COMPOSITE は src,dst∈B、mask は種別ごとに7/4。422 の PUT/GET は詳細4 の動画のセル（UPLOAD と、セルの面への raw の READBACK）で扱い、raw の形式 9・10 の PUT/GET は初版では無い（詳細4 §2「raw の 422」）。各 op の役に合わない形式は INVAL、有効な組で実転送経路なしは NOSYS。|

### 2.2　拡張の入力（新設、gfx2_extended/gfx2_ext_caps）

公開 C は GNU89、Rust は repr(C)。構造体の整数は ILP32 native endian。有効バイト数は header を含む。面の pixel bytes は sys/hal/gfx/v2/format.c（gfx2_px_read・gfx2_px_write） の順。payload に USER ポインタを追加しない。

```c
/* 新設 sdk/include/os32/os32_gfx2_ext2d.h。取り込むのは os32_gfx2.h（GFX2_ExtHeader・GFX2_Op・
   GFX2_EXT_MASKED_ROP・GFX2_EXT_COMPOSITE は既存の定義を使い、ここでは足さない）と
   os32_gfx2_draw.h（GX・GXSurface）。W = unsigned long、I = int はこの文書の記法で、
   ヘッダには unsigned long・int と書く（公開の typedef W・I は作らない）。 */
typedef struct {
    GFX2_ExtHeader h;
    GFX2_Op op;                   /* @8。FILL / COPY / LINE */
    W planemask;                  /* @88 */
} GFX2_MaskedRop;                 /* 92 */
typedef struct {
    GFX2_ExtHeader h;
    W dst, src, mask;             /* @8,12,16 */
    W rule, src_kind, mask_kind;  /* @20,24,28 */
    W solid;                      /* @32 premultiplied ARGB */
    I dx, dy, sx, sy, mx, my;     /* @36,40,44,48,52,56 */
    W w, hgt;                     /* @60,64 */
} GFX2_Composite;                 /* 68 */
int gfx2_draw_extended(GX *g, GXSurface *dst, GXSurface *src,
                       GXSurface *aux, const GFX2_ExtHeader *cmd);
```
C マクロと Rust の pub const（u32）は同じ綴り・値。GFX2_EXT_MASKED_ROP=1、GFX2_EXT_COMPOSITE=2 は既存（sdk/include/os32/os32_gfx2.h、sdk/rust/os32api/src/gfx2.rs）。新しく足すのは次の物。GFX2_RULE_ に CLEAR,SRC,DST,OVER,OVER_REVERSE,IN,IN_REVERSE,OUT,OUT_REVERSE,ATOP,ATOP_REVERSE,XOR,ADD を順に付けて0..12。GFX2_SRC_SURFACE=0、GFX2_SRC_SOLID=1、GFX2_MASK_NONE=0、GFX2_MASK_A8=1、GFX2_MASK_COMPONENT=2。
```rust
// 新設 sdk/rust/os32api/src/gfx2_ext2d.rs。lib.rs に `pub mod gfx2_ext2d;` を 1 行足す
// （既存の gfx2 と同じ形。crate root への glob の再公開は足さない）。
use crate::gfx2::{GFX2_ExtHeader, GFX2_Op, GX, GXSurface};
#[repr(C)] pub struct GFX2_MaskedRop { pub h: GFX2_ExtHeader, pub op: GFX2_Op, pub planemask: u32 }
#[repr(C)] pub struct GFX2_Composite { /* 上の C と同順の u32・i32 の欄 */ }
extern "C" { // cmd はどちらの payload も先頭の h を渡す
    pub fn gfx2_draw_extended(g: *mut GX, dst: *mut GXSurface, src: *mut GXSurface,
        aux: *mut GXSurface, cmd: *const GFX2_ExtHeader) -> i32;
}
```
新しいヘッダは sdk/include/os32/os32_gfx2.h と os32api.h からは取り込まない（使うソースが名指しで取り込む。既存の検査の sources を広げない）。段 A が置くのは型・定数・宣言で、gfx2_draw_extended の実体と両 CPU のリンクの確かめは段 F-3a（U/extended.c）。段 A の検査は大きさと offset だけを見て、宣言した関数を呼ばない。

**段ごとの gfx2_extended の長さ（S-L-0）。** 型を公開した段から正長だけを受ける。段 A は H/extended.c の gfx2_extended_for の長さの照合を、番号ごとの正長（code 1 は sizeof(GFX2_MaskedRop)=92、code 2 は sizeof(GFX2_Composite)=68、payload が未定の 3〜7 と 32〜42 は header の 8）との一致に替える。code 1・2 は 8 B を含む他の長さが INVAL、正長が NOSYS（実行未登録）。読むのは今と同じ header の 8 B だけで、段 A は残りを読まない。段 C が code 1・2 の NOSYS を担当の呼出しに替える。

SDK の code 1・2 は cmd 内の sid=0 を検査し、同じ GX 系統の面から必要な sid だけを私有入力へ埋める。不要面は NULL。resident は段0 B の欄23 extended を使う。SDK の同期は [境目の表 v4](GFX_LIB2_SHARED.md) の S-Q-1・S-Q-2。raw と SDK は同じ演算を実行し、gfx2_extended は内部 HW の完了まで待つ。発行後の IO で拡張全体を再送しない。
入口・照会は [境目の表 v4](GFX_LIB2_SHARED.md) の S-I-5・S-R-1・S-C-1。拡張の公開番号と正長は [境目の表 v4](GFX_LIB2_SHARED.md) の S-L-0〜S-L-8・S-L-32〜S-L-42。D3 の dispatcher 担当は S-I-5 の 3 引数の型で、命令の正長を copy_caller_bytes（sys/include/redir_access.h）で local へ 1 回写し、bytes を照合して run_masked・run_composite に渡す。今の sys/hal/gfx/v2/extended.h の gfx2_ext_command は 4 引数なので、最初に担当を結ぶ段 C がこの型を 3 引数に直し、gfx2_ext_copy を外す。入口が範囲を確かめた後の読み方に、回数の決まりは置かない。実面選択はgfx2_extendedの内部 planner が行う。

**段 C の入口の結線。** H/extended.c の gfx2_extended_for は、adapter_status → header の 8 B を copy_caller_bytes で写す → 番号ごとの正長の照合（段 A の形）の後、code 1・2 だけ担当 gfx2_ext_2d（新設 H/extended_2d.c。型は gfx2_ext_command の 3 引数）を呼ぶ。3〜7 と 32〜42 の予約の枝は今のまま NOSYS を返し、照会（gfx2_ext_caps_for）の形も変えない。gfx2_ext_copy を外した後の header の読みは copy_caller_bytes の直呼びで、動画の fixture tests/support/fixtures/gfx2/gfx2_upload_copy.c の代理の入口も同じ直呼び（番地に offset を足してから copy_caller_bytes）に替える。この helper と旧 dispatcher の文に掛かっていた変異の移し先は §6 の段 C。

**呼び手（S-C-1）。** planner に渡す呼び手は既存の struct gfx2_caller（app_id・as・owner。H/gfx2_int.h）の 1 つで、欄を足さない。取り方は入口ごとに次のとおり。

|入口|呼び手の取得|user（番地の範囲を確かめるか）|
|---|---|---|
|submit・gfx2_check_actual の USER と WM|今の gfx2_caller_get（H/backend_reg.c）。WM の thunk（sys/kern/exec/shell_service.c の WM_THUNK）が gfx2_wm_enter で固定の WM の呼び手に切り替える。|今の ring3_call_from_user()。|
|gfx2_extended の USER（gfx2_extended）|今の caller_access_get_user の access から、担当が app_id・as・owner を同名の欄で写す。|1。|
|gfx2_extended の WM（wm_extended）|今の wm_caller の固定値（CALLER_TRUSTED・APP_ID_SHELL・LEDGER_OWNER_GSHELL）から同じ写し方。as は NULL。|0。|

gfx2_extended の担当の中の面の解決も gfx2_surf_get を通り、画面の alias では gfx2_surf_get の中の gfx2_caller_get が呼び手を取り直す（S-C-1 の今の動き）。wm_extended は固定の access を作るだけで gfx2_wm_enter を呼んでいないので、このままでは取り直しが中断中の USER の frame を拾う。段 C で wm_extended の gfx2_extended_for の呼出しを、ほかの thunk と同じく gfx2_wm_enter(1)・gfx2_wm_enter(0) で包む（wm_ext_caps は面を解決しないので包まない）。cmd の写しは S-I-5 のとおり gfx2_ext_caller の access で copy_caller_bytes。2D の payload は USER の番地を持たないので、gfx2_extended の 2D が USER のメモリに触るのはこの写しの 1 回だけ。

**MASKED_ROP。** 内包 op は §2.1 の FILL/COPY/LINE の文法。COPY は同形式・等寸（番号幅4と8は別形式）、P は fg.v、PAT は束状態を持たないので INVAL。鍵は既存の COPY の規則。FILL/LINE は P=fg、S=0。マスク m は転送形式の格納幅（4面だけ4）へ切る。各対象画素の raw 結果は (ROP3(P,S,D)&m)|(D&~m)。m=0 は有効な空操作。X の未選択 bit も元値を保つ。線・鍵で対象外の点は dirty 不変、対象で同値を書いた点は dirty に含む。

code 1 の planner（gfx2_plan_ext）の順は次の 1 本。①内包 op の番号（FILL・COPY・LINE 以外は INVAL）と PAT の旗（INVAL）、80B と同じ fields の文法。②面の解決と範囲（80B と同じ関数。§2.3 の gfx2_plan_actual の前半）、COPY の同形式。③格納幅から全幅 full を決め、m = planemask & full。④m=0 は、ここまでの検証を済ませた成功の空操作（適合の判定・発行・書込み・dirty は 0）。⑤ex.planemask = m として適合の判定（§2.3 の gfx2_plan_route。80B と共用）。m=full は、通常面では 80B の同じ命令と同じ判定になり（同じ gfx2_plan_route の戻り。HW か、CPU から見える面の SW）、部分 mask は §2.3 の「部分 mask の候補」の規則で SW か、許可された提供者の HW。DRAW を含む gfx2_extended は、mask の幅に依らず帯の候補（ROUTE_BAND / SW。辺は EDGE_ROWS）で、80B の DRAW の native の枝（check_native の HW・SW → run_draw）と今の packed の分岐（gfx2_packed_check → run_packed）の戻りを gfx2_extended の経路に使わない（gfx2_extended の実行は HW の発行の枝・見える面の SW・帯の 3 つで、native と run_packed を gfx2_extended に結ぶ段は §4 に無い。段 D-c からの backing の V の HW は §2.3 の経路の表のまま）。全幅の gfx2_extended は ex だけでは 80B と区別できないので、この分けは gfx2_plan_ext が持ち、gfx2_plan_route は gfx2_extended を見分けず、引数も増やさない。gfx2_extended の帯の候補を置くのは gfx2_plan_ext の 1 か所で（80B の DRAW の帯の候補は §2.3 の経路の表のとおり gfx2_plan_route が返す）、順は次のとおり。DRAW を含む命令は、gfx2_plan_route の DRAW の枝（今の H/plan_actual.c の check_native と gfx2_packed_check の照会）に入れず、その手前で分ける: 段 D-c からは、先に密な命令の backing の V の HW の判定（§2.4「GF の DRAW を V に置く形」の描画の項。適合なら ROUTE_HW）を通す。帯の候補へ進むのは、その項の不適合の条件（疎な出力、check が NOSYS、印の無い提供者への部分 mask）の時だけで、gfx2_plan_ext が帯の候補（ROUTE_BAND / SW）を置いて gfx2_plan_band を 1 回呼ぶ（D-c の前は HW の判定が無く、そのまま帯の候補）。判定が返したほかの負（NOSPC・IO・INVAL など）は、帯の候補を置かず、発行の前にその rc をそのまま返す（§2.3「backend の check の戻り」と同じ分け。未結線の辺の NOSYS に置き換えない）。DRAW を含まない命令は gfx2_plan_route を呼び、経路なし（CPU から見えない面があり、check が NOSYS か部分 mask を判定に出さなかった）で戻った時だけ、同じく帯の候補を置いて gfx2_plan_band を 1 回呼ぶ。gfx2_plan_route の負の戻りはその rc のまま返す。したがって段 C-3 では、全幅の mask でも DRAW を含む gfx2_extended は gfx2_plan_band の EDGE_ROWS で発行前 NOSYS になり（同じ内包 op の 80B が run_packed で成功する入力でも）、段 F-1a から rows の辺で実行される。同じ命令を 80B でも実行できる組（その段の 80B が受ける op と ROP。F-1b の前の packed の INDEX8 の DRAW では、H/packed_sw.c の gfx2_packed_check が受ける PATCOPY の FILL と等寸の SRCCOPY の COPY）では 80B と同じ画素になり、80B が受けない組の画素は上の式で確かめる。書く物の無い命令（④の m=0 と、切り詰めた clip が空の命令。空の clip は gfx2_plan_ext が④と同じ扱いにする）は、DRAW 宛でもどの段でも成功の空操作のまま。80B の入口（gfx2_plan_actual）は ex.planemask を面の解決の後に full で埋めてから同じ gfx2_plan_route を呼ぶので、mask を後から載せる順にはならない。

**COMPOSITE。** dst は DRAW または通常 packed RGB/index/alpha/luma 面。src_kind=0 は同寸の面（src 必須、solid=0）、1 は定色（src=sx=sy=0）。mask_kind=0 は無し（mask=mx=my=0）、1 は A8 面、2 は ARGB8888 面の独立した A,R,G,B coverage。必要面の sid=0、形式違い、不明な種別は INVAL。A8 は通常 S を gfx2_draw_create(fmt=7,usage=CPU)→put で作る。成分面も通常 S に生の4成分を PUT する。段 C で allocation と PUT/GET の形式集合を両 CPU に登録する。mask の成分は premul 色でなく coverage、RGB>A も有効。元・mask の開始は非負、元・mask に w×hgt 全体が収まることを減算で検査。dst は64bitで端を計算し実面と交差する。寸法0は INVAL。クリップで元と mask の原点を同じ量だけ進める。

入力色は premul 表現。ARGB の色成分は A 以下が呼出者の契約、定色で違反は INVAL。面から読む非正規値は各 RGB を A まで飽和して演算する。αなし色は A=255、A8 は RGB=0。c=A,R,G,B ごとに k=255／mask.A／mask.c、S=M(src.c,k)、a=M(src.A,k)、D=dst.c、b=dst.A とする。各項を独立に M で丸め、O=min(255,M(S,Fs)+M(D,Fd))。演算番号と係数は次の通り。

|rule|0 Clear|1 Src|2 Dst|3 Over|4 OverReverse|5 In|6 InReverse|
|---|---|---|---|---|---|---|---|
|(Fs,Fd)|(0,0)|(255,0)|(0,255)|(255,255−a)|(255−b,255)|(b,0)|(0,a)|
|rule|7 Out|8 OutReverse|9 Atop|10 AtopReverse|11 Xor|12 Add||
|(Fs,Fd)|(255−b,0)|(0,255−a)|(b,255−a)|(255−b,a)|(255−b,255−a)|(255,255)||

αのある色面は最終 RGB を出力 A まで飽和して premul を維持。αなしの色面は黒背景上の premul RGB をそのまま §2.1 の形式に一度格納、A8 は A のみ。Dst は書込み0、Over で全成分の寄与・被覆が0なら飛ばす。Clear と Src では mask=0 でも結果を消す場合がある。実際に書く連続区間だけ通知する。

### 2.3　実面 planner、帯、発行順

```c
/* HAL の内部。H/gfx2_int.h と H/gfx2_sw.h に、詳細3 の段 B が一度だけ定義する（K1c は足していない。詳細1 §2.2）。
   新設と拡張だけを示す。 */
enum gfx2_route { ROUTE_NONE, ROUTE_SW, ROUTE_HW, ROUTE_NATIVE, ROUTE_BAND, ROUTE_SYNC };
enum gfx2_edge { EDGE_NONE, EDGE_CPU, EDGE_ROWS, EDGE_IFC, EDGE_PCI };
struct gfx2_plan {                        /* 走査 1 が決め、走査 2 はこの値のまま実行する */
    u8 route, dense, descending;
    u8 get[3], put;                       /* gfx2_edge。0=src,1=aux,2=dst */
    u16 tile_w, tile_h;                   /* 共通の断片（dst の矩形）の最大の幅と行数。画素 */
    u32 tile_bytes[3], save_bytes[3];     /* その断片に要る役ごとの帯と、重複の退避に要る量 */
};
struct gfx2_need { u32 tile_bytes[3], save_bytes[3]; };            /* 束の全命令の欄ごとの最大 */
struct gfx2_work { u8 *tile[3], *saved[3]; };
struct gfx2_runs { void *ctx; int (*put)(void *ctx, const struct gfx2_rect *run); };
/* struct gfx2_view に i32 ox, oy を足す（view の先頭の画素の面座標。面全体の view は 0,0）。
   struct gfx2_exec に足す欄:
     struct gfx2_plan plan; u32 planemask; const struct gfx2_caller *caller;
     const u32 *pal; u32 colors;          色表と有効色数（gfx2_session_colors）
     const struct gfx2_runs *runs;        非 NULL: SW は書く連続区間ごとに put を呼ぶ */
struct gfx2_ext_exec { struct gfx2_exec ex; struct gfx2_surf *aux; struct gfx2_view av; const GFX2_ExtHeader *cmd; };

int  gfx2_plan_actual(struct gfx2_adapter *a, const GFX2_Op *op, const struct gfx2_caller *caller, int user,
                      const struct gfx2_pattern *active_pat, struct gfx2_exec *ex);   /* H/plan_actual.c */
int  gfx2_plan_route(struct gfx2_adapter *a, struct gfx2_exec *ex);                   /* 同。80B と gfx2_extended の共用 */
void gfx2_band_shape(const struct gfx2_ext_exec *r, struct gfx2_plan *p);             /* 同。共通の断片と役ごとの最大の量 */
void gfx2_band_rect(const struct gfx2_ext_exec *r, const struct gfx2_plan *p, unsigned role,
                    const struct gfx2_rect *frag, struct gfx2_rect *out);              /* 同。断片 1 つに要る役の標本の矩形。band の 2 つは段 F-1a が置く */
void gfx2_need_add(struct gfx2_need *n, const struct gfx2_plan *p);                   /* 同。欄ごとの最大 */
int  gfx2_work_reserve(const struct gfx2_need *n, struct gfx2_work *w);               /* 同。0/NOSPC */
void gfx2_work_free(struct gfx2_work *w);                                             /* 同。確保の逆順 */
int  gfx2_session_colors(struct gfx2_adapter *a, const u32 **pal, u32 *colors);       /* H/session_palette.c */
int  gfx2_ext_2d(const struct gfx2_ext_caller *, struct gfx2_adapter *, const GFX2_ExtHeader *cmd); /* H/extended_2d.c */
int  gfx2_plan_ext(struct gfx2_adapter *a, const GFX2_ExtHeader *cmd, const struct gfx2_caller *caller,
                   int user, struct gfx2_ext_exec *out);                              /* 同 */
int  gfx2_transfer_rows(struct gfx2_adapter *a, const struct gfx2_ext_exec *r, unsigned role, unsigned write,
                        const struct gfx2_rect *rect, u8 *buf, u32 pitch, struct gfx2_work *work); /* H/transfer_rows.c */
int  gfx2_transfer_check(struct gfx2_adapter *a, const struct gfx2_ext_exec *r, unsigned role, unsigned write,
                         const struct gfx2_rect *rect, u32 pitch);                    /* 同。辺 1 つ・矩形 1 つの発行前の判定。0/NOSYS/NOSPC/他の負 */
int  gfx2_plan_band(struct gfx2_adapter *a, struct gfx2_ext_exec *r);                 /* H/plan_actual.c。帯の形と全辺の照会の唯一の所。同じ戻り */
/* gfx2_transfer_rows・gfx2_transfer_check・gfx2_plan_band の宣言は H/gfx2_sw.h。3 つとも段 C-3 が置く */
int  gfx2_run_sync(struct gfx2_adapter *a, const struct gfx2_ext_exec *r, struct gfx2_work *work,
                   const struct native_changes *changed);                             /* H/extended_2d.c */
```

**gfx2_extended の実行の順。** gfx2_ext_2d は、正長の写し（§2.2）→ gfx2_plan_ext（code 1 は埋込 op と正規化した mask、code 2 は src・aux・dst と定色を展開。面の解決・範囲・適合の判定は 80B と同じ関数。帯の候補は、中で gfx2_plan_band を 1 回呼んで、帯の形と全辺の発行前の判定を済ませる。下の「辺の照会の所」）→ gfx2_work_reserve → gfx2_run_sync → 内部で出した HW の完了の待ち → gfx2_work_free の 1 本。gfx2_ext_2d は辺の照会を自分では呼ばない（gfx2_plan_ext の戻りが照会の結果を含む）。発行前の判定と確保までの負 rc（INVAL・BUSY・STALE・NOSYS・NOSPC・IO）は、確保した物を返してその rc で終わり、面・fence・dirty は変わっていない。gfx2_extended が NOSYS を返すのはこの発行前だけ。gfx2_run_sync が最初の GET か発行を始めた後の負は、STALE（依存の待ちが、既に失敗の区間に入っている f に当たった）を除いて、途中の辺が NOSYS・INVAL・NOSPC を返した場合も含めて装置の故障として扱い、gfx2_adapter_lost で LOST にして IO を返す（辺の適合は発行前の判定で済んでいるので、始めた後に出る負は故障。80B の走査 2 と同じ分け方、手順6）。途中まで書いた後に NOSYS が外へ出る事は無く、GX が同じ拡張を T で掛け直して済んだ区間を二重に描く道は無い。HW で全部済む命令（部分 mask の許可された組と、全幅の mask で通常面の check が 0 の組）は、帯を使わず run_one と同じ発行の枝を通してから完了を待つ。80B の命令が帯を使う時（READBACK、段 F-1b からの DRAW 宛の SW）は、ex を gfx2_ext_exec に包み aux・cmd を NULL にして同じ gfx2_transfer_rows・gfx2_run_sync へ渡す。

**gfx2_exec の入力の欄。** 既存の cpu・cpu_pitch（MONO・HOSTDATA・ROP4 の mask の元の先頭と pitch）をそのまま使い、同じ事を持つ別の型（gfx2_input_view）は作らない。設定するのは gfx2_plan_actual の 1 か所で、今の check_one と同じく範囲を確かめた後の op の data・pitch。READBACK の出力先は元の op の data・pitch で、exec に写しを持たない。提供者は今のとおり cpu・cpu_pitch と op の矩形・pitch を読む（G/gf_v2_ops.c の emit・readback）。caller は入口が所有する値を同期呼出しの終了まで借り、fence・queue に残さない。

**gfx2_plan_actual の境界。** 今の H/submit.c の check_one の本体を H/plan_actual.c へ移した物で、80B の submit と gfx2_check_actual の唯一の判定。中の順は、fields の文法 → 面の解決（surface。owner・状態・binding） → 寸法と元の矩形 → 入力・出力の範囲（range） → 専有4面の HOSTDATA の番号（下の手順1） → ex.planemask を全幅で埋める → gfx2_plan_route → 段 F-1a からは READBACK、段 F-1b からは帯の候補（plan.route が ROUTE_BAND）の時に gfx2_plan_band（下の「辺の照会の所」。それより前の 80B は呼ばず、packed の今の経路は今の分岐のまま）。柄は引数 active_pat を読むだけで、どの static も書かない。SET_PATTERN は入力（8 B か 256 B）の範囲を確かめて how=SW を返し、柄の形（kind・fg・bg）を走査 1 の状態へ写すのは呼出し側（gfx2_submit の走査 1 の loop）。gfx2_check_actual は空の柄を渡し、何も残さない（今の gfx2_check_one とその中の static の柄の消去は無くなる）。同じ面の中の交差の INVAL（今の check_one の STRETCH・ALPHA・異形式の交差）は段 C が退避の計画（下の手順3）に替える。

**gfx2_plan_route の経路。** 面と planemask が決まった ex から plan.route と ex.how を 1 回決め、走査 2 は決めた経路のまま実行する（実行の直前に check_native を呼び直さない。同じ呼出しの中で面・世代・binding は変わらない）。

|対象|判定|route / how|
|---|---|---|
|DRAW を含む HOSTDATA・READBACK|今のとおり同期の転送。|ROUTE_SYNC / SW|
|80B の DRAW を含むその他（80B の mask は全幅。この行と次の行は 80B の入口だけで、gfx2_extended はこの 2 行の戻りを使わない。§2.2 の MASKED_ROP の⑤）|binding の check_native が HW か SW を返した。|ROUTE_NATIVE / その how|
|同上で check_native が NOSUPPORT|段 B・C の間は packed の今の gfx2_packed_check の形（INDEX8 の FILL・MONO・COPY）だけで、4面は今のとおり NOSUPPORT。段 F-1b からは rows の辺を持つ全命令（4面は番号の rows、packed は transfer_fmt の rows）。相手の通常面が CPU から見えない V の時は、その V の辺（下の手順4。F-1a が結線した物）が発行前の判定を通る事が条件。|段 B・C・F-1a の間は今のとおり ROUTE_BAND / SW で確定し、gfx2_plan_band を通さずに今の run_packed へ進む（gfx2_packed_check が受けた INDEX8 の 3 命令。辺の照会は無い）。段 F-1b からは帯の候補（ROUTE_BAND）で、確定は同じ gfx2_plan_band の 1 か所。0 なら ROUTE_BAND / SW。受けない形と、V の辺の判定が NOSYS の時は ROUTE_NONE / NOSUPPORT。V の辺の判定が NOSPC・その他の負の時はその rc（gfx2_check_actual も submit の走査 1 も同じ rc）|
|DRAW の backing が V（§2.4。段 D-c から）|DRAW の役を backing に差し替えた ex で、通常面と同じ backend の check。密な出力（下の手順5）で 0 の時だけ。|ROUTE_HW / HW。他は上の行へ|
|通常面を元にする 80B の READBACK|段 F-1a の前は今のとおり下の通常面の行（backend の check に元の矩形を出す。HW なら提供者の readback、SW なら CPU から見える面の読み。段 C-3 は SW の方の実行を S の辺の帯にする）。段 F-1a からは、gfx2_plan_route は backend の check を呼ばず、HW の候補にするだけ。提供者への照会は gfx2_plan_band が出す断片の矩形だけで、元の矩形は照会しない。元の面が CPU から見えるかどうか（SYSMEM、kva を持つ面、読み取りの lock で map 済みの GeForce の VRAM。H/lock.c の gfx2_cpu_visible）に依らず、先に提供者の断片の判定を出す。見える面を一律に SW にしない（今の READBACK は、map 済みの GeForce の VRAM でも HW を選び、staging の不足は NOSPC で返る）。|ROUTE_HW / HW の候補（辺は V の辺）。確定は gfx2_plan_band: 全断片が 0 なら ROUTE_HW / HW（提供者の readback）。NOSYS なら、面が CPU から見える時だけ ROUTE_SW / SW（S の辺に替える）、見えなければ ROUTE_NONE / NOSUPPORT。NOSPC・その他の負はその rc（見える面でも SW に落とさない）。今の戻り（check が 0 なら HW、NOSYS で見える面なら SW、他の負はその rc）と同じ|
|通常面（SHADOW の alias 宛）|今のとおり。|ROUTE_SW / SW|
|通常面（その他）|backend の check の戻り（下の表）。|0 は ROUTE_HW / HW|
|通常面で check が NOSYS、src・dst とも CPU から見える|HAL の SW。|ROUTE_SW / SW|
|通常面で check が NOSYS、見えない面がある（80B）|経路なし（今のまま。GX は末尾の表の T へ進む）。|ROUTE_NONE / NOSUPPORT|
|gfx2_extended の拡張で、DRAW を含む（mask が全幅でも。HW になった物と、判定が NOSYS 以外の負を返した物を除く。後者はその rc）か、CPU から見えない面を含み HW（上の通常面の行）にならなかった|段 C の間は経路なし。段 F-1a からは、各辺（下の手順4）が発行前の判定を通れば帯。raw の gfx2_extended には SDK の T が無いので、HAL の中で終える。|帯の候補（ROUTE_BAND / SW）を置くのは gfx2_plan_ext（§2.2 の MASKED_ROP の⑤の順。DRAW を含む命令は gfx2_plan_route の DRAW の枝の手前、通常面は gfx2_plan_route が経路なしで戻った後）。この行は gfx2_extended の帯の候補の事で、80B の DRAW の帯の候補は上の「同上で check_native が NOSUPPORT」の行のとおり gfx2_plan_route が返す（段 F-1b からは gfx2_plan_actual が gfx2_plan_band へ渡す）。gfx2_plan_route は gfx2_extended を見分けず、gfx2_extended のための帯の候補を足さず、辺の照会も呼ばない。gfx2_extended の確定は gfx2_plan_ext が 1 回呼ぶ gfx2_plan_band の 1 か所（下の「辺の照会の所」）: 0 なら ROUTE_BAND / SW。辺の判定（gfx2_transfer_check）が NOSYS（経路の不適合）なら ROUTE_NONE で、gfx2_extended は発行前 NOSYS。NOSPC（PCI の staging の不足）なら gfx2_extended は発行前 NOSPC。その他の負はその rc。どれも面・fence・dirty は不変（下の「backend の check の戻り」と同じ分け）|

**部分 mask の候補。** ex.planemask が全幅でない命令を HW の判定に出す相手は、mask を解釈する提供者の check に限る。印は gfx2_ext_caps と同じ struct gfx_provider の ext2d_hw の bit1（MASKED_ROP の物理の能力。§2.4 末尾。立っているのは GeForce の行だけ）。v2 の表を持っていても印の無い提供者（PEGC の pegc_backend_v2、of_fb の of_fb_v2）と、shim で登録した提供者（Cirrus・Trident・標準4面）の check、どの提供者でも binding の check_native（4面・Cirrus・PEGC・of_fb・Trident・GeForce の native 表）には、部分 mask の命令を渡さない。渡さない時は SW の経路になる（可視面は gfx2_plan_route が ROUTE_SW。不可視面は経路なしで戻り、gfx2_plan_ext が帯の候補にする。gfx2_extended の DRAW は gfx2_plan_ext が DRAW の枝の手前で分けるので、check_native には届かない）。mask を見ない判定が素の塗り・COPY として受ける事を、HAL の側で止める。

**backend の check の戻り（詳細2 §2.7 の判定の表の受け皿）。** H/check_op.c の check は、今は非 0 を全部「HW にしない」に畳む。段 B で次に替える。判定は純粋で装置に触れないので、どの行でも adapter・面・fence は変わらず、LOST にもしない。

|check の戻り|gfx2_check_actual|submit の走査 1|
|---|---|---|
|0|0 / how=HW|その命令は ROUTE_HW。|
|NOSYS|可視なら 0 / how=SW、見えない面があれば 0 / how=0。|可視なら ROUTE_SW。経路なしは束全体が NOSYS、done=0。|
|INVAL・NOSPC・IO・その他の負|その rc。how は書かない。|束全体がその rc、done=0、fence は束の前の最新の発行済み f。|

adapter が OK でない時に check を呼ばない事（今の a->state の条件）は変えない。IO は予約の台帳に無い面（詳細2 の同じ表の 3 行目）で、製品の入力では起きない。NOSPC は段 D-b が足す PCI の staging の不足。

**色表。** INDEX8 の展開と番号への量子化に使う表は gfx2_session_colors の 1 か所で決める。gfx2_session_info の colors が 16 か 256 なら、表は既存の影 gfx2_pal（H/palette_state.c）、有効色数はその colors。colors が 0（TrueColor の mode）なら、表は既定の論理 256 色、有効色数は 256。既定の表の式は新設 lib/gfx2_pixel.h の gfx2_px_default_color(i) の 1 つで、今の U/surface.c の default_color と同じ値（i<8 は成分 119、i<16 は 255、ほかは 0。bit1=R・bit2=G・bit0=B）。段 C で U/surface.c の default_color をこの関数の呼出しに替え、HAL と GX が同じ式を引く。取る時点は gfx2_plan_actual・gfx2_plan_ext の面の解決の後で、ex.pal・ex.colors と view の pal に同じ値を入れる。量子化の関数は lib/gfx2_pixel.h に置き、(argb, pal, colors) を受けて番号を返す（RGB の二乗距離が最小、同点は小さい番号。U/color.c の gx_pack_n と同じ規則で、段 C で gx_pack_n もこの関数を呼ぶ）。GX の側は今の gx_palette_read（palette_get が 0 を返したら既定の 256 色）で同じ組を得る。

**帯と区間。** 帯は、CPU から直に触れない面（DRAW の rows、V の upload・readback）と、重複の退避が要る命令のための作業域で、役ごとに 1 枚（tile[0..2]）。大きさは共通の断片で決める。断片は dst の矩形（bw×bh 画素）で、切り詰めた矩形を左上から bw×bh の格子に切った物（右端の列の幅と下端の行の高さは残りに clamp した端数）。役ごとの帯はその断片に要る標本の矩形。関数は 2 つで、計画（容量の予約）・発行前の照会・実行の 3 か所が同じ 2 つを呼ぶ。gfx2_band_rect は、断片 1 つに対する役の標本の矩形を返す。dst は断片そのもの。等寸の命令（COPY・ROP4・MASKED_ROP・COMPOSITE）の src と mask は、断片と同じ大きさで同じ量だけずらした矩形。STRETCH と ALPHA の src は、各軸で、断片の最初と最後の画素が §2.1 の式で引く標本の番号の最小から最大まで（フィルタ付きは補間の相手の隣の標本まで。端は元の矩形に clamp）。拡縮では、同じ幅の断片でも位置（位相）で標本の幅が 1 画素変わる。gfx2_band_shape は bw・bh と容量を決める。①bw を切り詰めた幅、bh を密な出力（plan.dense）なら切り詰めた高さ・疎な出力なら 1 から始める。②その bw・bh の格子の全部の列と行について gfx2_band_rect を引き、役ごとに「標本の幅の最大 × 標本の高さの最大 × その役の cpp」を求める（標本の幅は列だけ、高さは行だけで決まるので、列の数と行の数だけ引けば全断片の最大になる）。③どれかの役が GFX2_SW_ROW_BYTES−1（16383 B）を超える間、bh が 2 以上なら bh を bh/2（整数の切捨て）に、bh が 1 なら bw を bw/2（整数の切捨て）にして②へ戻る。どちらも 1 より小さくしない。bw=bh=1 では各役の標本は 2×2 画素以下で、必ず収まる。④tile_w・tile_h はその bw・bh、tile_bytes[役] は②の最大（全位相の最大。先頭の断片の値ではない）。発行前の照会と実行は、下の「断片の列挙」の 1 つの格子を回し、断片ごとに同じ gfx2_band_rect の矩形を使う。異形式（src が 4 B・dst が 1 B など）や縮小でも、どの役の帯も 16383 B を超えず、どの断片の標本も予約した帯に収まる。束では gfx2_need_add が命令ごとの tile_bytes・save_bytes の欄ごとの最大を取り、走査 1 が全件通った後に gfx2_work_reserve が 1 回で確保する（kmalloc。今の gfx2_sw_rowbuf は既存の SW の行の作業のまま使い、帯には使わない）。一部でも取れなければ取った分を逆順に返して NOSPC（発行 0）。束の完了か失敗の後、確保した口（80B は gfx2_submit、gfx2_extended は gfx2_ext_2d）が gfx2_work_free で返す。

**断片の列挙（計画・照会・実行の 1 つの形）。** 格子は、行の帯（切り詰めた矩形の y を bh ずつ）の中を列（x を bw ずつ）で進む 1 つの順で、plan.descending の時は高番地の行の帯と列から進む。gfx2_band_shape の②（容量）、発行前の照会（下の手順4）、gfx2_run_sync の実行の 3 か所は、この同じ格子を回し、役ごとの矩形には gfx2_band_rect の戻りだけを使う（呼ぶ側で幅や行数を作り直さない）。

- GET（その命令が読む役。src、mask、旧 D に依る dst。dst を読むのは結果が旧 D に依る時だけで、D に依る ROP・DSTKEY・部分 mask・COMPOSITE の Clear と Src 以外の rule）: 断片 1 つ・役 1 つにつき gfx2_transfer_rows の read を 1 回呼ぶ。矩形は gfx2_band_rect の戻りそのままで、多行を含む（密な出力は bh 行、フィルタ付きの拡縮は bh が 1 でも 2 行）。帯の pitch は、矩形の幅 × その役の cpp。V の辺では、この 1 回が私有 exec の READBACK 1 つ（下の断片。sx・sy・sw・sh がその矩形、pitch がその帯の pitch）になり、行ごとには割らない。D の辺は、同じ矩形と pitch を native の rows に渡す。
- PUT: 密な出力は、断片（dst の矩形）1 つを 1 回の write。疎な出力は、書く連続区間（1 行の中の [x0,x1)）ごとに 1 回の write。
- 発行前の照会（V の辺）: 同じ格子を回し、GET は役ごとの gfx2_band_rect の矩形を、密な出力の PUT は断片の矩形を、実行と同じ私有 exec（下の edge_exec が作る READBACK・HOSTDATA。番号・矩形・pitch・面が同じで、元の命令の番号と flags は載らない）にして、gfx2_transfer_check で backend の check に出す。省いてよいのは、役・方向（read か write）・幅・高さの 4 つが、既に出した矩形と全部同じ物だけ（照会は純粋なので、省き方は回数にだけ効く）。方向は必ずキーに入れる。旧 D を読む命令では、dst の READBACK と同じ大きさの HOSTDATA が出るが、判定は別（READBACK は常に staging、HOSTDATA は IFC か staging。提供者が片方だけ拒む事がある）なので、READBACK を出した事で HOSTDATA を省かない。転送の判定は面とその中の矩形の大きさで決まり、面の中の位置では変わらない（今の GeForce では、G/accel_surface.c の gf3_surface_check が位置で見るのは面に収まる事と欄の幅だけ、G/accel_transfer.c の transfer_ifc が見るのは形式・行幅・行数だけ）。出る形は、密な出力の dst が最大 2 通り（帯の全体と端数。gfx2_band_shape は高さを 1 まで縮めてから幅を縮めるので、縦の端数と横の端数は同じ命令に出ない）、等寸の src・mask は dst と同じ形、拡縮の src は標本の幅か高さが 1 画素違う位相の分と、端数の列・行の分。疎な出力の PUT は、区間が画素の中身で決まり列挙できないので、帯の 1 行（bw × 1）と最短の 1 画素の 2 通りを出す。
- 80B の READBACK（下の「READBACK」）は、役が src だけで、bh を 1 に固定した同じ格子（標本の矩形は断片そのもの）。

照会に出た（役・方向・幅・高さ）の集合と、実行の GET と密な PUT の（役・方向・幅・高さ）の集合は一致する。帯の 1 行に割った形や、先頭の断片だけの形を照会に使わない。

**辺の照会の所（1 つ）。** 帯の形の決定と全辺の発行前の判定は、gfx2_plan_band（H/plan_actual.c）の 1 か所で行う。呼ぶのは 2 つの planner だけで、1 命令に 1 回。gfx2_extended は gfx2_plan_ext が、自分で帯の候補（plan.route が ROUTE_BAND）にした命令に呼ぶ（段 C-3 から。§2.2 の MASKED_ROP の⑤の順）。80B は gfx2_plan_actual が呼び、呼ぶ命令は段で決まる: 段 C-3 では 80B からは呼ばない。段 F-1a から 80B の READBACK（元が S・V・DRAW のどれでも帯で読む。経路は ROUTE_SW・ROUTE_HW・ROUTE_SYNC のまま）、段 F-1b から ROUTE_BAND の候補の全部。段 F-1b より前の 80B の ROUTE_BAND は、今の gfx2_packed_check が選んだ packed の INDEX8 の DRAW 宛の FILL・MONO・COPY だけで、gfx2_plan_band に渡さず、今の分岐のまま gfx2_check_actual は how=SW、submit は run_packed で実行する（今の H/plan_actual.c の gfx2_plan_route の packed の枝と H/submit.c の run_packed。C-3 で未結線の EDGE_ROWS に当てて NOSYS にしない）。これは 80B の入口（gfx2_plan_actual）だけの扱いで、同じ内包 op を載せた全幅の mask の gfx2_extended は gfx2_plan_ext から gfx2_plan_band に渡り、C-3 では EDGE_ROWS の NOSYS、F-1a から rows の辺で実行される（§2.2 の MASKED_ROP の⑤）。F-1b が gfx2_packed_check と run_packed を外す時に、この命令を帯の候補に載せ替える。80B の呼び方は、gfx2_plan_actual が ex を gfx2_ext_exec に包んで呼び、戻った plan と how を ex に写す（gfx2_check_actual と submit の走査 1 はどちらもこの中を通る）。gfx2_plan_route・gfx2_ext_2d・gfx2_submit・gfx2_run_sync は辺の照会を呼ばない。位置は面の解決と経路の候補が決まった後で、作業域の確保（gfx2_work_reserve）より前。中の順は次のとおり。

1. 役ごとの辺の種類を面から決めて plan.get[役]・plan.put に入れる。その命令が読まない・書かない役は EDGE_NONE、CPU から見える面は EDGE_CPU、DRAW は EDGE_ROWS、CPU から見えない V は write が EDGE_IFC・read が EDGE_PCI（V の辺である事の印で、IFC か PCI かの実際の選択は断片ごとに提供者が行う）。80B の READBACK の元（通常面）だけは、見えるかどうかに依らず、先に V の辺（EDGE_PCI）として置く。
2. gfx2_band_shape で bw・bh と tile_bytes を決める（段 F-1a から）。
3. 上の「断片の列挙」の格子を回し、EDGE_NONE でない辺の矩形ごとに gfx2_transfer_check を呼ぶ。負が返ったらそこで止める。
4. 戻り: 全部 0 なら経路はそのままで 0。NOSYS なら plan.route を ROUTE_NONE・how を NOSUPPORT にして NOSYS を返す（gfx2_plan_ext はそのまま NOSYS、gfx2_plan_actual は今の経路なしと同じ 0/how=NOSUPPORT にして返し、gfx2_check_actual は 0/how=0、走査 1 は束を NOSYS にする）。NOSPC とその他の負はその rc を返す（gfx2_check_actual も走査 1 も gfx2_extended も同じ rc）。80B の READBACK だけは、NOSYS で元の面が CPU から見える時、辺を EDGE_CPU に替えて ROUTE_SW・how=SW で 0 を返す（上の経路の表の READBACK の行。提供者に出し直さない。NOSPC とその他の負は見える面でもその rc）。

段の割り付け: 段 C-3 は gfx2_plan_band を 1 と 3 だけの形で置く（帯の形はまだ無いので、3 は使う辺ごとに、その役の切り詰めた矩形で 1 回）。C-3 の gfx2_transfer_check は D・V の辺に NOSYS を返すので、C-3 の帯の候補（DRAW を含む gfx2_extended と、見えない V を含み HW にならなかった gfx2_extended。mask が全幅でも同じ）は全部ここで ROUTE_NONE になり、gfx2_extended は発行前 NOSYS。未結線の辺を拒む所はここだけ。段 F-1a が 2 と格子を入れ、gfx2_transfer_check の D・V の判定を結線する。80B の READBACK（F-1a）と DRAW 宛の SW（F-1b）は、gfx2_plan_actual の同じ呼出しを通る。C-3 と F-1a の間、今の packed の INDEX8 の DRAW 宛の 80B の 3 命令は gfx2_plan_band を通らない。

SW の演算は、帯の時も面全体の時も同じ関数（H の sw_*.c と H/masked_rop.c・H/composite.c）で、座標は面の座標のまま。帯の view は base が帯、ox・oy がその帯の先頭の面座標で、画素の番地は view の原点を引いて求める（sw_*.c の番地の式を 1 つの inline に揃える）。書いた範囲の返し方は 2 通り。ex.runs が NULL の時は今のとおり外接の touched を返す（可視の通常面。gfx2_cpu_end に渡す今の形）。ex.runs が非 NULL の時は、書く連続区間（1 行の中の [x0,x1)）ごとに runs->put を呼び、負が返ったらそこで止めてその rc を返す。

gfx2_run_sync は上の「断片の列挙」の格子を回し、断片ごとに、依存する役の GET（役ごとに gfx2_band_rect の矩形で gfx2_transfer_rows の read を 1 回。多行の矩形もそのまま 1 回で読む）→ 演算 → PUT の順で進む。密な出力は runs を NULL にして断片の全体を計算し、断片の矩形 1 つを gfx2_transfer_rows の write で出してから changed->rect にその矩形を渡す。疎な出力は runs->put の中で、区間 1 つを gfx2_transfer_rows の write で出し、成功した区間だけ changed->rect に渡す。通知は PUT の成功の後で、区間ごと。途中の GET・PUT が失敗した時は、成功済みの区間は通知済み、失敗した区間は通知せず、上の「gfx2_extended の実行の順」のとおり LOST にして IO を返す（辺が返した rc の種類に依らない。STALE だけはそのまま）。changed は、DRAW 宛なら binding と gfx2_dirty_mark、通常面宛なら外接矩形を広げる関数で、呼出し側が終わりに gfx2_cpu_end へ今の形で渡す。

**READBACK。** 各行の横断片 (x,y,w) ごとに rect=(元sx+x,元sy+y,w,1)、kernel pitch=w×転送cpp と同容量の帯を gfx2_transfer_rows に渡す。既存の GF/SW の hook には下の edge_exec が作る私有 exec を渡す。op は番号が READBACK で、sx/sy/sw/sh がこの rect、pitch が kernel pitch、data は 0。cpu・cpu_pitch は帯とその pitch、clip は rect（G/gf_v2_ops.c の readback、H/sw_readback.c の gfx2_sw_readback）。native rows は同じ rect・帯・kernel pitch を受ける。元の op の pitch は出力範囲の検証と行送りに使う。成功した有効区間だけ、元の op の data + y×元の pitch + x×転送cpp へ帯から写す。書込み先は走査 1 が範囲を確かめ済みなので、今の run_one と同じ直書きで、copy_to_caller は挟まない（WM の呼出しに APP 帯の番地の検査が掛からない。§5 の B/C の行）。段の割り付けは、S（CPU から見える面）の辺が段 C、V（提供者の readback）と D（native rows）の辺が段 F-1a。段 C・F-1a の前の READBACK は今の run_one・run_draw の経路のまま。S の辺（段 C-3）の帯の量は、gfx2_plan_actual が gfx2_plan_route の後に、ROUTE_SW の READBACK の plan へ入れる: 横の断片の幅 bw は元の幅 sw から始めて、bw × 転送cpp が 16383 B を超える間の切捨ての半分（F-1a の gfx2_band_shape の bh=1 と同じ値）、plan.tile_w = bw、plan.tile_h = 1、plan.tile_bytes[0] = bw × 転送cpp。走査 1 は今の gfx2_need_add でこの量を束の最大に積み、走査 1 の後の束の一括の確保（C-1 が gfx2_submit に結んだ gfx2_work_reserve）が帯を取る。走査 2 の READBACK の枝は work の tile[0] を使い、x を bw ずつ進める。CPU の辺は発行前の照会を持たない。gfx2_check_actual は量を計算するだけで確保しない。段 F-1a は、この量の計算を gfx2_plan_band の中の gfx2_band_shape に移し（値は同じ）、S・V・D の READBACK を上の「断片の列挙」の格子に載せる: 役は src だけ、bh は 1 に固定（出力の pitch が帯の pitch と違うので 1 行ずつ写す）、bw は元の幅から始めて行が 16383 B を超える間の切捨ての半分。V の辺の発行前の照会は、同じ矩形（bw × 1 と右端の端数 × 1）の私有 exec を出す。合成の GET（多行の標本の矩形）とは格子の bh が違うだけで、照会と実行が同じ矩形を使う事は同じ。HOSTDATA（80B の PUT）は帯を挟まず、今のとおり提供者と SW が cpu を直に読む。

帯の hook に渡す私有 exec は、H/transfer_rows.c の static の関数 1 つが作る。発行前の照会（gfx2_transfer_check）と実行（gfx2_transfer_rows）は、どちらもこの関数だけを通る。元の命令（STRETCH・COPY・拡張の内包 op など）の番号・flags・rop・鍵・色・clip の欄は引き継がず、op と exec を 0 から作って、転送に要る欄だけを入れる。番号は READBACK か HOSTDATA で、提供者の判定と hook は転送の命令として読む。
```c
/* H/transfer_rows.c。照会と実行が共用する唯一の生成箇所。role は 0=src, 1=aux, 2=dst。 */
static void edge_exec(const struct gfx2_ext_exec *r, unsigned role, unsigned write,
                      const struct gfx2_rect *rect, u8 *buf, u32 pitch,
                      GFX2_Op *op, struct gfx2_exec *part)
{
    struct gfx2_surf *s = role == 0 ? r->ex.src : role == 1 ? r->aux : r->ex.dst;   /* その辺で解決した実面 */
    const struct gfx2_view *v = role == 0 ? &r->ex.sv : role == 1 ? &r->av : &r->ex.dv;
    kmemset(op, 0, sizeof(*op)); kmemset(part, 0, sizeof(*part));
    op->op = write ? GFX2_OP_HOSTDATA : GFX2_OP_READBACK;    /* flags は 0（鍵・CLIP・FILTER・PAT 無し） */
    op->rop = GFX2_ROP_SRCCOPY;
    op->pitch = pitch;                                       /* 帯の pitch。data は 0 のまま */
    if (write) {                                             /* 帯 → 面。src・sv は空 */
        op->dst = s->sid; op->dx = rect->x; op->dy = rect->y; op->dw = rect->w; op->dh = rect->h;
        part->dst = s; part->dv = *v;
    } else {                                                 /* 面 → 帯。dst・dv は空 */
        op->src = s->sid; op->sx = rect->x; op->sy = rect->y; op->sw = rect->w; op->sh = rect->h;
        part->src = s; part->sv = *v;
    }
    part->op = op; part->clip = *rect;
    part->cpu = buf; part->cpu_pitch = pitch;                /* 照会の時の buf は NULL（帯は照会の後に確保する） */
    part->planemask = full;                                  /* その面の格納幅の全幅。部分 mask を載せない */
    part->caller = r->ex.caller; part->pal = r->ex.pal; part->colors = r->ex.colors;
    /* pat・runs は NULL、plan・how は 0 */
}
```
照会と実行で違うのは cpu（照会は NULL、実行は帯）だけで、番号・矩形・pitch・面・view・clip は同じ。提供者の判定（HOSTDATA・READBACK の枝）は cpu を読まない（今の G/gf_v2_ops.c の check_shape が cpu を見るのは MONO だけ）。gfx2_transfer_check は、辺の種類（read は plan.get[役]、write は plan.put）で分ける。EDGE_NONE（その役を転送しない）は 0 で、gfx2_plan_band はこの辺を呼ばない。EDGE_CPU は 0。EDGE_ROWS は、段 C-3 では NOSYS（未結線）、段 F-1a から 0。V の辺（EDGE_IFC・EDGE_PCI）は、段 C-3 では NOSYS（未結線）、段 F-1a からこの exec を gfx2_check_exec に出し、how が HW なら 0、NOSUPPORT と SW（提供者が転送を受けない）は NOSYS、負はその rc（staging の不足の NOSPC を含む）を返す。edge_exec・gfx2_transfer_check・gfx2_transfer_rows は段 C-3 が H/transfer_rows.c に置き（宣言は H/gfx2_sw.h）、C-3 の gfx2_transfer_rows は S の辺だけを実行する。gfx2_transfer_rows は同じ exec を、S の辺は gfx2_sw_readback・gfx2_sw_hostdata、V の辺は提供者の readback・emit、D の辺は矩形・帯・pitch だけを native の rows に渡す。80B の READBACK を帯に載せる時も、元の op を写さずにこの関数で作る。

GX の帯は SDK 私有の次の型を受ける。面は公開記述と GX のハンドルで解決し、別 sid の backing の非交差を公開情報で証明できなければ依存元を全退避する。
```c
struct gx_band { GXSurface *src, *aux, *dst; GFX2_SurfaceDesc desc[3]; const GFX2_Op *op;
    const GFX2_ExtHeader *ext; GXRect sr, dr, mr, clip, band; int x2, y2;
    const unsigned char *input; unsigned char *output; W pitch; const W *palette; W colors; };
int gx_run_band(GX *g, const struct gx_band *b); /* SDK 内部（新設 U/band.c）。op または ext、線端は元座標 */
```

1. submit は両出力の書込み先を確認する。done と fence の戻りは下の表。入口判定は [境目の表 v4](GFX_LIB2_SHARED.md) の S-R-1・S-C-1。束の op は今の gfx2_submit の 1 回の写しを使う。入力行と柄は入口で範囲を 1 回確かめ、実行の時に USER から直に読む。呼出しの間アプリは走らないので値は変わらない。束内の SET_PATTERN は実行の順に kernel の柄の状態へ写し、後続の命令はその時点の状態を使う。専有4面 HOSTDATA は clip 外も含む各有効入力 byte が0..15かを発行前に直に読んで調べ、16以上なら全束 INVAL。padding は対象外。この検査は gfx2_plan_actual の中（HOSTDATA・DRAW 宛・binding の display_fmt が 0 の枝。今の check_one の文をそのまま移す）で、gfx2_check_actual と submit の走査 1 の両方に効く。READBACK は出力範囲を検証する。その出力範囲が同じ束の後続の命令の入力の範囲と重なっても、今のコードのとおり拒まない（重なりの検査は足さない）。入力は実行の時に直に読むので、後続の命令は READBACK が書いた値を読む（既存の fixture tests/support/fixtures/gfx2/gfx2_submit.c の試験 10 が固定している今の動き）。この時だけ、走査1 が確かめた後の専有4面の HOSTDATA の入力に 16 以上の番号が入り得る。走査2 は確かめ直さず、rows は番号の下位 4 bit を書く（詳細1 §2.2 の rows の行と同じ規則。検査は rows の前の 1 回だけ）。SRCKEY の比較は、今の HOSTDATA と同じく転送元の値のままで行い、下位 4 bit にしてから比べない（詳細1 §2.2）。束は成功で、INVAL にも LOST にもならない。全件の文法、権限、面状態、範囲、適合と scratch の確保を発行前に済ませる。後ろの拒否でも先頭を書かない。元画素自体の退避は**その命令の直前**、prefix の書込みを反映した時点で行う。
   DRAW を含む HOSTDATA・READBACK の行幅・clip の位置・鍵は、転送の画素の大きさで数える。専有4面（binding の display_fmt が 0）は 1 番号 1 B、packed は binding の screen.transfer_fmt の cpp（INDEX8 は 1、565 は 2、XRGB は 4）。行幅は dw（sw）× cpp、clip で進める入力の位置は (r.x − dx) × cpp、SRCKEY は cpp バイトの生の値（gfx2_px_read）で比べ、鍵で切った区間の入力の開始も start × cpp（今の run_draw は data + start）。今の check_one と run_draw は DRAW を一律 1 B で数えていて、565・XRGB の DRAW では範囲の確かめが行の半分・4 分の 1 で、clip で切れた時の位置と鍵がずれる。段 B で直す（末尾の「既存の直し」）。
2. gfx2_check_actual と submit の入口は [境目の表 v4](GFX_LIB2_SHARED.md) の S-R-1。gfx2_check_actual は割当、kick、wait、dirty 変更をしない。柄は書かない（上の gfx2_plan_actual の境界。段 B の後は static の柄にも触れない）。負 rc の時は how を書かない。専有面は詳細1/2 の check_native、通常面は backend check→見える backing の HAL SW。照会の後に世代が変われば、次の submit の入口が STALE を返す。 gfx2_check_actual は束先頭相当。4面 HOSTDATA は有効 byte を読んで番号を検査し、写しを持たない。PAT 使用 op は未設定 INVAL、正当な単独 SET_PATTERN は入力8/256Bの読出し範囲を調べ 0/how=SW（保持なし）。束内の PAT だけが直前の SET_PATTERN の柄を使う。READBACK は元形式から有効幅を計算し、各出力行末の桁あふれ・pitch・書込み権限を検査、転送は0。 DSTKEY の 3 つの写しに対する HW の答えは見込みで、実行時に VRAM の作業面が取れなければ CPU で描く。
3. 名前の違う sid も同じ backing を指し得る（raw の DISPLAY と CLIENT の alias が同じ VRAM を指す SHADOW の構成、scan の V とその alias）。重複は面のポインタでなく backing で調べる。backing の識別は (空間, 先頭) の組で、VRAM の面は (adapter の VRAM, gpu_off)、kva だけを持つ面（SYSMEM と alias）は (CPU, kva の番地)、GART の面と S の DRAW は面ごとに別の空間（ほかの面と重ならない）、V の DRAW は backing の V の組。同じ空間の時に、各行の先頭 + pitch・byte の範囲で交差を調べる。等形式・同 pitch の平行移動は同じ物理空間の clip 後の byte 開始差 Δ=(dst.base+dy*pitch+dx*cpp)−(src.base+sy*pitch+sx*cpp) を広い整数で求める。全行・各対応画素で一定なら、交差かつ Δ>0 は高番地の行・横帯から、それ以外は低番地から読む（plan.descending）。各帯は PUT 前に退避し、局所 y や sid で順を選ばない。拡縮、変換、複数入力の合成、単一移動で表せない交差は全交差の依存元と mask を最初の宛先書込み前に退避（plan.save_bytes。保存する時点は手順1 のとおりその命令の直前）。拡縮はフィルタの隣接標本まで含む。必要サイズは広い整数で算出し、確保不能は事前 NOSPC。
   可視の通常面（ROUTE_SW）の退避と向きの実行は run_one が持ち、段 C-1 で入れる。plan.save_bytes が非 0 の役は、gfx2_cpu_begin の後・SW の関数を呼ぶ前に、依存元の矩形（src は元の矩形にフィルタの隣接標本を足した範囲、mask は mask の矩形）を work の saved[役] へ行ごとに写し、ex の sv（code 2 の mask は av）を「base が saved[役]、ox・oy がその矩形の先頭、pitch が幅×cpp」の view に差し替えてから呼ぶ。SW の関数は view の原点を引いて読むだけで、退避かどうかを知らない。同形式・同 pitch の平行移動（素・ROP・鍵の COPY）は退避せず、plan.descending の向きで読む（今の H/sw_copy.c・H/sw_ckey.c の「同じ面のポインタで dy > sy なら逆順」を plan.descending に替える。別の sid が同じ backing を指す時も同じ向きになる）。横の分割も同じ段: sw_*.c のうち行の作業に gfx2_sw_rowbuf を使う物（sw_copy・sw_rop・sw_rop4・sw_ckey・sw_alpha・sw_line の、同期の view と変換の行）は、行幅×cpp が GFX2_SW_ROW_BYTES を超えると INVAL か上限で打ち切る今の枝を、GFX2_SW_ROW_BYTES / cpp 画素ごとの横の区間に分けて同じ行を処理する loop に替える（区間の順は descending に従う）。
4. HAL の同期実行または GX の T は、前の依存 fence を待ち、GET→整数演算→各行の実書込み区間だけ PUT。例外として、透明 MONO の RAM の DRAW 宛 (rows) は帯ごとに背景を読み、合成して帯を 1 回書く (dirty は字の実画素の区間だけ)。COMPOSITE の定色 Src・mask 無しは旧 D に依存せず GET は不要。同幅の全行を埋める密な出力は予約帯に収まる連続行を一つの矩形 PUT とし、計画と終端で同じ断片を使う。4面は番号 rows、packed は実 DRAW の rows。raw 拡張gfx2_extendedにも同じ転送手段を内部で用意する。読めない／書けない辺を成功扱いしない。 新設の終端 gfx2_transfer_rows は、S と CPU から見える面＝同期 CPU access（EDGE_CPU。段 C）、D＝native rows（EDGE_ROWS。段 F-1a）、CPU から見えない V＝提供者の HOSTDATA の emit と readback を完了まで（EDGE_IFC・EDGE_PCI。段 F-1a）。SDK は raw submit/wait または lock/unlock、HAL は解決済み面の同じ低層 emit/wait を呼ぶ。辺の preflight で不適合なら NOSYS、再び planner/T を呼ばない。段 C の間、D・V の辺は事前 NOSYS で、対象は gfx2_extended の拡張だけ。今 main で通っている 80B の経路（通常面の HW と SW、DRAW の native・gfx2_packed_sw・rows の HOSTDATA/READBACK、V の readback）は段 C で変えない。例外は 1 つで、通常面の SW の READBACK（CPU から見える面の読み）は、段 C-3 で S の辺の帯を通る（上の「READBACK」。経路の選び方と how と戻りは変えない。出力は行ごとの断片で写す）。
   発行前の判定は辺ごとに 1 回で、出す矩形は上の「断片の列挙」のとおり（実行と同じ格子、同じ gfx2_band_rect の矩形、同じ私有 exec）。V への PUT は、計画した各断片の形（密な出力は帯の全体と、縦か横のどちらかの端数の最大 2 通り、疎な出力は帯の 1 行と最短の 1 画素の 2 通り）を私有 exec の HOSTDATA として backend の check に出す。V の GET は、各役の断片ごとの標本の矩形（多行を含む。80B の READBACK は bw × 1 と端数 × 1）を私有 exec の READBACK として出す。実行が読む矩形と違う形（帯の 1 行に割った形）では照会しない。提供者の判定が全断片で 0 なら、その辺は成立（PUT は断片ごとに提供者が IFC か PCI の staging を選ぶ。sys/dev/video/geforce/accel_transfer.c（transfer_ifc） の条件（IFC の形式がある、行が最小の行幅以上、行数が上限以下、行が scratch に収まる、rows ≤ (16384−1)/rowbytes）を満たす断片が IFC、満たさない断片は PCI M2MF で staging_live 必須。HAL の断片は 16383 B 以下なので総量の条件は常に満たし、PCI に回るのは 1 画素などの短い行（4 B 未満）・IFC の形式が無い形式（INDEX8。G/accel_surface.c の formats の ifc が 0 で、IFC を持つのは RGB565 と 32bpp）・行数の上限を超える断片・scratch に収まらない長い行（7168 B を超える行）。transfer_ifc が真で、面が sys/dev/video/geforce/accel_ifc.c（gf3_ifc） の IFC・2D の条件を外す時は PCI に回さず拒否で、判定は NOSYS、実行は発行 0 の同じ戻り。判定と実行の分け方は §2.4 の gf3_transfer_check の 1 つ）。NOSYS は不適合（経路なし）、必要な PCI staging の不足は NOSPC。GF の側のこの判定は段 D-b が gf_v2_plan に足す（§2.4）。GF check は 0/HW を成功、0/NOSUPPORT を NOSYS に写し、HAL はこの NOSYS だけで可視 SW を調べる。全経路なしはgfx2_check_actualが 0/how=0、実行が発行前 NOSYS。gf_v2_plan は適合だけを判定し、装置の故障を調べない。既知の故障（LOST）は gfx2_check_actual・gfx2_extended の入口が [境目の表 v4](GFX_LIB2_SHARED.md) の S-R-1 の順で IO を返す。submit の入口は今の sys/hal/gfx/v2/submit.c のまま足さない（S-R-1。旧世代は STALE、現世代の LOST の空束は done=0 と最新の発行済み f で 0、発行に進んだ束は手順6の故障の経路）。新しい故障は既存の発行の経路（各 accel_* の発行列が呼ぶ gf2_fault_check）と fence の待ちが検出し、§2.3 手順6で処理する。gfx2_check_actual は判定を返して終わる。raw359 は同じ判定で全辺を確かめてから（gfx2_plan_ext の中の gfx2_plan_band の 1 回。上の「辺の照会の所」）作業域を確保し、GX は必要な各辺をgfx2_check_actualで照会する。負 rc なら両者とも確保を返して終了。準備時に判明した不足は全発行より前に返す。run か待ちが失敗した時は adapter が LOST になり（gfx2_adapter_lost）、確保した口は帯を gfx2_work_free で返す。LOST の間の解放の扱いは既存の経路（sys/hal/gfx/v2/surface.c の gfx2_surface_free）のままにし、拡張のための隔離の状態を足さない。
5. DRAW の書込み集合を発行前に用意。SW・native は成功時の通知を採用、HW は dense が既知の場合に矩形、原則として疎な DRAW は省略位置が事前に確定できる時だけ HW。先行書込みを待たずに古い鍵値を測って通知しない。未知の途中書込みは IO、DRAW の扱いは段0 C、窓 COPY は [境目の表 v4](GFX_LIB2_SHARED.md) の S-C-2。 密な出力（plan.dense）は、鍵なし・透明の mono と透明の柄なしの FILL・COPY・STRETCH・不透明 MONO・HOSTDATA（鍵なし）と、COMPOSITE のうち mask 無しで rule が Src か Clear の物（旧 D に依らず、切り詰めた矩形の全画素を書く）。ALPHA とほかの COMPOSITE は疎。V の DRAW 宛の HW（§2.4）は原則この密な出力だけで、発行（fence の commit）が成功した時に切り詰めた矩形を gfx2_dirty_mark に渡す。例外として DSTKEY の COPY は走査 1 の CPU の計画を残し、実行時に裏の面を使う 3 つの写しを試す。成功時は鍵で全画素を飛ばしても切り詰めた矩形全体を汚れにする。次の present では DISPLAY の別名に直接書いた部分も裏の値に戻る。 Trident の疎な D の候補の条件（先行依存 fence 完了後・最初の設定前に、退避した変換前 S と旧 D の鍵述語、または設定済みの mono の位相から書く連続区間を作れる場合に限る。完了後の差分を使わない）は段 E の物で、段 E は持越し（§4）。
6. HW の発行と失敗は今の sys/hal/gfx/v2/submit.c（run_one）のままにする。emit が INVAL か NOSYS を返したら予約を放棄し、副作用前の拒否とする。それ以外の失敗は gfx2_fence_commit_fail が f を失敗にし、adapter は LOST になる。submit は IO を返し、後続を発行しない。走査 2 の戻りは 4 つに揃える: 0、副作用前の拒否（HW の emit の INVAL・NOSYS。そのまま返す）、STALE（依存の待ちが、既に失敗の区間に入っている f に当たった。adapter は変わらず、今の gfx2_cpu_begin の戻りのまま）、それ以外の負（emit・fence の発行・同期辺・native・rows・SW の途中の故障と、待ちの中で検出した新しい故障。今の経路が adapter を LOST にし、submit は元の rc の種類に依らず IO を返す）。IO に写す所は gfx2_submit の走査 2 の loop の出口の 1 か所。束末の kick が故障した時は、rc が NOSYS/INVAL でも IO を返し、kick の時点の a->fence.issued（この束で最後に commit した f）を gfx2_fence_commit_fail に渡して失敗として記録し LOST にする。以後の口は IO か STALE を返す。故障の種類や位置で戻りを分けない。対象の開始位置と kick 済みを低層から返す出力は足さず、GfxBackendV2 の emit・fence_emit・kick の署名を変えない。fence の公開の戻りは [境目の表 v4](GFX_LIB2_SHARED.md) の S-F-1〜S-F-5。DIRECT は [境目の表 v4](GFX_LIB2_SHARED.md) の S-I-6（gfx2_plan_surface で走査面への raw を発行前に BUSY とする）、動画の待ちは S-I-2・S-I-3 を使う。同期辺の前の待ちは次の所で行う。通常面の CPU の辺は今の gfx2_cpu_begin（run_one。旧束の依存も同じ待ちに入る）。S の DRAW は HW が触らないので待つ物が無く、今のとおり rows を直に呼ぶ。V の DRAW（段 D-c から）は、rows と present の呼出しの前の gfx2_draw_wait（§2.4。backing の gfx2_surf_quiesce）。帯の V の辺（段 F-1a）は gfx2_transfer_rows の中の gfx2_cpu_begin・gfx2_cpu_end。未 kick の命令は提供者の fence_wait が送り出す（sys/dev/video/geforce/gf_v2_fence.c の gf_v2_fence_wait）。同期辺の途中 IO は後続の発行を止める。
7. READBACK の同期転送が失敗した時は、今の run_one のとおり IO を返して adapter を LOST にする（gfx2_adapter_lost）。公開 f が 0 でも同じ。G/gf_v2_ops.c の readback → G/accel_transfer.c の download → G/accel_m2mf.c の内部 wait の失敗を呼出し元まで戻す。完了した帯だけを copyout する。停止の確認ごとに backing・staging・AS を分けて持つ状態は足さない。この受入は main の gfx2_fault_submit（今の run_one の経路）が持ち、帯経由に載せ替える段 F-1a が同じ fixture を回す。
8. GX の queue は64命令・入力8192B。put/mono は戻る前に有効 byte を所有領域へ写す。満杯なら順に flush、幅超過は横分割して mono の開始 bit を詰め直す。GET、CPU access、free、色変更、mode、park、COMMIT、present、close、同期拡張が同期点。同期点は flush の後、保存した最新の f を 1 回 fence_wait する。成功したら保存 f を 0 にし、失敗はその rc を返す。待ちの前後で登録・世代を照合し直さない。失効は kernel の各口が入口で STALE を返す。保存 f と再送可否は [境目の表 v4](GFX_LIB2_SHARED.md) の S-Q-1・S-Q-2・S-F-3。raw 柄束は分割しない。
   今の U/queue.c（L0）は、registration（gx_live と adapter_gen の KAPI）を flush・待ち・照会・enqueue の度に呼び、STALE の後と IO の後に fence_query を呼ぶ。段 F-2 が gx_flush_prior・gx_wait_prior・gx_enqueue の中をこの手順の形に替える: 呼び手の照合は gx_live の 1 回（S-Q-2。adapter_gen の KAPI は呼ばず、引数の a・ag が GX の値と違えば STALE）、fence_query の 2 か所を外す。2 つの口の署名（S-Q-1）は変えず、借用 GX・MPEG・raster・canvas の呼び手は同じ変更で新しい規則になる（別の段に分けない）。
GXRect の元座標/clip/線端を広い符号付き整数で検証し、raw 化する各座標は −32768..32767、各寸法は0..65535かつ op 別の正寸法条件内。外れる値を cast して送らない。正当な広い幾何はキューの先行命令を flush/wait 後、元の値のまま T、無効な元範囲・入力長は INVAL。帯の終端転送に raw 表現可能な面内矩形が作れず同期 CPU/rows もなければ発行前 NOSYS。 面の中に切った矩形が raw 化できる根拠は面の寸法の上限で、今の提供者の caps の max_w・max_h（最大は GeForce の 4096。H/surface.c の gfx2_surf_new が作成の時に確かめる）と mode の寸法では、面の中の座標は 32767 を超えない。SDK の gfx2_draw_create の 65535 までの確かめだけでは 32768 以上の座標を除けないので、T は GET・PUT の断片ごとに raw の範囲を確かめ、入らない断片があれば cast せず、最初の PUT の前に NOSYS を返す（今の提供者では起きない。受入は、面の記述の寸法を 40000 にした service 表の模型で見る）。
今の U/transfer.c の入口は gx_rect_valid を外れた幾何を INVAL で返す。段 F-3c が入口ごとに次の形にする。無効（寸法が 0 以下、元の矩形が元面の外、入力長の不足、広い整数でも表せない和）は今のとおり INVAL。

|入口（U/transfer.c）|raw の範囲を外れた正当な幾何の扱い|
|---|---|
|gfx2_draw_fill|塗りは位置に依らないので、広い整数で面に切ってから積む（T に回さない）。切った結果が空なら成功で何も積まない。|
|gfx2_draw_copy（blit の等寸）|dst の矩形を dst の面に切り、同じ量だけ src の矩形を進めてから積む（src は元面の中なので raw 化できる）。鍵はそのまま。空なら成功。|
|gfx2_draw_put（transfer の HOSTDATA）|dst の矩形を面に切り、入力の先頭を (切った x)×cpp + (切った y)×pitch だけ進めてから今の分割に渡す。空なら成功。|
|gfx2_draw_get（transfer の READBACK）|元の矩形が面の外なら INVAL（広い幾何は無い）。|
|gfx2_draw_line・gfx2_draw_stretch・gfx2_draw_alpha・gfx2_draw_mono|結果が元の幾何（誤差列、倍率と位相、bit の原点）に依るので切らない。gx_sync の後、struct gx_band に元の値のまま入れて gx_run_band（T）。T の中の GET・PUT は面の中の矩形だけ。|

queue の命令が NOSYS で T に回る口は int gx_op_fallback(GX *g, const GFX2_Op *op)（U/gx_internal.h に宣言、実体は U/fallback.c）の 1 つで、U/queue.c の単発の手順（下の表）が how=0 の時にだけ呼ぶ。段 F-2 は U/fallback.c に NOSYS を返すだけの実体を置き、段 F-3b が T に替える。T は 80B の op から struct gx_band を組む: 面のハンドルは op の sid を所有 GX とその借用 GX の面の一覧と screen から引く（新設の gx_surface_by_sid）、幾何は op の欄、入力は queue の所有領域、色表はその時点の gx_palette_read（色の変更は先に queue を flush するので、積んだ時の表と同じ）。
帯の引数は (元 op/広い幾何, 面内 clip, 今回の行・x区間, 元データ/pitch, 色表)。STRETCH/ALPHA の i=x−元dx、j=y−元dy、LINE は元始点の誤差列を走査し区間内だけ出力、MONO は元 bit i で読んで転送帯へ詰め直す。帯幅を倍率の分母に使わない。 GX の帯は HAL と同じ共通の断片の規則（上の「帯と区間」の 2 つの関数と①〜④。全位相の最大で確保し、断片ごとの標本の矩形で GET・PUT する）で、上限だけ queue の入力と同じ 8192 B。GET・PUT は今の U/transfer.c の transfer の断片の規則（1 断片は 8192 B 以下、pitch が行幅と同じ時だけ複数行）をそのまま通る。帯と退避の領域は malloc で、最初の PUT の前に全部取り、取れなければ取った分を逆順に返して NOSPC。T は最初の PUT の前に、使う GET・PUT の断片の形（HAL と同じ「断片の列挙」。GET は役ごとの標本の矩形で多行を含む、密な PUT は断片の矩形、疎な PUT は帯の 1 行と 1 画素。形の違う物を 1 回ずつ）を gfx2_check_actual で照会し、how=0 があれば発行前 NOSYS、負ならその rc。GX は G（GART の面）を作らない（U/surface.c の gfx2_draw_create は REUSE が VRAM、CPU が SYSMEM）ので、T が扱う面は S・V・借用の DRAW で、本人の G を GX に渡す口は足さない。REUSE の面の作成の時の照会（今は 1 画素の PUT と GET）は、帯の 1 行（min(面の幅, 8192 / cpp) × 1）の PUT と GET を足した 4 通りにし、どれかが how=0 なら今のとおり S に落とす（片方向だけ可能な V を再利用面に選ばない。詳細2 §2.3）。

submit の戻りは次の表のとおり。fence の出力は、入口の拒否の行を除くどの行でも「その adapter の最新の発行済み f」（今の gfx2_submit の k_fence。HW の発行が一度も無ければ 0）で、done は実行を終えた件数。GX は非零の fence を保存し、次の同期点で 1 回待つ。

|束の結果|rc|done|adapter|返した f の wait・query|
|---|---|---|---|---|
|入口の拒否。done・fence の書込み先の不正（INVAL）、adapter の番号の不正（INVAL）、未 ACTIVE（NOSYS）、旧世代（STALE）、n の過大・ops の範囲の不正（INVAL）、呼び手の取得の失敗（INVAL）。この順は本体の順で、照合する所は HAL の直呼びと WM の表の欄16。USER の呼出しでは、done・fence の書込み先と ops の範囲は既存の生成 wrapper が先に確かめ、外れていれば呼び手を kill する（今の動き。段0 A）。op の中の data の範囲は wrapper の後の走査1 の INVAL。|左のとおり|書かない|不変|出力は無い。GX は呼ぶ前に done と fence を 0 にしている（実装済みの userland/lib/gfx/v2/queue.c（gx_flush_prior））。|
|走査1の拒否（文法・owner・面の世代・範囲・経路なし・確保・backend の判定の負）。束の前に発行済みの f があっても同じ。|INVAL/BUSY/STALE/NOSYS/NOSPC/IO|0|不変|f は前の束の物。wait は完了を待って 0。|
|先頭 k 件の成功の後、次の emit が副作用前の NOSYS/INVAL。束末の kick は成功。|NOSYS/INVAL|k|不変|wait は 0。|
|同じ束で、束末の kick が故障。|IO（kick の故障を優先する）|k|LOST。最新の発行済み f までを失敗として記録。|返す f は最新の発行済み f。完了済みの f は 0、未完の f は STALE。query の failed_upto はその f。|
|途中の emit・fence の発行の故障（副作用の後）。|IO|失敗の前までの件数|LOST。失敗した f（予約した番号。最新の発行済み f の次）までを失敗として記録（gfx2_fence_commit_fail）。|返す f は最新の発行済み f で、失敗した f ではない。完了済みの f は 0、未完の f は STALE。query の failed_upto は失敗した f。|
|途中の同期辺・native・rows・SW の故障、依存の待ちの中の新しい故障。|IO|失敗の前までの件数|LOST（gfx2_adapter_lost。失敗の区間は今のコードのとおり）。|返す f は最新の発行済み f。完了済みの f は 0、未完の f は STALE。|
|依存の待ちが、既に失敗の区間に入っている f に当たった（前の故障で内容を失った面）。|STALE|失敗の前までの件数|不変|返す f は最新の発行済み f。|
|全件成功。|0|n|不変|wait は完了を待って 0。|

wait(f) の規則は 1 つ。完了済みの f は adapter が LOST でも 0、失敗区間に入る f と LOST の時の未完の f は STALE（sys/hal/gfx/v2/fence.c（gfx2_fence_wait_k）、実装済み）。今のコードと違うのは 2 点で、どちらも段 D-a が H/submit.c に入れる。束末の kick の故障（今の gfx2_submit は rc が既に負の時に kick の故障を捨て、失敗区間も記録しない。末尾の「既存の直し」）と、走査 2 の故障の戻りを IO に揃える事（今は提供者の元の rc が出る）。

単発へ進める条件は [境目の表 v4](GFX_LIB2_SHARED.md) の S-F-3・S-Q-2。単発の SW・T の前に、保存 f を 1 回待つ。以下は GX が生成した独立命令に適用する。束の submit が NOSYS を返したら、done の件数だけ進めた先頭の 1 件を単発の手順に掛け、その後の残りをまた束で submit する。done が 0（走査 1 の拒否で 1 件も実行していない）でも k（先頭 k 件の後の副作用前の拒否）でも同じ手順で、done の値で分けない。今の L0 の 2 つの打ち切り（done=0 で f が非零なら NOSYS のまま終わる、done>0 で f が非零なら保存 f を消す）は段 F-2 で外す（HAL の f は前の束の物でも非零なので、この 2 つは prefix の有無を表さない）。

単発の手順の順と回数は 1 件につき、保存 f の待ち 1 回 → gfx2_check_actual を 1 回 → 下の表。

|単発照会・実行の結果|GX の次動作|
|---|---|
|gfx2_check_actual が0/how=0|未発行。T 一度、成功時だけ次へ。|
|gfx2_check_actual が0/HOW_SW|HAL SW へ単発 submit。成功時の T は0回。|
|gfx2_check_actual が0/HOW_HW|HW へ単発 submit し、返った f を保存する（次の同期点か次の単発の前に待つ）。|
|上記の単発 submit が副作用前 NOSYS、done=0|保存 f（返った最新の f を含む）を 1 回待ってから T 一度。|
|gfx2_check_actual の負 rc、submit の INVAL/BUSY/NOSPC/IO/STALE、非零 f の失敗、prefix wait 失敗、T の失敗|rc を返し停止。queue の残りは捨てる。T の再入・次命令の発行は0。GX は自動で再 bind・再送をしない。STALE・IO の後の取り直しは [詳細8](GFX_LIB2_D8_DESIGN.md) §2.3 の mode・close の手順。|

GX の拡張（gfx2_draw_extended。段 F-3a、T は F-3d）は同期点で、flush と保存 f の待ちの後、常駐は WM の表の欄23 extended、USER は KAPI の gfx2_extended を 1 回呼ぶ（U/gx_internal.h の GX_CALL）。面は役ごとに次を確かめる（外れは INVAL、呼出し 0）: cmd の中の sid は全部 0、渡した面は生きていて同じ所有 GX の系統、code 1 は dst 必須・aux は NULL・src は内包 op が COPY の時だけ必須（他は NULL）、code 2 は dst 必須・src は src_kind=0 の時だけ・aux は mask_kind が 0 でない時だけ。SDK は cmd を私有の領域（92 B 以下）へ写して sid を埋める。gfx2_extended の戻りが NOSYS の時だけ T を 1 回（上の表の「未発行」と同じ扱い。gfx2_extended の NOSYS は発行前に限るので、T が済んだ区間を描き直す事は無い）、ほかの負はその rc を返して終わる。

### 2.4　x86 と PowerPC の適合境界

|実面|発行できる条件と完了の境界|
|---|---|
|PC-98 4面／PEGC／PowerMac of_fb|4面は詳細1の素塗り・同じ binding の COPY・MONO・転送だけ native SW。PEGC/of_fb は論理 DRAW の packed rows。MASKED_ROP と COMPOSITE は全て整数 SW。of_fb の CLUT 写像は確定側だけ。|
|Cirrus|詳細2の INDEX8 CLIENT の密な素塗り/同面 COPY だけ。mask 全幅なら同じ操作へ縮約可。部分 mask、LINE、成分 mask は SW。|
|Trident|旧 hook は INDEX8 CLIENT 同一 base/pitch に限る。新設の面指定経路は GE 初期化、feature、同 cpp・mode byte pitch、両 off の pitch 整除、off/pitch を足した終端座標、領域所有を純粋に検査する。SHADOW S は SW。初回の結線対象は INDEX8 V。565/XRGB は低層の能力として記録し同じ実面 fixture が成立する段まで SW。 今の main は DRAW も通常面も S で、この経路に渡る面が無い（段 E は持越し。§4）。|
|Trident の鍵・柄・線|単一点の鍵だけ候補。src一致を飛ばす／dst一致だけ通すのうち S≠D で識別できる3組を物理観測し、再現した向きだけ結線。範囲鍵、両鍵、全1に複製される鍵、観測前は SW。mono pattern は割当あり・宛先位相が面内原点と一致する時に upload→塗り→sync。LINE は実線の軸平行から結線、端点を除いた長さと逆向きを照合、斜線は全8象限でタイが一致するまで SW。部分 planemask は全て SW。 同じく段 E の物で、持越しの間は全部 SW。|
|GF 0221|詳細2の V/G 転送条件。素 FILL/COPY/MONO、柄ROP、STRETCH は実 reservation/gen/base/pitch/fmt/範囲を check/emit 共通 preflight（下の「GF の共通判定」の gf_v2_plan）で照合。MONO は対応形式で**元の dst 矩形全体を描いても clip と一致**する時 (透過も同じ)。ARGB8888 で透過かつ前景の α=0 は NOSYS。1 色の展開は、透過なら ROP3 0xcc で 0 の bit の背景を残し、不透明なら SRCCOPY。8・16 bit と XRGB8888 は色より上の使わない bit を 1 にする (実機の画面は未確認)。STRETCH は下の許可式を使う。重複 COPY の方向を保証できない場合は HAL SW、HOW_NOSUPPORT なら §2.3 末尾の表の条件で T。|
|GF の部分 mask|INDEX8/565 の V、単色 FILL または P 非依存・同形式 V COPY のみを評価。鍵・LINE・柄・32bpp は SW。実画素で登録済みの (fmt,op,ALU) 集合は新設 G/gf_v2_tables.c の表で、製品は空で始める。§5 の照合を通った組だけを静的に登録する。|
|GF の COMPOSITE|NV44 class の物理合成は hw=1。3D の予約は NOSYS のまま。2D の整数合成は S、直接読書可能な V/G、または同期帯で完了する。|
|GF の DRAW|v1 の policy によらず、適合すればHAL が取った V を backing にする（下の「GF の DRAW を V に置く形」。段 D-c・D-d）。V の DRAW 宛は、密な出力だけ通常面と同じ判定で HW、ほかは rows の SW。|

**GF の共通判定（段 D-b）。** 今の G/gf_v2_ops.c の static の plan と check_shape、G/gf_draw_transfer.c の gf_draw_plan が、詳細2 が gf_plan と呼んでいた判定の実体。段 D-b は check_shape と plan を新設 G/gf_v2_preflight.c へ移し、入口を int gf_v2_plan(struct gf_v2 *g, const struct gfx2_exec *ex, struct gf_draw_copy *copy)（宣言は G/gf_draw_transfer.h）の 1 つにする。check と emit は今と同じくこの 1 つを呼ぶ（emit は最初に呼んで、非 0 ならそのまま返す）。gf_draw_plan（COPY と STRETCH の実面）はそのまま中から呼ぶ。移す物と足す物は次のとおり。

|命令|今の判定（移す）|段 D-b が足す判定（実面を持つ実命令だけ。形だけの照会は今のとおり形の戻り）|
|---|---|---|
|FILL|check_shape の形式・柄・ROP。|実面: surface で予約を引き、gf3_surface_check の GF3_USE_GDI（gf3_fill_emit が発行の前に通す物と同じ）。部分 mask は下の「GF の部分 mask」。|
|COPY|check_shape、gf_draw_plan の gf3_copy_check か G↔V の span。|部分 mask は同上。重複の向きを保証できない組は今のとおり低層の check が拒み NOSYS。|
|STRETCH|check_shape、gf_draw_plan の gf3_scale_check。|下の「GF scale の許可式」。許可表が空の間は形の判定の段で NOSYS（形だけの照会 gfx2_check_op とも一致させる）。|
|MONO|check_shape の「元の dst 矩形が面の外に出る実命令は NOSYS」。emit の中の同じ確かめは外す（判定は 1 か所）。|切り詰めた clip が元の dst 矩形と一致しない（内側の CLIP で削られた）実命令も NOSYS。実面は GF3_USE_GDI。|
|HOSTDATA|check_shape の pool。|実面と断片: 新設の純粋な口 gf3_transfer_check（下）。staging が要るのに staging_live が偽なら NOSPC。|
|READBACK|check_shape の pool。|実面: 同じ gf3_transfer_check（upload でない方。常に staging）。staging_live が偽なら NOSPC。|

空の clip の ex が gf_v2_plan に届くのは、形だけの照会（公開の gfx2_check_op が寸法と pool から作る仮の面）だけにする。実面を解決した命令で切り詰めた clip が空の物（§2.1 の「空交差は検証済みの成功」）は、HAL の gfx2_plan_route が提供者の判定を呼ばずに ROUTE_SW・how=SW にし、実行は書込み・発行・dirty が 0 の成功（今は check が形の戻りを返し、HW を選ぶと空の emit の後に fence を発行する）。これで戻りは 4 つに分かれる。提供者の判定（gf_v2_plan）の NOSYS は「HW にしない」の内部の戻りで、外へ出ない。公開の形の照会 gfx2_check_op は 0 を返し、how が HW・SW・NOSUPPORT のどれか（提供者が NOSYS で、その pool が形の上で CPU から見えるなら SW、見えなければ 0）。実面の命令で経路が無い時は gfx2_check_actual が 0/how=0、submit が発行前 NOSYS。実面の有効な空操作は gfx2_check_actual が 0/how=SW、submit は成功。

低層の戻りの写し方は詳細2 §2.7 の判定の表のまま（GF3_ERANGE・GF3_EFORMAT・GF3_EUNSUPPORTED は NOSYS、GF3_ESTATE ほかは gf_v2_rc の既定の IO、GF3_EINVAL は INVAL）。gf3_transfer_check は G/accel_transfer.c に足す純粋な関数で、発行・待ち・staging への書込み・故障の照会をしない。
```c
/* G/accel_transfer.c（宣言は G/accel.h）。*staging は PCI の staging を使う断片の時に真。 */
int gf3_transfer_check(struct gf3_ctx *c, const struct gf3_surface *s, struct gf3_rect r,
                       bool upload, bool *staging);
```
中は transfer と同じ順で、gf3_surface_check の GF3_USE_BYTES → upload で transfer_ifc が真なら、gf3_ifc が発行の前に通す 2 つ（その矩形の GF3_USE_IFC と面全体の GF3_USE_2D）を通して *staging=偽（どちらかが負ならその戻り。実行の transfer も同じ所で同じ戻りを返す） → それ以外は *staging=真。判定と実行が同じ関数（transfer_ifc）と同じ低層の check を読むので、適合と転送で断片の扱いは分かれない。IFC の不適合の扱いも 1 つで、transfer_ifc が偽（短い行・行数・総量・形式）なら PCI に回し、transfer_ifc が真で面が IFC・2D の条件を外すなら拒否（判定は NOSYS、実行は発行 0 で同じ低層の戻り）。段 D-b は transfer の中の IFC の選択を、この関数と同じ static の述語を呼ぶ形に揃える（今の transfer の順のまま。戻りは変わらない）。

**GF の DRAW を V に置く形（段 D-c・D-d。詳細2 §2.1 の GF の行と §2.8 の受け皿）。** v1 の policy によらず、DRAW の backing を HAL が自分の面として取った V にする。V が取れない・適合しない時は今のとおり S。決めるのも取るのも返すのも HAL で、提供者の native 表の署名は変えない。足す欄は HAL の内部の 2 つ（H/draw_bind.h）: struct native_screen の struct gfx2_surf *backing（bind_screen への入力。NULL なら提供者が今のとおり自分の S を取る）と、struct gfx2_binding の struct gfx2_surf *backing（HAL が持ち主として控える）。

- 候補にする条件（gfx2_bind_prepare の中、bind_screen の前）: adapter が OK、提供者の scan が VRAM の通常面（struct gfx_provider の scan_pool が GFX2_POOL_VRAM。今は GeForce の行だけ）、VRAM の heap がある（a->heap.size が非 0）。v2 の表を持つ PEGC・of_fb も、Cirrus（私有の V を提供者が持つ）・Trident（S）・4面も、この条件に入らず今のまま。policy が変わっても binding の backing は替えない（次の bind で決め直す）。
- 旧 binding の待ち（物理を変える前）: その head の今の binding が backing を持ち、adapter が OK で、その binding が今の世代の物（binding の generation が a->gen と同じ）の時だけ、候補の取得より前に gfx2_surf_quiesce でその V の依存の fence を待つ。負ならその rc で prepare を終える（何も変えていない。新しい故障なら今の待ちの経路が LOST にして世代を進めている）。adapter が OK でない時と、旧 binding が前の世代の物（LOST で失効済み）の時は待たない。その V の f は失敗の区間に入っていて、待てば STALE が返り、回復のための mode_set（詳細2 §2.1。提供者の mode_set の成功で gfx2_adapter_recovered）に届かなくなる。待たずに進み、この時は候補の条件（adapter が OK）を外れるので新しい DRAW は S になる。回復が成功した後の commit が旧 binding を返し、旧 V は下の「V の返し方」（その場か、隔離と drain）で返る。待った場合は、この後 commit か abort まで、同じ呼出しの中で旧 V を宛先にする命令は出ない。待ちを commit の後の返却の中に置かないのは、mode の設定が成功した後で故障を見つけても、戻り値の無い返却からは伝えられず、新しい DRAW を公開して成功を返してしまうから。
- 取得: gfx2_surf_new(a, mode の w, h, fmt, GFX2_POOL_VRAM, GFX2_USE_RENDER2D, LEDGER_OWNER_KERNEL, &v)。heap が位置を選び、GF の台帳には既存の gf_v2_alloc が載る（front・hold・DMA の予約との非重複は、heap の範囲と台帳の予約が保証する）。新しく取った面なので走査には出ていない（scan_ref が 0 の非可視の V）。CPU から見えるかどうかは問わず、DRAW の読み書きは rows だけで、公開する alias の kva は NULL。失敗（INVAL・NOSPC・NOSYS）は候補なしで S へ。
- 双方向の適合: その V に対する HOSTDATA と READBACK を、帯の 1 行（面の幅 × 1）と 1 画素の形で gfx2_check_exec に出し、4 つとも HOW_HW、かつ全面の FILL（0xf0）が HOW_HW。1 つでも外れたら gfx2_surf_destroy で返して S へ。check が NOSPC（staging 不足）・NOSYS の時も S へ。check の IO はそのまま返す。
- ゼロ化: 全面の FILL（fg=0）を 1 命令、通常の発行の経路（gfx2_fence_reserve → emit → gfx2_fence_commit → kick）で出し、gfx2_fence_wait_k でその f の完了まで待つ。emit が副作用前の NOSYS・INVAL なら予約を放棄し、V を返して S へ。それ以外の発行・kick・待ちの失敗は装置の故障で、今の経路が adapter を LOST にする。V は下の「V の返し方」で返し、prepare は alias と dirty を返して IO。
- 採否: next->screen.backing に v を入れて bind_screen を呼ぶ。提供者が採れば out の draw.pool が GFX2_POOL_VRAM で、HAL は binding の backing に控える。採らなかった時（pool が VRAM でない）と bind_screen が負の時は、V を返す。
- V の返し方（1 つの static の関数。H/draw_bind.c）: gfx2_surf_destroy を呼び、0 でなければ既存の隔離（gfx2_surf_quarantine）に渡す。待たない。destroy が 0 でないのは、adapter が LOST_HELD の時（H/surface.c の gfx2_surf_destroy は停止を確かめていない間の VRAM を返さない）と、未完の fence が残る時。隔離した V は、今の gfx2_quarantine_drain（回復の時と、次の公開の surface_free の時）が、停止の確認と fence の完了の後に返す。
- abort（mode の設定の失敗。gfx2_bind_abort）: 今の順（失効 → native_release）の後に V を上の返し方で返す。提供者の ctx は今のとおり state に依らずその場で返る（詳細2 §4 の決定④）。V は、adapter が OK か LOST（停止を確かめた）ならその場で返り、heap の割当と GF の台帳の予約が bind の前に戻る（ゼロ化の完了を待った後、どの命令の宛先にもなっていない）。mode の設定が故障して LOST_HELD になった時だけ、V は隔離に入り、回復の後の drain で戻る。その間、heap の割当と予約は 1 面分残る。
- commit と解放（gfx2_binding_release）: 提供者の ctx の native_release の後、backing を上の返し方で返す。commit の道では、旧 V は prepare で待ち終えているのでその場で返る（待たずに進んだ回復の道では、f が失敗の区間に入っていて完了扱いなので、回復の後の adapter が OK ならその場で、そうでなければ隔離と drain で返る）。ほかの 4 つの解放の所（CUI の leave、session の停止、部品の解除、再 enter）は待たずに呼び、未完の fence が残っていれば隔離に入って drain が返す。LOST_HELD の間は今のとおり binding ごと残す（gfx2_binding_release の頭の条件のまま）。返却の中では待たないので、返却が新しい故障を見つける事は無い。
- 提供者（G/gf_draw_bind.c の bind_screen）: backing が非 NULL なら ctx はその面を指すだけで、S を取らない。draw の記述は backing の pool・pitch・bytes・gpu_off、kva は NULL。rows は今の gf_draw_rows が pool で分ける（V の rows は HOSTDATA の発行と PCI の staging の読戻し。main に在り、gfx2_gf_transfer が見ている）。gf_draw_release は自分で取った S だけを返す。
- 確定（G/gf_draw_transfer.c の gf_draw_present。front は呼ぶ度にその head の今の物を引く）: V の DRAW は、今は front が home でも通常の V でも V→front の COPY（gf3_copy）の一本で、COPY が適合しない front では present が負を返す。段 D-d で次の順にする。①gf3_copy_check（純粋）で V→今の front の COPY の適合を見る。②適合すれば今の COPY。③発行前の不適合（GF3_ERANGE・GF3_EFORMAT・GF3_EUNSUPPORTED）なら同期の経路: 矩形を 16384 B 以下の行の帯ごとに gf3_download で V から読み、front へ出す。front が home なら S の DRAW と同じ gf_draw_home。front が通常の V なら gf3_upload を M2MF の強制（第 5 引数の force_m2mf を真）で呼ぶ。COPY を拒まれる front（pitch が 2D の整列から外れた V など）は IFC の整列の条件にも合わず、S の DRAW と同じ force 無しの gf3_upload では、IFC の形式を持つ形式（RGB565・32bpp。INDEX8 は IFC の形式が無く、force の有無に依らず M2MF）の短くない帯が IFC を選んで同じ理由で落ちる（G/accel_transfer.c の transfer は、IFC が面の条件で負を返すと PCI に回さない）。M2MF の byte の転送は、同じ形式で矩形の byte の範囲が予約に収まれば通る（gf3_surface_check の GF3_USE_BYTES）。これも外れる front は発行 0 で NOSYS を返し、dirty は残る。帯は部品が kmalloc で取り、取れなければ NOSPC、PCI の staging が無ければ NOSPC（どちらも今の H/draw_dirty.c の present の 2 分けで LOST にならず、dirty が残る）。④それ以外の負は今のとおり返す（装置の故障は LOST）。bind の後に front が替わっても（通常の V への切替、home への復帰。同じ binding の間の公開の gfx2_flip は今のとおり BUSY を返すので、flip で front が替わる事は無い。D-d の sol のレビューの P3 で直した、2026-12-12）、確定は COPY か同期の経路のどちらかで必ず通り、不適合を理由に負を返さない。製品の構成では home も通常の V も COPY が適合する（どちらも HAL か v1 の予約の面で、同じ形式・同じ整列）。同期の経路は適合しない front の時の正しさの道で、速さは見ない。受入で使う「適合しない通常の V」は、同じ形式で、pitch を 64 B の整列から 4 B ずらし、byte の範囲は予約に収まる記述の V（fixture が作る）。force の有無で経路が分かれるように、形式は RGB565、確定する矩形は幅 640・高さ 8 にする（1 帯 10240 B。行は 1280 B で、8 行は IFC の総量の条件 16383 / 1280 = 12 行以下なので、force が無ければ transfer_ifc が真になる）。
- 描画: gfx2_plan_route は、DRAW の役の面を binding の backing に差し替えた ex で、通常面と同じ gfx2_check_exec を呼ぶ（GF の check と emit が読むのは上の gf_v2_plan の 1 つ。native 表の check_native は今のとおり常に NOSUPPORT、run_native は届かない）。HW にするのは密な出力（§2.3 手順5）で check が 0 の時だけ。発行は run_one の今の HW の枝で、fence の記録は backing の last_write・last_read に付く。commit が成功したら切り詰めた矩形を gfx2_dirty_mark に渡す。HW にしない命令は rows の SW（段 F-1b までは今の gfx2_packed_sw の形）。gfx2_extended の DRAW を含む命令も、帯の候補より先にこの判定を通す（gfx2_plan_ext が、80B と同じ判定の関数を呼ぶ。§2.2 の MASKED_ROP の⑤の順。部分 mask を判定に出すのは §2.3「部分 mask の候補」の印のある提供者だけ）: 密な出力で check が 0 なら ROUTE_HW で、発行は 80B と同じ run_one の HW の枝。fence の記録は 80B と同じく役ごとで、backing が宛先の時は last_write、読み元の時は last_read に付く。dirty の更新は宛先が DRAW の時だけで、commit が成功したら切り詰めた矩形をその DRAW の gfx2_dirty_mark に渡す。DRAW が読み元だけの命令（宛先は通常面の COPY）は、どの DRAW の dirty も変えない。適合しない時（疎な出力、check が NOSYS、印の無い提供者への部分 mask）は帯の候補で、rows の辺が未結線の間（F-1a の前）は発行前 NOSYS、F-1a から rows。check がほかの負（NOSPC・IO・INVAL など）を返した時は、帯の候補にせず、発行の前にその rc を返す。native の枝と gfx2_packed_sw には回さない。結ぶ段は C-3 と D-c のうち後から入る方（今の順では D-c）。
- 同期の辺の前の待ち: H/draw_bind.c に int gfx2_draw_wait(struct gfx2_binding *b) を 1 つ足す（backing があれば gfx2_surf_quiesce で依存の fence を待つ。無ければ 0）。binding の rows と present を呼ぶ所（H/submit.c・H/packed_sw.c・H/draw_dirty.c・H/window_copy.c・sys/hal/gfx/gfx_core.c の親の退避と復帰）は、呼出しの文を変えずに、その前にこの 1 行を足す（負ならその rc で rows・present を呼ばずに戻る。既存の変異が掛かる呼出しの文は動かさない）。S の DRAW は待つ物が無く、今と同じ動きになる。

**GE の完了と鍵。** sys/dev/video/trident/accel.c（ge_poll・tri_clear_sync） の ge_poll は期限切れで GE_STATUS=0 を書き、期限切れの失敗を返す。E の新経路はこの失敗を IO に写し、全 sync（柄 upload 前を含む）は idle を実読した場合だけ成功とする。期限切れはリセット成功でも IO。鍵 COPY は ClearSync の idle 後に GE_OPERMODE=engine_operation を復元し、復元の書込みの失敗も IO。以降の無鍵 COPY は復元の成功を前提とする。IO を返した時は §2.3 手順6の共通の経路で adapter が LOST になり、以後の口は IO か STALE を返す。DRAW ごとの隔離と、確定画像から新しい DRAW を bind し直す経路は持たない。
鍵を展開した後が全1、範囲鍵、両鍵は SW。単一点鍵 k の (S==k,D==k) を (0,0),(0,1),(1,0),(1,1) と並べると、SRCKEY の書く列は 1100、DSTKEY は 0101。GE の物理観測は最初の3組に S≠D を与えて書込みと省略を識別する。(1,1) は両方向とも GE 許可の根拠から除く。DSTKEY の (1,1) を含む DRAW は §2.3 #5 の SW が同色を書いて dirty を立てる。選択した意味と実画素・解除後の無鍵出力が一致した側だけ許す。
段 E を再開する時の低層の決め（段 E は持越し。再開の条件は §4 の E の行。今は実装に出さない）。①面の照合は、今の T/accel.c の ge_rect の式（GE の初期化、cpp、mode の byte pitch、off の pitch 整除、off/pitch を足した終端の座標）を、MMIO を出さない口 tri_ge_surface_check（T/accel.c に新設、宣言は T/trident.h）にして、native の判定と ge_rect が同じ式を読む。面の所有（その領域がその binding か通常面の物である事）は呼ぶ側が持つ。②重複 COPY の向きは、判定の側が §2.3 手順3 の Δ から xdir・ydir を決め、発行の直前に tri_copy_direction に渡す（面の原点と物理の y の差は ge_rect が足す row で吸収済み）。③鍵・柄・線の通知の元は、発行の前に作った区間（§2.3 手順5）で、GE の完了の後の差分を使わない。④idle の後の復元は、新経路だけが呼ぶ口 tri_ge_finish（ge_poll で idle を実読し、鍵を使った後なら GE_OPERMODE に engine_operation を書く）を足し、TRI_E_TIMEOUT と復元の書込みの失敗を新経路の入口で IO に写す。今の tri_sync・tri_clear_sync と、旧 hook（T/backend_trident.c の tri_hal_fill・tri_hal_blit）・present・video・cursor の呼出しは変えない。⑤fake GE（tests/support/fixtures/gfx2/trident_device_fake.c）は鍵の比較の向きを fixture の設定で受け、観測の前でも設定列の検査を通せるようにする。製品の純粋な判定は、向きの許可（観測済みの組の静的な表。空で始める）に無い鍵を SW にする。
**ALU 対応。** 左から番号0..15。COPY の P 非依存 ROP3 は 00 88 44 cc 22 aa 66 ee 11 99 55 dd 33 bb 77 ff、FILL/LINE の S 非依存 ROP3 は 00 a0 50 f0 0a aa 5a fa 05 a5 55 f5 0f af 5f ff（sys/dev/video/trident/accel.c（ROP_COUNT・pattern_rop））。一致した列番号を tri_* に渡す。GF でも同じ番号を使い、FILL は公開 P=fg を HW の S=color に、COPY は公開 S を HW の S に渡す。
GF では各 bit の候補 ROP が全 m,S,D に対し m?ALU(S,D):D を満たすことを先に検査する。現 rop_table[0][1]=0x00 等はこれを満たさず SW。許可された組は pattern bind→format→SELECT=1 (mono)→mask 色と全1柄→ROP bind/value→operation→面→描画。次の色柄は再 bind→format→SELECT=2→色データ→ROP→operation から設定し直す。変更は sys/dev/video/geforce/accel_rop.c（gf3_rop_set） と sys/dev/video/geforce/accel_rop3.c（gf3_rop3_set） の既存列に合わせる。
```c
/* sys/dev/video/geforce/gf_v2_ops.c（emit） の custom 判定より前。純粋判定で許可済みの V だけ。 */
if (ex->planemask != fullmask) {
    u8 alu = plan_alu; /* §2.4 の列番号。登録表の fmt,op,alu と同じ値 */
    u32 m = ex->planemask & fullmask;
    rc = op->op == GFX2_OP_FILL ? gf3_fill_emit(g->g3, &dst, r, op->fg.v, alu, m, dl)
         : gf3_copy_emit(g->g3, &src, &dst, sr, r.x, r.y, alu, m, dl);
    return rc ? OS32_ERR_IO : 0;
}
```
**GE 軸線。** 固定軸が clip 外なら空。主軸始点 a、終点 b、clip [l,u) に対し a<b は [a,b)、a>b は [b+1,a+1)、同点は空。交差 [L,U) の順方向始点 L、逆は U−1。tri_line_setup(fg,−1,alu,0)、tri_line(...,dmaj=U−L,dmin=0,error=0,len=U−L,octant,dash=0,phase=0)。octant は縦・減少軸の対応 bit。斜線は SW。XAA の12bit宣言は誤差項の幅だけを示す（1.3.8 trident_accel.c:143–147）。追加許可には同版の線設定で GE_SRC/DIM に詰める主副増分・誤差・長さを OS32 の引数と対応させ、境界値を含む全象限のタイ・clip・端点を実画素で照合する。
**GF scale の許可式。** geom && exact_class。geom は SRCCOPY、flags に SRCKEY/DSTKEY/PAT なし、同形式の対応 src V/G→dst V（dst≠INDEX8）。元の sr/dr と交差 clip が非空、sr は元面内、dr と clip は先面内、clip⊆dr。負の元 dr を clip して許可しない。sys/dev/video/geforce/accel_surface.c（gf3_surface_check・gf3_ram_check） の純粋な SIFM_SRC(sr)、2D(dr,clip,先面全体) の検査を使う。元 sx,sy≤4095、元面寸法・先の各欄・pitch は16bit、base/pitch は所定整列。正規化 DMA が同じなら全 backing の半開 byte 区間が非交差。各軸 n=元寸法,d=先寸法で 0<(n<<20)/d≤0xffffffff を64bit整数商で調べる。
初回の検証候補 exact_class は RGB565、最近傍、両軸 n=d、clip=dr、元先 V、倍率ちょうど1。中心の標本は sr 原点+i,j で全て sr 内。物理照合前はこの集合も空。filter は隣接4点の端クランプ、8bit分率の二段丸め、HW の実読が sr と backing 内に収まる証拠がないので全て SW（退避には4点を含める）。他倍率・部分 clip・別形式・G は登録しない。許可表は fixture の構造検査と実機の画素一致が揃った組のみ。geom の純粋な判定は G/gf_v2_preflight.c の関数（gf_v2_scale_geom。宣言は G/gf_draw_transfer.h）で、許可表が空でも fixture が直に呼べる。gf_v2_plan は geom が真でも exact_class の表（G/gf_v2_tables.c）に無ければ NOSYS。形だけの照会（clip が空）でも、表が空の間は STRETCH を NOSYS にする（形の照会と実行の選択を揃える）。
gfx2_ext_caps の (hw,now_hw,now_sw,exact) は code1 の GF で (1,1,1,1) を上記部分 mask の結線後に返す。結線前は第2欄0。code2 の GF は (1,0,1,1)。他の5提供者は両 code とも (0,0,1,1) を SW 結線後に返す。全幅への縮約だけで任意 mask の HW 能力を立てない。両 CPU の利用者は同じ put→演算→get→present を使う。値の出所は 2 つの印で、struct gfx_provider（sys/include/display_provider.h）に足す u8 ext2d_hw・ext2d_now（bit1 が code 1、bit2 が code 2）。GeForce の行（sys/platform/pc98/gfx_selector.c）は ext2d_hw に 2 bit、ext2d_now は 0 で始め、部分 mask の許可表に最初の組を足す変更で bit1 を立てる。ほかの提供者は両方 0。H/extended.c の gfx2_ext_caps_for は code 1・2 で (ext2d_hw の bit, ext2d_now の bit, 1, 1) を返す（段 C-3 から。それまでは今の全 0）。提供者の hook は足さない。基本 code の gfx2_ext_caps は集約の答えで、各欄の意味は次のとおり。hw は「その装置に物理の能力がある」。now_hw は「今の版で、HW で実行される組（面の種類・形式・命令・ALU）が 1 つ以上ある」。now_sw は「今の版で、SW で実行される組が 1 つ以上ある」。exact は「SW の結果が §2 の画素の規則どおり」。個々の組の可否は gfx2_ext_caps からは読めず、gfx2_extended を呼んだ戻りで分かる（発行前の NOSYS は面・fence・dirty を変えない）。段ごとの中身は、C-3 の now_sw=1 が「src・mask・dst が CPU から見える通常面の組」だけ、F-1a からは DRAW と CPU から見えない V の組も入る。now_hw=1 の組は許可表（G/gf_v2_tables.c）の (形式, 命令, ALU) で、mode や形式で絞られる。

## 3　大きさの見積もり

常駐 GX は段0の13312B＋色表最大1024B。重複時の一時領域は交差元の行幅×行数と mask の同量。入力の写しは持たない。一時領域（帯は役ごとに 1 枚 16383 B 以下、退避は交差の分）は実行時に確保し、束の完了か失敗の後に返す。FD 空き64KiB、vmkernel.lz4 508KiB、kdebug.bin image/mem 各256KiB の上限は各段の make all で確認する。MAX_IMAGE_SIZE 520,192 B。2026-12-10 の像は 506,170 B。fixture は host に置く。

## 4　ファイルと段

各行は半日〜1日の実装単位（段の中の枝番が 1 単位）。登録の規則は今の main で次のとおり。

- H（sys/hal/gfx/v2）の新しい .c は、build/sources/common.mk と build/sources/order.mk の wildcard（sys/hal/gfx/v2/*.c）で実行集合に入る。build/sources/ownership.mk には `OWN_FILE += sys/hal/gfx/v2/<名前>.c|共通実装|-` の 1 行を足す（今の draw_bind.c・packed_sw.c・session.c の行と同じ形）。H は両機種で組まれるので ppc_common_compile も回す。
- G（GeForce の部品）の新しい .c は、build/geforce-module.mk の GEFORCE_OBJS の一覧と、その下の compile の規則の一覧（gf_v2_*.c を並べた patsubst と gf_draw_*.o を並べた行）の 2 か所に足し、ownership.mk に `OWN_COMPILE += sys/dev/video/geforce/<名前>.c|pc98` を足す。HAL から新しい関数を import する時は tools/prototypes/geforce_imports.def（詳細3 の段は import を足さない）。
- U（userland/lib/gfx/v2）の新しい .c は、build/libs.mk の GFX2_SRC と build/ppc-user.mk の PPC_GFX2_SRC の wildcard で両 CPU の libos32gfx2.a に入る。ownership.mk に `OWN_COMPILE += userland/lib/gfx/v2/<名前>.c|pc98|powermac` を足す。
- sdk/ と lib/ の新しいヘッダは置き場の規則（ownership.mk の OWN_DIRECTORY の sdk・lib）に入るので、行を足さない。
- host の fixture は tests/support/fixtures/gfx2/ に C、tests/gfx/ に runner、tests/registry.toml に検査（spec はこの文書の §5 の見出し）。H/submit.c が新しい H のファイルを呼ぶようになる段は、submit.c を直に列挙する runner（tests/support/gfx2_host.py の BACKING_SOURCES と、tests/gfx/ の gfx2_backing_submit・gfx2_batch_snapshot・gfx2_draw_abi・gfx2_fault_submit・gfx2_gart_visible・gfx2_how・gfx2_layer_issue・gfx2_mpeg_prefix・gfx2_owner_release・gfx2_packed_prefix・gfx2_pattern・gfx2_shim・gfx2_submit_scan・gfx2_sync_publish・gfx2_unsupported・gfx2_video_order の各 runner、submit.c を別の一覧から引く gfx2_pc98_bind 系）と、registry.toml の sources に submit.c を持つ検査（§6 の段 B の一覧）に、同じ変更で新しいファイルを足す。
- 触る検査は、段の差分に対して .claude/skills/os32-touched-checks/touched_checks.py を回して引く（§6 は 2026-12-10 の main で引いた一覧）。新設・変更した検査は --mutate も完走する。

|段・依存|機能別のファイルと概算行数|
|---|---|
|fixture 先行（最初の段）|§5 冒頭の host fixture と変異だけを作る。main に入っている（tests/registry.toml の gfx2_fault_submit・gfx2_fault_refresh）。照合するのは今の fence.c・submit.c の戻りだけで、対象の開始位置の伝達と READBACK の隔離は対象にしない。製品変更は A 以降で行う。|
|A　K0後|新設 sdk/include/os32/os32_gfx2_ext2d.h 約45行、sdk/rust/os32api/src/gfx2_ext2d.rs 約45行、sdk/rust/os32api/src/lib.rs に pub mod の 1 行（§2.2）。payload、定数、宣言、GNU89/Rust の size/offset。H/extended.c の gfx2_extended_for の長さの照合を番号ごとの正長に替える（約8行。code 1・2 は正長だけ NOSYS、S-L-0）。gfx2_draw_extended の実体とリンクは段 F-3a。|
|B-1　A後|新設 H/plan_actual.c 約150行。今の H/submit.c の fields・range・intersect・surface・check_one を移して gfx2_plan_actual・gfx2_plan_route にする（§2.3）。H/gfx2_sw.h と H/gfx2_int.h に §2.3 の型と欄（plan・planemask・caller・pal・colors・runs、view の ox・oy、gfx2_need・gfx2_work）、gfx2_need_add・gfx2_work_reserve・gfx2_work_free。gfx2_check_one を外し、H/extended.c の gfx2_check_actual と H/submit.c の走査 1 が gfx2_plan_actual を直に呼ぶ。柄の形は走査 1 の loop が持ち、判定は static を書かない。走査 2 は plan.route のまま実行し、run_draw の中の check_native の呼び直しを外す。この枝番は画素と戻りを変えない（80B の planemask は全幅、帯の量は全部 0）。|
|B-2　B-1後|H/check_op.c の check の負 rc の保持（§2.3 の表）。H/plan_actual.c と H/submit.c の run_draw の、DRAW の HOSTDATA・READBACK の行幅・clip の位置・鍵を転送の cpp で数える直し（§2.3 手順1。末尾の「既存の直し」）。§5 の B の行の fixture。|
|C-1　B後|新設 lib/gfx2_pixel.h 約90行にポインタ非依存の整数 ROP・量子化・合成係数・既定の 256 色を置く。H の sw_*.c（sw_fill・sw_copy・sw_rop・sw_rop4・sw_mono・sw_hostdata・sw_readback・sw_stretch・sw_ckey・sw_alpha・sw_line）は担当 op ごとに約8–30行で、共通の演算、view の原点、runs の区間、異形式の変換、INDEX8 宛の量子化を結ぶ。H/check_op.c の check の 3 つの拒否（INDEX8 でない元から INDEX8 宛、INDEX8 宛の ALPHA、INDEX8 宛のフィルタ付き STRETCH）を外す（PLANAR4・422 の拒否は残す。422 は詳細4）。H/plan_actual.c の同じ面の交差の INVAL を退避の計画に替える（backing の識別、descending、save_bytes）。H/session_palette.c に gfx2_session_colors。U/surface.c の default_color と U/color.c の gx_pack_n を lib/gfx2_pixel.h の関数の呼出しに替える。H/sw_table.c の表と run_one の op 別の分け方（鍵つき COPY は sw_ckey、柄か ROP つきの FILL・COPY は sw_rop）は今のまま。 可視の通常面の重複の実行もこの枝番: H/submit.c の run_one が、SW の関数を呼ぶ前に plan.save_bytes の役を work の saved へ写して view を差し替え、平行移動は plan.descending で読む（§2.3 手順3）。行の作業の幅の上限（GFX2_SW_ROW_BYTES を超える行の INVAL・打切り）を横の区間の loop に替える（sw_copy・sw_rop・sw_rop4・sw_ckey・sw_alpha・sw_line）。束の作業域の確保と返却（gfx2_need_add・gfx2_work_reserve・gfx2_work_free）を gfx2_submit に結ぶ。|
|C-2　B後（C-1 と並行可）|H/caps.c の gfx2_caps が公開の fmt_surface・fmt_render2d・fmt_src_stretch に通常 S の形式 1..8 の和を足す（a->caps の中身は提供者の V/G の形式のまま）。H/surface.c の gfx2_surf_new の形式の確かめを pool 別にする（SYSMEM は 1..8、VRAM・GART は a->caps.fmt_surface。fmt が 0 か範囲の外は INVAL、既知の形式（1..10）でその pool に無い物は NOSYS）。確保の失敗を NOSPC に畳む今の巻戻しは変えない。約15行。scan や V の対応形式は独立に判定。|
|C-3　C-1・C-2・D-b後|H/extended.h の gfx2_ext_command を 3 引数にし、gfx2_ext_copy を外す。H/extended.c は code 1・2 を担当へ渡す（§2.2）。新設 H/extended_2d.c 約110行（gfx2_ext_2d・gfx2_plan_ext・gfx2_run_sync。header、面、重複退避、同期完了）。新設 H/masked_rop.c 約75行、H/composite.c 約125行。新設 H/transfer_rows.c 約60行に S の辺（EDGE_CPU）と、CPU から見える面の READBACK を帯経由にする分。私有 exec の生成（edge_exec）と辺の判定の口 gfx2_transfer_check もこのファイルに置き、宣言は H/gfx2_sw.h。D・V の辺は事前 NOSYS（gfx2_transfer_check が未結線の辺に返す。結線は F-1a）。H/plan_actual.c に gfx2_plan_band（§2.3「辺の照会の所」。この枝番は辺の種類を決めて辺ごとに gfx2_transfer_check を呼ぶ所まで）を置き、この枝番で呼ぶのは gfx2_plan_ext（gfx2_extended の帯の候補に 1 回）だけ。80B からは呼ばず、今の packed の INDEX8 の DRAW 宛の 3 命令（gfx2_packed_check の ROUTE_BAND）は今の分岐のまま run_packed へ進む（F-1b で載せ替える）。同じ内包 op を載せた全幅の mask の gfx2_extended は 80B の分岐に回さず、DRAW を含むので発行前 NOSYS（§2.2 の MASKED_ROP の⑤）。CPU から見える面の READBACK の帯の量（plan.tile_w・tile_h・tile_bytes[0]）は gfx2_plan_actual が入れ、束の一括の確保に渡す（§2.3「READBACK」）。sys/kern/exec/shell_service.c の wm_extended を gfx2_wm_enter で包む（2 行）。gfx2_ext_caps の値: sys/include/display_provider.h の struct gfx_provider に u8 ext2d_hw・ext2d_now（bit1 が MASKED_ROP、bit2 が COMPOSITE）を足し、sys/platform/pc98/gfx_selector.c の GeForce の行に ext2d_hw の 2 bit を立てる。H/extended.c の gfx2_ext_caps_for は code 1・2 で (hw, now_hw, now_sw, exact) = (ext2d_hw の bit, ext2d_now の bit, 1, 1) を返す（§2.4 末尾）。 部分 mask の分け目（§2.3「部分 mask の候補」。印 ext2d_hw を読む H/plan_actual.c の gfx2_plan_route の枝）もこの枝番で、印の欄と一緒に入れる（80B は全幅なので、C-3 より前に部分 mask の命令は無い）。 D-b が main に入っている事が前提（PM 決定 2026-12-11。段の順は C-1 → C-2 → D-a → D-b → C-3）。GeForce の行に印の bit1 を立てる時点で、GeForce の判定（gf_v2_plan）が planemask を読んでいる。公開の gfx2_extended・gfx2_ext_caps から見た登録の前後の対照と、印を読む HAL の側の対照（§5 の「gfx2_ext_caps と gfx2_extended の対」の行の許可表の部と印の対照の部）は、この枝番の受入で、走行と変異はこの枝番の新設の検査 gfx2_masked_rop に置く。|
|C-4　C-3後|§5 の C の行の host fixture（§6）。受入のゲスト 新設 userland/diag/gfx2ext.c（両 CPU で同じソース。GX の create→put→演算→get→部分 present と、GX に入口の無い ROP4 の raw submit）。x86 は build/programs.mk の DEFINE_TEST で $(GFX2_OBJ) をリンクし（今の gfx2_i2 と同じ形）、C_TESTS の除外の並びと programs の依存の並びに足す。PowerPC は build/ppc-user.mk に userland/diag/snd2_test.c と同じ形の compile の規則と PPC_USER_APPS への追加、その .elf のリンクに $(PPC_GFX2)。ownership.mk に OWN_COMPILE の 1 行（pc98・powermac）、registry.toml の c_dialect と ring3_instructions の診断プログラムの一覧に 1 行ずつ。|
|D-a　B後、Cと並行可|H/submit.c の発行部と H/fence.c は今の戻り（INVAL/NOSYS は予約の放棄、他の失敗は gfx2_fence_commit_fail で LOST）のままにする。入口の拒否が done・fence を書かない事も今のまま。直すのは 2 点。束末の kick の故障を rc が負の時にも IO で優先し、最新の発行済み f を失敗として記録する（§2.3 の表、末尾の「既存の直し」）。走査 2 の故障の戻りを IO に揃える（§2.3 手順6）。sys/hal/gfx/gfx_hal2.h の GfxBackendV2 の署名と内部 ABI の版は変えない。gfx2_fault_submit の期待 RED と変異の整理（§6 の D-a）。|
|D-b　B後。C-1・C-2 と並行可、C-3 より先|新設 G/gf_v2_preflight.c 約120行（gf_v2_plan。§2.4「GF の共通判定」）、新設 G/gf_v2_tables.c 約15行（部分 mask の (fmt,op,ALU) と scale の exact_class の許可表。製品は空）。G/gf_v2_ops.c 約45行（check・emit が gf_v2_plan を読む、emit の MONO の端の確かめを外す、部分 mask の発行。§2.4 の断片）。G/accel_transfer.c に gf3_transfer_check、G/accel.h に宣言。G/accel_rop.c の mono 選択を明示する。B の planemask と許可集合を使い、既存 check/emit が同じ値を読む。tests/support/fixtures/gfx2/gf_v2_ops.c と userland/diag/gfx2_rh.c の GF の STRETCH の HW の期待を、許可表が空の製品の形（NOSYS・発行 0）に直す。 H/plan_actual.c の gfx2_plan_route に、実面の空の clip を提供者に渡さず成功の空操作にする枝（§2.4）。依存の単位: G/gf_v2_ops.c を組む所には必ず G/gf_v2_preflight.c と G/gf_v2_tables.c を足す（check・emit が gf_v2_plan を呼び、gf_v2_plan が表を読む）。gf_v2_preflight.c が新しく引く低層は gf3_surface_check（G/accel_surface.c）と gf3_transfer_check（G/accel_transfer.c）で、gf_v2_ops.c を組む host の runner ごとの足し方は §6 の D-b。この枝番から段 F-3b まで、CPU から見えない通常の V 宛の STRETCH は、HAL が NOSUPPORT、GX の T がまだ無いので、SDK の gfx2_draw_stretch は flush で NOSYS を返す（段の期待。F-3b で T が入ると通る）。 この枝番の受入は提供者まで（gf_v2_plan・check・emit を直に呼ぶ fixture と、80B の gfx2_check_actual・submit。部分 mask の命令は fixture が ex.planemask を入れた exec を提供者に直に渡す）。公開の gfx2_extended・gfx2_ext_caps から見た登録の前後の対照（§5 の「gfx2_ext_caps と gfx2_extended の対」の行の許可表の部）と、印 ext2d_hw を読む HAL の側の対照（同じ行の印の対照の部。印の無い提供者の判定に部分 mask を渡さない）は、D-b の後に入る C-3 の受入に置く（PM 決定 2026-12-11: D-b を C-3 より先に main に入れる）。|
|D-c　B-2・D-a後|HAL の DRAW の backing（§2.4「GF の DRAW を V に置く形」）。H/draw_bind.h の 2 欄、H/draw_bind.c 約90行（旧 binding の待ち（adapter が OK で今の世代の時だけ）、候補・取得・適合・ゼロ化・採否、V の返し方、gfx2_draw_wait）、rows と present の呼出しの前に待ちの 1 行を足す（H/submit.c・H/packed_sw.c・H/draw_dirty.c・H/window_copy.c・sys/hal/gfx/gfx_core.c）、H/plan_actual.c の backing への差し替えと密な出力の HW（C-3 が先に入っている時は、gfx2_plan_ext の DRAW の分けの先頭にも同じ判定を結ぶ。§2.4 の描画の項）、H/submit.c の HW の DRAW 宛の dirty。提供者が backing を採らない間は、どの提供者も今のとおり S で動く。受入は模型の提供者（§5 の D-c の行）。|
|D-d　D-b・D-c後|G/gf_draw_bind.c 約25行（bind_screen が backing を採る、gf_draw の面をポインタにする、gf_draw_release は自分の S だけ返す）。G/gf_draw_transfer.c の gf_draw_present 約30行（V の確定を、COPY の適合の確かめ → COPY、不適合なら帯の読戻し → home は gf_draw_home、通常の V は M2MF を強制した gf3_upload、の順にする）。受入は §5 の D-d の行（両 head の bind・ゼロ・S への落ち方、home と通常の V の front への確定、適合しない front の同期の経路、DRAW 宛の HW と GET）。gfx2_gf_route の走行 4（実効の DIRECT で S を選ぶ）の期待を V に直す。|
|E　持越し|Trident の GE の経路（面指定の COPY・鍵・柄・軸線。T/trident_draw_2d.c と T/accel.c の直し）は実装に出さない（PM 決定 2026-12-10）。再開の条件は、Trident の DRAW か通常面を VRAM に置く設計が決まった時。今の main では Trident の DRAW も通常面も S で、v2 の submit から GE に届く面が無い（詳細2 §2.1。H/v1_shim.c の shim_check は常に NOSYS、T/trident_draw.c の check_native は常に NOSUPPORT）。持越しの間、Trident の MASKED_ROP・COMPOSITE・鍵・柄・線は全部 SW で、利用者の入口と画素は他機種と同じ。再開する時の低層の決めは §2.4「GE の完了と鍵」。2026-12-12 のユーザー決定で、再開の方向 (Trident 専用の GfxBackendV2、退避と GE の分離、今の mode の予約で全深度 GE、8 bpp の実の flip、段 E0〜E8) と時期 (M2 の後に設計の往復) が決まった (gfx-lib2 の票 §0 の 2026-12-12 の行)。|
|F-1a　B/C/D後|H/transfer_rows.c に D の辺（EDGE_ROWS。gfx2_draw_wait の後に native の rows）と、CPU から見えない V の辺（提供者の HOSTDATA の emit と readback を完了まで。EDGE_IFC・EDGE_PCI）を結線し、C が置いた事前 NOSYS を外す（gfx2_transfer_check の D・V の判定を結線する。約60行）。辺の発行前の判定（§2.3 手順4）は、C-3 が置いた gfx2_plan_band の 1 か所に gfx2_band_shape と「断片の列挙」の格子を入れる形で、照会を呼ぶ所は増やさない。gfx2_plan_actual は 80B の READBACK で gfx2_plan_band を呼ぶ（C-3 の READBACK の量の計算はここへ移る）。通常面を元にする READBACK では、gfx2_plan_route は backend の check を呼ばずに HW の候補にするだけで、提供者への照会は断片だけにする。CPU から見える面（map 済みの GeForce の VRAM を含む）も先に提供者の断片を照会し、NOSYS の時だけ S の辺の SW にする。gfx2_check_actual と submit の how と戻りは今と同じ（§2.3 の経路の表）。今の packed の DRAW 宛の 3 命令は、この枝番でも今の分岐のまま。V と DRAW の READBACK（80B）を帯経由にする（run_one・run_draw の READBACK の枝を gfx2_transfer_rows へ）。gfx2_extended の拡張が DRAW と V で通る（全幅の mask の DRAW 宛も rows の辺で通し、native の枝と run_packed には回さない）。 H/plan_actual.c に gfx2_band_shape・gfx2_band_rect を置く（§2.3「帯と区間」。約50行）。断片は gfx2_band_shape の物（16383 B 以下）で、計画・発行前の照会・実行が §2.3「断片の列挙」の同じ格子と gfx2_band_rect の矩形を使う（V の GET は多行の矩形のまま READBACK 1 つ）。80B の READBACK も同じ格子（bh は 1）に載せる。この枝番で製品の経路に乗る帯は、等寸の MASKED_ROP・COMPOSITE（gfx2_extended）と 80B の READBACK だけ。拡縮（STRETCH・ALPHA）の標本の部は 2 つの関数に入れるが、通す命令は F-1b からなので、この枝番の受入は fixture が 2 つの関数を直に呼ぶ照合（§5 の F-1a の helper の行）。|
|F-1b　F-1a後|DRAW 宛の 80B の SW を帯の経路（ROUTE_BAND、gfx2_run_sync）に替える。4面は番号の rows、packed は transfer_fmt の rows で、cpp 2・4 と全命令を受ける。H/packed_sw.c の gfx2_packed_check・gfx2_packed_sw とファイルを外し、H/submit.c の run_packed を外す。幅が 1 枚の帯を超える命令は横に分ける（今の GFX2_SW_ROW_BYTES の幅の上限は無くなる）。拡縮の標本（多行の GET）と横の分割の帯は、この枝番で初めて製品の経路に乗る。gfx2_check_actual と submit の走査 1 は、gfx2_plan_actual の中の同じ gfx2_plan_band を 1 回通る（照会を呼ぶ所は足さない）。今の packed の INDEX8 の 3 命令も、この枝番で帯の候補に載せ替える。発行前の照会と実行の GET の矩形の一致は、この枝番の受入（§5 の F-1b の行。模型の提供者の CPU から見えない V を元にした、模型の DRAW 宛の STRETCH）。変異の掛け直しは §6。|
|F-2　F-1a と並行可|U/queue.c の同期の規則（§2.3 手順8 と末尾の表）。registration を gx_live の 1 回にし、fence_query の 2 か所と L0 の 2 つの打ち切りを外す。NOSYS の後の単発の手順（待ち → gfx2_check_actual → gx_op_fallback か単発 submit）。約60行の入替え。新設 U/fallback.c 約10行（gx_op_fallback。この枝番では NOSYS を返すだけ）。受入の fixture は、U/fallback.c の代わりに自分の gx_op_fallback（呼ばれた回数と op を記録し、指定の rc を返す）を組んで、T の手前までの順と回数を見る（§5 の F-2 の行）。製品の実体での how=0 は今のとおり NOSYS。|
|F-3a　F-1a・F-2後|新設 U/extended.c 約50行で SDK のハンドル束縛（gfx2_draw_extended。§2.3 末尾。役ごとの面の確かめ、私有の cmd、欄23 か KAPI の 1 回、NOSYS は T へ）。この枝番の T は NOSYS を返す所まで（拡張の T は F-3d）。両 CPU のリンクの確かめ: C の実体は両機種の libos32gfx2.a に入り、ゲスト gfx2ext（C）にこの枝番で gfx2_draw_extended の呼出しを 1 つ足して（CPU から見える S への MASKED_ROP の mask=0。成功の空操作）、実際の SDK の記号を引く C のリンクを両機種の make all で確かめる（拡張の画素の部は F-3d）。Rust の宣言は gfx2_draw_abi の探針（tests/support/fixtures/gfx2_draw_abi/probe.rs が sdk/rust/os32api/src/gfx2_ext2d.rs を取り込み、gfx2_draw_extended を呼ぶ関数を足す。受けは receiver.c に os32_gfx2_ext2d.h の原型で置く）を両 CPU の cross の gcc でリンクして qemu-user で走らせ、5 つの引数と戻りの受け渡しを見る。|
|F-3b　F-1b・F-3a後|新設 U/band.c 約150行（gx_run_band の 80B の命令の部。画素は lib/gfx2_pixel.h、断片は共通の規則で上限 8192 B、重複の退避）。U/fallback.c を T に替える（gx_surface_by_sid、op から gx_band を組む。約40行）。U/surface.c の REUSE の照会を 4 通りにする。受入は §5 の F-3b の行（queue の命令が T に回った時の画素と回数）。|
|F-3c　F-3b後|U/transfer.c 約60行（§2.3 の入口ごとの表。fill・copy・put は面に切って積む、line・stretch・alpha・mono の広い幾何は T）。受入は §5 の F-3c の行。|
|F-3d　F-3b後（F-3c と並行可）|U/band.c に拡張（MASKED_ROP・COMPOSITE）の部 約60行、U/extended.c の NOSYS を T に繋ぐ。受入のゲスト gfx2ext に拡張の部を足す。最後の受入: 同じ幾何・同じ入力の命令を、HAL の SW（CPU から見える面）と GX の T（見えない V）で実行した GET が一致する事を、STRETCH（等倍でない・フィルタ付き）・ALPHA・COMPOSITE・MASKED_ROP で見る（§5 の F-3d の行）。|
|各段と同時|tests/support/fixtures/gfx2/ に §5 の機能別 C、tests/gfx/ に runner、tests/registry.toml に sources/basis/mutations。host の故障注入は製品の経路に入れない。|

## 5　受入　順序・host fixture・変異

|段|入力の順序 → 合格の観測|検出する変異|
|---|---|---|
|fixture 先行|実 H/fence.c・H/submit.c と遅延 backend。HW の発行が途中で失敗 → IO、adapter は LOST、失敗した f の wait は STALE、query.failed_upto はその f、旧世代の submit は STALE。公開 f=0 のまま実 GF READBACK の内部 wait が失敗 → IO、失敗した帯の copyout 0、adapter は LOST。成功対照では wait 後に有効 byte を写す。|失敗の登録を落とす、READBACK の失敗で LOST にしない。|
|A|両 CPU の GNU89/Rust で [境目の表 v4](GFX_LIB2_SHARED.md) の S-L-1・S-L-2（92 B・68 B）と各欄 offset・定数・const 宣言を照合（既存の gfx2_draw_abi の静的な探針に足す）。gfx2_extended に code 1・2 を 8 B で渡すと INVAL、正長で NOSYS（段 C の結線まで。S-L-0）。3〜7 と 32〜42 は今のとおり 8 B で NOSYS。|同寸の src/mask 欄を入替、code 1 を 8 B で受ける。|
|C-3|両 CPU の USER と WM thunk に、正常・誤長・末尾不足の2D payload を渡し [境目の表 v4](GFX_LIB2_SHARED.md) の S-I-5・S-C-1 と照合。誤入力で面・fence 不変。WM thunk から画面の alias（raw の面。F-1a からは DRAW も）を dst にした拡張は、中断中の USER の frame が残っていても WM の呼び手で解決して成功する。|短い入力で発行する、wm_extended の gfx2_wm_enter を外す。|
|C-3・F-1a。許可表の部と印の対照の部も C-3（D-b が先に入っている）|gfx2_ext_caps と gfx2_extended の対。段 C-3: code 1・2 の gfx2_ext_caps は now_sw=1・exact=1 で、CPU から見える通常面の組の gfx2_extended は実行され、DRAW を含む組（mask が全幅でも）と、見えない V を含み HW で全部済まない組の gfx2_extended は発行前 NOSYS（面・fence・dirty 不変）。全幅の DRAW 宛の対照は、packed INDEX8 の DRAW 宛の鍵・柄なしの FILL（ROP=PATCOPY、planemask=0xff）で、同じ内包 op の 80B は今のとおり gfx2_check_actual が how=SW、submit が run_packed で成功し、gfx2_extended だけが発行前 NOSYS。書く物の無い命令（mask=0、空の clip）は DRAW 宛でも成功の空操作。見えない V の対照: 通常の V で check が 0 の組（模型の提供者が受ける全幅の mask の FILL）は、V が CPU から見えなくても HW で発行されて成功し、同じ V で check が NOSYS の組だけが発行前 NOSYS。段 F-1a: 同じ gfx2_ext_caps の値のまま、DRAW を含む組と HW 不適合の見えない V の組も実行される。上の対照の全幅の gfx2_extended（PATCOPY の FILL。同じ命令を 80B でも実行できる組）は rows の辺で実行され、画素と dirty の範囲（切り詰めた矩形）が 80B の同じ命令と同じ。80B が受けない組の画素は §2.2 の式で見る。DRAW 宛の部分 mask は native の check_native に渡らず（呼出し 0 回）、帯の SW で実行される。（ここから先も C-3 の受入。D-b が先に main に入っているので、GeForce の判定は planemask を読む。検査は gfx2_masked_rop。）許可表の部: 許可表が空の製品は now_hw=0 で、部分 mask の gfx2_extended は全部 SW。fixture の表に (565, FILL, ALU 3) を 1 つ登録し、fixture の提供者の行の ext2d_now を立てると now_hw=1 で、その組だけ HW で発行され、同じ形式の別の ALU・INDEX8・32bpp は SW のまま。印の対照の部: 部分 mask の gfx2_extended を、印（ext2d_hw の bit1）の無い提供者（shim の提供者と、v2 の表を持つ PEGC・of_fb の模型）の通常面に出す → その提供者の check に部分 mask の命令が渡った回数は 0 で、同じ命令が SW で実行され、画素は §2.2 の式のとおり。印のある提供者（GeForce）では同じ命令が check に渡り、表に無い組は提供者の NOSYS で SW になる（上の許可表の部と同じ走行）。|登録の無い組を HW に出す、C-3 で帯の要る組（DRAW を含む組と、HW 不適合で見えない V を含む組）を成功にする、表が空のまま now_hw を立てる、部分 mask を mask を見ない判定へ渡す。|
|A/C-3|常駐表の offsetof(extended)=100 と隣接欄96/104、raw gfx2_extended/gfx2_ext_caps の予約番号を [境目の表 v4](GFX_LIB2_SHARED.md) の S-L-8・S-L-32〜S-L-42・S-R-1 と照合。|隣接欄を使う、予約された3Dを発行する。|
|F-3a|実 SDK extended.c から resident GX で有効な拡張を実行。署名別の表 stub で欄23だけ1回、隣の22/24は各0、引数と rc の伝達を照合。USER の GX は KAPI の gfx2_extended を 1 回。cmd の中の sid が非 0、役に合わない面（code 1 の FILL に src、code 2 の mask_kind=0 に aux）は INVAL で呼出し 0。gfx2_extended が NOSYS を返した時だけ T を 1 回（F-3a の間は T の口が NOSYS を返す所まで、画素は F-3d）。Rust の宣言は gfx2_draw_abi の探針で両 CPU の受け渡しを見る。|SDK の呼出し先を隣の欄へずらす、役の確かめを外す。|
|B|全束の最後に不正文法・別 owner・失効・経路無しを各々置く → INVAL/BUSY/STALE/NOSYS、先頭未実行、done=0、fence は束の前の最新の発行済み f（先に 1 束を発行しておき、その f が返る事を照合）。故障中の有効世代は、gfx2_check_actual が IO、空の submit は今の submit.c のとおり 0・done=0・fence=最新の発行済み f（§2.3 手順4）。2回 SET_PATTERN の間と後で異なる画素、次束には持越し0。backend の判定が INVAL・NOSPC・IO を返す命令を束の最後に置くと、その rc、done=0、adapter・面・fence 不変で、同じ命令の gfx2_check_actual は同じ rc（how は書かない）。判定が NOSYS の命令は、可視面なら gfx2_check_actual が how=SW で束は実行、見えない面なら gfx2_check_actual が 0/how=0 で束は NOSYS。|先頭を先行発行、最後の柄を双方に使用、拒否の時に fence を 0 にする、backend の負 rc を SW に畳む、走査 1 の IO で LOST にする。|
|B|先頭 FILL、後続の4面 HOSTDATA 有効行末に16 → INVAL、done=0、書込み0。padding の16は無視。READBACK の出力先を後続の HOSTDATA の入力と重ねた束は今のとおり成功し、HOSTDATA は READBACK が書いた値を読む。重ねた値が 16 以上（0x6d）の時も束は成功で、専有4面には下位 4 bit（0x0d）が書かれる。この最後の対照は、tests/support/fixtures/gfx2/gfx2_submit.c の試験 10（入力を読んだ事の観測）に加えて、実際の 4面の rows を組む gfx2_pc98_pixels に 1 ケース足し、DRAW の GET が 0x0d を返す事まで見る。|rows まで番号検証を遅延、rows が 16 以上を拒む。|
|B-2|packed の DRAW（cpp 2 と 4。Trident の 565・XRGB の mode）に、面の右下へはみ出す HOSTDATA と左上が clip で削られる HOSTDATA、行の途中に鍵の画素を挟んだ SRCKEY 付きの HOSTDATA（鍵の後ろの区間が 2 つ以上）、READBACK。入力・出力の各行の有効 byte の次と末行の次に番兵。範囲の確かめは行幅 w×cpp で、末行の w×cpp が読めない入力と、末行だけ書込み不可の出力は INVAL（発行と書込み 0）。右下と左上の clip で進めた位置の画素が cpp 単位で元の画像と一致し、鍵は cpp バイトの値で比べ、鍵の後ろの区間は入力の start×cpp から読まれ、番兵は不変。|行幅を w で数える、clip の位置を画素数のまま足す、鍵を先頭 1 B で比べる、鍵の後ろの区間を start から読む。|
|B|gfx2_check_actual と単発 submit の SET_PATTERN、柄なし PAT、書込み不可な末行の READBACK、実面不適合を比較。照会時の割当・kick・wait・柄・dirty 更新は全て0（gfx2_check_actual の前に束で設定した柄の状態が、gfx2_check_actual の後も変わっていない事を次の束の先頭で見る）。|gfx2_check_actual で待ちを呼ぶ、単発間で柄を保持。|
|C-3（HAL SW）・F-1a（実 GF readback・native rows）|実 GF readback・HAL SW・native rows それぞれで、(sx,sy)=(3,2)、幅5・高さ3の行別画素を INDEX8 の1行帯へ読み、caller pitch=13 で返す。終端の各 rect=(3,2+y,5,1)、pitch=5、有効5B、kernel 帯末尾・caller padding・別 caller の番兵を照合。USER と常駐表（通常／USER frame を残した WM）で成功。末行だけ USER の PTE を書込不可にし、gfx2_check_actual/submit とも INVAL、全行の終端・書戻し 0回（範囲の確かめは B の planner）。常駐（WM）は TRUSTED（詳細8 §2.3、境目の表 S-C-1）で APP 帯の事前の番地検査を足さず、有効な領域で caller pitch・padding と保存 USER frame に影響されない事を照合する。|GF/SW に元 op を渡す、native に caller pitch を渡す、常駐で保存 USER frame を選ぶ。|
|C（INDEX8 の DRAW。今の gfx2_packed_sw の 3 命令で、既存の gfx2_packed_core・gfx2_pegc_draw・gfx2_trident_draw・gfx2_gf_display の照合を維持する）・F-1b（cpp 2・4、全命令、拡張）|同じ行に MONO の離れた1bit、閉区間鍵の COPY、外に未確定番兵 → 成功通知の区間と部分 present の実 front、穴の旧色、次の present で外の番兵を確認。旧 dirty のある穴はその旧 dirty の意味を保持。|外接矩形通知、全透過で dirty を消す。|
|C-2|通常 S を fmt 1..8 で作成→PUT→GET（A8・L8・1555 を含む。両 CPU）。GeForce で V を fmt 5..8 で作成すると NOSYS で確保 0。fmt 0 と範囲の外は INVAL。公開の caps の fmt_surface は S の 1..8 と提供者の V/G の和。heap が尽きた V の作成は今のとおり NOSPC。|S を提供者の形式で拒む、未提供の pool を INVAL か NOSPC で返す。|
|C|ROP3 の全真理値、ROP4 の bit7/bit0、柄の x=7/8 と y=7/8、双鍵の同番号と同RGB別番号、HOSTDATA/READBACK の padding 番兵 → 独立な期待 byte 列と一致。|P/S 入替、鍵端の排除、padding の転送。|
|C/F|両 CPU の公開 create→put→copy→get。INDEX8 番号1=RGB(1,2,3) を ARGB8888 に無鍵 COPY → byte 03 02 01 ff。ROP4 は rop=aa66、D=ff020201 なら mask bit=1 は00030002、bit=0 はff020201。A8=80 と ARGB8888 成分 mask も公開 create/put→COMPOSITE→get で照合。|異形式を元 cpp で memcpy、生番号を XOR、S を provider fmt で拒否。|
|C/F|負 dx=-1、元 L8=[0,200]→幅3 の双線形は元の出力 [0,100,200]、clip 後 [100,200]。横帯幅1でも同じ。ALPHA は黒の565先に premul R=15,A=128（ALPHA_PIXEL 有り）、opacity=128 → 最終R=8、raw=0800。MONO の帯境界を bit3、線の帯境界をタイに置く。|半画素減算を削る、ALPHA の元を先に565化、bit/線誤差を帯先頭で初期化。|
|C|COMPOSITE の src=a848290d、dst=c1381d2f、成分 mask=bbf16735。rule 0..12 の期待 ARGB は 00000000 7b441103 c1381d2f df59262c df492130 5d330d02 5d230806 1e110401 64151529 c148222b 7b340c07 8226192a ff7c2e32。各 W は下位 byte から GET。|RGB に一律 mask.A、rule の係数入替。|
|C-3|水平・垂直・斜め8象限・タイ・長さ0、mask=0/全幅/交互で FILL/COPY/LINE → 終点と非選択 bit が保持される。mask=0 は検証の後の成功で書込み・dirty 0、全幅は、この段で gfx2_extended が実行する組（CPU から見える通常面）で、80B の同じ命令と同じ画素と how。DRAW 宛の全幅は、C-3 では発行前 NOSYS、80B との画素の一致（同じ命令を 80B でも実行できる組）は F-1a（どちらも「gfx2_ext_caps と gfx2_extended の対」の行）。（HW 適合の tri 面と base/pitch 違いの面を隣接配置する部は段 E で、持越し。）|終点を含む、塗りだけ mask を無視、mask=0 を面の検証の前に返す。|
|C|定色と同じ premul 画素面、A8=0/1/127/128/254/255、成分マスク各1チャネル、全13規則 → 定色と面が一致。Over の S=(128,64,0,0)、D=(255,0,0,64)、A8=128 は (255,32,0,48)。565 の境界と palette 同距離は一度だけ量子化。|先に量子化、共通の mask.A を使う、元 RGB に α を二重乗算。|
|C-1（可視の通常面。gfx2_overlap_save）・F-3b（GX の T）|異なる sid が同じ backing の後続行を指す。両局所 y=0、dst.base=src.base+pitch と逆の組。先行 FILL で元行を0x11から0x72へ更新してから横・縦重複 COPY、ALPHA/STRETCH、mask が先の書込みと重なる合成 → FILL 後・対象命令の最初の PUT 前に元、旧先、mask、フィルタの隣接標本を同時に保存して計算した参照画像に一致。scratch 不足は NOSPC、書込み0。行幅×cpp が 16384 B を超える行（模型の提供者の面で、切り詰めた後の幅が 4097 画素以上の XRGB。4096 画素は 16384 B ちょうどで分割に入らない）を 1 画素ずらした COPY、鍵つき、ROP は横の区間に分かれて同じ画素になる。|局所 y だけで行順決定、束入口で画素を退避、退避を PUT 後へ移す、横の分割を外す。|
|D-b|画面端をまたぐ不透明 MONO、内側 CLIP、非安全な重複 COPY、丸めを表せない scale → GF preflight 不適合、CPU 可視面ではgfx2_check_actual=HOW_SW→HAL 単発 submit 成功、GX T=0。元 bit・端・外側番兵が参照と一致、GF 状態設定・LOST 0回。|MONO の端判定を emit だけに残す。|
|D-b|GF の戻りの 4 つの分け。①提供者の判定: 許可表が空の STRETCH で gf_v2_plan は NOSYS。②公開の形の照会 gfx2_check_op: 同じ STRETCH を V の pool で聞くと 0 で how=0、SYSMEM の pool で聞くと 0 で how=SW（どちらも NOSYS は返らない）。③実面で経路が無い命令（見えない V 宛の STRETCH）: gfx2_check_actual は 0/how=0、submit は発行前 NOSYS、done=0。④実面の有効な空操作（CLIP で全部切れた V 宛の STRETCH・FILL・COPY）: gfx2_check_actual は 0/how=SW、submit は成功で、提供者の check・emit の呼出しと fence の発行は 0、dirty 不変。|空の clip の実命令を提供者に渡す、形の照会が NOSYS を返す、空操作で fence を発行する。|
|D-b|純粋 geom に仮想元幅4097で sx=4095/4096・幅1、同一 DMA の半開区間の隣接/1B交差、倍率4095:1/4096:1を与え、各対の前者だけ許可。実面は幅4096以下、整列済みの隣接 allocation と同一 backing の交差 alias で試す。565、sr=(3,2,3,2)、dr=(1,1,3,2)、元6色を行ごとに変え、周囲を別色にして登録後の GET が6色の順と外側番兵に一致。負 dr、部分 clip、非等倍、filter、未登録候補は HW 発行0。登録は fixture が自分の許可表を組んだ走行で、製品の空の表の走行では形だけの照会（gfx2_check_op）も実命令も HW を選ばず発行 0。|12.4 切捨て、矩形だけで交差判定、sr 原点無視。|
|D-b/C|CPU 可視な GF 実面へ SET_PATTERN(10100000、透明 bg) と幅8 STRETCH を同じ raw 束で submit。GF emit=0、HAL SW の書込み区間は [0,1),[2,3)、他6画素不変。色柄・不透明 mono は全8画素。SRCKEY/DSTKEY の GX 単発 T は §5 F の HOW_NOSUPPORT 対照で各々通過画素だけ PUT。|柄束を単発化、透明区間を全面 PUT。|
|D-a|実 submit.c＋fence.c と遅延 backend。束の途中の HW の発行が失敗 → IO（提供者の元の rc が TIMEOUT でも NOSPC でも IO）、done は失敗の前までの件数、返す f は最新の発行済み f、query の failed_upto は失敗した f、adapter は LOST、後続の発行と再送は各0回。f1 を受理した後に次の emit が副作用前 NOSYS を返した対照は、予約を放棄して NOSYS/1 を返し、LOST にならない。|失敗の後に後続を発行する、副作用前の NOSYS で LOST にする。|
|D-a|先頭 1 件の HW を受理（f1）→次の emit が副作用前 NOSYS→束末の kick を故障させる。IO、done=1、fence=f1、adapter は LOST、wait(f1) は STALE、query の failed_upto=f1。kick が成功する対照は NOSYS/1 で LOST にならない。|rc が負の時に kick の故障を捨てる、失敗区間を記録しない。|
|D-a（CPU の辺）・D-c（V の DRAW の rows と present）|旧束の HW 書込み f1→新束先頭の CPU/native 読取り、旧束の HW 読取り f1→新束先頭の同期書込み。同期辺は f1 の完了後に実行し、画素が参照と一致する。待ちの中の新しい故障は IO、同期辺・後続0。既に失敗の区間に入っている f に当たった待ちは STALE で adapter 不変。|束内の発行だけを待つ、書込み前の last_read を無視、依存故障後に同期辺を呼ぶ。|
|D-b（提供者まで）|GF の INDEX8/565 V で別色柄→部分 mask FILL/COPY→全幅 COPY→別色柄。部分 mask の命令は、fixture が ex.planemask を入れた exec を gf_v2_plan・check・emit に直に渡す（公開の gfx2_extended と HAL の分け目を通さないので、D-b 単独で組める）。全幅の命令は既存の 80B の gfx2_check_actual・submit を通す。PATCOPY/SRCCOPY（ALU=3）と試験登録した非 copy（例 XOR=6）で custom/ALU_KEEP 呼出し0、低層 alu と正規化 mask を採取。各登録候補 ALU で全 S,D bit 対、mask=交互/その反転、選択 bit の結果と非選択 bit の保存を実画素 GET で検査。不合格組は提供者の判定が NOSYS で発行 0（HAL が SW にする元）。登録の前後で、32bpp・LINE・鍵・柄の部分 mask は提供者の判定が NOSYS のままで、次命令の ROP を検査。（Trident の鍵対照、鍵0xff、画面原点からずれた柄、逆向き線は段 E で、持越し。）登録の前後の gfx2_ext_caps の値と、印（ext2d_hw の bit1）を読む HAL の側の対照（印の無い提供者の判定に部分 mask を渡さない）は、この行では見ない。D-b の後に入る C-3 の受入（上の「gfx2_ext_caps と gfx2_extended の対」の行の許可表の部と印の対照の部）。|GF mask=~0u 固定。|
|D-c|模型の提供者（scan_pool が VRAM、VRAM の heap あり）で、bind → DRAW の backing は V で、公開の前に全画素 0（GET で照合）、S のページは増えない。scan_pool が VRAM でない提供者（v2 の表は持つ）、heap 不足、HOSTDATA か READBACK の片方が HW でない、ゼロ化の emit が副作用前 NOSYS、の各々は S に落ちて bind は成功。ゼロ化の発行か待ちの故障は IO・LOST で、V は返るか隔離に入り、alias と dirty は残らない。bind_screen の失敗と、切替の前の拒否で終わった mode の設定（abort。adapter は OK）は V をその場で返し、heap の割当と提供者の予約が bind の前に戻る。mode の設定が故障して停止も確かめられなかった時（LOST_HELD）の abort は、提供者の ctx はその場で返り、V は隔離に入って、回復の後の drain で heap と予約が戻る（それまで 1 面分残る）。旧 binding が V を持つ再 bind は、旧 V の依存の fence を物理の設定の前に待ち、その待ちが新しい故障を見つけたら mode の設定を呼ばずに負を返して新しい DRAW を公開しない（adapter は LOST、世代が進む）。同じ mode_set をもう一度呼ぶと、旧 binding は前の世代なので待たずに進み（STALE で止まらない）、提供者の mode_set に届いて回復し、adapter は OK に戻り、新しい DRAW（この回は S）が公開され、旧 binding が返されて旧 V の heap の割当と予約が戻る（その場か、drain の後）。その後の再 bind は V を採る。故障の後の最初の再試行で prepare が STALE を返さない事を見る。commit の後の旧 V はその場で返る。待たない解放（leave など）で未完の fence が残る V は隔離に入り、完了の後の drain で返る。LOST_HELD の間は binding ごと残る。V の DRAW 宛の密な FILL・COPY は HW で、commit の後に切り詰めた矩形が dirty、鍵つきと透明は rows の SW。C-3 が入っている時は、同じ密な FILL を全幅の mask の gfx2_extended で出しても HW で発行され（fence は backing、dirty は DRAW の切り詰めた矩形、rows の呼出し 0）、鍵つきの gfx2_extended は帯の候補（F-1a の前は発行前 NOSYS、F-1a から rows）。旧束の HW の書込みの後の rows と present は、その f の完了の後に呼ばれる。|公開の前のゼロ化を待たない、旧 V の待ちを commit の後に回す、失効した旧 binding の V を待つ（回復の mode_set に届かない）、LOST_HELD で V を heap に返す、解放の中で待つ、HW の DRAW 宛を dirty にしない、rows の前の待ちを外す、採らなかった V を残す。|
|D-d|実際の GF の部品（gfx2_gf_route の走行に足す。確定の下の層は gfx2_gf_transfer）。実効の DIRECT で head 0 と head 1 を bind → 両方の DRAW が V（desc の pool は VRAM、GF の台帳の予約と HAL の heap の割当が head ごとに 1 つ）、0 で始まる。DRAW に 2 矩形を PUT → 片方を present → その head の front にだけ出る（head 1 に head 0 の V を使わない）。front が home の時と、通常の V に切り替えた後の両方で、確定は V→front の COPY で出て画素が一致。bind の後に front を home→通常の V→home と替えても同じ binding で確定が通る。COPY が適合しない front は 2 つ見る。home の記述の pitch を整列から外した物は、COPY の発行 0、帯の読戻し → gf_draw_home で同じ画素。通常の V で pitch を 64 B の整列から 4 B ずらした物（同じ形式、byte の範囲は予約に収まる。形式は RGB565、確定する矩形は幅 640・高さ 8 の 1 帯 10240 B。行は 1280 B で 8 行は IFC の総量の条件の 12 行以下なので、force が無ければ transfer_ifc が真になり、IFC は pitch の整列で拒まれて確定が負になる。INDEX8 は IFC の形式が無く force の有無で経路が変わらないので、この対照に使わない）は、COPY の発行 0、帯の読戻し → M2MF を強制した転送で同じ画素が出て、IFC の発行は 0。どちらも LOST にならない。帯が取れない時と staging が無い時は NOSPC で dirty が残る。DRAW の GET は未確定の分も返す。DRAW 宛の素 FILL と同じ DRAW の中の COPY は HW で発行され、次の present の前に完了を待つ。staging が無い構成では V を採らず S。|head 0 の backing を head 1 に使う、適合しても S に固定、V の DRAW を native 表の判定に渡す、不適合の front で present が負を返す、適合の確かめを飛ばして COPY を出す、不適合の通常の V へ force 無しで upload する。|
|E（持越し。再開の時の受入）|実 T/accel.c と fake GE で BUSY 固定＋リセット成功/失敗 → 両方 IO、adapter は LOST、再送0。idle が期限前に出た対照だけ成功。|リセット成功を完了成功として返す。|
|E（持越し。再開の時の受入）|鍵付き COPY→無鍵 COPY。k=7、(S,D)=(2,3),(2,7),(7,3) の物理画素は SRCKEY で 2,2,3、DSTKEY で 3,2,3。実書込み通知の穴、idle 後の OPERMODE と後続画素を照合。透明柄は x=7/8 をまたぐ穴も照合。|比較状態を残す、事後差分で通知。|
|E（持越し。再開の時の受入）|clean な DRAW に DSTKEY で S=D=k を含める → GE 発行0、SW の同色画素が dirty に加わる。SRCKEY の S=D=k は SW を選んだ対照で対象 GE 発行0、 dirty 増分0。先行 FILL が D を k に変え、計画時に組を確定できない DSTKEY も対象 GE 発行0、SW は FILL 後の D で同色を含む通知を出す（命令別に採取）。別の GE 許可鍵で BLT idle 後の OPERMODE 復元だけ失敗 → IO、次命令の発行0。|同色セルを clean に残す、復元の失敗を成功として返す。|
|F-2|[境目の表 v4](GFX_LIB2_SHARED.md) の S-Q-1・S-Q-2 の満杯→空→借用、HW prefix→INVAL→次の同期、別 backing への単発再送を実 queue.c で検査。同期点が保存 f を 1 回待ってから進む事を、画素と rc で照合する。flush・待ち・enqueue の中の adapter_gen と fence_query の呼出しは 0 回で、呼び手の照合は gx_live の 1 回。借用 GX と MPEG の呼び手も同じ規則。|返却0で保存 f を消す、待ちの後に登録を照合し直す。|
|F-2（T は fixture の gx_op_fallback）・F-3b（実際の T の画素）|64/65件、8192/8193B、入力を呼出し後に変更。prefix 成功→NOSYS→単発 T→残り、単発 IO・NOSPC・STALE と prefix wait 失敗も注入（T/次の発行0）、how=0 と未発行 NOSYS だけ T=1。順序と各発行回数を照合（F-2 は fixture の gx_op_fallback が呼ばれた回数・渡った op・返した rc の伝わり方まで。製品の U/fallback.c を組んだ走行では how=0 が NOSYS で返り、残りは捨てられる。画素は F-3b）。束の NOSYS は done が 0（走査 1 の拒否）でも k でも同じ手順で、先頭の 1 件に「保存 f の待ち 1 回 → gfx2_check_actual を 1 回 → T か単発 submit を 1 回」を掛けてから残りを束で出す。束の前から f が非零でも打ち切らない。raw 柄束は分割0回。|prefix 再送、先行待ち失敗で T、USER VA を持越し。|
|F-2（T は fixture の gx_op_fallback）・F-3b（実際の T）|鍵付き単発を含む独立 queue で束内の HW prefix 受理後、対象命令の開始前拒否 NOSYS→GX が保存 f を 1 回待つ→gfx2_check_actual=HOW_NOSUPPORT→T=1。対照は同じ鍵・GF 不適合でも可視面でgfx2_check_actual=HOW_SW→HAL submit=1、T=0。単独の照会は両 how とも submit/T=0。|照会だけで再送開始、GF 拒否を HAL 拒否にする。|
|F-1a（raw359）・F-3d（GX T）|raw359 と GX T で、CPU から見えない V と借用 DRAW、帯と退避の確保の不足、辺の不適合を試す。NOSPC/NOSYS 時の未発行・T 再入0。V の GET と PUT の全辺で待ちを注入、4面/packed の端と行 padding、kernel の帯の末尾の番兵を照合。事前不足 NOSPC。raw359（F-1a）が通す帯は等寸の MASKED_ROP・COMPOSITE で、異形式の COMPOSITE（src が XRGB の見えない V、dst が INDEX8 の見えない V、幅 4096・高さ 3、mask 無しの Src。INDEX8 宛の PUT は PCI の側なので staging 有りの構成）は、src の役で断片が 2048 × 1 になり（dst の cpp だけで決めると 4096 × 3）、採取した全断片の役ごとの byte 数が 16383 B 以下で、発行前の照会に出た（役・方向・幅・高さ）の集合と実行の GET・PUT の集合が一致する。旧 D を読む密な命令（部分 mask の MASKED_ROP の FILL。dst の GET と PUT が同じ大きさ）で、dst の READBACK は通し同じ大きさの HOSTDATA だけ NOSYS を返す模型の提供者は、gfx2_extended が発行前 NOSYS で、GET・PUT の発行は 0（READBACK の照会で HOSTDATA の照会を省かない）。拡縮（STRETCH・ALPHA）の帯は raw359 に無いので、HAL の側は下の 2 行（F-1a の helper、F-1b の模型の DRAW）で見る。GX T（F-3d）は、異形式（src が XRGB・dst が INDEX8、幅 4096）と 4:1 の縮小の STRETCH・ALPHA、XRGB の双線形の幅 4096 → 2459 を実際の T で通し、採取した全断片の役ごとの byte 数が 8192 B 以下、gfx2_check_actual の照会に出た形と GET・PUT の形が一致、各断片の GET は自分の標本の矩形で、帯の末尾の番兵は不変。|一辺の待ちを削除、帯全体を書き戻す、帯の高さを dst の cpp だけで決める、照会の重複を方向を見ずに省く。|
|F-1a（helper の直の照合）|fixture が gfx2_band_shape・gfx2_band_rect を直に呼ぶ（80B の STRETCH・ALPHA の ex を gfx2_ext_exec に包んだ形。面は記述だけで、製品の経路・転送・提供者は通さない）。異形式（src が XRGB・dst が INDEX8、幅 4096）と 4:1 の縮小で、格子の全断片について、役ごとの標本の byte 数が 16383 B 以下で tile_bytes に収まり、標本の矩形は元の矩形の中。XRGB の双線形の STRETCH で幅 4096 → 2459（高さ 1）は、bw が 2459 → 1229（切捨ての半分）になり、断片の幅は 1229・1229・1（横の端数）、src の標本の幅は 2047・2048・2、tile_bytes の src は全断片の最大（2048 画素の 8192 B）。密な出力（等寸の定色の Src）の INDEX8 の幅 127・高さ 259 は、bh が 259 → 129（127 × 129 = 16383 B ちょうど）になり、断片の高さは 129・129・1（縦の端数）、bw は 127 のまま。gfx2_band_rect の戻りは、§2.1 の式で断片の両端の画素が引く標本（フィルタ付きは隣の標本まで、端は clamp）と一致する。|先頭の断片の標本の量で予約する、半分を切上げにする、高さより先に幅を縮める。|
|F-1b（模型の DRAW。照会と GET の一致）|模型の提供者（CPU から見えない通常の V を持ち、check と readback が受けた私有 exec の矩形と pitch を記録する）と、模型の packed の DRAW（INDEX8、幅 641 以上。rows が受けた矩形を記録する）。80B の双線形の STRETCH で、XRGB の V の (0,0,2564,8) を DRAW の幅 641・高さ 2 へ（4:1 の縮小。鍵と柄は無しで密）。bh は 2 → 1、bw は 641 → 320 になり、断片は幅 320・320・1（横の端数）× 2 行の 6 つ。src の GET は断片ごとに多行の矩形 1 つで、V の座標で (1,1,1278,2)・(1281,1,1278,2)・(2561,1,2,2)・(1,5,1278,2)・(1281,5,1278,2)・(2561,5,2,2)、帯の pitch は幅 × 4。発行前の照会（走査 1 と gfx2_check_actual）が check に出した READBACK の（幅・高さ）の集合は 1278 × 2 と 2 × 2 の 2 つで、実行の readback の集合と一致し、実行の矩形は上の 6 つ。tile_bytes の src は 10224 B（1278 × 2 × 4）で、帯の末尾の番兵は不変。DRAW への PUT は断片の矩形 6 つの rows で、画素は、同じ命令を CPU から見える面で HAL の SW に掛けた参照と一致する。V の check が 2 × 2 の形だけ NOSYS を返す模型では、gfx2_check_actual は 0/how=0、submit は発行前 NOSYS で、readback と rows の呼出しは 0。照会の回数は、gfx2_check_actual の 1 回の呼出しと、1 命令の submit の走査 1 のそれぞれで、V の check に READBACK の 1278 × 2 と 2 × 2 が 1 回ずつ（照会を呼ぶ所は gfx2_plan_band の 1 つ）。|GET を 1 行ずつに割る、照会を帯の 1 行の形で出す、照会を先頭の断片の形だけで出す、gfx2_plan_band を走査 1 の後にもう一度呼ぶ。|
|F-1a・F-3a|途中の故障と再送。疎な出力の拡張（鍵つきの MASKED_ROP の COPY と、mask 付きの OVER）で、1 本目の PUT が成功した後の 2 本目の PUT に NOSYS・NOSPC・IO をそれぞれ注入 → raw359 はどれも IO、adapter は LOST、1 本目の区間だけが書かれて通知済み。GX の gfx2_draw_extended は IO を返して T を呼ばず（T の呼出し 0 回）、済んだ区間は 1 回だけ描かれている（OVER が二重に掛かっていない）。発行前の辺の不適合は NOSYS で書込み 0、GX は T を 1 回。|途中の NOSYS をそのまま返す、IO の後に T へ進む、途中の故障で LOST にしない。|
|F-3c|入口ごとの広い幾何。幅 70000 の STRETCH（面に入るのは 100 画素）、端点が −40000 と 40000 の LINE、dx=−40000 から始まる MONO、広い ALPHA → 先行の queue を flush・待ちの後、元の値のまま T で実行し、画素は同じ幾何の参照と一致（帯幅を倍率の分母にしない、線の誤差列と mono の bit の原点が元の値のまま）。dx=−40000・幅 50000 の FILL と PUT、幅 40000 の模型で dx=−32767・幅 40000・元 sx=0 の COPY → 面に切ってから queue に積まれ（T の呼出し 0 回）、COPY は sx=32767・幅 1031 で鍵を保持し、PUT の入力が切った量だけ進んでいる。切って空になる FILL・COPY・PUT は成功で発行 0。寸法 0・元の矩形が元面の外・入力長の不足・面の外の GET は INVAL で発行 0。面の記述の幅を 40000 にした service 表の模型で、x が 32768 以上の断片が要る T は、最初の PUT の前に NOSYS（cast した座標の発行 0）。|広い幾何を cast して queue に積む、広い幾何を INVAL にする、切った時に src か入力を進めない、線・拡縮を切ってから積む。|
|F-3b|queue の命令が NOSYS で T に回る時（CPU から見えない V 宛の鍵つき COPY・STRETCH・ALPHA・LINE）、面は op の sid から、色表はその時点の表から引かれ、CPU から見える面に同じ命令を HAL の SW で実行した GET と一致する。借用 GX の面と screen も sid から引ける。GX の REUSE の作成は、1 画素と帯の 1 行の PUT・GET の 4 通りの照会のどれかが how=0 なら S に落ちる。|T の面を sid でなく最後に使った面から取る、片方向だけの V を再利用面に選ぶ。|
|F-3d|最後の受入。同じ幾何・同じ入力で、HAL の SW（CPU から見える S）と GX の T（見えない V）の GET が一致: 等倍でない STRETCH（最近傍とフィルタ付き、拡大と 4:1 の縮小）、ALPHA、COMPOSITE の 13 規則、部分 mask の MASKED_ROP。段 D-b から F-3b の前まで NOSYS だった「見えない通常の V 宛の STRETCH」が、この段では SDK の入口から通る。両 CPU のゲスト gfx2ext の拡張の部が同じ表示で終わる。|T の丸めを HAL と変える、縮小の標本を帯ごとに取り直す。|
|D-b（直接の gfx2_check_actual）・P2-2|非 CPU 可視の実 V に対する gfx2_check_actual の密な RGB565 の HOSTDATA は幅 32（行 64 B）・pitch=64、255/256行を直接照会し、PCI staging 無しで 255 行（16320 B）は HW、256 行（16384 B。IFC の総量の条件を外れる）は NOSPC。staging 有りでは 256 行も HW で、転送は PCI の側。1 画素の HOSTDATA（2 B。IFC の最小の行幅 4 B に足りない）も staging 無しで NOSPC。INDEX8 の V は IFC の形式を持たない（G/accel_surface.c の formats の ifc が 0）ので、255 行でも staging 無しは NOSPC、staging 有りは HW で転送は PCI の側。transfer_ifc が真で面が IFC・2D の条件を外す形（fixture が面の記述の pitch を外す）は、gfx2_check_actual が 0/how=0（可視でない V）で、直に呼んだ emit は発行 0 の同じ戻り。READBACK は staging 無しで NOSPC。照会の中の発行・待ち・staging への書込みは 0。|IFC 総量条件を落とす、適合と転送で別の述語を使う、判定の中で staging に書く。|
|F-1a（帯の断片）・P2-2|raw359 は CPU から見えない V 宛の定色 Src、mask 無し（密な出力。§2.3 手順5）で旧 D の GET 0。実 planner の各 PUT 断片 (rowbytes,rows) を採取し、どの断片も 16383 B 以下で、発行前の照会に出た形と転送列が一致する事を、2 つの走行で見る。①上限ちょうどと縦の端数: INDEX8 の幅 127・高さ 259。bh は 259 → 129 になり、断片は 127 × 129（16383 B ちょうど）が 2 つと 127 × 1 の端数で、照会に出る形はこの 2 通り。INDEX8 は IFC の形式を持たないので転送は PCI の側で、staging 有りで画素と PCI 側の byte が一致し、staging 無しでは発行前 NOSPC・全発行 0。②staging 無しで全断片が IFC: RGB565 の幅 90・高さ 183。bh は 183 → 91 になり、断片は 90 × 91（16380 B。行 180 B で、IFC の総量の条件 16383 / 180 = 91 行の上限）が 2 つと 90 × 1 の端数で、staging 無しで全断片が IFC で発行され、画素が一致する。横の端数は、高さを 1 まで縮めてから幅を縮めるので、縦の端数と同じ走行には出ない。横の端数の断片は拡縮の走行で見る（上の F-1a の helper の行の 1229・1229・1 と、F-1b の模型の DRAW の行の 320・320・1）。疎な出力は、旧 D を読まない命令で見る: SRCKEY 付きの MASKED_ROP の COPY（全幅の mask、rop 0xcc。src は CPU から見える RGB565 の S、dst は見えない RGB565 の V、幅 90）。GET は S の CPU の辺だけで、V の READBACK の照会と発行は 0 回。PUT の照会は帯の 1 行（90 × 1。180 B で IFC）と最短の 1 画素（2 B。IFC の最小の行幅に足りず PCI）の 2 通りで、staging 無しでは 1 画素の照会だけが NOSPC を返し、gfx2_extended は発行前 NOSPC・全発行 0。staging 有りでは同じ命令が通り、鍵で切れた 1 画素の区間は PCI の側で出て、その byte も照合する。mask 付きの Over のように旧 D を読む疎な命令は、V の READBACK が常に staging を要るので、staging 無しでは GET の照会だけで NOSPC になり、最短の PUT の照会の有無を戻りで分けられない。この対照には使わない。|実断片を1行扱いする、適合と転送で別の断片を使う、最短の断片を照会しない。|

実装受入のゲストは両 CPU で同一の小画像を作成→put→演算→get→部分 present（新設 userland/diag/gfx2ext.c。段 C-4 が 80B の部、段 F-3d が拡張の部。利用者の入口と表示の文言は両機種で同じ）。GET は DRAW、物理は別に画面採取で確認。Trident 鍵の向き（GE の設定列を記録する host 試験と、書込みを識別できる3組の物理画素の両方で判定する。根拠が揃わない向きは SW のまま受入可能）は段 E の物で、持越しの間は対象外。

## 6　既存検査と固定

2026-12-10 の main（d37fa8029）の tests/registry.toml の sources・mutations から引いた一覧（.claude/skills/os32-touched-checks/touched_checks.py の「直接」）。実装の各段は自分の差分で引き直し、出た検査を完走する。新設・変更検査は --mutate も完走する。どの段も c_dialect・src_owner・build_sources・include_layers・link_layers・gfx_provider_boundary、共通（H・lib）に触る段は ppc_common_compile を回す。最終変更後に両機種 make all、像の容量を確認。設計稿では実行せず、試験結果は実装段に帰属する。

変異は製品の文（registry.toml の replace と old）に掛かっている。段が文を動かす時は、同じ変更で replace と old・new を移した先に合わせる。下の表の「動く変異」は今の main で該当する物。新しいヘッダを取り込むソースを sources に持つ検査は、同じ変更で sources にそのヘッダを足す（検査の宣言の lint の出力に従う）。

|段|回す既存の検査（直接）|動く変異・直す期待|新設の検査|
|---|---|---|---|
|A|H/extended.c を sources に持つ 20 件: gfx2_cirrus_draw・gfx2_draw_abi・gfx2_gf_display・gfx2_gf_route・gfx2_mpeg_prefix・gfx2_mpeg_wait・gfx2_packed_core・gfx2_pc98_bind・gfx2_pc98_pixels・gfx2_pc98_window・gfx2_pegc_draw・gfx2_planar_budget・gfx2_planar_landing・gfx2_reserved_status・gfx2_trident_draw・gfx2_upload_copy ほか。sdk の側は kapi_sync・ring3_instructions・gfx2_abi・gfx2_kapi_guard・gfx2_caps_size。|長さの照合の文（header.bytes != sizeof(header)）に掛かる 3 件の old・new: gfx2_draw_abi の gfx2_reserved_length、gfx2_upload_copy の gfx2_upload_header_reread、gfx2_reserved_status の gfx2_reserved_status_allocate。gfx2_draw_abi と gfx2_reserved_status の fixture で、code 1・2 を 8 B で渡して NOSYS を見ている所を「8 B は INVAL、92/68 B は NOSYS」に直す。80B と gfx2_extended・gfx2_ext_caps・gfx2_check_actual・gfx2_present_draw の型は維持。|無い。探針は gfx2_draw_abi の fixture（tests/support/fixtures/gfx2_draw_abi/ の C の静的な探針と probe.rs）に足し、変異 gfx2_ext2d_field_swap（os32_gfx2_ext2d.h の src と mask の入替）と gfx2_ext2d_short（code 1 を 8 B で受ける）を gfx2_draw_abi に足す。|
|B-1|H/gfx2_int.h・H/gfx2_sw.h の型が変わるので、gfx2 の host の検査の全部（gfx2_int.h を sources に持つ 126 件）。H/submit.c を sources に持つ 30 件が中心: gfx2_backing_submit・gfx2_batch_snapshot・gfx2_cirrus_draw・gfx2_draw_abi・gfx2_fault_submit・gfx2_gart_visible・gfx2_gf_display・gfx2_gf_route・gfx2_how・gfx2_layer_issue・gfx2_mpeg_prefix・gfx2_of_session・gfx2_owner_release・gfx2_packed_core・gfx2_packed_prefix・gfx2_pattern・gfx2_pc98_bind・gfx2_pc98_pixels・gfx2_pc98_window・gfx2_pegc_draw・gfx2_shim・gfx2_submit_scan・gfx2_sync_publish・gfx2_trident_draw・gfx2_unsupported・gfx2_video_order。下段の gfx2_sw_* 11 件・gfx2_heap・gfx2_format_id・gfx2_enum_bounds。|H/submit.c から H/plan_actual.c へ文が移る変異（replace を移す）: gfx2_pattern の gfx2_pattern_skip、gfx2_pc98_pixels の gfx2_pc98_unchecked_data、gfx2_packed_core の gfx2_packed_put_planar_limit・gfx2_packed_no_sw_check。gfx2_check_one が無くなるので gfx2_draw_abi の gfx2_reserved_write_how は H/extended.c の gfx2_check_actual の how の書込みへ移す。H/submit.c に残す文（変異が掛かる）: gfx2_batch_snapshot_skip の run_one の呼出し、gfx2_submit_scan_skip の 2 走査の間、gfx2_unsupported_skip・gfx2_how_skip の NOSUPPORT→NOSYS、gfx2_backing_submit_skip の世代の照合、kick の条件の 4 件。上の runner と sources に H/plan_actual.c を足す（§4 の規則）。H/extended.c を H/submit.c 抜きで組む fixture（gfx2_mpeg_wait・gfx2_reserved_status・gfx2_mpeg_prefix が使う tests/support/fixtures/gfx2/wm_endpoint.h）の gfx2_check_one の模型は、gfx2_plan_actual の模型に替える。|無い（画素と戻りを変えない移設。既存の検査が全部通る事が受入）。|
|B-2|H/check_op.c を sources に持つ 30 件（B-1 の一覧に gfx2_gf_channel・gfx2_gf_range・gfx2_lost が加わる）。|gfx2_lost の gfx2_lost_skip（check の呼出しの文が戻りを保持する形に変わる）。gfx2_mpeg_prefix の gfx2_draw_key_low_bits（run_draw の鍵の比較が cpp の値になる）。gfx2_pc98_pixels に実際の 4面の rows の 1 ケース、gfx2_trident_draw（565・XRGB の DRAW）に cpp 2・4 の番兵のケースを足す（§5 の B の行）。|gfx2_plan_actual（tests/support/fixtures/gfx2/gfx2_plan_actual.c、tests/gfx/gfx2_plan_actual.py）。§5 の B の 4 行（束の最後の拒否と backend の負 rc、4面の番号、gfx2_check_actual と単発の比較）を実際の H/plan_actual.c・H/submit.c・H/check_op.c と模型の backend で見る。|
|C-1|gfx2_sw_fill・gfx2_sw_copy・gfx2_sw_rop・gfx2_sw_rop4・gfx2_sw_mono・gfx2_sw_hostdata・gfx2_sw_readback・gfx2_sw_stretch・gfx2_sw_ckey・gfx2_sw_alpha・gfx2_sw_line（各独立 ID）、gfx2_format、gfx2_format_id、gfx2_user_color、gfx2_draw_l0、gfx2_mpeg_prefix、H/session_palette.c を持つ gfx2_present_retry・gfx2_session_switch ほか 18 件、B-1 の submit の一覧。|sw_*.c の画素の文に掛かる 11 件（gfx2_sw_fill_fill_pixels・gfx2_sw_copy_overlap_pixels・gfx2_sw_rop_rop_pixels・gfx2_sw_rop4_mask_pixels・gfx2_sw_mono_mono_pixels・gfx2_sw_hostdata_keyed_pixels・gfx2_sw_readback_output_pitch・gfx2_sw_stretch_bilinear_pixels・gfx2_sw_ckey_key_endpoint・gfx2_sw_alpha_alpha_pixels・gfx2_sw_line_line_pixels）は、文が lib/gfx2_pixel.h へ移る物だけ replace を移す。量子化が移るので gfx2_user_color の 3 件（gfx2_user_color_count・gfx2_user_color_distance・gfx2_user_color_skip）の replace を U/color.c から lib/gfx2_pixel.h へ。gfx2_mpeg_prefix の gfx2_mpeg_prefix_active_truecolor・gfx2_mpeg_prefix_default_index8（U/surface.c）は文を残す。外接矩形だけの固定に実区間を追加。同じ面の交差の STRETCH・ALPHA を INVAL と見ている fixture の期待を「退避して成功」に直す。重複の向きの文（gfx2_sw_copy の gfx2_sw_copy_overlap_pixels、H/sw_ckey.c の同じ面の判定）は plan.descending を読む形に合わせる。行幅が GFX2_SW_ROW_BYTES を超える入力を INVAL と見ている gfx2_sw_* の fixture の期待を「横の区間に分けて成功」に直す。|gfx2_pixel_ops（ROP3 の全真理値・ROP4・柄の位相・双鍵・padding・異形式・INDEX8 宛の量子化。§5 の C の 3 行）、gfx2_overlap_save（§5 の C-1 の重複の行。実際の H/submit.c の run_one の退避と向き、横の分割。変異は「退避の前に PUT する」「局所 y だけで行順を決める」「束の入口で退避する」）。|
|C-2|H/surface.c を sources に持つ 42 件（gfx2_alloc_rollback・gfx2_alias_owner・gfx2_alias_update・gfx2_surface_state・gfx2_scan_release・gfx2_detach_failure・gfx2_free_order・gfx2_rebind・gfx2_register_twice・gfx2_owner_release・gfx2_shim・gfx2_sync_publish・gfx2_gart_visible・gfx2_backing_submit ほか）、H/caps.c を持つ 15 件（gfx2_caps_size・gfx2_of_pixels ほか）。|巻戻しと解放の文は動かさない（gfx2_alloc_rollback_overflow・gfx2_alloc_rollback_skip・gfx2_free_order_skip ほかの既存の期待と変異を維持）。gfx2_caps_size の公開の fmt_surface の期待に S の和。|§5 の C-2 の行は gfx2_pixel_ops に入れる（作成→PUT→GET）。|
|C-3|H/extended.h・H/extended.c の 20 件（A と同じ）、sys/kern/exec/shell_service.c を持つ 11 件（gfx2_draw_abi・gfx2_layer_park・gfx2_mpeg_prefix・gfx2_mpeg_wait・gfx2_pc98_bind・gfx2_pc98_window・gfx2_reserved_status・input_exec_boundary ほか）、sys/include/display_provider.h を持つ 49 件、sys/platform/pc98/gfx_selector.c を持つ 13 件、H/reserved_caps.c の 15 件。|gfx2_ext_copy を外すので、その呼出しの文に掛かる 7 件の old・new を copy_caller_bytes の形に直す: gfx2_upload_copy の 5 件（gfx2_upload_short_wait・gfx2_upload_short_issue・gfx2_upload_peer_recopies_header・gfx2_upload_header_reread・gfx2_upload_tail_recopies_header。fixture の代理の入口も同じ直呼びに）、gfx2_reserved_status の gfx2_reserved_status_overlay_tail・gfx2_reserved_status_reread_upload。gfx2_draw_abi の gfx2_reserved_first・gfx2_reserved_last は reserved_command の範囲の文を残せば動かない（code 1 の観測が「実行」に変わる分だけ fixture の期待を直す）。gfx2_draw_abi・gfx2_reserved_status の code 1・2 の期待を「正長で実行、gfx2_ext_caps は §2.4 の値」に直す。|gfx2_ext2d_entry（§5 の C と A/C の行。USER と WM thunk、正常・誤長・末尾不足、WM の alias の解決）、gfx2_masked_rop、gfx2_composite（§5 の C の 3 行）。gfx2_masked_rop には、§5 の「gfx2_ext_caps と gfx2_extended の対」の行の許可表の部と印の対照の部の走行（実際の G/gf_v2_preflight.c と、fixture の許可表・fixture の提供者の行）と、変異「登録の無い組を HW に出す」「表が空のまま now_hw を立てる」「部分 mask を mask を見ない判定へ渡す」を置く（D-b が先に入っている）。全幅の mask の gfx2_extended の DRAW 宛の対照（同じ行の段 C-3 の部。80B が run_packed で成功する packed INDEX8 の FILL と同じ内包 op が、gfx2_extended では発行前 NOSYS で面・fence・dirty 不変）と、見えない V の対照（check が 0 の組は HW で成功、check が NOSYS の組だけ発行前 NOSYS）も gfx2_masked_rop に置く。|
|D-a|B-1 の submit の一覧。H/fence.c は触らないので gfx2_cpu_end・gfx2_module_abi・gfx2_fence_order/failure/wrap は今の期待のまま回す。|gfx2_fault_submit: 変異 gfx2_fault_early_start_report・gfx2_fault_partial_start_report を外し、fixture の packets の「legacy／corrected」の分岐と期待 RED の出力（開始位置の伝達）を、今の戻り（どの故障の位置でも IO、done=1、返す f は最新の発行済み f、失敗の記録は予約した f）の 1 つの期待にする。download の「AS released at exit」の期待 RED も今の動き（V と staging は隔離のまま、退出で AS は返る）を通常の期待にし、runner の EXPECTED RED の受けと registry の limits を直す。gfx2_fault_start_before_reserve（失敗した予約が語を書かない）・gfx2_fault_missing_method_word・gfx2_fault_retained_reservation・gfx2_fault_reuse_held_backing・gfx2_fault_skips_zero_fence は残す。kick の条件の文に掛かる 4 件（gfx2_batch_kick_after_stop・gfx2_packed_stop_kick・gfx2_packed_drop_prefix・gfx2_mpeg_prefix_omit_kick）は文を残す。故障の後の submit の戻りを提供者の元の rc で見ている fixture があれば IO に直す。|gfx2_submit_fault（§5 の D-a の 3 行。実際の H/submit.c・H/fence.c と遅延 backend）。|
|D-b|G/gf_v2_ops.c を持つ 14 件（gfx2_fault_submit・gfx2_gf_channel・gfx2_gf_display・gfx2_gf_range・gfx2_gf_readback・gfx2_gf_route・gfx2_gf_transfer・gfx2_how・gfx2_layer_issue・gfx2_register_twice ほか）、G/accel.h の 26 件、G/accel_transfer.c・G/accel_rop.c の各 9〜12 件、build/geforce-module.mk の 10 件（gfx2_final_i1/i2/i3・gfx2_gf_detach・gfx2_layer_module_inputs ほか）。次命令の ROP 再設定を実出力で判定する。|G/gf_v2_ops.c から G/gf_v2_preflight.c へ文が移る変異: gfx2_gf_channel の gfx2_gf_mono_accepts_surface_edge、gfx2_gf_range の gfx2_gf_range_fill。gfx2_gf_transfer の gf_transfer_check_shape は check の中の呼出しの文（gf_v2_plan）に合わせる。gf_transfer_emit_rc・gfx2_gf_channel_skip・gfx2_gf_readback の 2 件・gfx2_layer_issue_clock_error_ignored は文を残す。GF の STRETCH の HW を見ている fixture（tests/support/fixtures/gfx2/gf_v2_ops.c。gfx2_gf_channel・gfx2_gf_range・gfx2_how）の期待を空の許可表の形に直す。host のリンクの単位: G/gf_v2_ops.c を SOURCES に直に並べる runner は tests/gfx/ の gfx2_gf_channel・gfx2_gf_display・gfx2_gf_range・gfx2_how・gfx2_layer_issue・gfx2_register_twice の 6 本（ほかに GF の一覧を別の所から引く gfx2_gf_route・gfx2_gf_transfer・gfx2_gf_readback・gfx2_fault_submit）。全部に G/gf_v2_preflight.c と G/gf_v2_tables.c を足す（許可表を差し替える走行は tables の代わりに fixture の表）。gf_v2_preflight.c が引く gf3_surface_check は、G/accel_surface.c を組んでいない runner（gfx2_how・gfx2_register_twice）にも足す。gf3_transfer_check は、実際の G/accel_transfer.c を組む runner（gfx2_gf_display ほか）ではそのまま解決し、組まずに gf3_upload・gf3_download を fixture の模型で持つ runner（gfx2_gf_channel・gfx2_gf_range・gfx2_how・gfx2_layer_issue・gfx2_register_twice）では同じ fixture に模型（0 を返し、staging は偽）を足す。registry.toml の各検査の sources も同じ並びにする。回す命令は検査ごとに python3 -B -m tests.infra.ci run --check <id>（上の 10 件と gfx2_gf_preflight）。|gfx2_gf_preflight（§5 の D-b の行。fixture が自分の G/gf_v2_tables の代わりの表を組む走行と、製品の空の表の走行）。|
|D-c|H/draw_bind.h は gfx2 の host の検査の全部（125 件）。H/draw_bind.c の 20 件、H/draw_dirty.c の 20 件、H/window_copy.c の 16 件、H/packed_sw.c の 16 件、sys/hal/gfx/gfx_core.c の 18 件（gfx2_session_switch・gfx2_pc98_bind・gfx2_planar_parent・gfx2_session_exit ほか）。|待ちは呼出しの前に 1 行足すだけなので、rows・present の呼出しの文に掛かる変異（gfx2_session_switch の gfx2_capture_draw_error、gfx2_pc98_bind の gfx2_pc98_omit_capture・gfx2_pc98_read_bound_scan、窓の cirrus_window_band_pitch・pegc_window_band_pitch・tri_window_pitch、gfx2_dirty_clear_busy・gf_display_clear_all_dirty）は動かない。H/draw_bind.c の bind の文に掛かる gfx2_packed_core の 7 件（gfx2_abort_keeps_reserved_ctx・gfx2_publish_reserved_draw・gfx2_stale_binding・gfx2_present_at_commit・gfx2_read_at_commit・gfx2_bind_during_flip・gfx2_ignore_bind_failure）は文を残す。|gfx2_draw_backing（§5 の D-c の行。模型の v2 の提供者で、候補の条件・取得・適合・ゼロ化・採否・abort・解放・故障）。|
|D-d|G/gf_draw_bind.c の 6 件（gfx2_gf_display・gfx2_gf_route ほか）、gfx2_gf_transfer。|G/gf_draw_bind.c の文に掛かる gfx2_gf_display の 4 件（gf_display_bind_head・gf_display_band_size・gf_display_release_ram・gf_display_bind_cpp）は、面をポインタにする直しで old が動く物を合わせる。gfx2_gf_route の走行 4（実効の DIRECT）の期待を「DRAW の pool は VRAM、GF の台帳の予約と HAL の heap の割当が 1 つ増え、S のページは増えない」に直す。gfx2_gf_display は模型の check が READBACK を断り、S に落として見る。G/gf_draw_transfer.c の gf_draw_present に掛かる gfx2_gf_transfer の変異（gf_transfer_front_head・gf_transfer_second_front_other_head・gf_transfer_front_cpp・gf_transfer_draw_origin）は、V の枝に適合の確かめが入る分だけ old を合わせ、gfx2_gf_transfer に「適合しない front の同期の経路」の走行と変異（不適合で負を返す、確かめを飛ばして COPY を出す、不適合の通常の V へ force 無しで upload する）を足す。force を外す変異が落ちるように、この走行の通常の V は RGB565 の幅 640・高さ 8（§5 の D-d の行。fixture の VRAM の模型をその分広げる）。|無い（gfx2_gf_route に走行を足す。§5 の D-d の行）。|
|E（持越し）|trident_sync、kdebug_display（trident_ge_reset_returns_success・product_counts_ge_command は維持）。|再開まで触らない。|—|
|F-1a|D-a・B-1 の submit の一覧、gfx2_gf_readback、gfx2_fault_submit、gfx2_sw_readback。|READBACK の枝が帯経由になるので、gfx2_fault_submit の gfx2_fault_skips_zero_fence（run_one の READBACK の後の文）を移した先に合わせる。gfx2_sw_readback の gfx2_sw_readback_output_pitch は私有 op の pitch の文に合わせる。C-3 が置いた「帯の要る組（DRAW を含む組と、HW 不適合で見えない V を含む組）の gfx2_extended は発行前 NOSYS」の期待（gfx2_masked_rop ほか）を「実行される」に直し（見えない V で check が 0 の組の HW の成功は C-3 のまま）、全幅の mask の gfx2_extended の DRAW 宛が、同じ命令を 80B でも実行できる組（PATCOPY の FILL）で 80B と同じ画素・dirty の範囲になる走行を足す（§5 の「gfx2_ext_caps と gfx2_extended の対」の行の段 F-1a の部）。|gfx2_transfer_edges（§5 の F-1a の行。S・D・V の辺、帯の番兵、待ちの注入、事前の NOSPC・NOSYS、照会と実行の矩形の一致。gfx2_band_shape・gfx2_band_rect を直に呼ぶ helper の走行と変異「先頭の断片の標本の量で予約する」「半分を切上げにする」「高さより先に幅を縮める」を含む）。|
|F-1b|gfx2_packed_core・gfx2_packed_sw・gfx2_pegc_draw・gfx2_cirrus_draw・gfx2_trident_draw・gfx2_gf_display・gfx2_gf_route・gfx2_of_session・gfx2_pc98_bind・gfx2_pc98_pixels・gfx2_pc98_window、詳細1/2 の rows と新旧の dispatch を通す。|H/packed_sw.c を外すので、そこに掛かる 5 件を帯の経路の対応する文へ掛け直す: gfx2_packed_core の gfx2_packed_sparse_clip（疎な区間の通知）・gfx2_packed_copy_forward（重複 COPY の向き）、gfx2_packed_sw の gfx2_packed_wrong_source（元面の取り違え）、gfx2_trident_draw の tri_copy_overlap（同じ向き）。gfx2_packed_no_width_limit は「1 枚の帯を超える幅が横の分割で通る」の照合（分割を外すと落ちる）に替える。検査 gfx2_packed_sw は帯の経路を組む形にする。ownership.mk の packed_sw.c の OWN_FILE の行を外す。|無い（上の検査に cpp 2・4 と全命令の走行を足す）。gfx2_transfer_edges に、§5 の F-1b の行（模型の提供者の見えない V を元にした模型の DRAW 宛の双線形の STRETCH）の走行と変異「GET を 1 行ずつに割る」「照会を帯の 1 行の形で出す」「照会を先頭の断片の形だけで出す」を足す。|
|F-2|gfx2_draw_l0、gfx2_mpeg_prefix（U/queue.c を持つ 2 件）、ring3_instructions。|変異 gfx2_draw_l0 の gfx2_draw_l0_query_gen と gfx2_mpeg_prefix の gfx2_mpeg_prefix_lose_io_fence を外す（STALE の後・IO の後の fence_query が無くなる。IO の後は adapter が LOST で、次に kernel を呼ぶ口が IO か STALE を返す）。gfx2_mpeg_prefix_forget_empty・gfx2_mpeg_prefix_retain_suffix・gfx2_mpeg_prefix_early_band_flush・gfx2_draw_l0_input_alias は文を残す。fixture の service 表の期待から、adapter_gen と fence_query の呼出しの回数（flush・待ち・enqueue ごとの registration）を外し、gx_live の 1 回にする。|gfx2_gx_queue（§5 の F-2 の行。実際の U/queue.c と、U/fallback.c の代わりの fixture の gx_op_fallback、service 表）。U/fallback.c を足すので、U の全部を並べる既存の runner（gfx2_draw_l0・gfx2_mpeg_prefix）の SOURCES と sources にも足す。|
|F-3a|gfx2_draw_abi（pc98・powermac）、gfx2_draw_l0、gfx2_mpeg_prefix、gfx2_final_i1/i2/i3、kapi_sync。|gfx2_draw_abi の探針（probe.rs・receiver.c）に gfx2_draw_extended の受け渡しを足し、変異 gfx2_ext2d_arg_order（Rust の宣言の src と aux の入替）を足す。回す命令は python3 -B -m tests.infra.ci run --check gfx2_draw_abi（両機種の行）。C の実体のリンクは両機種の make all（この枝番でゲスト gfx2ext に足す gfx2_draw_extended の 1 呼出しが、実際の SDK の記号を引く）。|gfx2_gx_extended（§5 の F-3a の行。実際の U/extended.c と欄23 の表の stub・KAPI の stub）。|
|F-3b|gfx2_draw_l0、gfx2_mpeg_prefix、gfx2_user_color、gfx2_gx_queue。|U/surface.c の REUSE の照会の文に掛かる gfx2_mpeg_prefix_vram_put_rop は文を残す（照会が 4 通りになる分、fixture の service 表の期待の回数を直す）。gfx2_gx_queue は製品の U/fallback.c を組んだ走行の期待を「T が動く」に直す。|gfx2_gx_band（§5 の F-3b の行。実際の U/band.c・U/fallback.c・U/queue.c・U/transfer.c と service 表）。|
|F-3c|gfx2_draw_l0、gfx2_mpeg_prefix。|U/transfer.c の 5 件（gfx2_mpeg_prefix_put_rop・gfx2_mpeg_prefix_mono_rop・gfx2_mpeg_prefix_alpha_rop・gfx2_mpeg_prefix_key_range・gfx2_mpeg_prefix_padded_rows）は文を残す。raw の範囲の外の幾何を INVAL と見ている fixture の期待を §2.3 の入口の表に直す。|gfx2_gx_band に §5 の F-3c の行の走行と変異を足す。|
|F-3d|gfx2_gx_band、gfx2_gx_extended、gfx2_staging_failure、c_dialect・ring3_instructions（ゲスト）。旧口の引退は詳細8。|gfx2_gx_extended の「T の口が NOSYS」の期待を「T が動く」に直す。|gfx2_gx_band に §5 の F-3d と F-1a・F-3d の行の GX の部を足す（HAL の SW の参照は同じ fixture の中で実際の H の演算を呼んで作る）。|

**実装の依頼に書く送り項目（sol の照合 r2・r3。段の依頼文に 1 行ずつ添える）。**

|段|送り項目|
|---|---|
|C-1|横の分割の受入は、模型の提供者の面で、切り詰めた後の幅が 4097 画素以上の XRGB（16384 B を超える行）で通し、分割を外す変異で落ちる事を見る。4096 画素は 16384 B ちょうどで分割に入らない（R3）。|
|C-3|部分 mask の分け目（印 ext2d_hw を読む gfx2_plan_route の枝）は、印の欄を足すこの枝番で入れる。B-2 には置かない（R4）。H/transfer_rows.c の edge_exec・gfx2_transfer_check・gfx2_transfer_rows（宣言は H/gfx2_sw.h）と H/plan_actual.c の gfx2_plan_band はこの枝番が置き、未結線の D・V の辺は gfx2_transfer_check の NOSYS で拒む（拒む所は gfx2_plan_band の 1 つ。F-1a が結線する）。C-3 で gfx2_plan_band を呼ぶのは gfx2_extended だけで、今の packed の INDEX8 の DRAW 宛の 80B の 3 命令は今の分岐のまま（gfx2_check_actual と submit の今の戻りを保つ。既存の gfx2_packed_core ほかが受入）。CPU から見える面の READBACK の帯の量は gfx2_plan_actual が plan に入れ、束の一括の確保へ渡す。|
|C-3|通常面の SW の READBACK が帯（1 行ずつの断片）を通るので、tests/support/fixtures/gfx2/gfx2_submit.c の期待を直す。試験 6 の SW の stub は、幅 2 の XRGB の出力（行 8 B）に命令 1 件分（80 B）を書いていて、帯の容量を越える。試験 10 は高さ 2 の READBACK で hook 1 回を期待している。stub の書込みを有効な行幅に収め、束の写し（試験 6）と後続の入力への反映（試験 10）は行単位の書込みで見る形にする（sol の照合 r4）。|
|C-3|§2.3 手順4 の「80B の経路は段 C で変えない」の例外（通常面の SW の READBACK は C-3 で S の辺の帯を通る）は本文に書いた。依頼にも 1 行添える（sol の照合 r4）。|
|C-3|mask が全幅でも、DRAW を含む gfx2_extended は C-3 では発行前 NOSYS（80B の native の枝と run_packed に回さない）。gfx2_plan_ext が、gfx2_plan_route の DRAW の枝（check_native・gfx2_packed_check の照会）の手前で分け、帯の候補を置いて gfx2_plan_band を 1 回呼ぶ。通常面は gfx2_plan_route が経路なしで戻った時だけ同じく帯の候補にする。C-3 で発行前 NOSYS になるのは帯の要る組（DRAW を含む組と、HW 不適合で見えない V を含む組）で、通常の V で check が 0 の組は見えない V でも HW で成功する（対照に置く）。全幅で 80B と画素・how が一致する受入は CPU から見える通常面で、DRAW 宛の一致は F-1a。mask=0 と空の clip は DRAW 宛でも成功の空操作（§2.2 の MASKED_ROP の⑤。C-3 の実装で見つかった食い違いの埋め）。|
|F-1a|C-3 が置いた「帯の要る組（DRAW を含む組と、HW 不適合で見えない V を含む組）の gfx2_extended は発行前 NOSYS」の期待を「実行される」に直す（見えない V で check が 0 の組の HW の成功は変えない）。全幅の mask の gfx2_extended の DRAW 宛は rows の辺で実行し、同じ命令を 80B でも実行できる組（packed INDEX8 の鍵・柄なしの PATCOPY の FILL。80B はこの枝番ではまだ run_packed）で、80B と画素・dirty の範囲が同じ事を見る。80B が受けない ROP の組は §2.2 の式で見る（C-3 の実装で見つかった食い違いの埋め）。|
|D-c|C-3 が先に入っている時は、gfx2_extended の DRAW を含む密な命令にも backing の V の HW の判定を結ぶ（gfx2_plan_ext の DRAW の分けの先頭。適合なら backing に役ごとの fence（宛先は last_write、読み元は last_read）、dirty は宛先が DRAW の時だけ。不適合（疎な出力、check が NOSYS、印の無い提供者への部分 mask）なら帯の候補で、F-1a の前は発行前 NOSYS・F-1a から rows。check のほかの負はその rc を発行前に返す。§2.4 の描画の項。C-3 の実装で見つかった食い違いの埋め）。|
|C-3・D-b|D-b の受入は提供者まで（部分 mask は fixture が ex.planemask を入れた exec を gf_v2_plan・check・emit に直に渡す。全幅は既存の 80B の gfx2_check_actual・submit）。公開の gfx2_extended・gfx2_ext_caps から見た登録の前後の対照と、印 ext2d_hw を読む HAL の側の対照（印の無い提供者の判定に部分 mask を渡さない）は、C-3 で受け入れる（§5 の「gfx2_ext_caps と gfx2_extended の対」の行の許可表の部と印の対照の部。走行と変異は C-3 の新設の検査 gfx2_masked_rop）。C-3 の依頼には「D-b が main に入っている事」を前提として書く（PM 決定 2026-12-11。段の順は C-1 → C-2 → D-a → D-b → C-3）（R10）。|
|F-1a|staging 無しで全断片が IFC になる境界の対照は、密な出力の命令で通す。COMPOSITE は mask 無しの Src・Clear だけが密（§2.3 手順5）で、定色 Src・mask 無しはこれに当たる。mask 付きや Over は疎で、最短の 1 画素の断片が staging を要る。IFC を持つのは RGB565 と 32bpp で、INDEX8 は常に PCI（staging が要る）。上限ちょうどの 16383 B と縦の端数は INDEX8 の 127 × 259（staging 有り）、staging 無しで全断片が IFC の対照は RGB565 の 90 × 183、横の端数は拡縮の走行（helper の直の照合と F-1b の模型の DRAW）で見る。最短の 1 画素の PUT の照会の対照は、旧 D を読まない疎な命令（SRCKEY 付きの MASKED_ROP の COPY、src は CPU から見える S）で通す。Over は旧 D の READBACK だけで staging を要る（R8）。|
|F-1a|80B の READBACK は、CPU から見える面でも先に提供者の断片を照会する（§2.3 の経路の表の READBACK の行）ので、模型の HW が CPU から見える SYSMEM の READBACK を受ける試験は HW のままで、HW の対照を見えない面へ移す必要は無い。gfx2_check_actual と submit の how も今のまま（gfx2_check_op との比較はそのまま通る）。変わるのは提供者に届く形で、判定は元の矩形でなく断片（bw × 1 と端数）、readback の呼出しは元の矩形 1 回でなく断片ごと（行数 × 横の断片の数）。tests/support/fixtures/gfx2/gfx2_submit.c の「HW の READBACK は 1 回」の期待（試験 30 の emits+readback_calls==1 と試験 36。登録検査 gfx2_how も同じ fixture の比較を回す）を、断片の数と画素の期待に直す。提供者が NOSYS を返す見える面は SW で、その断片の数と画素も見る（sol の照合 r4）。|
|D-d|適合しない通常の V の front の受入は RGB565 の幅 640・高さ 8（1 帯 10240 B）で通し、M2MF の強制（gf3_upload の第 5 引数）を外す変異で落ちる事を見る。INDEX8 は IFC の形式が無く、force の有無で経路が変わらない（R5）。|
|F-1a・F-1b|発行前の照会と実行は §2.3「断片の列挙」の同じ格子と gfx2_band_rect の矩形を使い、V の GET は多行の矩形のまま READBACK 1 つ。私有 exec は H/transfer_rows.c の edge_exec の 1 か所で 0 から作り（番号は READBACK か HOSTDATA、元の命令の番号と flags は載せない）、照会（gfx2_transfer_check）と実行（gfx2_transfer_rows）が共用する。照会を呼ぶ所は gfx2_plan_band の 1 つ（gfx2_plan_actual と gfx2_plan_ext が帯の候補に 1 回）で、省く重複のキーは役・方向・幅・高さ。F-1a の拡縮の部は gfx2_band_shape・gfx2_band_rect の直の照合まで、照会と GET の一致は F-1b の模型の DRAW で受け入れる（R2）。|
|F-3b・F-3c|T は GET・PUT の断片ごとに raw の範囲を確かめ、入らない断片は cast せず最初の PUT の前に NOSYS。今の提供者の caps と HAL の面の寸法の確かめでは起きないので、受入は寸法 40000 の service 表の模型（R11）。|
|F-3a|ゲスト gfx2ext に gfx2_draw_extended の呼出しを 1 つ足し（S への mask=0 の MASKED_ROP）、実際の SDK の記号を引く C のリンクを両機種で確かめる。拡張の画素の部は F-3d（R12）。|

**F-1a・F-1b を出す前に直す物（2026-12-10、sol の照合 r3。往復の上限の後、ユーザー決定「今のまま確定し A から出す」）— 確定（2026-12-11、sol 照合 4 回、ユーザー決定で 4 回目）。** この 5 件は段 F-1a・F-1b と、D-d・D-b の受入の各 1 行に効く。GX の T（F-3b・F-3d）の照会の形は HAL と同じ規則なので、同じ文に揃えた。ほかの段の実装の形は変えていない。直しの中身は末尾の「sol の照合 r3 の直し」。

|指摘|受け皿（埋めた節）|
|---|---|
|P1 R2（照会と実行の矩形）|§2.3「断片の列挙」（新しい段落）、「帯と区間」、gfx2_run_sync の段落、「READBACK」、手順4 の発行前の判定、手順8 の後の GX の帯。§4 の F-1a の行。|
|P1 R2（F-1a と F-1b の受入の分け）|§4 の F-1a・F-1b の行、§2.3「gfx2_plan_route の経路」の F-1b の行。§5 の「F-1a（raw359）・F-3d（GX T）」「F-1a（helper の直の照合）」「F-1b（模型の DRAW。照会と GET の一致）」の 3 行。§6 の F-1a・F-1b の行。|
|P2 R5（force を外す変異が落ちる大きさ）|§2.4「GF の DRAW を V に置く形」の確定、§5 の D-d の行、§6 の D-d の行、送り項目の D-d の行。受入の段は D-d（2026-12-10 の記録が「D-c の受入の 1 行」としていたのは、D-d の行の事）。INDEX8 は IFC の形式を持たないので、RGB565 の幅 640・高さ 8（10240 B）にした。|
|P2 R8（縦と横の端数）|§5 の「F-1a（帯の断片）・P2-2」の行（INDEX8 の 127 × 259 と RGB565 の 90 × 183 の 2 走行）、「F-1a（helper の直の照合）」の行、§2.3「断片の列挙」と手順4（密な出力の dst の形は最大 2 通り）、送り項目の F-1a の行。|
|P2 R10（ext2d_hw を読む HAL の側の対照）|§5 の「gfx2_ext_caps と gfx2_extended の対」の行の印の対照の部（D-b の後に入る C-3 の受入）、§4 の C-3 の行、§6 の C-3 の行、§5 の「D-b（提供者まで）」の行、§4 の D-b の行、送り項目の C-3・D-b の行。|
|指摘の外（R5・R8 と同じ根拠の追随）|§5 の「D-b（直接の gfx2_check_actual）・P2-2」の行を INDEX8 から RGB565 の幅 32（行 64 B）に替えた。§2.3 手順4 の「PCI に回る断片」に、IFC の形式が無い INDEX8 と 7168 B を超える行を書いた。|

## 7　未決

ユーザー判断を要する項目は 0 件。2026-12-10 の埋め直しで出した 2 件は PM が決めた（2026-12-10）。

- 未 map の G の辺（本人の GART の面を予約 V 経由で読み書きする辺。段 F-4 としていた物）は設計から外した。今の main では G は作成の時に本人の AS へ map され（H/surface.c の gfx2_surf_new）、破棄まで外れず、他人の G は S-C-1 で BUSY、GX は G を作らないので、この辺に届く製品の入力が無い。§2.3 の plan の via_v、work の予約 V、§5 の P2-1 の行と F の「未 map G」の句を外した。
- Trident の GE の経路（段 E 全体）は持越し。再開の条件は、Trident の DRAW か通常面を VRAM に置く設計が決まった時（§4 の E の行）。その間 Trident は全部 SW で、利用者の入口と画素は他機種と同じ。

詳細2 の改訂が要るとしていた 1 件は、詳細2 に反映済み（2026-12-10、PM 決定: 詳細3 の段 D の形を採り、詳細2 を合わせる）。

- [詳細2](GFX_LIB2_D2_DESIGN.md) §2.1 の binding の返却の文と §4 の決定④は、backing が提供者の ctx の中の S である前提で書かれていた。§2.4 で GeForce の DRAW の backing を HAL の V にすると、提供者の ctx は今のとおりその場で返るが、V は HAL の面の規則に従う（LOST_HELD の間と未完の fence が残る間は既存の隔離に入り、回復の後の drain で返る。§2.4 の「V の返し方」、§5 の D-c の行）。詳細2 のその 2 か所にこの趣旨が在る。

実装者が止まらないよう、次を決めておく。

- GF の部分 mask と scale の登録表（G/gf_v2_tables.c）は空で始める。実機の画素が一致した組だけを後から足す。空のままで D を受け入れ、gfx2_ext_caps の code1 の第2欄は0を返す。表に最初の組を足す変更で、sys/platform/pc98/gfx_selector.c の GeForce の行の ext2d_now の bit1 を立てる。
- H/transfer_rows.c の S の辺は段 C、D・V の辺は F の最初（F-1a）に結線する（§4）。
- 装置の故障と STALE の後、GX は rc を返すだけにする。取り直しは [詳細8](GFX_LIB2_D8_DESIGN.md) §2.3 の手順が持つ。
- 段 D-b の後、GeForce の STRETCH は許可表が空の間 HW を選ばない（今の main は HW で出す）。CPU から見える面は HAL の SW。CPU から見えない通常の V は、GX の T が入る段 F-3b まで SDK の入口が NOSYS を返し（段の期待。§4 の D-b）、F-3b からは T で通る。2026-12-05 のユーザーの選択（全機種で同じ画素）のとおり。

## 既存の直し (台帳の候補)

- 1件（段 D-a）。sys/hal/gfx/v2/submit.c（gfx2_submit）の束末の kick。今は rc が 0 の時だけ kick の故障を採り、失敗区間を記録しない。kick が故障したら、rc が NOSYS/INVAL でも IO にし、最新の発行済み f を gfx2_fence_commit_fail で失敗として記録する（§2.3 の表）。
- 1件（段 B-2）。sys/hal/gfx/v2/submit.c（check_one・run_draw）の、DRAW の HOSTDATA・READBACK の行幅。今は packed の DRAW でも 1 画素 1 B で数えるので、565・XRGB の DRAW（Trident・GeForce）では、入力・出力の範囲の確かめが行の半分・4 分の 1 になり、clip で切れた時の入力の位置と SRCKEY の比較が cpp の分ずれる（面の中に収まる鍵なしの PUT・GET は、提供者の rows が cpp で読むので今も正しい）。転送の cpp で数える（§2.3 手順1）。
- sys/hal/gfx/v2/fence.c の gfx2_fence_wait_k と refresh は直さない。[境目の表 v4](GFX_LIB2_SHARED.md) の S-F-1・S-F-2 の順（失敗区間の判定が先、新しい故障を検出した回は失敗を返す）になっている。

## 段 0 への問い

0件。

## SHARED への問い

0件。

## 確定時の PM の反映 (sol の CHECK.r6 より)
- P2・実 GeForce の故障応答は、実 `gf_v2_fence_state` に poll の故障を注入する fixture（tests/registry.toml の gfx2_fault_refresh）で通す。照合するのは今の fence.c の戻り（故障を検出した回は失敗、adapter は LOST、失敗した f の wait は STALE）。

**ユーザーの選択の反映 (2026-12-05)**　GeForce の拡大縮小は全機種で同じ画素を返す。ユーザー確認済み。

## シングルタスクの棚卸し (2026-12-06)
ユーザー指示 (2026-12-06)「設計書のシングルタスクで過剰な部分を訂正」による。本文は書き換え済み。

| 節 | 削った物 | 代わりに足りる物 |
|---|---|---|
| §1・§2.3 手順1・2・§3・§4 B | 束の入力行と柄の snapshot、柄の版、gfx2_input_view の snapshot 欄、H/submit_snapshot.c | 入口の範囲の確かめ 1 回と直読み。op は今の gfx2_submit の写し |
| §2.2・§5 C | gfx2_extended の header を再読しない事の確かめと変異 | 入口の範囲の確かめと正長の照合 |
| §2.3 手順4・§5 D | gf_plan が未回収の IRQ を調べて gfx2_check_actual で IO を返す経路。発行直前の故障の位置で返す f を分ける fixture | 入口の LOST の判定と、既存の gf2_fault_check・fence の待ち |
| §2.3 手順4・7・§3 | 失敗の後に V・staging・AS を「停止確認済みだけ解放、未停止は隔離」と分ける状態 | adapter の LOST（gfx2_adapter_lost）と既存の解放の経路 |
| §2.3 手順6・§4 D・§6 D | 対象の開始位置と kick 済みを低層から返す出力。GfxBackendV2 の署名の変更と内部 ABI の版上げ。同期辺の前の明示の kick。依存の f と返却 f の区別 | 今の run_one（INVAL/NOSYS は予約の放棄、他の失敗は commit_fail で LOST）。gfx2_cpu_begin・gfx2_surf_quiesce の待ち。提供者の fence_wait の kick |
| §2.3 手順8・末尾の表・§5 F | 待ち・query・dispatch の前後の登録と世代の再照合。STALE の後の query で IO と STALE を分ける分岐。待ち中の登録差替えの試験 | 同期点で保存 f を 1 回待つ。失効は kernel の各口の入口の STALE |
| §2.4「GE の完了と鍵」・§5 E | 復元の失敗の後の DRAW の隔離、通知の破棄、確定画像から新しい DRAW の bind と再描画の通知 | IO を返して adapter が LOST |
| r5→r6・§4・§5 冒頭 | fixture 先行の 3 行（失敗区間の下限と同一 refresh の通知順、対象 packet の開始位置、READBACK の停止失敗の後の隔離） | 今の fence.c・submit.c の戻り（IO・LOST・STALE）を照合する 1 行 |
| §5 D | 故障の注入点ごとの done と f の組、束末 kick の回数、別面の backing の保持、失敗の境界 f1/f2 を照合する 5 行 | 途中の失敗 → IO・LOST・後続 0 の 1 行と、依存の待ちを画素で照合する 1 行 |
| 確定時の PM の反映 | 同一 refresh の「f1 通知→未完宛先の閉鎖→f2 記録→LOST」の順の fixture と変異 | gfx2_fault_refresh の今の fence.c の戻りの照合 |

### 埋めた欠け
- §2.3（2026-12-06、K1c の洗い出し 35 件。詳細1 の同じ日の項目と同じ基準）: gfx2_check_actual の「柄設定をしない」「保持なし」は、次の公開の呼出しに効かないという意味（K1c は既存の check_one を共用し、static の柄は書かれるが頭で空にされる）。gfx2_check_actual は負 rc で how を書かない。submit の入口の拒否の順は本体の順で、USER の不正な出力先と ops の範囲は生成 wrapper の kill が先。SRCKEY は転送元の値で比べる。
- §2.3・§5（2026-12-06 の総点検）: READBACK の出力と後続の入力の重なりを拒む規則は、今のコードに無く、既存の fixture（gfx2_submit.c の試験 10）が重なった束の成功を固定していた → 規則を外した（拒まない。後続は READBACK が書いた値を読み、rows は下位 4 bit を書く）。
- §2.3 末尾の表・§2.4: 「#7」が指す先が本文に無かった → T の条件は §2.3 末尾の表、STALE・IO の後の取り直しは詳細8 §2.3 とした。GX は自動で再 bind・再送をしない。
- §4 C・F・§7: H/transfer_rows.c の D/V/G の辺は「揃った時点で結線」で、結線する段が決まっていなかった → F の最初に結線する。gfx2_ext_caps の SW 結線後の値は C の最後に返す。
- §2.2: COMPOSITE の mask 面の形式集合の登録が「実装段」だった → 段 C。
- §3: 各段の make all で起動 FD に載ることを確認する。
- §7: Trident の鍵の物理観測と GF の登録表が揃う前の受入が決まっていなかった → SW のまま（登録表は空のまま）で E・D を受け入れる。
- §4 fixture 先行: 実装済みかどうかと照合の範囲が書かれていなかった → main の gfx2_fault_submit・gfx2_fault_refresh で、今の戻りだけを照合する。
- 既存の直し: fence.c の wait と refresh の直しが台帳の候補に残っていた → 今のコードが S-F-1・S-F-2 の順なので fence.c は 0 件。束末の kick の故障の扱いが決まっていなかった → submit.c の 1 件。
- §2.3: 拒否の時の fence の出力が段0（最新の発行済み f）と食い違っていた → 全部の戻りで最新の発行済み f とし、束の結果ごとの表を置いた。
- §2.3 手順1: 同じ束の READBACK の出力が後続の入力を書き換える場合 → 今のとおり通す（走査1は番号の検査 1 回だけ。既存の gfx2_submit の試験 10）。
- §2.4: ge_poll の期限切れの戻りの記述が今のコードと違っていた → 期限切れの失敗を返す今の形に合わせ、E はそれを IO に写すだけにした。

### 後で削る候補（実装済みのコードと試験）
コードと試験は棚卸しでは直していない。2026-12-10 の埋め直しで、直す段を次のとおり決めた（§6）。
- userland/lib/gfx/v2/queue.c の gx_wait_prior・gx_flush_prior・gx_enqueue: 待ち・照会・enqueue の前後の registration の繰り返しと、STALE と IO の後の gfx2_fence_query。kernel の入口の STALE の 1 回で足りる。段 F-2 が §2.3 手順8 の形に替え、tests/registry.toml の変異 gfx2_draw_l0_query_gen・gfx2_mpeg_prefix_lose_io_fence を外す。
- tests/registry.toml の gfx2_fault_submit: 変異 gfx2_fault_early_start_report・gfx2_fault_partial_start_report と、開始位置の出力を待つ期待 RED。開始位置で戻りを分けない。段 D-a が外し、今の戻りを期待にする。gfx2_fault_start_before_reserve は、失敗した予約が push buffer に語を書かない事の照合で、開始位置の伝達に依らないので残す。停止を確認していない backing の再利用を見る gfx2_fault_reuse_held_backing も残す（早期の再利用は実害）。
- tests/registry.toml の gfx2_batch_snapshot の変異 gfx2_batch_snapshot_skip は外さない。束の op の写し（今の gfx2_submit の k_ops）で実行する事を見る変異で、設計から外した柄の snapshot の物ではない。段 B-1 は、この変異が掛かる run_one の呼出しの文を H/submit.c に保つ。

## 今の main への埋め直し (2026-12-10)

この文書は 2026-12-05 の main 3e9748338 に合わせて書いた。その後 K1c・K1a・K1b（全提供者）・L0 が main に入り、HAL・SDK・Trident・GeForce の形が変わった。sol が読み取りだけで照合した「実装に出したら止まる所」37 件（~/os32-tmp/run/gfx2-d3-gaps/GAPS.md。リポジトリの外）を、設計者が今の main（d37fa8029）のコードで確かめて 1 回で埋めた。ユーザー決定 2026-12-06（実装者に設計を埋めさせない）による。確定本文の方針・ユーザー決定・境目の表の公開の形は変えていない。変えたのは HAL の内部の型と関数の形、段の割り付け、検査の追従で、下の表の「決めた事」のとおり。同じ日に sol の照合 r1（要修正。P1 1・P2 11）の直しと PM の決定 2 件を入れた（表の後の「sol の照合 r1 の直し」）。境目の表への問いは 0 件のまま（struct gfx_provider に足す印 ext2d_hw・ext2d_now は kernel の側の提供者の表の欄で、scan_pool と同じ置き方。S-R-5 の「部品が渡す欄」には当たらない。native_screen・gfx2_binding の backing は HAL の内部の型）。27〜29（Trident の GE）は PM の決定で持越しにして閉じ、34 のうち未 map の G の辺は PM の決定で設計から外した（§7）。

詳細2 から送られた物の受け皿は次の所。§2.1 の「描画元と確定先」の表の GF の行 → §2.4「GF の DRAW を V に置く形」（19・20・21）。詳細2 §2.8 の GF の項（V は HAL が自分の面として取る、ゼロ化の手段、命令の宛先になった未公開の ctx の返し方）→ 同じ節の取得・ゼロ化・採否・abort。HAL の負 rc の保持（check_op.c）→ §2.3「backend の check の戻り」（07）。詳細2 §2.7 の、FILL・MONO・HOSTDATA・READBACK の実面の事前の判定と staging の NOSPC → §2.4「GF の共通判定」（22・26）。詳細2 §2.3 の経路の選択 → §2.3 手順4 と段 F-1a（12・34。G の本人の AS の mapping と予約 V 経由の切替は、未 map の G の辺を外したので持たない）。

|GAPS|直した箇所|決めた事|
|---|---|---|
|01|§2.2「段ごとの gfx2_extended の長さ」、§4 A、§5 A、§6 A|段 A が H/extended.c に番号ごとの正長の照合を入れる。code 1・2 は 92/68 B だけ NOSYS、8 B は INVAL（S-L-0 を型の公開の段から満たす）。|
|02|§1 の表、§2.2 の断片、§4 A|W・I は文書の記法でヘッダは unsigned long・int。既存の定義（header・番号・GX の型）を使い、新ヘッダは os32_gfx2.h と os32_gfx2_draw.h を取り込む。Rust は新 module を pub mod で足し既存の型を use。A は宣言まで、リンクの確かめは F-3a。|
|03|§2.2「段 C の入口の結線」、§6 C-3|3〜7・32〜42 の予約の枝は今のまま。gfx2_ext_copy を外した後は copy_caller_bytes の直呼びで、動画の fixture の代理の入口と変異 7 件を同じ形に移す。|
|04|§2.2「呼び手」の表、§4 C-3、§5 C|planner の呼び手は既存の gfx2_caller のまま（欄を足さない）。gfx2_extended は access から同名の欄を写す。wm_extended を gfx2_wm_enter で包み、alias の解決が中断中の USER の frame を拾わないようにする。|
|05|§2.3「gfx2_exec の入力の欄」と私有 exec の断片|cpu・cpu_pitch を残し、gfx2_input_view は作らない。設定は gfx2_plan_actual の 1 か所。帯の私有 exec は op・cpu・cpu_pitch・clip を揃えて置き換える。|
|06|§2.3「gfx2_plan_actual の境界」、手順2、§5 B|判定は柄を読むだけで static を書かない。SET_PATTERN の形を走査の状態へ写すのは呼出し側。gfx2_check_actual は何も残さず、「柄の更新 0」は文字どおりになる。|
|07|§2.3「backend の check の戻り」の表、submit の表、§5 B|0 は HW、NOSYS だけが「HW にしない」、ほかの負（INVAL・NOSPC・IO）はそのまま返す。走査 1 の負で LOST にしない（判定は純粋）。出力は done=0・最新の発行済み f。|
|08|§2.3 手順1、§5 B、§6 B-2|番号の検査は gfx2_plan_actual の中へ文のまま移す。試験 10 に加え、実際の 4面の rows を組む gfx2_pc98_pixels に 0x6d→0x0d の 1 ケース。|
|09|§2.3 手順1、§5 B（新しい行）、既存の直し|DRAW の HOSTDATA・READBACK の行幅・clip の位置・鍵を転送の cpp（4面は 1 B）で数える。段 B-2。cpp 2・4 の番兵は gfx2_trident_draw に足す。|
|10|§2.3「帯と区間」、手順3、型の断片|束の作業域は欄ごとの最大（gfx2_need）を走査 1 の後に 1 回確保し、束の終わりに確保した口が返す。帯は共通の断片（gfx2_band_shape が全位相の最大で容量を決め、gfx2_band_rect が断片ごとの矩形を返す）で、どの役も 16383 B 以下。退避の時点は命令の直前で、可視の通常面の退避は run_one（C-1）。backing の識別は (空間, 先頭) の組。|
|11|§2.3「gfx2_plan_route の経路」、手順5・6|経路は plan.route に 1 回決め、走査 2 は呼び直さない。画素の中身に依る条件は計画の時点で SW。走査 2 の負は、副作用前の拒否・STALE・それ以外は IO の 3 分け。|
|12|§2.3「READBACK」、手順4、§4 C-3・F-1a|READBACK の帯経由は、S の辺が C-3、V と D の辺が F-1a。出力は元の op の data・pitch へ直書き。HOSTDATA は帯を挟まない。|
|13|§2.1 の S の行、§4 C-2、§5 C-2（新しい行）|公開の caps に S の 1..8 の和を足すのは gfx2_caps。gfx2_surf_new は pool 別に見て、既知の形式でその pool に無い物は NOSYS、確保の失敗は今のとおり NOSPC。提供者の caps は V/G の形式のまま。|
|14|§2.3 手順3、§4 C-1、§6 C-1|check_op.c の 3 つの拒否と同面の交差の INVAL を C-1 で外し、同じ C-1 で run_one に退避と向き（plan.descending）、sw_*.c に横の分割を入れる。op 別の分け方（sw_table・sw_ckey・sw_rop）は今のまま。DRAW 宛の一般化は F-1b。|
|15|§2.3「色表」、§2.1 の段落|表と有効色数は gfx2_session_colors の 1 か所（colors が 16・256 なら gfx2_pal、0 なら既定の 256 色）。既定の式と量子化は lib/gfx2_pixel.h の 1 つで、GX も同じ関数を引く。|
|16|§2.3「帯と区間」「gfx2_extended の実行の順」、型の断片（gfx2_runs・view の ox・oy）、§5 F-1a・F-3a|SW は runs が非 NULL の時だけ区間ごとに put を呼ぶ。通知は PUT の成功の後・区間ごと。始めた後の負は STALE を除き LOST と IO で、NOSYS は発行前だけ（GX の T と二重に描かない）。通常面は外接の touched のまま gfx2_cpu_end へ。|
|17|§2.3 手順4、§5 の「C と詳細1/2 の DRAW」の行|C の DRAW の受入は今の gfx2_packed_sw の形（INDEX8 の 3 命令）の維持まで。拡張と cpp 2・4・全命令の DRAW 宛は F-1a・F-1b。|
|18|§2.2 の code 1 の planner の順、§2.3「部分 mask の候補」|文法 → 面と範囲 → 格納幅と mask の正規化 → m=0 の空操作 → 適合の判定（gfx2_plan_route を 80B と共用）。部分 mask を判定に出す相手は ext2d_hw の bit1 を持つ提供者だけ（v2 の表を持つ PEGC・of_fb は入らない）。|
|19|§2.4「GF の DRAW を V に置く形」、§4 D-c・D-d|scan_pool が VRAM の提供者で、HAL が gfx2_bind_prepare の中で V を取り（走査に出ていない新しい面）、双方向の適合を確かめ、native_screen の backing で提供者に渡す。外れたら S。callback の署名は変えない。|
|20|同上（ゼロ化・採否・V の返し方・abort・解放）、§7|ゼロ化は HAL が全面の FILL を出して完了まで待つ。V の返し方は destroy → 駄目なら隔離の 1 つで、待たない。LOST_HELD の abort の V は隔離に入り回復の後に戻る（詳細2 の §2.1 と決定④に反映済み。§7）。|
|21|同上（確定・描画・待ち）、§5 D-c・D-d|DRAW の役を backing に差し替えて通常面と同じ check・emit を通す。密な出力だけ HW、dirty は commit の後。確定は COPY の適合を確かめ、不適合の front は帯の読戻しの同期の経路（home は gf_draw_home、通常の V は M2MF を強制。home・通常の V・切替の後・整列を外した通常の V を受入に入れた）。rows・present の前に gfx2_draw_wait。|
|22|§2.4「GF の共通判定」の表と戻りの 4 つの分け、§4 D-b|入口は gf_v2_plan の 1 つ（新設 G/gf_v2_preflight.c）。実面の空の clip は HAL が成功の空操作にし、提供者に届く空の clip は形の照会だけ。許可表は別ファイル（G/gf_v2_tables.c）で、fixture が差し替える。|
|23|§2.3 手順6、submit の表|IO に写すのは走査 2 の出口の 1 か所。kick の故障に渡すのは kick の時点の issued。emit の失敗の行は「返す f は最新の発行済み、failed_upto は失敗した f」に分けた。|
|24|§2.3 手順6・7、§2.4 の旧 binding の待ち、§5 D の待ちの行|通常面は今の gfx2_cpu_begin、S の DRAW は待ち無し、V の DRAW は gfx2_draw_wait（D-c）、帯の V は transfer_rows（F-1a）。旧 binding の V の待ちは物理の設定の前（prepare）で、adapter が OK で今の世代の binding の時だけ。失効した旧 binding は待たずに回復の mode_set へ進み、成功の後に返す。返却の中では待たない。|
|25|§2.4 末尾の gfx2_ext_caps の段落、§4 C-3、§5 の gfx2_ext_caps と gfx2_extended の対の行、§7|gfx2_ext_caps の code 1・2 の hw と now_hw は struct gfx_provider の ext2d_hw・ext2d_now の印。基本 code は「使える組が 1 つ以上」の集約で、個々の組は gfx2_extended の戻りで分かる。段と登録表の前後で、照会の値と実行できる組を対で見る。|
|26|§2.4 の gf3_transfer_check、§2.3 手順4、§5 P2-2 の 2 行|IFC と staging の判定を発行の前に使う純粋な口。16384 B の境界は D-b の直接の gfx2_check_actual、帯の断片（16383 B 以下・端数・1 画素）は F-1a で見る。IFC の不適合は、transfer_ifc が偽なら PCI、真で面が外すなら拒否の 1 つ。|
|27|§4 E、§7|PM 決定（2026-12-10）で段 E を持越しにして閉じた。再開の条件は Trident の面を VRAM に置く設計が決まった時。その間 Trident は全部 SW。|
|28|§2.4「GE の完了と鍵」の末尾|同じ決定で持越し。再開する時の決めとして、面の照合の共用（ge_rect の式の純粋な口）、重複 COPY の向き、通知の元を書いてある。|
|29|同上|同じ決定で持越し。再開する時の決めとして、idle の後に OPERMODE を戻す口と TRI_E_TIMEOUT→IO の写し、旧 hook を変えない事、fake GE の鍵の向きの受け方を書いてある。|
|30|§2.3 手順8、§4 F-2、§6 F-2、後で削る候補|同期の規則の置換えは F-2 の 1 回で、gx_flush_prior・gx_wait_prior の全部の呼び手に同時に効く。変異 2 件を外す。|
|31|§2.3 末尾の単発の手順と表|束の NOSYS は done の値で分けず、先頭の 1 件を「待ち 1 → gfx2_check_actual を 1 → T か単発 submit」に掛ける。L0 の 2 つの打ち切りを外す。|
|32|§2.3 手順8 の後の入口の表、§4 F-3b・F-3c、§5 F-3b・F-3c|入口ごとに決めた: fill・copy・put は面に切って積む、get は面の外が INVAL、line・stretch・alpha・mono の広い幾何は T。NOSYS の命令から gx_band を組む元は op の欄・sid から引くハンドル・queue の所有領域・その時点の色表。|
|33|§2.3 末尾の GX の拡張の段落、§4 F-3a・F-3d|常駐は欄23、USER は KAPI を GX_CALL で 1 回。役ごとの面の確かめを列挙。gfx2_extended の NOSYS だけ T。GX は G を作らないので、G を渡す口は足さない。|
|34|§2.3 手順4・手順8、§4 F-1a・F-3b|辺の事前の判定は断片の形ごとに backend の check。作業域は確保した口が逆順に返す。始めた後の負は LOST と IO（再送しない）。REUSE の照会は 4 通り。未 map の G の辺は PM 決定で外した。|
|35|§2.3「帯と区間」、手順8 の後の段落、§5 P2-2・F-1a の行|帯は共通の断片で決め、どの役も HAL は 16383 B・GX は 8192 B 以下（bh、bw の順に切捨ての半分、最小 1、端数は clamp。容量は全位相の最大、照会と実行は断片ごとの矩形）。密は複数行・疎は 1 行。疎な出力は最短の 1 画素の断片も事前に判定。|
|36|§6 D-a・B-1、後で削る候補|gfx2_fault_submit は開始位置の変異 2 件と期待 RED 2 つを外して今の戻りを期待にする。start_before_reserve と保持の変異は残す。gfx2_batch_snapshot_skip は op の写しの検査なので残す（文を B-1 で保つ）。|
|37|§4 の冒頭の規則と各行、§6（D-b の host のリンクの単位、F-3a の両 CPU のリンク）|H は wildcard と OWN_FILE、G は部品の 2 つの一覧と OWN_COMPILE、U は両 CPU の wildcard と OWN_COMPILE。gf_v2_ops.c を組む runner ごとの足し方を §6 に書いた。Rust の宣言は gfx2_draw_abi の探針、C の実体は両機種のゲスト gfx2ext のリンクで確かめる。|

### sol の照合 r1 の直し (2026-12-10)
sol の照合 r1（~/os32-tmp/run/gfx2-d3-fill-rv1/REVIEW.md。リポジトリの外。要修正、P1 1・P2 11）の直し。sol が可とした 4 点（cpu・cpu_pitch の再利用、READBACK の直書き、80B の不可視の通常面の NOSUPPORT→GX の T、gfx2_ext_caps の提供者の印）は変えていない。

|指摘|直した箇所|直し|
|---|---|---|
|R1（P1）|§2.3「gfx2_extended の実行の順」「帯と区間」、GX の拡張の段落、§5 F-1a・F-3a|gfx2_extended の NOSYS は発行前だけ。始めた後の負は STALE を除き LOST と IO（辺が NOSYS を返しても）。GX は IO で T に進まない。1 本目の PUT の後に負を注入する受入を足した。|
|R2|§2.3「帯と区間」、型の断片、§5 F-1a|帯を共通の断片（gfx2_band_shape）で決める。各役の標本（拡縮の隣接を含む）が 16383 B を超える間、高さ・幅の順に半分にする。計画・照会・実行が同じ結果を使う。|
|R3|§2.3 手順3、§4 C-1、§5・§6 C-1|可視の通常面の退避（saved への写しと view の差し替え）と向き（plan.descending）を run_one に、16384 B を超える行の横の分割を sw_*.c に、どちらも C-1 に置いた。退避の前に PUT する変異は同じ段の gfx2_overlap_save。|
|R4|§2.3「部分 mask の候補」、§2.4 の候補の条件、§5 D-b|部分 mask を判定に出す相手は ext2d_hw の bit1 を持つ提供者だけ（v2 の表の有無では決めない）。DRAW を V に置く候補は scan_pool が VRAM の提供者。PEGC・of_fb が判定を受けない対照を受入に入れた。|
|R5|§2.4 の取得・確定、§4 D-d、§5 D-d、§6 D-d|V は走査に出ていない新しい面と明記。確定は COPY の適合を確かめ、適合しない front は帯の読戻しの同期の経路で必ず通す。home・通常の V・切替の後・不適合の front を受入に入れた。|
|R6|§2.4「V の返し方」・abort、§5 D-c、§7|完了済みの未公開の V も、LOST_HELD の間は既存の隔離に入れ、回復の後に戻すと明示した。受入の「heap と予約が元に戻る」を OK・LOST の時と LOST_HELD の時に分けた。詳細2 の §2.1 と決定④にも同じ趣旨を足した（§7）。|
|R7|§2.4 の旧 binding の待ち・commit と解放、§5 D-c|旧 V の待ちを物理の設定の前（prepare）に移し、返却の中では待たない。待ちが故障を見つけたら mode の設定を呼ばずに負を返し、新しい DRAW を公開しない。|
|R8|§2.3 手順4、§2.4 の gf3_transfer_check、§5 P2-2 の 2 行|16384 B の境界は D-b の直接の gfx2_check_actual で見る。F-1a は実際の断片の上限（16383 B）・端数・1 画素の PCI を見る。IFC の不適合の扱い（PCI に回すか拒否か）を判定と実行で 1 つにした。|
|R9|§2.4「GF の共通判定」、§4 D-b、§5 D-b（新しい行）|提供者の NOSYS、公開の形の照会の 0/how、実面で経路が無い時の NOSYS、実面の有効な空操作の成功を分けた。実面の空の clip は HAL が提供者に渡さない。|
|R10|§2.4 末尾、§5 の gfx2_ext_caps と gfx2_extended の対の行|基本 code の gfx2_ext_caps は「使える組が 1 つ以上」の集約と明記し、段（C-3・F-1a）と登録表の前後で、照会の値と実行できる組を対で見る受入を足した。|
|R11|§2.3 手順8 の後の入口の表と gx_op_fallback、§4 F-2・F-3a〜F-3d、§5・§6|F-2 は T の口（U/fallback.c）を fixture の物に差し替えて T の手前までを受け入れ、実際の T は F-3b。F-3 を 4 つの試験の単位に割った。入口ごとの広い幾何の扱いを列挙し、面の中の矩形は必ず raw 化できるので NOSYS の分岐は置かない。|
|R12|§4 D-b・F-3a、§6 D-b・F-3a|gf_v2_ops.c を組む runner ごとに、preflight・tables・accel_surface・gf3_transfer_check の足し方と検査の ID を書いた。Rust の宣言は gfx2_draw_abi の探針（両機種）、C の実体は両機種のゲストのリンクで確かめる。|

sol の照合点のうち直しに入れた物: B-2 は鍵の後ろの区間の開始（start×cpp）を対象に足し、右下と左上の clip・末行の権限・番兵を受入に書いた。D-b の STRETCH は、D-b から F-3b の前まで見えない通常の V の GX の経路が NOSYS になる事を段の期待に書き、F-3d で同じ幾何の HAL の SW と GX の T の画素を見る。

### sol の照合 r2 の直し (2026-12-10)
sol の照合 r2（~/os32-tmp/run/gfx2-d3-fill-rv2/REVIEW.md。リポジトリの外。P1 3 件、送り項目 6 件）の直し。

|指摘|直した箇所|直し|
|---|---|---|
|R2（P1）|§2.3「帯と区間」と型の断片、§5 F-1a|半分は各軸の整数の切捨てで最小 1、端数の断片は clamp。容量は格子の全部の列と行の標本の最大（全位相の最大）。断片ごとの矩形は gfx2_band_rect の 1 つで、予約・照会・実行の 3 か所が使う。双線形 4096→2459 の幅 1229 の断片（標本の幅 2047 と 2048）を受入に入れた。|
|R5（P1）|§2.4 の確定、§4 D-d、§5 D-d|COPY を拒まれる通常の V の front へは、M2MF を強制した転送（同じ形式で byte の範囲が合う時）で出す。force 無しの upload は IFC の整列で落ちる。受入の V を「pitch を 4 B ずらした同じ形式の通常の V」と指定した。|
|R7（P1）|§2.4 の旧 binding の待ち・commit と解放、§4 D-c、§5 D-c|待つのは adapter が OK で今の世代の旧 binding だけ。失効した旧 binding は待たずに回復の mode_set へ進み、成功の後の commit が返す。故障の注入の後の再試行が回復に届く所までを受入に入れた。|
|R3・R4・R8・R10・R11・R12|§6 の末尾の「実装の依頼に書く送り項目」、§4 の B-2・C-3・D-b・F-3a の行、§2.3 手順5・手順8 の後、§5 の該当の行|送り項目を段ごとに 1 行ずつ書き、本文も合わせた（部分 mask の分け目は C-3、D-b の受入は提供者まで、COMPOSITE の mask 無しの Src・Clear は密、T の断片の raw の範囲の確かめと NOSYS、F-3a の C のリンク、4097 画素以上の横の分割）。|

確かめ（設計者。2026-12-10、作業木 wt/docs-gfx2-d3、main d37fa8029。その後の main 1d2cf055e は詳細1・2 の文書だけで、対象のソースに差は無い）: コードは grep と該当の関数の読みで照合した。ビルドと host の検査は回していない（設計稿。試験結果は実装段に帰属する）。文書の検査 docs_links・docs_navigation・docs_source_refs・docs_status は作業木で PASS。

### sol の照合 r3 の直し (2026-12-11)
sol の照合 r3（~/os32-tmp/run/gfx2-d3-fill-rv3/REVIEW.md。リポジトリの外。P1 2 件・P2 3 件）の直し。2026-12-10 のユーザー決定「今のまま確定し A から出す」で、F-1a・F-1b を出す前に設計者が埋めて sol が照合する約束だった物。基点は main 713df4ef5（段 A・B-1 が入っている。gfx2_plan・gfx2_need・gfx2_work の型と gfx2_need_add・gfx2_work_reserve・gfx2_work_free は H/gfx2_sw.h と H/plan_actual.c に在り、gfx2_band_shape・gfx2_band_rect・gfx2_transfer_rows・gfx2_run_sync はまだ無い）。確定本文の方針・ユーザー決定・境目の表の公開の形は変えていない。

|指摘|直した箇所|直し|
|---|---|---|
|R2（P1。照会と実行の矩形）|§2.3「断片の列挙」（新しい段落）、「帯と区間」、gfx2_run_sync の段落、「READBACK」、手順4、手順8 の後の GX の帯、§4 F-1a|計画・照会・実行は 1 つの格子を回し、役ごとの矩形は gfx2_band_rect の戻りだけを使う。GET は断片 1 つ・役 1 つにつき多行の矩形のまま read 1 回（V の辺は READBACK 1 つ）。照会は同じ矩形を同じ私有 exec で出し、同じ役で幅と高さが同じ物だけ省く。「V の GET は帯の 1 行と端数」の文を外した。80B の READBACK は bh を 1 に固定した同じ格子。gfx2_band_shape・gfx2_band_rect を置く段を F-1a と書いた。|
|R2（P1。F-1a と F-1b の受入）|§4 F-1a・F-1b、§2.3 の経路の表の F-1b の行、§5 の 3 行、§6 F-1a・F-1b|F-1a の raw359 は等寸の MASKED_ROP・COMPOSITE だけなので、異形式の COMPOSITE（幅 4096、断片 2048 × 1）で照会と実行の一致を見る。拡縮の標本の部は、F-1a が gfx2_band_shape・gfx2_band_rect を直に呼ぶ照合（4096 → 2459 の 1229・1229・1 と標本の幅 2047・2048・2）、照会と GET の一致は F-1b の模型の DRAW 宛の双線形の STRETCH（2564 × 8 → 641 × 2。断片 6 つ、GET の矩形は 1278 × 2 と 2 × 2）で受け入れる。数値は H/sw_stretch.c の position の式で計算した。|
|R5（P2）|§2.4 の確定、§5 D-d、§6 D-d、送り項目 D-d|sol の案は INDEX8 の 640 × 16 行（10240 B）だったが、INDEX8 は IFC の形式を持たない（G/accel_surface.c の formats の ifc が 0。G/accel_transfer.c の transfer_ifc が最初に見る）ので、force を外しても経路が変わらない。同じ 10240 B を RGB565 の幅 640・高さ 8 で作る（行 1280 B、8 行 ≤ 12 行）。force を外すと IFC が pitch の整列で GF3_ERANGE を返し、確定が負になって落ちる。受入の段は D-d（M2MF を強制する gf3_upload は D-d の gf_draw_present）。本文の「第 4 引数」を第 5 引数の force_m2mf に直した。|
|R8（P2）|§5 の「F-1a（帯の断片）・P2-2」の行、「F-1a（helper の直の照合）」の行、§2.3「断片の列挙」・手順4、送り項目 F-1a|16383 B ちょうどと縦の端数は INDEX8 の 127 × 259（断片 127 × 129 が 2 つと 127 × 1）。INDEX8 は IFC に乗らないので、この走行は staging 有りの PCI の側で見て、「staging 無しで全断片が IFC」の対照は RGB565 の 90 × 183（断片 90 × 91 = 16380 B が 2 つと 90 × 1）に分けた。横の端数は拡縮の走行（helper の 1229・1229・1、F-1b の 320・320・1）。密な出力の dst の形は「最大 4 通り」でなく最大 2 通り。|
|R10（P2）|§5 の「gfx2_ext_caps と gfx2_extended の対」の行、「D-b（提供者まで）」の行、§4 D-b、送り項目 C-3・D-b|印 ext2d_hw を読む HAL の側の対照（印の無い提供者の判定に部分 mask を渡さない）と変異を、D-b の行から「gfx2_ext_caps と gfx2_extended の対」の行の合流後の部へ移した（後から入る方の段が、C-3 の新設の検査 gfx2_masked_rop に足す）。DRAW の check_native の分は同じ行の F-1a の部。D-b 単独の受入は、fixture が ex.planemask を入れた exec を提供者に直に渡す部と、既存の 80B の gfx2_check_actual・submit。|
|指摘の外（同じ根拠の追随）|§5 の「D-b（直接の gfx2_check_actual）・P2-2」の行、§2.3 手順4|IFC の総量の境界（255 行は HW、256 行は NOSPC）は INDEX8 では成り立たない（常に PCI）ので、RGB565 の幅 32（行 64 B）に替えた。D-b の依頼の前に sol の照合で見る。|

範囲の外で気づいた点（直していない。PM の判断待ち）: C-3 が D-b より先に main に入ると、合流までの間、GeForce の行は印 ext2d_hw の bit1 を持つのに、今の G/gf_v2_ops.c の判定（check_shape）は planemask を読まない。GeForce の V 宛の部分 mask の MASKED_ROP（FILL・COPY）が、mask を見ない判定で HW に出る。D-b を先に入れるか、C-3 の依頼で GeForce の行の bit1 を D-b と揃うまで立てないかを、C-3 を出す前に決める。→ PM 決定 (2026-12-11): D-b を C-3 より先に main に入れる (段の順は C-1 → C-2 → D-a → D-b → C-3)。C-3 の依頼に「D-b が main に入っている事」を前提として書く。

**照合 r1→r2 の変更（2026-12-11。sol の照合 r1 は ~/os32-tmp/run/gfx2-d3-f1fix-rv1/impl.log の末尾。リポジトリの外。要修正、P1 1・P2 3）。** 上の表の R10 の「後から入る方の段」は、下の 4 行目のとおり C-3 に替わった。

- P1 R2（私有 exec）: §2.3 の私有 exec の断片を、元の op を写す形から、H/transfer_rows.c の static の edge_exec が 0 から作る形に替えた（番号は READBACK か HOSTDATA、flags は 0、転送に要る欄だけ）。照会の口 gfx2_transfer_check を足し、照会と実行がこの 1 つの関数を通る。
- P2 R8（疎な対照）: §5 の「F-1a（帯の断片）・P2-2」の行の疎な命令を、mask 付きの Over から、旧 D を読まない SRCKEY 付きの MASKED_ROP の COPY（src は CPU から見える S）に替えた。staging 無しの NOSPC は最短の 1 画素の PUT の照会だけから出る。dst を読む条件を「断片の列挙」に書いた。
- P2 戻り値: §2.3 の経路の表の gfx2_extended の行と F-1b の行に、辺の判定の NOSYS（経路の不適合）は NOSYS、NOSPC（staging の不足）は NOSPC、その他の負はその rc と書いた。
- P2 R10（段の順）: PM 決定（D-b を C-3 より先）に合わせ、§4 の C-3 の前提に D-b を加え、D-b の行を「C-3 より先」にした。「後から入る方の段」の句（§4 D-b、§5 の「gfx2_ext_caps と gfx2_extended の対」と「D-b（提供者まで）」の行、送り項目）を C-3 に替え、§6 の C-3 の行の gfx2_masked_rop に合流の走行と変異を置いた。

**照合 r2→r3 の変更（2026-12-11。sol の照合 r2 は ~/os32-tmp/run/gfx2-d3-f1fix-rv1/REVIEW.r2.log の末尾。リポジトリの外。要修正、P1 1・P2 2）。**

- P1（重複を省くキー）: §2.3「断片の列挙」の照会の重複のキーを、役・幅・高さから役・方向（read か write）・幅・高さに替えた。旧 D を読む命令で、dst の READBACK が同じ大きさの HOSTDATA の照会を消さない。§5 の「F-1a（raw359）」の行に、HOSTDATA だけ拒む模型の対照と変異を足した。
- P2（gfx2_transfer_check の段と EDGE_NONE）: 宣言は H/gfx2_sw.h、edge_exec・gfx2_transfer_check・gfx2_transfer_rows は段 C-3 が置き、C-3 では D・V の辺に NOSYS、F-1a で結線する。EDGE_NONE は 0 で、照会の所はその辺を呼ばない。§2.3 の私有 exec の後の段落、§4 の C-3・F-1a の行、送り項目の C-3 の行。
- P2（照会を呼ぶ所）: 帯の形の決定と全辺の照会を gfx2_plan_band（H/plan_actual.c）の 1 か所にし、§2.3 に「辺の照会の所」の段落を置いた。呼ぶのは gfx2_plan_actual（80B の gfx2_check_actual と走査 1）と gfx2_plan_ext（gfx2_extended）だけで、位置は経路の候補の後・作業域の確保の前。「gfx2_extended の実行の順」から独立の照会の段を外し、経路の表は「候補にするだけ」と書いた。§5 の F-1b の行に照会の回数の観測と変異を足した。

**照合 r3→r4 の変更（2026-12-11。ユーザー決定「4 回目で直して確定 (推奨)」で往復を 1 回足した。sol の照合 r3 は ~/os32-tmp/run/gfx2-d3-f1fix-rv1/REVIEW.r3.log の末尾。リポジトリの外。要修正、P1 1・P2 2）。**

- P1（今の packed の経路）: gfx2_plan_band を呼ぶ命令を段ごとに書いた。C-3 は gfx2_extended だけ、F-1a から 80B の READBACK、F-1b から ROUTE_BAND の候補の全部。今の gfx2_packed_check が選ぶ packed の INDEX8 の DRAW 宛の 3 命令は、F-1b で載せ替えるまで今の分岐（run_packed）のままで、未結線の EDGE_ROWS に当てない。§2.3「辺の照会の所」・経路の表・gfx2_plan_actual の境界、§4 の C-3・F-1a・F-1b、送り項目の C-3。
- P2（V の 80B の READBACK）: 経路の表に READBACK の行を足した。F-1a からは gfx2_plan_route は backend の check を呼ばず候補（見える面は ROUTE_SW、見えない V は ROUTE_HW）だけ決め、提供者への照会は gfx2_plan_band の断片だけ。§4 の F-1a。
- P2（S の READBACK の帯の量）: C-3 では gfx2_plan_actual が ROUTE_SW の READBACK の plan に tile_w・tile_h・tile_bytes[0]（幅は切捨ての半分の規則）を入れ、走査 1 の gfx2_need_add と束の一括の確保が帯を取る。F-1a で gfx2_band_shape に移す（値は同じ）。§2.3「READBACK」、§4 の C-3。

**照合 r4 の後の直し（PM 決定 2026-12-11、指示の外の決めを外す。sol の照合 r4 は ~/os32-tmp/run/gfx2-d3-f1fix-rv1/REVIEW.r4.log の末尾。リポジトリの外。r3 の 3 件は解消、新しい P1 1・P2 2・P3 1）。**

- P1（READBACK の見える面）: 設計者が r3→r4 で指示の外に決めた「F-1a からの READBACK は、元が CPU から見える面なら照会せず ROUTE_SW」を外した（上の r3→r4 の 2 行目の「見える面は ROUTE_SW」はこの行で置き換わる）。読み取りの lock で map 済みの GeForce の VRAM は CPU から見え、今の READBACK はその時も HW を選ぶので、一律の SW は gfx2_check_actual を HW から SW に変え、D-b の staging の不足の NOSPC も迂回する。sol の推奨の形にした: 見える面も先に提供者の断片を照会し、全断片が 0 なら HW、NOSYS の時だけ見える面の SW、他の負はその rc。§2.3 の経路の表の READBACK の行、「辺の照会の所」の 1 と 4、§4 の F-1a。
- P2（gfx2_submit.c の試験 6・10。C-3 に添える）: 送り項目の表に C-3 の行を足した（SW の stub を有効な行幅に収め、行単位で見る）。
- P2（gfx2_submit.c の HW の READBACK 1 回の期待。F-1a に添える）: 上の P1 の直しで見える面も HW を先に照会するので、「HW の対照を見えない面に置く」は要らなくなった。送り項目の表の F-1a の行は、提供者に届く形が断片になる事（判定の矩形と readback の回数）に合わせて期待を直す、と書いた。
- P3（手順4 の文。C-3 に添える）: §2.3 手順4 の「80B の経路は段 C で変えない」に、通常面の SW の READBACK は C-3 で帯を通る例外を本文に書いた。送り項目にも 1 行。

確かめ（設計者。2026-12-11、作業木 wt/docs-gfx2-d3-f1fix、main 713df4ef5）: コードは grep と該当の関数の読み（G/accel_transfer.c の transfer・transfer_ifc、G/accel_surface.c の formats・gf3_surface_check、G/accel_ifc.c の gf3_ifc、G/gf_draw_transfer.c の gf_draw_present、H/sw_stretch.c、H/plan_actual.c、H/submit.c、H/draw_bind.h の native_ops）で照合した。断片の数値は H/sw_stretch.c の式を写した手元の計算で、製品のコードでは回していない（gfx2_band_shape・gfx2_band_rect はまだ無い）。ビルドと host の検査は回していない。

### C-3 の実装で見つかった食い違いの埋め (2026-12-11)
段 C-3 の実装者が止まった 1 件（~/os32-tmp/run/gfx2-d3-c3/LINK_LIST.md。リポジトリの外）の埋め。基点は main c64451923（C-1・C-2・D-a・D-b が入っている。D-c はまだ無いので、今の DRAW に HW の経路は無い）。確定本文の方針・ユーザー決定・境目の表の公開の形は変えていない。

|食い違い|選んだ形|直した箇所|
|---|---|---|
|packed INDEX8 の DRAW 宛の全幅の mask（planemask=0xff）の MASKED_ROP（内包 op は鍵・柄なしの FILL、ROP=PATCOPY。80B は tests/support/fixtures/gfx2/gfx2_packed_core.c の同じ命令で、gfx2_check_actual が how=SW、submit が run_packed で成功する）を gfx2_extended で出す時、§2.2 の MASKED_ROP の⑤と §5 の線・mask の行は「全幅なら 80B と同じ判定・画素・how」、§2.3 の経路の表と §5 の「gfx2_ext_caps と gfx2_extended の対」の行は「C-3 の gfx2_extended で DRAW を含む組は発行前 NOSYS」を求め、同じ入力で両方は満たせない。|実装者の案 1。DRAW を含む gfx2_extended は、mask の幅に依らず帯の候補で、80B の DRAW の native の枝と今の packed の分岐（run_packed）の戻りを使わない。C-3 では全幅でも発行前 NOSYS（面・fence・dirty 不変）、F-1a から rows の辺で実行し、同じ命令を 80B でも実行できる組では 80B と同じ画素。「全幅は 80B と同じ判定・画素・how」の対象は通常面（C-3 の受入は CPU から見える通常面）。分けは gfx2_plan_ext が、gfx2_plan_route の DRAW の枝の手前で持つ（D-c からは backing の V の HW の判定が先）。mask=0 と空の clip は DRAW 宛でも成功の空操作のまま。|§2.2 の MASKED_ROP の⑤、§2.3 の「gfx2_extended の実行の順」・経路の表（DRAW の native の行と gfx2_extended の行）・「辺の照会の所」・段の割り付け、§4 の C-3・F-1a の行、§5 の「gfx2_ext_caps と gfx2_extended の対」の行（C-3 の対照と F-1a の一致、変異の句）と線・mask の行、§6 の C-3・F-1a の行と送り項目の C-3・F-1a・D-c の各 1 行。照合 r1→r2 で §2.3「部分 mask の候補」、§2.4 の描画の項、§4・§5 の D-c の行。|

理由: gfx2_extended の実行が持つ経路は HW の発行の枝・見える面の SW・帯の 3 つで、native の枝と run_packed を gfx2_extended に結ぶ段は §4 に無い。案 2 は、F-1b で外す run_packed を C-3 の gfx2_extended に結び、「DRAW を含む組は NOSYS」と gfx2_ext_caps の now_sw の段ごとの中身（§2.4 末尾）に全幅だけの例外を足す事になる。同じ命令を 80B が実行できる組（今の packed の INDEX8 の DRAW では PATCOPY の FILL と等寸の SRCCOPY の COPY、ほかは native が受ける組）は、全幅の mask なら 80B で出せる。80B も受けない組（PATCOPY 以外の ROP の FILL など）は C-3 の前から DRAW 宛の手段が無く、C-3 で減る物は無い（F-1a で gfx2_extended から通る）。

同じ文の読みを揃えた物（新しい決めではない）: §5 の「見えない V を含む組は発行前 NOSYS」は、経路の表の通常面の行のとおり「HW で全部済まない組」の事で、通常面の check が 0 の組（全幅の mask と、許可表に登録した部分 mask）は見えない V でも C-3 から HW で発行される。

確かめ（設計者。2026-12-11、作業木 wt/docs-d3-c3gap、main c64451923）: H/plan_actual.c の gfx2_plan_route（先頭の空の clip の枝、DRAW の check_native と gfx2_packed_check の枝）と H/submit.c の run_one（ROUTE_BAND は run_packed、ROUTE_NATIVE・ROUTE_SYNC は run_draw）を読んで照合した。ビルドと host の検査は回していない（設計の埋め。試験結果は実装段に帰属する）。

**照合 r1→r2 の変更（2026-12-11。sol の照合 r1 は ~/os32-tmp/run/gfx2-d3-c3gap-rv/REVIEW.r1.log の末尾。リポジトリの外。要修正、P1 2・P2 2。元の食い違いは解消、mask=0 と空の clip の扱いは可）。**

- P1（帯の候補を置く所）: gfx2_extended の帯の候補を置くのは gfx2_plan_ext の 1 か所にした。DRAW を含む命令は gfx2_plan_route の DRAW の枝（check_native・gfx2_packed_check の照会）の手前で分け、通常面は gfx2_plan_route が経路なしで戻った後に、帯の候補を置いて gfx2_plan_band を 1 回呼ぶ。gfx2_plan_route は gfx2_extended を見分けない。§2.2 の MASKED_ROP の⑤、§2.3 の経路の表の gfx2_extended の行・「部分 mask の候補」・「辺の照会の所」、送り項目の C-3。
- P1（backing の V の HW の順）: D-c からは、gfx2_extended の DRAW を含む密な命令も帯の候補より先に backing の V の HW の判定を通す。適合なら backing に fence・DRAW に dirty、不適合なら帯の候補で、F-1a の前は発行前 NOSYS・F-1a から rows。結ぶのは C-3 と D-c のうち後から入る段。§2.2 の⑤、§2.4 の描画の項、§4・§5 の D-c の行、送り項目の D-c。
- P2（見えない V の変異と対照）: 変異と送り項目を「帯の要る組（DRAW を含む組と、HW 不適合で見えない V を含む組）」に絞り、通常の V で check が 0 の組が見えない V でも HW で成功する対照を置いた。§5 の「gfx2_ext_caps と gfx2_extended の対」の行、§6 の C-3・F-1a の行、送り項目の C-3・F-1a。
- P2（80B で代わりに出せる組）: 「全幅なら 80B で出せる」と F-1a の画素の一致を、同じ命令を 80B でも実行できる組（今の packed の INDEX8 は PATCOPY の FILL と等寸の SRCCOPY の COPY。H/packed_sw.c の gfx2_packed_check）に限った。80B が受けない組の画素は §2.2 の式で見る。§2.2 の⑤、§5 の 2 行、§6 の F-1a の行、送り項目の F-1a、上の理由の段落。

**照合 r2→r3 の変更（2026-12-11。sol の照合 r2 は ~/os32-tmp/run/gfx2-d3-c3gap-rv/REVIEW.r2.log の末尾。リポジトリの外。要修正、P1 2・P2 1。r1 の 4 件は解消。往復の最後の回）。**

- P1（帯の候補の範囲）: 「gfx2_plan_ext が置く」のは gfx2_extended の帯の候補と範囲を書いた。80B の DRAW の帯の候補は経路の表のとおり gfx2_plan_route が返す（F-1b からは gfx2_plan_actual が gfx2_plan_band へ渡す）。§2.2 の MASKED_ROP の⑤、§2.3 の経路の表の gfx2_extended の行。
- P1（fence と dirty の役）: backing の V の HW で、fence は役ごと（宛先は last_write、読み元は last_read）、dirty の更新は宛先が DRAW の時だけ。DRAW が読み元だけの命令は DRAW の dirty を変えない（上の r1→r2 の 2 行目の「backing に fence・DRAW に dirty」はこの行で置き換わる）。§2.4 の描画の項、送り項目の D-c。
- P2（帯へ進む条件）: backing の V の HW の判定から帯の候補へ進むのは、不適合の条件（疎な出力、check が NOSYS、印の無い提供者への部分 mask）の時だけ。ほかの負（NOSPC・IO・INVAL など）は発行の前にその rc を返し、未結線の辺の NOSYS に置き換えない。通常面の gfx2_plan_route の負の戻りも同じ。§2.2 の⑤、§2.3 の経路の表の gfx2_extended の行、§2.4 の描画の項、送り項目の D-c。

**D-c の実装で見つかった食い違いの埋め (PM 決定 2026-12-12)。** §2.4「V の返し方」は、隔離した V の回収のきっかけを「回復の時と次の公開の surface_free」としていた。今の main の gfx2_surface_free は対象の面だけを返し、隔離の drain は gfx2_adapter_recovered (fence.c) と gfx2_closing_sweep (surface.c、入口は gfx2_fence_query・gfx2_submit) が呼ぶ。回収のきっかけは、この今の形 (回復の時と、fence の完了の後の drain) に合わせる。§5 の D-c の受入 (未完の DRAW を leave で待たずに解放し、公開の fence_wait・fence_query の後に回収される事) はこの形で満たす。surface_free のたびに他の面も回収する保証は、シングルタスクでは要らないので足さない (astra の LINK_LIST、~/os32-tmp/run/gfx2-d3-dc/LINK_LIST.md)。
同じ埋めの追記 (D-c の直し ef018c028 の Opus reviewer の P3、2026-12-12)。回収のきっかけには 3 つ目として「部品を外す時」がある。gfx2_adapter_unregister は、停止を確かめ (state が LOST) てから完了を取り込んで drain し (gfx2_fence_drain_stopped)、その後に提供者を差し替える。停止に失敗した時 (LOST_HELD) は何も返さず、V と binding を残して IO を返す。送り項目: fence.c の read_fences の前提 (state==LOST は停止の成功で、失敗した fence ももう走らないので回収してよい) を、次に fence.c に触る段でコメントに書く。

**F-2 の直しの送り項目 (Opus reviewer の P3、2026-12-12、b316818c5)。** F-2 の直しで手で RED を確かめた変異 2 件を、次に gfx2_gx_queue・gfx2_draw_l0 に触る段 (F-3b) で登録の変異に足す。`wrong_keyed_output` (H/sw_ckey.c の出力を 1 ビット反転。gfx2_gx_queue の 1 構成) と `send_put_after_failed_fallback` (U/queue.c で NOSYS の後に次の op を単発で送る。gfx2_draw_l0 の pc98)。記録は ~/os32-tmp/run/gfx2-f2-fix/manual.log。
D-d の直しの追記 (Opus reviewer の P3、2026-12-12)。回収のきっかけの 4 つ目は CUI の leave (gfx_core_shutdown.inc の shutdown_display) で、停止を確かめた後 (LOST_HELD でない時) に binding を解き、gfx2_fence_drain_stopped で完了を取り込んで回収する。停止に失敗した時は残す。送り項目: 停止に失敗した時に残す事は、今は手の確かめ (~/os32-tmp/run/gfx2-d3-dd-fix/held.py、ROUTE_CASE=4) だけなので、次に gfx2_gf_route に触る段で登録の場合と変異にする。

**F-1a の直しの送り項目 (Opus reviewer の P3、2026-12-12、19222e270)。** check_grid は、1 回の照会の中で役・方向・幅・高さが同じ帯の照会を省く (各軸の先頭と短い末尾の 4 通りだけを照会する)。これは「提供者の照会は、範囲の判定を除けば帯の位置に依らない」ことを前提にしている (今の GF・v1 の提供者は成り立つ)。位置で判定が変わる提供者 (64 KB の境界 [HW2]・窓の位置など) を足す段では、この前提を確かめ、成り立たないなら省く条件に位置を足す。

**F-1b の追従の送り項目 (Opus reviewer の P3、2026-12-13)。** F-1b の直しで check_grid が照会するのは V の辺 (PCI・IFC) だけになり、gfx2_transfer_check の先頭の「EDGE_NONE・EDGE_CPU・EDGE_ROWS は 0」は唯一の呼び手から届かない。動きは同じ。§2.3「辺の照会の所」の手順 3 の「EDGE_NONE でない辺ごとに照会」の字面と合わないので、次に transfer_rows.c か plan_actual.c に触る段で、手順 3 を「V の辺 (PCI・IFC) だけ、CPU と D の辺は照会を持たない」に直すか、gfx2_transfer_check の先頭を「V の辺でなければ 0」の 1 本にまとめる。

**F-3c の実装で見つかった食い違いの埋め (PM 決定 2026-12-13、astra 起草・sol 照合)。**

① §5 の F-3c の COPY の値「dx=−40000、幅 50000」は、左を切った後の sx が 40000 以上になり、GFX2_Op.sx (signed short、上限 32767) で表せないので出せない。値を「幅 40000 の模型、dx=−32767、幅 40000、元 sx=0」に直す (切った後の sx=32767、幅 1031、鍵の保持を観測する)。FILL・PUT の値は今のまま。

② 共通の画素の式 lib/gfx2_pixel.h の gfx2_px_position と gfx2_px_span は、広い寸法 (SDK の広い入口の dst が 65535 を超える時) で u32 の積と余りのずらしが一周する (幅 70000・filter で 7/100、幅 1,100,000 で 100/100 の不一致)。直し方は案 B (32 ビットの商と余りで計算し、画素と標本の矩形で共用。除算の helper を足さない) とする。dst ≤ 65535 は今の関数のままで、HAL の sw_stretch・sw_alpha・plan_actual は変えない。受入に、幅 70000 と 1,100,000 の照合、境界 dst=INT_MAX・src=3・i=dst−2、左右の端のクランプの直接の照合を足す。変異は、画素の側は座標の直接の照合で、矩形の側は発行前の GET の照会で落とす (sol の照合)。起草の全文は次のとおり。

基点 51daba324622f16d01ae0d05fba35a00c37dec59。採否は PM・設計者に委ねる。**案 B を推奨**。変更候補は lib/gfx2_pixel.h の整数関数、userland/lib/gfx/v2/band.c の T の呼出し、gfx2_gx_band の受入。HAL、raw ABI、§2.4 の発行条件、他の入口を維持する。

**軸ごとの契約と原因

§2.1 の中心位置を 16.16 で表すと V = floor((2i+1) × src × 32768 / dst)。最近傍と ALPHA は V、双線形は max(0,V−32768) を使う。整数部が元位置、双線形の次点は元の最終画素まで、重みは小数部の上位 8 bit。横→縦の丸めは従来どおり。§2.3 の T は先行命令の同期後、切る前の原点から i を取り、元の倍率を保つ。縦も同じ。

- sdk/include/os32/os32_gfx2.h の GFX2_Op の sw/sh/dw/dh は u16。拡縮は 1..65535、0 ≤ i < dst。lib/gfx2_pixel.h の n=i×src は最大 65534×65535、rem=2(n mod dst)+src は最大 196603、(rem mod (2dst)) << 15 は最大 131069×32768。全て u32 に収まる。n=q×dst+r を代入すると現行の整数部と分率の和は V に等しい。
- F-3c の GXRect は i32。正寸法かつ終端の和が表現可能で、元は inside が面内を要求する。GFX2_SurfaceDesc.w/h は u16、gfx2_draw_create も上限 65535。従って src ≤ 65535、dst ≤ 2147483647。V < src×65536 なので戻り値は u32 でよい。元面まで i32 全域に広げる場合は位置の表現から再設計が要る。
- src=4096、dx=100−dst。dst=70000 の x=13 は i=69913、余り 131392 を左に 15 桁ずらすと 4305453056。上位が落ち、青 112 が 128 になる。dst=1100000 の x=0 は i=1099900、n=4505190400 が既に一周し、元 x=4095 が 191 になる。さらに大きな dst では rem の加算も危険。2×dst 自体は u32 に収まる。
- gfx2_px_span が同じ式で両端を取るため、取得元の矩形も誤る。画素だけ直すと取得外を参照し得る。元面内の非空断片について 0 ≤ i、1 ≤ n ≤ dst−i とし、先頭と末尾 i+n−1 の位置の整数部を a,b とする。区間は [a, min(src,b+1+filter))（filter は 0/1）。その後で元原点を足す。照会、確保、退避、GET と描画で同じ式を使う。

**選択肢

A・B は共通ヘッダに static inline の広い入口を設け、T の位置と span の両軸から使う。dst ≤ 65535 は現行関数へ渡す。HAL の sw_stretch、sw_alpha、plan_actual は現行関数を直接使い続ける。

|案|計算と費用|両機種の HAL SW・カーネル像の増分見込み|
|---|---|---|
|A　64 bit|広い軸で `(((2ULL*i+1)*src)<<15)/dst`。分子は 2^63 未満。短く、各位置で 64 bit 除算 1 回。SDK の最終リンク先に注意。|raw 一致、i386・PPC32 とも 0 B。広い呼出しは SDK のみ。|
|B　32 bit の商と余り|下記の 31 段。両機種で同じ整数結果。除算 helper 不要。広い軸の繰返しの時間は未測定。|raw 一致、両機種 0 B 見込み。A・B とも HAL 3 ファイルの試験コンパイルで変更前後の .o が同一。|
|C　寸法制限|SDK で STRETCH/ALPHA の先寸法が 65535 を超えれば発行前 INVAL。簡単だが §2.3 と §5 を変更し、両再現例を拒む。|raw 一致、両機種 0 B 見込み。SDK 入口だけの変更。未試作。|

**除算の根拠

docs/CONSTRAINTS.md [L1] はカーネル等への libgcc リンクを禁じる。両機種とも build/sources/common.mk の lib/divdi3.c に OS32 自前の __udivdi3 があり、既存の build/out/kernel.map と ppc-powermac/PPCKERN.map、対応 ELF の nm で確認した。PC-98 は 0x18f534、PowerMac は 0x10d494。自前の整数除算は利用可。別の helper まで全て残るとは限らない。

SDK の独立アプリは build/programs.mk、build/ppc-user.mk の最終リンクで -lgcc を使える。両クロス GCC 13.2.0 で A の単体 .o は __udivdi3 を要求し、各 ABI で -nostdlib と -lgcc で解決した。SDK の静的ライブラリ自体が提供する前提は置かない。PC-98 の /sys/lib/libos32gui.shlib も GFX2_OBJ を取り込み、リンク行に -lgcc がある。[L1] は OS 配布の共有ライブラリも対象とするため、A なら自前の helper を優先し、最終 map で由来を確認する案がある。現行共有像で新たに何が取り込まれるかは未確認。B はこの判断を要さず、単体で -lgcc なしでリンクできた。

**推奨 B の手順

広い軸だけで次を行う。全ての数量は u32、ループ変数 k は符号付き。最後に現行と同じ半画素補正を行う。

```c
u32 p = 2u*i + 1u;
u32 whole = p >= dst, part = p - whole*dst;
u32 v = 0, r = 0;
for (int k = 15; k >= -15; --k) {
    v += v;
    r += r;
    if (r >= dst) { r -= dst; ++v; }
    if (k >= 0 && ((src >> k) & 1u)) {
        v += whole;
        r += part;
        if (r >= dst) { r -= dst; ++v; }
    }
}
return filter ? (v < 32768 ? 0 : v - 32768) : v;
```

p < 2dst なので whole と part は p の商と余り。src の上位から 16 bit、続けてゼロ 15 bit を読む。読んだ部分を m とすると各段の終わりで p×m = v×dst+r、0 ≤ r < dst。倍化と加算の直後に別々に繰り上げるので各余りは最大 2dst−2。商は単調で最終値 V 以下。最後の m は src×32768 となる。§2.1 の「積は64bit」に、同じ値を商と余りで厳密に求めてもよい旨を追記する案。将来の保守では span の端点から長さを作る部分を共用し、位置の選択だけを分けることを推奨する。

**§5 F-3c 追加受入案

tests/registry.toml の gfx2_gx_band で pc98・powermac の双方を走らせる。tests/gfx/gfx2_gx_band.py で Python 整数の V から期待値を作り、tests/support/fixtures/gfx2/gfx2_gx_band.c の service 表で照合する。製品関数から期待値を作らない。高さ 1、元幅 4096、dx=100−幅、表示 100。gfx2_draw_stretch と gfx2_draw_get の成功、全画素一致、標本 GET の起点と幅を独立に要求する。背景の先行 flush/wait の確認も残す。

|青の列|先幅|filter|変更前の不一致 /100|A・B 各案の不一致 /100|
|---|---:|---:|---:|---:|
|0/255 交互|1100000|0|0|0|
|0/255 交互|70000|1|7|0|
|元 x の下位 8 bit|1100000|0|100|0|
|元 x の下位 8 bit|70000|1|0|0|

- 変異は個別に、位置で i×src の u32 積に戻す、分率だけ旧左シフトに戻す、span だけ旧式に戻す。順に 1100000 の最近傍、70000 の交互、1100000 の GET 元区間 [4095,4096) の検査で落とす。取得外を読ませず照会時点で区間を検査する。双線形の右隣を省く変異には内部の短い断片を使う。
- 追加候補は縦軸への転置、ALPHA の最近傍、dst=65535/65536/INT_MAX、src=1/65535 の両端と中央での位置・span 直接照合。表以外の追加候補と変異は未実行。

**試行の範囲とログ

/home/hight/os32-tmp/run/gfx2-f3c/LINK_LIST.md の 2 と final/phase.log に基づき、同ディレクトリの gfx2-f3c.patch の描画ソースと C fixture を一時コピーへ適用。コピーに含めなかった登録表・Python ドライバ等のパッチはスキップし、元の BAND_SOURCES と専用の比較処理を使った。元の追加試験スクリプトは見当たらず、記載条件を再構成した。Python で参照配列を生成し、各行の不一致数を個別に検査した。QEMU i386・PPC32 とも表の結果。旧式の終了値 107 は不一致数の合計。試作は span の広い版をヘッダに並置した。

- /home/hight/os32-tmp/run/px-wide/phase32.log と /home/hight/os32-tmp/run/px-wide/link32.log が B の画素・リンク・HAL 比較。unresolved の次に未解決名なし。
- /home/hight/os32-tmp/run/px-wide/phase.log と /home/hight/os32-tmp/run/px-wide/link.log が A。同所の link-first.log は stdin の引用符付き include が元ヘッダを先に拾い失敗した初回。山括弧に直して再実行した。
- /home/hight/os32-tmp/run/px-wide/trial.log に試行条件と比較処理を保存。リポジトリは読み取りのみ。preflight --fix-fonts、製品の再リンク、make all、登録検査、実機・エミュレータでの OS 起動は行っていない。像の増分は設計上の見込みで、圧縮像の実測値ではない。

**F-3c の LINE の端点の上限 (PM 決定 2026-12-13、sol のレビューの P2 を受けて)。** 広い入口の LINE は、max(|dx|, |dy|) が 1,073,741,823 までを描き、1,073,741,824 以上は INVAL で発行 0 とする (誤差の更新の 2 × major が signed 32 bit に収まる限界)。その先を誤差の位相を保って見える区間から描く処理は、10 億画素も離れた端点がシングルタスクの現実の使い方で起きないので足さない (POLICY_DEV §10)。上限のすぐ内側の画素の一致と外側の INVAL は gfx2_gx_band で固定する。

**F-3d の直しの送り項目 (Opus reviewer の P3、2026-12-13)。** gfx2_gx_band の 3 つの小試験 (composite rules・overlap・borrowed_draw) が同じ rc 18 を返す。次に gfx2_gx_band に触る段で番号と文言を分け、F-3d の直しで手で RED を確かめた変異 2 件 (mask を後で読む、退避の確保の失敗の時に GET する。~/os32-tmp/run/gfx2-f3d-fix/manual-final.log) を登録の変異に足す。

**F-3c の直しの送り項目 (Opus reviewer の P3、2026-12-13)。** 上限の外側の試験は正の dx の 1 本だけで、transfer.c の判定の負の dx・正負の dy の節を通らない。内側の試験は水平線で誤差の更新の枝 (error -= 2 × major) を通らない。次に gfx2_gx_band に触る段で、外側に逆向き (16,0)→(16−0x40000000,0) と縦向き (0,16−0x40000000)→(0,16) を、内側を (16−0x3fffffff,0)→(16,1) に足す (どれも走査の回数は増えない)。
