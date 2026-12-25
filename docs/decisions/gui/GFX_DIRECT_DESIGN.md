# gfx-direct 詳細設計 — 子の表示開始と直接色

> 出所: PM の作業置き場 `~/os32-tmp/run/gfx-direct/DESIGN.final.md・ADDENDUM.final.md・ADDENDUM2.final.md` (2026-12-23 確定)
> 状態: **現行 (2026-12-23)** — GUI の下の直接色 (16・32 bpp) の設計 (確定)。段の状態は V3_PLAN の該当の行が持つ

**この文書は 3 つの確定稿を順に並べた物。後の物が優先する**: 追記 2 > 追記 1 > 本体。各稿の末尾の「確定」の節は、その稿の本文より優先する。

---

## 本体 (DESIGN.final)

### gfx-direct 詳細設計 r2　子の表示開始と直接色
## r1→r2 の変更
- P1-1　子が INDEX8 を選んだ後は親の v2 モード適用で CLIENT と DISPLAY を再構成する。
- P1-2　GeForce の固定面と各 head の継承を分ける。
- P2-1　reusable_format の両呼び手から暫定条件を外す。
- P2-2　v1 単色・lease と内部 DAC 復元の条件を定める。
- P2-3　診断2本と tilemap の直接色時の扱いを定める。
- P2-4　親退避と子の描画中のピークを基点と比較する。
- P2-5　色指定・索引変換・公開色表と CASE=2 の受入・変異を加える。
- P2-6　両機種の fallback 回帰と判定削除の変異を指定する。
- P3　DRAW 取得後の GXSurface 確保不足で leave を確かめる。
- 前提外　装置故障の注入を試験対象から外す。

## 1. 実物の確認
基点 main 8c9d04d04。「枝」と書いた物は作業中の gui-handoff の枝のコードで、main とは違う。観測は gh-s2e/RESULT.md。
- sys/hal/gfx/gfx_core.c の gfx_enter_for は開始オプションを受け取る。mode 8 は gfx2_mode_set の ID。enter に 8 を渡すと INVAL。
- 枝の同ファイルでは reuse_mode → select_checked → gfx_mode_fits。main では gfx_select_mode。引き継ぎ段2の上に適用する。
- sys/include/gfx_format.h は ID 2,3 を定義済み。記述と行幅は両方とも未対応。sys/include/gfx_mode.h の `gfx_mode_layout` から失敗し、gfx_core.c の容量比較の前で脱落。
- userland/lib/gfx/v2/context.c の `refresh_draw` は display_enter 後に DRAW の SID・世代・記述を読み、取得失敗なら leave。同じファイルの明示変更の経路は候補確保・mode_set・再照会を行う。
- sys/hal/gfx/gfx_core_surface.inc の `gfx_selected_source` は登録面を参照する。確保元は §3。開始時に面を増設しない。

|パレット・INDEX8 前提の利用側（相対パス）|境界|
|---|---|
|sys/hal/gfx/gfx_core_api.inc の `gfx_set_palette_hal`、枝 gfx_core.c の `capture_parent`|v1 単色・lease、内部復元|
|同 v2/session.c の `gfx2_session_info`、display.c、session_palette.c の `gfx2_session_colors`|公開色数、更新、論理色|
|同 v2/draw_bind.c の `gfx2_restore_palette16`、v1_shim.c の `shim_palette`|16色復元、互換用 RGB 表|
|sys/dev/video/trident/backend_trident.c の `trident_backend_prepare`、geforce/backend_geforce.c の `geforce_transfer`|INDEX8 転送・DAC・初期色|
|userland/lib/gfx/v2/surface.c の `gx_palette_read`、color.c の `gx_pack_n`|色表取得、色指定、更新|
|同 raster.c の `gfx2_draw_raster_present`、fallback.c の `gx_draw_band`、band.c の `color`、transfer.c|索引画像、変換、量子化、COPY キー|
|userland/system/gfxdiag.c の `run`、userland/diag/pc98/hwscroll_probe.c の `observe`、userland/lib/tilemap/tilemap_core.c の `tilemap_set_palette`|INDEX8 診断、灰色設定、16色設定|
|枝 gfx_core.c の `begin_display`・`stop_session_display`、sys/dev/video/geforce/geforce_module.c の `geforce_boot_reserve`、backend_geforce.c の `gf_hook_scan_changed`|再利用判定2か所、固定面、所有 scanout の v1 反映省略|

## 2. 形式の記述と行幅
sys/include/gfx_format.h の各 switch の default 直前に次を追加。冒頭の「SDK 公開前」の注記は HAL 内部 ID と v2 の区別に更新。
```c
/* gfx_format_desc */
case GFX_FMT_RGB565:
    *out = (GfxFormatDesc){16, 0, 1, 16, 0};
    return 1;
case GFX_FMT_XRGB8888:
    *out = (GfxFormatDesc){32, 0, 1, 32, 0};
    return 1;
/* gfx_format_row */
case GFX_FMT_RGB565:
case GFX_FMT_XRGB8888: {
    u32 cpp = fmt == GFX_FMT_RGB565 ? 2u : 4u;
    if (width > U32_MAX / cpp) return 0;
    *row_bytes = width * cpp;
    return 1;
}
```
- X を含む格納幅を使う。直接色で GFX_PAL_ENTRIES を展開しない。幅0・未知形式は既存の失敗、失敗時は出力不変。
- layout は最小行幅以上の pitch を許し、pitch×高さ、plane×面数の上限検査を維持。PLANAR4 の端数切上げと固定面間隔は維持。

## 3. CLIENT の容量
- sys/dev/video/trident/resources.c の `configure` の pitch は display_width×cpp。使用量は pitch×vd。予約は display_bytes/PAGE_SIZE。表示幅 hd で代用しない。
- 下表は行の余白なし、面開始0、4096 B/ページ。300ページ（1,228,800 B）は mode 8 の観測値。ほかは算例で、モード登録や同容量を仮定しない。

|寸法|RGB565 の B / 必要ページ|XRGB8888 の B / 必要ページ|
|---|---:|---:|
|640×400|512,000 / 125（mode 8）|1,024,000 / 250|
|640×480|614,400 / 150|1,228,800 / 300|
|800×600|960,000 / 235|1,920,000 / 469|

- gfx_core.c の容量の判定 (gfx_mode_fits) の CLIENT 形式・面数・closing・各 offset 間の残量・DISPLAY 数と容量を全て通す。300ページで最後の469ページ例は拒否。不足時は選択失敗を返し、既定へ黙って替えない。
- Trident 通常は同じ VRAM に2役（sys/kern/mm/pgalloc_surface.inc の `ledger_surface_create`）。RAM fallback は既存の予約分だけ別途必要。確保失敗は既存 cleanup。固定予約の増分0。
- GeForce は v1 CLIENT（RAM）と DISPLAY（MMIO）各640×480 INDEX8、各307200 B を維持。fits はこの v1 対に適用。v2 所有 scanout の pitch・寸法・形式は各 head の mode と面で検証し、固定面で直接色を転送しない。PowerMac は sys/platform/powermac/display_provider.c の `init` の INDEX8 shadow と stride・先頭ずれ込みの予約を維持。
- 枝の gfx_core.c の packed 退避 (capture_parent) は H=sizeof(struct parent_display)+sizeof(struct packed_parent)、C=bb_size、D=結合済み各 DRAW の pitch×h の和。連続 RAM は P=4096×ceil((H+C+D)/4096)。scan は参照保持のみ。確保不足は停止前に NOSPC。
- 下表は余白なし、単位 B。各欄は INDEX8 基点 → RGB565 → XRGB8888。ピーク欄は退避本体 C+D に同寸法の子 DRAW 全頭分を別確保した場合を加算。実測では C+D を P に置換し、共有面は重複加算しない。

|構成|退避本体|子 DRAW 込み|
|---|---:|---:|
|Trident 640×400、C=単頭 D|512000 → 1024000 → 2048000|768000 → 1536000 → 3072000|
|GeForce 640×480 単頭|614400 → 921600 → 1536000|921600 → 1536000 → 2764800|
|同 双頭|921600 → 1536000 → 2764800|1536000 → 2764800 → 5222400|

- 双頭の最大退避は同時に成立する列挙モード対と実 pitch で max P を取る。例として表の最大は H+2764800 をページ切上げ。固定640×480は v2 の上限ではない。各頭の最大 DRAW を M とすれば退避本体上限307200+2M、子込み307200+4M。基点と同じモード対なら退避式の変更分0。
- 機種別に固定分・保持中の親所有 scan・独立した子 scan と DRAW・切替候補・dirty 等の付随確保を RAM/VRAM 別に実体ごとに集計し、退避時（親 DRAW がまだ生存）と子の切替時・復帰時の最大を比較する。

## 4. パレット利用側と色の口
- 描画先は DRAW の transfer_fmt、一般面は desc.fmt で決める。GX_COLOR_ARGB → gx_pack → gx_pack_n → gfx2_from_argb。直接色は表取得も量子化も不要。
- GX_COLOR_INDEX の 0–255 は直接色では既存 default_color を不透明化して同じ変換へ。索引画像は gx_palette_read の既定256色を利用。生 COPY キーの索引比較は INDEX8 限定。
- 直接色のみの session は colors・lease_count・lease_mask 0。palette_get(0,0,NULL) は0、正数読出しは INVAL。display.c の gfx2_palette_apply は引数・所有者検査後に provider の有無を問わず session_info の colors が0なら NOSYS。gfx2_palette も同じ。色表設定を開始条件にしない。
- gfx_set_palette_hal は busy 判定後、gfx_lease_palette は busy・基本引数検査後、稼働中の対応 adapter の gfx2_session_info で colors=0 なら順に void のまま終了・OS32_ERR_NOSYS。query の lease_mask 分岐や provider・palette_set・shadow・再着色に到達させない。公開 v2 も同じく副作用なし。
- 混在時は session.c の接続中 INDEX8 head に対する256色を残す。直接色 DRAW の変換にはその色表を使わない。planar の16色と INDEX8 の貸出範囲は現状維持。
- capture_parent の gfx2_pal 全256色と palette_get_all の保存を維持。restore_packed_parent は mode 復元後、colors>0 なら gfx2_palette_update で該当分、残りは gfx2_pal_set。0でも apply_palette ありなら内部 gfx2_palette_update で256色を DAC と論理表へ戻し、なしなら gfx2_pal_set のみ。公開側の拒否を内部関数に移さない。初期 DAC と gfx2_restore_palette16 は変更なし。
- gfxdiag は video・3d の先行分岐と transfer_fmt の診断条件を維持（直接色は従来の1）。hwscroll_probe は200行の既存経路を維持し、400行で直接色なら灰色設定前に対象外として done で close、モードを強制変更しない。
- tilemap_set_palette は画面宛てで直接色なら void のまま何もしない。索引は既定色、任意16色の反映は索引画面限定と明記。混在時も直接色宛てから別 head の色を変更しない。

## 5. 引き継ぎとの合わせ
- ADDENDUM2「欠け 2 の改め 2」の暫定条件と reusable_format 定義を削除。枝の gfx_core.c の stop_session_display は g_backend == DISPLAY_FALLBACK_BACKEND の時だけ stop_for_switch、他は stop_display。begin_display は want != g_backend の時だけ finish_switch。only 単独では解放しない。
- §2 と同時適用。記述を広げるだけでも暫定条件の意味が変わる。fits 内の desc 検査は残す。
- 指定なしの子は現在の非 planar モードを選択。planar の legacy200、別装置指定、子の明示 mode_set は既存の道。子の途中で書き先を逐次戻さない。
- 枝の restore_parent は同一装置で保存 v1 モードが現 CLIENT に適合するときだけ selected_mode を先に戻す。子の INDEX8 と親8のように不適合なら、stop_child → stop_display で旧 DRAW を無効化・解放し head を外した後、子の適合モードを残して start_display(legacy200,be)。停止済みなら二重停止しない。
- 公開前に restore_packed_parent で保存 head の mode_id・conn_mask と再取得した DISPLAY alias を gfx2_mode_apply に渡す。Trident backend_trident.c の `tri_hal_mode` の configure(...,true) で旧貸出を取り消し両面を交換、mode_set・publish_mode・role 再登録後に親8の fits と bb_size を確認。旧 INDEX8 面に親の画素をコピーしない。別装置からの復帰も選択先の初期化後に同じ保存 head を適用。
- GeForce は v2/session.h の内部 start に capture 済み image を渡す（session.c の初回のみ、再入は NULL）。同じ装置を引き継ぐ時は親の restore_single 条件を初期化中だけ使い、固定 v1 で start_display。公開前に restore_packed_parent の head 適用ループを共用する。
- 各接続 head で scan_alias は新 DISPLAY を検索、所有 scan は capture 時に gfx2_scan_ref_get 済みの面を使用。mode_find と保存 conn_mask で mode_apply、SID・mode・接続が全て一致すれば省略。親の参照は drop_parent まで維持し、子に親の所有権を渡さない。
- 子は各保存 DRAW を該当 mode で gfx2_bind_draw し直して publish_display。親の画素・色・layer は復帰時だけ戻す。子の開始途中の確保不足は作成済み binding を停止解放して session_start の restore へ。子の再入では明示変更後の現 head を維持する。
- 正常終了・子の開始失敗・終了処理で親の保存モードを再初期化し、ID・幅・高さ・形式・pitch と新しい DRAW の有効性を確認。復元失敗は引き継ぎの既存失敗処理へ。CUI 復帰時に装置を解放。

## 6. 変更ファイル・段・受入と変異
|段・対象|受入|落とす変異|
|---|---|---|
|1　gfx_format.h、枝の gfx_core.c、tests/registry.toml、tests/support/fixtures/gfx2/gfx2_trident_draw.c|両形式の全記述値、幅1・最大安全幅と次の幅、0、未知、pitch 最小・余白・1不足、積 overflow。容量ぴったり成功・1ページ不足失敗|片方の case 削除、cpp 誤り、上限検査削除、容量比較反転|
|同段 TRI_PARENT_CASE=2|親8→無指定の子8→親8。各々1280 B/行、512000 B、色数0。子で赤を描き RGB565 0xf800 を読み戻す。親子間98行き・戻り各0、最後に98行き1|reuse を PACKED8 限定、既定再選択、子の期待を旧 INDEX8 に戻す|
|1　同 fixture、gfx_core_api.inc、v2/display.c、session.c/.h、gfx2_gf_display.c、gfx2_session_switch.c|子が明示 INDEX8→親8で両面形式・pitch・親画素復元。GeForce 単頭・双頭で所有 scan の XRGB8888、混在、conn_mask、子 DRAW、親復帰と参照数を確認|親 ID 先書き、子 ID 流用、head 1 適用省略、固定面に直接色 fits|
|1　gfx2_trident_draw.c の `visit_child`|CASE=2 は共通 palette(20,3,…) に NOSYS を期待。4 は従来どおり除外、他は成功|直接色で更新を許す、CASE=2 を成功扱い|
|1　両 backend の色表試験|直接色で §4 の get・更新・単色・lease の結果、論理表と DAC 書込数不変、親復帰後は保存色と内部更新数、混在は256色|公開拒否削除、void 経路で shadow 更新、lease を16色扱い、内部 DAC 復元削除|
|2　userland/lib/gfx/v2 の実装を結合した host fixture|gfx2_draw_enter→実 DRAW へ GX_COLOR_ARGB の赤、GX_COLOR_INDEX の非自明な既定色、同索引の INDEX8 画像を描き読戻す。赤は565で0xf800、8888下位24 bitで0xff0000。後二者は既定 RGB を独立にシフトして比較、混在の変更済み表でも同値|32 bit を24 bit 扱い、赤青交換、索引を生値化、画像の既定表を省略、混在の可変表を使用|
|2　context.c の `refresh_draw` の host 試験|display_enter と DRAW 記述取得成功後、GXSurface 用の残りヒープ不足で gx_alloc_zero が NULL。NOSPC、display_leave 1回、queue・GX 解放、子終了時に親復帰|leave 削除、成功扱い、queue 解放漏れ|
|2　hwscroll_probe.c、tilemap_core.c、gfxdiag 回帰|直接色で §4 の対象外・close・色表不変、INDEX8 で既存動作|形式分岐削除、close 省略|
|1　gfx2_of_session（ppc/powermac・of_fb）、gfx2_pc98_bind（x86/pc98・内蔵 fallback）|段2前の期待を変更せず、両方で gfx2_draw_enter(0)→DRAW→close→親復帰を追加確認。OF は INDEX8 shadow、PC-98 の PEGC は非 fallback|stop_session_display の fallback 分岐を削り常に stop_display とする変異を両 ID に登録し各々失敗|
- host の純粋な layout 試験は実ヘッダを include。子の描画試験は実際の DRAW 経由。未列挙の構成は明記し、模擬面の結果を実機扱いしない。追加変異は対象コードを実行する検査に登録する。
- GeForce 単頭・双頭、INDEX8 初期256色、planar 200/400、OF の親子再開を回帰。明示切替で形が変わる場合の98往復は別計数。gh-s2e の session_switch 失敗は段2基点で再確認し、期待を緩めない。

## 7. 実施条件と既存検査
|欄|内容|
|---|---|
|ビルドの規則と出力|GNU11、ソース集合・KAPI・SDK 不変。make all と make ARCH=ppc PLATFORM=powermac all で kernel・プログラム・起動像を生成|
|検査の関門と所要|見積り host・変異15–30分、両ビルド・変更入力の通常検査30–60分。最終変更後に完走。変更検査は python3 -B -m tests.infra.ci run --check ID --mutate。src_owner・build_sources・include_layers・link_layers・ppc_common_compile の週次専用構成は PM|
|pc98emu の手順|PM、15–30分見込み。停止中に配備、Cirrus 一時設定で CUI→GUI→gxfull→親操作→CUI。画面と wab_relay 全履歴で開始0→1、親子間変化0、最後1→0。停止後設定破棄。直接色は host と Ra266 対応カードで別確認|
|像の予算|引き継ぎ設計の目安を共用。両 kernel の text＋rodata を同条件の基点比で各+4 KiB 以内を目安に実測。既存像上限厳守、固定予約増分0。§3 の連続ページ数とピークを基点比で併記|
- 変更対象 gfx2_trident_draw・gfx2_gf_display・gfx2_session_switch・gfx2_of_session・gfx2_pc98_bind と段2の利用側 host 検査。回帰 gfx2_trident_route・gfx2_session_handoff・gfx2_session_exit・gfx2_planar_parent。週次 gfx2_gf_modes・gfx2_gf_palette・gfx2_modeset_failure・gfx2_v1_direct は PM。設計段階でビルド・検査未実施。

## 8. 未決
ユーザー判断を要する項目なし。

## 確定 (2026-12-20、U82: sol REVIEW.r1.md → astra r2 → Opus のレビュー (PM の作業置き場の `gfx-direct-opus/REVIEW.md`)「数行の直しで確定」、PM が反映)
- A: 子の開始で保存した head を当て直す処理は装置名で分けない。start_child(mode, image) は image が packed なら装置によらず restore_packed_parent の head ループ (apply_parent_heads、新設) を呼ぶ。Trident は head が無いので何もしない。共通層に装置名の分岐を入れない。
- B・段 1b (GeForce の直接色の継承): 持ち越し。gshell は mode_set を呼ばない (userland/gshell/src に呼び出し無し) ので、GUI が GeForce で直接色の親になることは今は無い。GeForce で親が直接色の時は ADDENDUM2 の改め 2 の暫定 (段 2 の前の道) を GeForce に限って残す。
- C: 段は 1a (gfx_format・gfx_mode_layout の直接色、Trident、reusable_format の暫定判定の削除) だけを今回の段にする。tilemap_core・gfxdiag は「コードは変えない・試験だけ」(gx_pack_n は既に pal256 変換、tilemap は戻り値を捨てる、gfx2_palette_apply は既に NOSYS)。
- D: gfx_set_palette_hal と lease に毎回 gfx2_session_info を引く判定は足さない (段 1a の Trident は直接色で DAC を素通しにする)。LUT を使う装置 (GeForce の 32bpp のガンマ) は段 1b で扱う。
- E: 子が INDEX8 を明示した後に親へ戻る時、Trident はモード設定を 2 回する (子のモードで起動→親のモードへ mode_apply)。正しさに影響しないのでそのまま。
- F: hwscroll_probe に「直接色なら対象外」の分岐は足さない (今でも色表の設定の失敗で -1 で終わる)。試験で close を確かめるだけ。
- (6) 公開 v2 で直接色の時に色表の設定が NOSYS を返すことを os32_gfx2.h のコメントに 1 行書く。
- (3) 同じ装置・同じモードの子は stop/start_display をせず DRAW を結び直すだけ (ユーザー決定 2026-12-20「結び直すだけに変える」) は、引き継ぎの設計の追記 3 (PM の作業置き場の `gh-rebind/`) で決める。この設計の §5 の親子の道は追記 3 に合わせて読み替える。


---

## 追記 1 (ADDENDUM.final)

### gfx-direct 段 1a 追記 r1　形式を変えた子から初期の親へ戻る時の mode

基点 main 5fd2ac555 (作業木 wt/os32-v3/gfx-direct、変更なし)。読んで照らしただけで、ビルドも検査も回していない。
略記: C = sys/hal/gfx/gfx_core.c、I = sys/hal/gfx/gfx_core_init.inc、V = sys/hal/gfx/v2/、T = sys/dev/video/trident/、F = tests/support/fixtures/gfx2/gfx2_trident_draw.c。
場面: 初期の INDEX8 の親 (保存した head の走査の欄が両方 0) → 子が gfx2_mode_set で RGB565 に変える → 子が終わる。登録済みの例は F の `visit_child` (tests/gfx/gfx2_trident_draw.py の `verify` の (0,3))。

## 1　場面の確かめ
- 退避: C の `capture_parent` は走査面の有無によらず head の mode_id と conn_mask を保存する。C の `capture_parent` の scan・scan_alias は head の scan_sid が 0 なら両方 0。初期の親の scan_sid は 0 (C の `begin_display` → V/enum.c の `gfx2_planar_head_mode` は mode_id と conn_mask だけ置く。scan_sid を置くのは V/modeset.c の `gfx2_mode_apply` だけ)。
- 子の変更: V/modeset.c の `gfx2_mode_set` → V/v1_shim.c の `shim_mode_set` → T/backend_trident.c の `tri_hal_mode`。T/resources.c の `configure` で CLIENT と DISPLAY の両方が RGB565 になり、T/backend_trident.c の `publish_mode` で selected_mode も子の mode になる。
- 今の main: C の `reusable_format` で RGB565 は stop_for_switch (98 へ 1 往復)。戻りは C の `restore_parent` の restore_hw → C の `select_probed` と T/backend_trident.c の `trident_backend_prepare` の暫定の INDEX8 で通っている。
- 暫定判定を消した後 (astra の 1 つ目): C の `stop_session_display` が論理停止になり key が残る。C の `restore_parent` が親の mode を先に置く → C の `restore_parent` → C の `begin_display` (解放なし) → I の `gfx_init_mode` → C の `gfx_select_and_init_backend` → C の `select_checked` → C の `gfx_mode_fits` で CLIENT (RGB565) と親の mode (PACKED8) の形式が違い、init の前に OS32_ERR_IO。**astra の読みは正しい。**
- §5 のとおり子の mode を残した時 (astra の 2 つ目): init は子の mode で通る (T/backend_trident.c)。C の `restore_packed_parent` が走査の欄 0/0 の head を飛ばし、C の `restore_packed_parent` の bb_size の比べで OS32_ERR_IO。この組では大きさが必ず違うので公開はされないが、C の `restore_packed_parent` は形式を見ていないし、親の mode を戻す者がいない。**正しい。**
- astra の読みに足す事: (a) 当て直しに要る mode_id と conn_mask は退避済み (C の `capture_parent`) で、mode_hw から引き直さなくてよい。(b) T/backend_trident.c の `trident_backend_prepare` は active で CLIENT が INDEX8 でない時に、台帳だけ暫定の INDEX8 へ組み直す (装置には書かない、T/resources.c の `trident_resources_rollback`)。子の mode の init の中でこれを 1 回通る。(c) restore_hw (C の `restore_parent`) は key を放した道だけの物で、この道では使わない (astra と同じ)。

|装置|子が形式を変えられるか|この場面|
|---|---|---|
|Trident|変えられる (set_mode = tri_hal_mode)。固定の CLIENT と DISPLAY も変わる|起きる|
|GeForce|head の形式は変えられる (自分の scan 面、geforce/gf_v2_display.c の `gf_v2_mode_set`)。固定 CLIENT は INDEX8 640×480 のまま (geforce/backend_geforce.c の `gf_hook_scan_changed`)|起きない。保存 mode_hw は必ず fits し、init が home に戻すので head の mode_id は保存と同じ|
|Cirrus・PEGC|set_mode = 0 (cirrus/backend_cirrus.c の `cirrus_child_defaults`、sys/platform/pc98/video/backend_pegc.c の `pegc_child_defaults`)、mode は 1 つ|起きない|
|98 標準|planar の 200/400 行だけ (V/modeset.c の `gfx2_mode_set`)。fallback は stop_for_switch のまま (C の `stop_session_display`)|起きない|
|PowerMac の of_fb|id 1 だけ (of_fb/backend_of_fb.c の `set_mode`)。fallback|起きない|

## 2　案の比べ
|案|中身|足す状態|足す分岐|98 の往復|失敗した時|
|---|---|---|---|---|---|
|P (astra の推奨)|保存 scan 無し・固定表示・親の mode が CLIENT に合わない、の 3 条件で mode_hw から当てる|0|C に 2〜3 と、mode_hw から v2 の mode を引き直す 1|0|既存の復元失敗|
|**Q (選ぶ)**|head ループの飛ばす条件を「保存 mode_id と今の mode_id が同じ時だけ飛ばす」に変える。当てる道具は確定 E と同じ|0|C に条件 1 項 (§5 で決定済みの fits 1 項は別)|0|既存の復元失敗|
|R (別案)|形式が違う時だけ stop_for_switch を残す|1 (stop_session_display は引数が無く、親の形式を覚える static が要る)|C に 2 (停止と開始)|1 (leave → 文字の面の書き戻し → 再 enable・再退避、BWCE の出入り)|既存。565 の親 → INDEX8 の子の向きは restore_hw が効かず (C の `restore_parent` は indexed だけ) 確定 E の道も残るので、道が 2 本になる|
|S|key を持った道でも probe・prepare を先に呼び、CLIENT を親の形に組み直してから選ぶ|0|共通 1 と、装置の prepare に親の mode を渡す口|0|init の前の失敗が増える。引き継ぎの「probe を省く」(GUI_HANDOFF_DESIGN §4) に反する|

Q を選ぶ。理由: 状態を足さず、変えるのは条件 1 項だけ。両方向 (初期の親・明示の親) が同じ head ループ 1 本を通り、98 の往復は 0。装置の性質の旗も mode_hw の引き直しも要らず、共通層に装置名は入らない。mode の設定が 2 回になるのは確定 E と同じ扱い (ユーザー「形が変わる時は単純さを優先」)。

## 3　選んだ案の関数と順
変えるのは C の 2 か所。暫定判定の削除 (C の `reusable_format`) は段 1a の本体で、ここには数えない。関数の新設は無い。
1. restore_parent C: `if (gfx_mode_fits(be, &be->modes[i])) be->selected_mode = &be->modes[i];`。§5 の「適合する時だけ先に戻す」を既存の gfx_mode_fits (C) で書く。合わない時は子の mode が selected_mode に残る。
2. restore_packed_parent C を次に変える。C は変えない。
```c
if (!saved->scan && !saved->scan_alias &&
    (!saved->mode_id || a->head[h].mode_id == saved->mode_id)) continue;
```
戻りの順 (保存 scan が無い時):
1. gfx_resume_parent (V/session.c) → stop_child → stop_session_display = stop_display (C) の論理停止。binding の解放で T/trident_draw.c の `trident_draw_release` が隠れた V を返す。key・経路・文字の面はそのまま。
2. restore_parent: 保存 mode_hw の mode は fits しないので、selected_mode は子の mode のまま。restore_single と restore_hw の行は今のまま。
3. start_display(image->legacy200, image->backend) (C の `restore_parent`): C の `begin_display` は解放しない → I の `gfx_init_mode` → C の `gfx_select_and_init_backend` で reuse_mode = 子の mode が fits → T の init (T/backend_trident.c)。prepare (§1 (b) の組み直し 1 回) → 子の mode で trident_screen_init (T/lifecycle.c。active なので退避と route_enable は通らない) → I の `gfx_init_mode` → C の `begin_display` で head 0 の mode_id = 子の mode、scan_sid = 0。
4. restore_packed_parent の head ループ: 保存 mode_id (親) ≠ 今 (子) → C の gfx2_find_alias(DISPLAY) → gfx2_mode_find(保存 mode_id) → gfx2_mode_apply(保存 conn_mask) (V/modeset.c) → tri_hal_mode。configure(final) で貸出を取り消し両面を親の形にし、tri_mode_set、publish_mode、V/modeset.c の `gfx2_mode_apply` で head の欄と役割の再登録。
5. C の `restore_packed_parent` の bb_size が一致 → C の `restore_packed_parent` → CLIENT の画素 → 色 (INDEX8 なので 256 色) → C の `restore_packed_parent` で親の mode の gfx2_bind_draw・画素・全面 commit → publish_parent (C)。**mode の適用は全部公開の前**で、appslot_gfx_access(1) は publish_display (C) だけが呼ぶ。

- 接続の情報と mode の出所: conn_mask と mode_id は退避した head (C の `capture_parent`)。走査面は戻った後に引き直す DISPLAY の alias (C の `restore_packed_parent`)。mode_hw は 1 の先置きだけに使う。
- 保存 scan が有る時 (確定 E、変えない): scan_alias の親 (明示して mode を変えた親) と所有 scan の親 (GeForce) は C の `restore_packed_parent` を通り抜け、今までどおり init の後に当てる。
- 同じ形式の時: mode_hw が fits → init が親の mode で始める → head の mode_id が保存と同じ → 飛ばす。mode の設定は今と同じ 1 回。退避の時に付いていなかった head (mode_id 0) は対象外。
- 当てた後の head: 走査の欄が DISPLAY の alias になる (V/modeset.c の `gfx2_mode_apply`)。次の退避からは scan_alias の親として確定 E の道を通る。明示して mode を変えた親と同じ状態で、V/enum.c の `gfx2_head_info` の見え方は変わらない。
- 隠れた V: 4 の時点で DRAW は結ばれていない (1 と C の `begin_display` で解放済み、結ぶのは 5)。T/backend_trident.c の `tri_hal_mode` は空振りで、BUSY の戻りに当たらない。V は 5 の後、親の mode_id と表示の pitch で v_get (T/trident_draw.c) が取り直す。子の pitch の V は残らない。
- pitch 1024/2048: 表示と CLIENT の pitch は mode ごとに tri_mode_prepare が決める (T/mode_640.c。8 bpp は 1024、565 は mask 32 が有れば 2048、無ければ 1280)。tri_vram_init と configure(final) (T/backend_trident.c の `tri_hal_mode`) が mode の設定のたびに置き場を取り直すので、子の pitch を親に持ち越さない。
- 文字の面・BWCE: 退避は trident_route_enable、書き戻しは return98 の末尾、BWCE の出入りは enable・disable の中だけ (sys/platform/pc98/video/route_ra266.c の `trident_route_restore_text`、T/lifecycle.c の `mode_enable`)。この道は active のままで、どれも 0 回。CUI に戻る時の 1 回は今のまま。
- 失敗した時: head ループの失敗は C の `restore_parent` の先の failed → stop_for_switch → V/session.c の `gfx_resume_parent` の console。今の復元失敗と同じで、足す物は無い。

## 4　段 1a の訂正文
- 確定 A (置き換え): 「保存した head を当て直すのは、親へ戻る時の restore_packed_parent の head ループだけ。子の開始では当て直さない (引き継ぎの追記 3)。start_child に image は渡さず、apply_parent_heads は新設しない。Trident にも head 0 は有り、mode_id と conn_mask は常に保存される。走査の欄は初期の親が 0/0、明示の mode_set の後は scan_alias。」
- 確定 E (足す): 「走査の欄が 0/0 の親も、形式が違う時は同じ 2 回の設定で戻る (この追記の §3)。」
- §5 の「両呼び手」(置き換え): 「暫定条件は C の `begin_display`・`stop_session_display`・`inherit_draw` の 3 か所と定義 C の `reusable_format`。inherit_draw の C (固定面が PACKED8 の時は全 head が INDEX8) は残す。確定 B の『GeForce の直接色は従来の道』はこの判定で成り立ち、装置名の分岐は要らない。」
- §3 の表と §6 の CASE=2 (確定 C、置き換え): 「640×400 RGB565 の 1280 B/行・512000 B・125 ページは、表示と CLIENT が加速なしの時の値 (既定の mask 31 は 565 を TRI_MODE_NOACCEL にする、T/mode_640.c の `tri_mode_prepare`)。mask に 32 を足すと表示と CLIENT は 2048 B/行・819200 B・200 ページ。DRAW は常に幅×cpp = 1280 B/行 (T/trident_draw.c の `bind_screen`)。試験の期待は DRAW の pitch と表示・CLIENT の pitch を別に書き、後者は modes[].pitch (T/backend_trident.c の `build_modes`) から引く。」
- §5 の行番号: restore_parent は C、head ループは C の `restore_packed_parent`、Trident の mode の設定は T/backend_trident.c の `tri_hal_mode`。
- §6 の「子が明示 INDEX8 → 親 8」: TRI_PARENT_CASE=5 を新設して受ける (§5)。

## 5　試験
|向き|検査と例|戻った後に見る事|
|---|---|---|
|INDEX8 の親 → 565 の子 → 親|gfx2_trident_draw の TRI_PARENT_CASE=3 ((0,3) 既存、(1,3) を足す)。gfx2_handoff_devices (tests/gfx/gfx2_handoff_devices.py) に (PACKED_CHILD 0、TRI_DIRECT 0 と 1、親 3) を足す|last_mode_id = 1、selected_mode の hw_mode・形式・pitch、resources.client_surface の形式、bb_size が退避の時と同じ、親の CLIENT と DRAW に置いた目印の画素、256 色。mode の設定は子の変更 1 回 + 戻り 2 回|
|565 の親 → INDEX8 の子 → 親|TRI_PARENT_CASE=5 (新設、(0,5) と (1,5))。handoff に (0,0,5)|last_mode_id = 8、形式 RGB565、表示・CLIENT の pitch = modes[].pitch、DRAW は 1280、色数 0、親の画素。戻りの設定 2 回|
|同じ形式|TRI_PARENT_CASE=1 (INDEX8、既存) と 2 (565 を継ぐ子、DESIGN §6)|戻りの設定が CASE=1 は 1 回、CASE=2 は 2 回 (確定 E)|
|経路 (3 つの向きの全部)|gfx2_handoff_devices の数え (fixture の gfx2_handoff_devices.c の `__wrap_v1_bridge_retire`)|親子の間で enables 1・disables 0・saves 1・restores 0・closes 0・bridge.writes 1。最後の CUI で disables・restores・closes が各 1|
|ほかの装置|gfx2_cirrus_draw・gfx2_pegc_draw・gfx2_pc98_bind・gfx2_planar_parent・gfx2_gf_display・gfx2_of_session・gfx2_session_switch|期待を変えない|

handoff の親 1 の数 (binds +2、色 +512) は向きごとに違う。mode の設定 1 回につき trident_sync_bind が 1 回増える (T/backend_trident.c の `init`) ので、期待は設定の回数から書く。

変異 (各行独立、C。対象を実行する検査に登録する):
|id (案)|置き換え|落ちる所|
|---|---|---|
|gd1a_head_same|§3 の 2 を元の `if (!saved->scan && !saved->scan_alias) continue;` に戻す|gfx2_trident_draw (0,3) の「Trident parent」|
|gd1a_fit_first|§3 の 1 の gfx_mode_fits の条件を外す|同 (0,3) と (0,5)|
|gd1a_child_id|C の `restore_packed_parent` の saved->mode_id を a->head[h].mode_id にする|同 (0,3)|
|gd1a_apply_always|§3 の 2 の `a->head[h].mode_id == saved->mode_id` を 0 にする|同 (0,1) の設定の回数。gfx2_cirrus_draw にも登録し、親の復元で落とす (set_mode が無い)|
|gd1a_physical|stop_session_display に形式の比べを戻す (案 R)|gfx2_handoff_devices の親 3 の「Trident stop order」|

実機 (Ra266 の Trident、ノートに頼む。像の更新が要る):
1. 既定 (mask 31)。GUI に窓と壁紙を置く → 565 のまま終わる子を起動して終える → GUI の大きさ・色・窓・壁紙が元どおりで、窓を動かしても周りが崩れない。親子の間で 98 の画面に切り替わらない。
2. KDEBUG=1 の像で `tri ge mask 63` にして 1 をもう一度 (表示 2048 B/行の 565 から 1024 B/行の INDEX8 へ戻る)。戻った後に GUI から gfx2_ge all が PASS。
3. 続けて同じ形式の子 (hello_gfx・gxfull) を 2 回。1 の後の親は scan_alias の道を通るので、その道も見える。
4. GUI → CUI で 98 へ 1 回、文字の面が GUI に入る前のまま。
565 の親の向きは実機で作れない (gshell は mode_set を呼ばない、userland/gshell/src/ffi.rs の `unicode_to_ank` は宣言だけ) ので、host だけで見る。

## 未決
1. 実機の手順 1 に使う子が今は無い。gfx2_ge 565 (userland/diag/pc98/gfx2_ge.c の `run_565`) も gfxdiag mode (userland/system/gfxdiag.c) も元の mode に戻してから終わる。gfx2_ge に「戻さずに終わる」引数を 1 つ足すか、host だけで受け入れるかは PM。
2. 当てた後に head の走査の欄を空に戻さない (§3)。戻すなら gfx2_scan_ref_swap(a, h, NULL) の 1 行。固定表示の装置では欄 0/0 と scan_alias は同じ意味なので、足さない方を推す。
3. §1 (b) の道 (active のまま T/backend_trident.c の `trident_backend_prepare` を通る) は今の検査に例が無く、ここでは読んだだけ。実装の最初に (0,3) で確かめ、通らなければ失敗の段を PM に返す。

## 確定 (2026-12-22、Opus の点検、PM が反映。**上の本文・DESIGN.final.md と食い違う所は、この節が正**)
- 飛ばす条件 (gfx_core.c の restore_packed_parent の head ループ): `if (!saved->scan && (!saved->mode_id || (a->head[h].mode_id == saved->mode_id && !child_scan_count))) continue;`。これで scan_alias の欄が要らなくなるなら消す (gfx2_packed_core の TEST 26 が通るかを確かめる。通らなければ残して報告)。
- GeForce: 「起きない」は誤り。head 0 に自分の走査面を張ったまま終わる子では、別 mode でも同 mode でも上の条件で親の mode を当て直す (今の main の戻し漏れの直り。gfxdiag mode がこの形)。gfx2_handoff_devices に「GeForce 単頭の親、head 0 に子の面、別 mode と同 mode」の 2 例。
- restore_parent の selected_mode の先置きは gfx_mode_fits が通る時だけ。
- 確定 E の「mode の設定 2 回」は、親子で形式か mode が違う時だけ。同じ形式の子から戻る時は 0 回。試験の回数は gfx2_mode_apply の呼び出し (0 か 1) で書く。
- 確定 C の大きさ: 台帳の npages は全 mode の最大で固定。125・200 ページは使用量で、試験で期待しない。DRAW は 1280 B/行、表示と CLIENT は mask 32 で 2048。
- (0,3) の 1 例は leave を呼ばない異常終了 (gfx_exit_stop → resume) に変える。
- 直す変異の一覧: tests/registry.toml の gfx_core.c 620 行付近・reusable_format・scan_alias を置換元に持つ物。gd1a_child_id は作らない (gfx2_omit_restore_scan と重なる)。
- 実機の手順 1・2 は今回は無し (565 のまま終わる子が無い)。host で受ける。実装の最初に (0,3) を実行して、静的な読み (backend_trident.c の prepare が台帳を暫定の INDEX8 に組み直す 1 回) を確かめる。


---

## 追記 2 (ADDENDUM2.final)

### gfx-direct 段 1a 追記 2 r1　親の画素を退避・復元する範囲

基点 main 5fd2ac555 (作業木 wt/os32-v3/gfx-direct、変更なし)。読んで追っただけで、実行はしていない。実測は gfx-direct-1a2/RESULT.md の (0,3) の表だけ。
略記: C = sys/hal/gfx/gfx_core.c、I = sys/hal/gfx/gfx_core_init.inc、B = sys/hal/gfx/gfx_core_framebuffer.inc、U = sys/hal/gfx/gfx_core_surface.inc、V = sys/hal/gfx/v2/、T = sys/dev/video/trident/、F = tests/support/fixtures/gfx2/gfx2_trident_draw.c。例は (TRI_DIRECT, TRI_PARENT_CASE)。「予約量」= 台帳の npages×4096、「使用量」= CLIENT の pitch×高さ。

## 1　bb_size を書く所・読む所
|書く所|値|通る時|
|---|---|---|
|B gfx_bind_client (全装置)|予約量|C の `gfx_select_and_init_backend` (init の前)、I の `gfx_init_mode`・I の `gfx_init_mode`・I の `gfx_init_mode`、U の `gfx_reinit_surface_roles` = gfx_reinit_surface_roles(1,·) の全部: V/modeset.c の `gfx2_mode_apply` (mode の適用の末尾、shim の装置)、C の `rebind_child` (結び直し)、V/draw_bind.c の `gfx2_bind_draw`、sys/hal/gfx/gfx_policy.c の `gfx_policy_reeval` (DIRECT への切替)、U の `gfx_v86_return` (V86 から戻る)|
|T/backend_trident.c publish_mode、prepare|使用量 (client_bytes、T/resources.c の `configure`)|init の末尾、enter、leave、shutdown、tri_hal_mode|
|sys/platform/pc98/video/backend_pegc.c の `pegc_reserve_backbuffer`、cirrus/backend_cirrus.c の `cirrus_init`、of_fb/backend_of_fb.c の `of_fb_bind`、backend_pc98.c の `pc98_child_defaults`|予約量 (98 標準は静的 128 KiB)|各 init|

|装置|初期化の後|明示の mode 変更の後|復帰の後|
|---|---|---|---|
|Trident (RAM fallback・LFB 共有とも)|使用量 (I の `gfx_init_mode` で予約量 → I の `gfx_init_mode` の enter で使用量)|予約量 (publish_mode で使用量 → V/modeset.c の `gfx2_mode_apply` で予約量)|適用を飛ばせば使用量、適用すれば予約量|
|GeForce|307200 (固定 CLIENT 640×480、予約量 = 使用量。geforce/geforce_module.c の `geforce_boot_reserve`)。モジュールの mode_set は shim でなく V/modeset.c の `gfx2_mode_apply` を通らない|同じ|同じ|
|Cirrus・PEGC|307200 (sys/platform/pc98/gfx_surfaces.c の `GFX_PFN`)。mode の変更は無い|—|同じ|
|98 標準 (planar)|131072。packed の道 (C の `restore_packed_parent`) を通らない|—|同じ|
|of_fb|予約量 (sys/platform/powermac/display_provider.c の `display_provider_boot_reserve`)。使用量 stride×高さ はそれ以下|id 1 だけ|同じ|

読む所: C の `capture_parent` (退避の範囲)、C の `restore_packed_parent` (packed の照合)、C の `restore_parent` (planar の照合)、U の `gfx_selected_selfcheck` (selfcheck、予約量と使用量の両方を許す)、T/trident_module.c の `modes_valid` (モジュールを読み込む時だけ)、geforce/backend_geforce.c の `geforce_transfer`。client_bytes を読むのは T/backend_trident.c の `publish_mode`、T/present.c の `trident_present`、T/trident_module.c の `modes_valid`。
今の main で明示の変更をした親が通る理由は「両方とも予約量だから」で合う。退避の時は予約量。戻りは scan_alias なので C の `restore_packed_parent` が必ず当て直し (init の後の scan_sid は 0 で C の `restore_packed_parent` が一致しない)、末尾の B の `gfx_bind_client` でまた予約量になる。初期の親は両方とも使用量。F の `parent_roundtrip` と F の `_start` は「明示の変更の後は bb_size = 予約量」を固定している。
崩れる組は 2 つ:
- (a) 初期の親 + 戻りに適用 = (0,3)・(1,3)。使用量 対 予約量。astra が見た物。
- (b) 明示の親 + 戻りに適用なし。ADDENDUM.final の確定の飛ばす条件で新しくできる組で、(0,2) (565 の親・継ぐ子) と gfx2_handoff_devices の (0,0,4) (mode 6 の親・BUILTIN の子)。予約量 対 使用量。**(a) だけ直すと次はここで止まる。**
ほかに 2 点。予約量で写すと、LFB 共有では表示面の後ろ (隠れた V・カーソル・模様の置き場、T/backend_trident.c の `tri_hal_mode`) まで写して C の `restore_packed_parent` で書き戻す。また初期の親でも gfx_policy.c の `gfx_policy_reeval` か U の `gfx_v86_return` を 1 回通ると予約量になるので、今の main の同じ形式の戻りも履歴で変わり得る (読みだけ)。
## 2　案の比べ
|案|変える所|範囲が一致するか|ほかの装置|
|---|---|---|---|
|A (astra の 1): bb_size を使用量に統一|B の `gfx_bind_client` (共通、全装置の全 init)・of_fb・pegc・cirrus の各 init、F の `parent_roundtrip`・F の `_start` と変異 tri_bb_capacity_only の期待|する|of_fb の bb_size の値が変わる。公開の alias の bytes (V/v1_bridge.c の `v1_alias_desc` は予約量) と意味が分かれる|
|B: 照合を「今の bb_size ≥ 退避」にする|C の `restore_packed_parent`|(a) は通る。(b) は通らない (512000 < 1228800)。予約量で写す分も残る|変わらない|
|C: 退避だけ mode の pitch×高さ (gfx_backend_mode)|C の `capture_parent`|照合が bb_size のままなら (a)(b) とも合わない|GeForce の mode の表は走査面の形を指す時が有る (geforce/backend_geforce.c の `gf_hook_scan_changed`)|
|**D (選ぶ): 退避と照合の両方を、台帳の CLIENT の面の pitch×高さから引く**|C の 2 行と小さい関数 1 つ|同じ関数なので必ず一致。範囲は mode が使う画素だけ|GeForce・Cirrus・PEGC は 307200 のまま。planar は通らない。of_fb は最後の行の後ろの端数を写さなくなるだけ (子が消すのも pitch×高さ、of_fb/backend_of_fb.c の `of_fb_child_defaults`)|

D を選ぶ。bb_size は書き手が 2 系統あり、途中で意味が替わるのが元なので、範囲の出所から外す。台帳の面は bb[0] と bb_pitch の出所 (B の `gfx_bind_client`) で、Trident は mode ごとに configure が幅・高さ・pitch を書く (T/resources.c)。既存の固定 (F の `parent_roundtrip`・F の `_start`) も変えずに済む。
## 3　確定する式・関数・順
```c
/* Pixels the current mode uses in CLIENT; bb_size may be the reservation. */
static u32 packed_client_bytes(const struct gfx2_adapter *a)
{
    const struct ledger_surface *client = ledger_surface_find(a->kind, LEDGER_ROLE_CLIENT);
    return client ? (u32)client->pitch * client->height : 0;
}
```
1. capture_parent: C の `u32 bytes = g_backend->bb_size;` は planar 用に残す。C の `capture_parent` の次に `if (packed && !(bytes = packed_client_bytes(a))) return OS32_ERR_IO;`。
2. restore_packed_parent の C を `if (packed_client_bytes(a) != image->bytes) return OS32_ERR_IO;` に替える。位置 (head ループの後、release_child_scans の前) は変えない。
3. C の `restore_parent` (planar) と bb_size を書く所は変えない。状態は足さない。bb_size は「予約量か使用量」のまま (U の `gfx_selected_selfcheck`)。
## 4　道の追跡 (退避 → 子 → 論理停止 → init と enter → head ループ → 写し → 色 → DRAW → 公開)
|欄|(0,3)・(1,3)|(0,5)|(0,1)・(1,1)|(0,2)・handoff (0,0,4)|判定|
|---|---|---|---|---|---|
|bb_size|使 → 予 (C の `rebind_child`) → 使 (子の mode) → 予 (適用)|予 → 予 → 使 → 予|使 → 予 → 使|予 → 予 → 使|意味が替わる。§3 で範囲から外す|
|範囲 (§3)|491520 = 491520 (1024×480)|512000 = 512000 (1280×400)|491520 両方|512000・409600 両方|一致|
|bb_pitch|prepare の暫定で一時 1024 (T/backend_trident.c の `trident_backend_prepare`) → publish_mode と B の `gfx_bind_client` が同じ値|同左|同じ値|暫定を通る (0,2)|復元は読まない (CLIENT は一括、DRAW は保存 draw_pitch)|
|gfx_current_height|I の `gfx_init_mode` で子 → 適用の T/backend_trident.c の `publish_mode` で親|480 → 400|親|親|替わらない|
|selected_mode|子 → 適用で親 (T/backend_trident.c の `publish_mode`)|同左|親 (C の `restore_parent`)|親|替わらない|
|head の mode_id・conn・scan_sid|子・1・0 (C の `begin_display`) → 親・保存・alias|同左|親・1・0|親・1・0 (退避の時は alias。固定表示の見え方は同じ、V/enum.c の `gfx2_head_info`)|替わらない|
|色 (gfx2_pal・装置の dac・16 色の影)|I の `gfx_init_mode` で初期化、565 の init は publish_colors 無し (T/backend_trident.c) → C の `restore_packed_parent` が 256 色と影の 16 色を全部書く (V/session_palette.c の `gfx2_palette_update`)|C の `restore_packed_parent` で 256 色を記録 (今の (0,2) と同じ並び)|C の `restore_packed_parent`|C の `restore_packed_parent`|途中の値は全部上書き|
|台帳の世代|configure で resources.generation と mode.generation が一緒に進む (T/backend_trident.c の `tri_hal_mode`)。I の `gfx_init_mode` の regen は台帳だけで、drawable (T/backend_trident.c) は装置の中の 2 つを比べる|同左|同左|同左|替わらない|
|DRAW の pitch と大きさ|C の `restore_packed_parent` は親の mode と保存 draw_pitch|同左|同左|同左|替わらない|
|dirty・layer・child_scan_count・restore_hw|末尾で戻す (C の `restore_packed_parent`)。Trident は 0、key を放さないので未使用|同左|同左|handoff は restore_hw を使う (C の `restore_parent`)|替わらない|
- 「(3,1)」は該当の例が無い (TRI_DIRECT は 0 と 1) ので、同じ形式の (0,1)・(1,1) と読んだ。(b) の 2 例も足した。
- 意味が替わる欄は bb_size だけだった。暫定の INDEX8 の組み直し (T/backend_trident.c の `trident_backend_prepare`) は (0,3)・(1,3) のほか (0,2) でも 1 回通る (565 の親の init)。
- fixture の落とし穴: (1,3)・(1,5) は F の `_start` の `chip.pc98_initialized = true` が要る。偽の装置は LFB への書きを黙って捨てる (trident_device_fake.c の `access`)。今は CASE 1 だけに付いている。
- 追っていない所: GeForce の 2 例は大きさの欄 (307200 で固定) だけ確かめ、道の全部は読んでいない。通す順: (0,3) → (1,3) → (0,5)・(1,5) → (0,2) → handoff (0,0,4) → (0,1)・(1,1) → handoff の PACKED_CHILD 3 例 → GeForce の 2 例 → ほかの装置の回帰。
## 5　試験と変異の足し引き
|変異 (案)|置き換え|落ちる所|
|---|---|---|
|gd1a_range_save|§3 の 1 の行を消す|(0,2) の「Trident RGB565 parent restore」、handoff (0,0,4) の「Trident reselect」|
|gd1a_range_check|§3 の 2 を元の bb_size の比べに戻す|(0,3) の「Trident parent」|
- 予約量を使う変異 (gd1a_range_reserve) は外した。大きい画面の段 2 から絵を控えないので、この値は前後の大きさの比べだけに使い、予約量に替えても結果が変わらない。
- 足す: 各例で、戻った後の台帳の CLIENT の pitch×高さが退避の前と同じ事と、CLIENT の最後の画素 ((高さ−1)×pitch + 幅−1、F の `parent_roundtrip` の式) の目印。(1,3)・(1,5) では、使用量の直後の LFB の 1 バイトを子の間に書き換え、戻った後も残る事。
- 直す・引く: ADDENDUM.final §5 の「bb_size が退避の時と同じ」は成り立たない ((0,3) は 491520 → 1228800) ので消す。F の `parent_roundtrip`・F の `_start`・tri_bb_capacity_only は変えない。
- tri_early_size (tests/registry.toml): (0,2) では落ちなくなる (init の後の使用量が退避と同じ)。(0,3)・(0,5) で落ちる。登録先は gfx2_trident_draw のまま。
- gfx2_palette_per_head・gfx2_palette_before_modes (同じ登録): 置換元に C の `restore_packed_parent` の行を含む。620 行の直しと一緒に直す。
## 未決
of_fb で端数を写さなくなる事を「動きが変わらない」に数えてよいか。gfx2_of_session で確かめる (未実行)。§1 の末尾の「初期の親でも予約量になり得る」道が実機の GUI で通るかは調べていない。D はどちらでも一致する。

## 確定 2 (2026-12-22、Opus の点検、PM が反映。**この節が ADDENDUM.final.md・ADDENDUM2 の本文より優先**)
製品: 案 D (packed_client_bytes 1 つと 2 行) をそのまま。条件式は ADDENDUM.final の確定のまま。
試験の側で必ず入れる物 (F = tests/support/fixtures/gfx2/gfx2_trident_draw.c):
1. F の `parent_roundtrip` の `bb_size` の期待を `(u32)sf->pitch * sf->height` に替える (F の `_start` はそのまま)。(0,0) も道の表と通す順に入れる。
2. 偽の台帳の CLIENT に高さを入れる: gfx2_session_switch.c の `setup` に `.width=mode.width,.height=mode.height`、gfx2_of_model.inc の `setup` に `.width=W,.height=H`。
3. gfx2_handoff_devices.c の GeForce 側で、setup_gf_display() の直後 (a を取った後) に `a->vram_phys = PAGE_SIZE;`。
4. 目印の 1 バイトは「親と子の使用量の大きい方の直後」に置く ((1,3) は 614400、(1,5) は子が mode 1 なら 512000)。模様とカーソルの確保はそこに書かない。
5. 変異 gd1a_range_save の fail は「FAIL Trident parent」。handoff の「Trident reselect」は gfx2_handoff_devices に登録する行にだけ使う。
6. (0,1) の子の前に gfx_v86_return() を 1 回呼ぶ例を足す (V86 から戻った後の親が、今の main では戻しに失敗する計算。案 D で直る。1 例だけ)。
通す順: (0,3) → (0,0) → (1,3) → 残りは追記のまま。GeForce の 2 例は、home へ戻す期待値が読みと違えば、その値を記録して止まる (製品の差分は残してよい)。
