# gfx-direct 詳細設計 — 子の表示開始と直接色

> 状態: **現行 (2026-12-23 確定、2026-12-29 に今のコードに合わせて畳んだ)** — GUI の下の直接色 (16・32 bpp) の設計。実装は main。畳む前の版: `git show cfcf7e759:docs/decisions/gui/GFX_DIRECT_DESIGN.md`

要点:
- 直接色は RGB565 と XRGB8888。色の表を持たず (色数 0)、kernel の表の設定は断る。LIB は自分の表で INDEX の色を引く。
- 同じ装置・同じモードの子は DRAW を結び直すだけ。親へ戻る時は kernel が保存した head のモードを当て直す。画素は控えない。
- 範囲の照合は台帳の CLIENT の pitch×高さ (`packed_client_bytes`)。`bb_size` (予約量か使用量) は使わない。

| 何をする時 | 読む節 |
|---|---|
| どこに色の表・INDEX8 の前提があるか | §1、§4 |
| 形式・行幅・容量 | §2、§3 |
| 親子の切替と復帰 | §5、§5-1、§5-2 |
| 試験・受入 | §6、§7 |
| 残り・未確認 | §8 |

略記: C = `sys/hal/gfx/gfx_core.c`、V = `sys/hal/gfx/v2/`、T = `sys/dev/video/trident/`。

## 1. 実物の確認

- `gfx_enter_for` (C) の mode は開始オプションで、`gfx2_mode_set` の mode ID ではない (`GFX2_ENTER_BUILTIN` を除いた値が 2 を超えると `OS32_ERR_INVAL`)。
- 形式 ID と行幅は `sys/include/gfx_format.h`、寸法の検査は `sys/include/gfx_mode.h` の `gfx_mode_layout`。
- LIB の `gfx2_draw_enter` は display_enter の後に DRAW の SID・世代・記述を読み (`userland/lib/gfx/v2/context.c` の `refresh_draw`)、取得に失敗したら display_leave する。

パレット・INDEX8 を前提にする利用側:

|利用側（相対パス）|境界|
|---|---|
|`sys/hal/gfx/gfx_core_api.inc` の `gfx_set_palette_hal`・`gfx_lease_palette`、C の `capture_parent`|v1 単色・lease、内部復元|
|V の `session.c` の `gfx2_session_info`、`display.c`、`session_palette.c` の `gfx2_session_colors`|公開色数、更新、論理色|
|V の `draw_bind.c` の `gfx2_restore_palette16`、`v1_shim.c` の `shim_palette`|16色復元、互換用 RGB 表|
|`sys/dev/video/trident/backend_trident.c` の `trident_backend_prepare`、`geforce/backend_geforce.c` の `geforce_transfer`|INDEX8 転送・DAC・初期色|
|`userland/lib/gfx/v2` の `surface.c` の `gx_palette_read`、`color.c` の `gx_pack_n`|色表取得、色指定、更新|
|同 `raster.c`、`fallback.c`、`band.c`、`transfer.c`|索引画像、変換、量子化、COPY キー|
|`userland/system/gfxdiag.c` の `run`、`userland/lib/tilemap/tilemap_core.c` の `tilemap_set_palette`|INDEX8 診断、16色設定|

## 2. 形式の記述と行幅

- `gfx_format_desc`: `GFX_FMT_RGB565` (HAL 内部 ID 2) と `GFX_FMT_XRGB8888` (3) は bpp 16・32、indexed 0、planes 1、palette_count 0。`GFX_PAL_ENTRIES` は展開しない。
- `gfx_format_row`: 幅 × 2 または × 4 (XRGB8888 は X を含む格納幅)。`width > U32_MAX / cpp` は失敗。幅 0・未知の形式も失敗で、失敗時は出力を変えない。
- `gfx_mode_layout`: pitch は最小行幅以上 (余白は可)。pitch×高さ、plane×面数の overflow は失敗。PLANAR4 の端数は切り上げ。

## 3. CLIENT の容量

- Trident の表示と CLIENT の pitch は display_width × cpp (`T/resources.c` の `configure`)。DRAW は常に幅×cpp (`T/trident_draw.c` の `bind_screen`) で、640×400 RGB565 は 1280 B/行。
- 640×400 RGB565 の表示と CLIENT は、加速なしで 1280 B/行・512000 B、GE の mask に 32 (`TRI_GE_D565`) を足すと 2048 B/行・819200 B。
  - 加速なしになる条件は `T/mode_640.c` の `tri_mode_prepare` (RAM fallback で GE を使わない形式など)。製品の既定 (`TRI_RAM_FALLBACK_DEFAULT` 1、mask 31) の 565 は 1280 B/行。LFB 共有 (RAM fallback なし) は mask 31 でも 2048 B/行。
- 台帳の npages は全 mode の最大で固定 (`T/vram.c` の `tri_vram_display_max_bytes`)。125・200 ページのような値は使用量で、試験で期待しない。
- 容量の判定は `gfx_mode_fits` (C): CLIENT の形式・面数・closing・各 offset の間の残量、DISPLAY の数と容量。不足する mode の選択は失敗し、既定へ黙って替えない。
- Trident は通常、同じ VRAM に 2 役を置く (`sys/kern/mm/pgalloc_surface.inc` の `ledger_surface_create`)。
- GeForce の v1 の CLIENT (RAM) と DISPLAY (MMIO) は 640×480 INDEX8 (各 307200 B) のまま。v2 の走査面の形式・寸法は head ごとの mode と面で決まり、固定面で直接色を転送しない。
- PowerMac は INDEX8 の shadow (`sys/platform/powermac/display_provider.c`) を保つ。

## 4. パレット利用側と色の口

### kernel の口

- 直接色だけの session は colors・lease_count・lease_mask が 0 (接続中に INDEX8 の head があれば 256、planar は 16)。
- `gfx2_palette_get`: `first`・`count` が色数の外は `OS32_ERR_INVAL`。count 0 は色数を返す (直接色は 0)。
- `gfx2_palette_apply` (`gfx2_palette` も同じ): 引数と所有者の検査の後、provider に `apply_palette` があって色数 0 なら `OS32_ERR_NOSYS` (副作用なし)。`sdk/include/os32/os32_gfx2.h` に直接色の NOSYS を 1 行で書く。
- v1 は backend の選択 mode が直接色かで断る (`direct_color_mode`): `gfx_set_palette_hal` は busy か直接色なら void のまま何もしない。`gfx_lease_palette` は busy (`OS32_ERR_BUSY`)・引数・backend の口の検査の後、直接色なら `OS32_ERR_NOSYS`。毎回 `gfx2_session_info` を引く判定は足さない (Trident は直接色で DAC を素通しにする)。
- 混在時は INDEX8 の head の 256 色を残す。直接色の DRAW の変換にはその表を使わない。planar の 16 色と INDEX8 の貸出範囲は変えない。
- 内部の復元は公開の拒否を通らない。`capture_parent` は 256 色と 16 色を保存し、`restore_packed_parent` は色数があれば `gfx2_palette_update` で当て、残りを `gfx2_pal_set`。色数 0 でも `apply_palette` があれば内部の更新で 256 色を DAC と論理表へ戻す。初期の DAC と `gfx2_restore_palette16` (planar) は変えない。
- GeForce の子の初期値は、直接色でも既定の 256 色を DAC と論理表へ入れ、LUT を直線に戻す (`backend_geforce.c` の `geforce_child_defaults`、`linear_lut`。親へ戻る時も直線にする。[GUI_MODES_DESIGN](GUI_MODES_DESIGN.md) §5)。

### 描画の側 (LIB・アプリ)

- 描画先の形式は DRAW の transfer_fmt、一般の面は desc.fmt で決める。ARGB の色はそのまま詰める (量子化しない)。
- 直接色の先の `GX_COLOR_INDEX` は、GX ごとの LIB の表 (無ければ既定の 256 色) で引く (`surface.c` の `gx_pack`・`gx_index_palette`)。`gfx2_draw_palette` は、直接色で kernel が 0 か NOSYS を返した時に LIB の表へ入れる。表の持ち方は GUI_MODES_DESIGN §2。
- 生の番号を比べる COPY の鍵は INDEX8 の元だけ。
- `gfxdiag`: `mpeg` は `main` で処理する (道の指定 `[auto|hw|shader|cpu]` は `mpeg` だけで、既定は `auto`。別に `gfxdiag mpeg time` が道ごとの時間を測る。キー待ちなし。[DVD_SHADER_DESIGN](DVD_SHADER_DESIGN.md) §7)。`run` は `3d`・`dev`・`calc`・`palblit`・`stretch8`・`video`・`overlay`・`scroll` を先に処理する (`calc` より後は session の照会の後)。残りの `display`・`owner`・`surface`・`rotate`・`mode` は transfer_fmt が INDEX8 でなければ rc=1。
- `gfxdiag` と tilemap は「コードは変えない・試験だけ」とした (`gx_pack_n` は渡した表で変換する、tilemap は戻り値を捨てる、`gfx2_palette_apply` は NOSYS を返すため)。
- `tilemap_set_palette` は `gfx2_draw_palette` を呼んで戻り値を捨てる。画面宛てが直接色なら LIB の表に入る。
- `hwscroll_probe` に直接色の分岐は足さないとした (色表の設定の失敗で -1 で終わるため)。`hwscroll_probe` は今の木に無い。
- GUI を直接色にする段の前に片付ける物は持越し台帳の GUI-DIRECT-APPS: gdi_test・hwscroll_probe・gfx200_test・paldac の色表、gfxdiag の display・owner・surface・rotate・mode が rc=1、tilemap の既定色。

## 5. 引き継ぎとの合わせ

- 同じ装置・同じモードの子は stop/start_display をせず DRAW を結び直すだけ (ユーザー決定 2026-12-20「結び直すだけに変える」)。順と失敗の扱いは [GUI_HANDOFF_DESIGN](GUI_HANDOFF_DESIGN.md) の「2　初回の分岐と結び直し」。
  - `inherit_draw` (C) の条件: 装置が同じ、`reuse_mode` が今の mode、mode を持つ head は結合があり保留 flip が無い。固定面の形式は見ない (GeForce の直接色の親子も結び直す。GUI_MODES_DESIGN §5)。合わなければ `rebind_child` は 1 を返し、stop → `start_child`。
- `stop_session_display` は fallback の backend の時だけ `stop_for_switch`、ほかは論理停止 (`stop_display`)。`begin_display` は別の backend を選んだ時だけ `finish_switch` する。
- 指定なしの子は現在の非 planar の mode (`reuse_mode`)。planar、組み込みの指定、子の明示の mode_set は既存の道。子の途中で書き先を戻さない。
- 子の開始では保存した head を当て直さない。当て直すのは親へ戻る時の `restore_packed_parent` の head ループだけで、共通層に装置名の分岐は入れない。
- 子の再入では明示して替えた現在の head を保つ。子の開始が途中で失敗したら、作った結合を解放して親を復元する。
- 親の走査面の参照は `drop_parent` まで親が持ち、子に所有権を渡さない。GeForce (`stop_before_detach`) の子の走査面は停止の時に参照を持ち、親の mode を当てた後に返す (`release_child_scans`)。
- CUI へ戻る時に装置を解放する。

### 5-1. 形式を変えた子から親へ戻る時の mode

順 (`restore_parent` → `restore_packed_parent`):
1. 保存した mode_hw の mode が `gfx_mode_fits` を通る時だけ、先に `selected_mode` にする (通らないのに置くと init の前に `OS32_ERR_IO`。合わなければ子の mode が残る)。`restore_single` は保存した head 1 に走査の欄 (`scan`・`scan_alias`) が無い時。
2. `start_display`。Trident は active のまま `trident_backend_prepare` を通り、CLIENT が INDEX8 でなければ台帳だけ暫定の INDEX8 に組み直す (装置には書かない)。
3. head ループ。飛ばす条件は次の式。
   ```c
   if (!saved->scan && (!saved->mode_id ||
       (a->head[h].mode_id == saved->mode_id && !child_scan_count))) continue;
   ```
   走査面は保存した `scan`、無ければ `gfx2_find_alias` の DISPLAY。`scan_sid`・`mode_id`・`conn_mask` が全て一致すれば省き、違えば `gfx2_mode_find` と `gfx2_mode_apply` (保存した conn_mask)。
4. §5-2 の照合 → `release_child_scans` → 色 (§4) → 保存時に DRAW があった head を現在の mode で `gfx2_bind_draw` → `publish_parent`。mode の適用は全部公開の前。

- 戻りの `gfx2_mode_apply` は、親子で mode (と形式) が違う時、親が自分の走査面 (ALIAS でない scan) を持つ時、GeForce の子が自分の走査面を張ったまま終わった時。Trident で同じ mode の子からは 0 回。形式が違う Trident は設定が 2 回になる (init で子の mode、次に親の mode)。正しさに影響しないので減らさない (ユーザー「形が変わる時は単純さを優先」)。
- GeForce: head 0 に自分の走査面を張ったまま終わる子 (`gfxdiag mode` の形) では、別の mode でも同じ mode でも親の mode を当て直す。
- 当てた後の head の走査の欄は空に戻さない。
- Trident はこの道で active のまま (98 の画面への往復・文字の面の退避と書き戻しは無い)。
- 失敗は `stop_for_switch` と引き継ぎの既存の失敗処理へ。
- 形式の違う時だけ物理停止を残す案は採らない (状態と 98 の往復が増える)。init の前に CLIENT を親の形へ組み直す案も採らない (装置の口と init 前の失敗が増え、引き継ぎの「probe を省く」に反する)。

### 5-2. 親の画素を退避・復元する範囲

- 退避は 1 ページの控え (`parent_display`: backend・mode・色・head の mode と接続・走査面の参照) だけで、CLIENT と DRAW の画素は控えない。
- packed (結合した DRAW に display_fmt がある) の親は `bytes` に `packed_client_bytes` (台帳の CLIENT の pitch×高さ) を置き、0 なら `OS32_ERR_IO`。復元で今の値と違えば `OS32_ERR_IO`。planar の親は `bb_size` のまま照合する。
- `bb_size` は書き手で意味が替わる (`gfx_bind_client` は予約量、Trident の `publish_mode` は使用量)。`gfx_selected_selfcheck` は両方を許す。mode の適用・結び直し・V86 からの戻り (`gfx_v86_return`) を通ると予約量になるので、packed の範囲の出所にしない。
- `bb_size` を使用量に統一する案は採らなかった (全装置の init と公開の alias の bytes の意味が分かれる)。「今の値 ≥ 退避」の照合は明示の親が予約量で退避する組で通らない。

## 6. 受入と検査

変異の正は `tests/registry.toml`。gfx2_trident_draw の組は (`TRI_DIRECT`, `TRI_PARENT_CASE`)。`TRI_DIRECT` 1 は LFB 共有、0 は RAM fallback。

|検査 ID|入力 → 観測|
|---|---|
|gfx2_trident_draw 全組の戻り|(0,0)・(1,0)・(0,1)・(1,1)・(0,2)・(0,3)・(1,3)・(0,4)・(0,5)・(1,5)。戻りで親の mode・形式・pitch、CLIENT の pitch×高さが退避前と同じ、DRAW の再描画、色数|
|同 CASE 0・1|INDEX8 の親と同じ形式の子 → mode_apply 0 回。CASE 1 は子の開始で色・CLIENT・表示が初期値。(0,1) は子の前に `gfx_v86_return` を呼び、戻れる|
|同 CASE 2|RGB565 の親と継ぐ子 → 色数・lease 0、get (3,1) は INVAL、apply は NOSYS、lease は count 0 が INVAL・1 が NOSYS、`gfx_set_palette_hal` で論理表と DAC 書込数が不変。赤 `0xf800` の読み戻し。表示の pitch は (1,·) 2048・(0,·) 1280、DRAW は 1280。mode_apply 0 回|
|同 CASE 3|INDEX8 の親・子が 565 へ替える → mode_apply 1 回。prepare の暫定 INDEX8 の組み直し 1 回。(0,3) は leave を呼ばない異常終了 (`gfx_exit_stop` → resume)|
|同 CASE 4|Trident の親から組み込み (98 標準) の子 → 親へ復帰|
|同 CASE 5|565 の親・子が INDEX8 へ替える → mode_apply 1 回、親は 565・色数 0・DRAW 1280|
|同 (1,3)・(1,5)|親と子の使用量の大きい方の直後の LFB の 1 バイト (`0xa5`) が戻った後も残る|
|gfx2_handoff_devices (Trident)|(`PACKED_CHILD`, `TRI_DIRECT`, CASE) = (0,0,1)・(1,0,1)・(1,1,1)・(0,0,4)・(0,0,3)・(0,1,3)・(0,0,5)・(0,0,2)。親子の間の経路は enable 1・disable 0・save 1・restore 0・close 0、最後の CUI で disable・restore・close が各 1。`trident_sync_bind` は +2 (形式を変える CASE 3・5 は +4)、CASE 1 の色の書きは +512。子の明示した mode は再入で保ち、親は元の mode・色・画素|
|同 (GeForce の home)|単頭の親・head 0 に子の面、別 mode と同じ mode → `gfx2_mode_apply` 1 回、home の mode と走査、子の面の参照 0、親の色と DRAW|
|同 (GeForce の直接色)|565 (単頭・双頭の両向き)・XRGB8888 の親 → 子は結び直し (start・stop・mode_apply 0)、DRAW が親の形式、子と戻った親の gamma が直線。確保失敗は NOSPC で親復帰。DRAW の無い走査面は stop/start して戻る|
|gfx2_of_session|形式の記述・行幅 (幅 1、最大安全幅と次、0、未知)、pitch の最小・余白・不足、積の overflow、直接色の CLIENT 容量の境界。of_fb で `gfx2_draw_enter(0)` → close → 親復帰|
|gfx2_pc98_bind|PC-98 の組み込みで `gfx2_draw_enter(0)` → close → 親復帰|
|gfx2_draw_l0|565・XRGB8888 の DRAW: 表なしは既定色、表を入れると番号 6 と INDEX8 の絵の鍵付き COPY が表の色、kernel が BUSY なら表は不変、借りた GX は持ち主の表、混在 (色数 256) でも同じ。INDEX8 では表を作らない|
|gfx2_gf_user_mode|赤を 565 で `0xf800`、8888 で下位 24 bit `0xff0000` と読み戻す|
|gfx2_packed_core|親の復帰で保存した色 256 件 (INDEX8 と TrueColor の DRAW 親)|
|gfx2_cirrus_draw|mode が同じ親の復元で mode を当てない|
|gfx2_session_switch|同じ装置・同じ mode の子は DRAW の交換だけ|

## 7. 実施条件と既存検査

- 回帰: `gfx2_trident_route`・`gfx2_session_handoff`・`gfx2_session_exit`・`gfx2_planar_parent`・`gfx2_gf_display`・`gfx2_gf_modes`・`gfx2_gf_palette`・`gfx2_modeset_failure`・`gfx2_v1_direct`。
- pc98emu の受入: 停止中に配備し、Cirrus の一時設定で CUI → GUI → gxfull → 親の操作 → CUI。画面と wab_relay の全履歴で、開始 0→1・親子の間の変化 0・最後 1→0。停止後に一時設定を破棄する。直接色は host と Ra266 の対応カードで別に確認する。
  - NP21/W の Cirrus の合格 (req413・419) は V3_PLAN の GUI の行にある。wab_relay の全履歴の記録は確かめられないので照合待ち。

## 8. 持ち越しと確かめていない事

ユーザー判断を要する未決は無い。

- GeForce の直接色の親子 (段 1b) は実装済み (GUI_MODES_DESIGN §5)。gshell は `GFXMODE` があれば mode を替える (`userland/gshell/src/screenmode.rs`) ので、GUI が直接色の親になる。GeForce の実機の確かめは GUI_MODES_DESIGN の段の表の G3 (照合待ち)。
- Ra266 (Trident) の実機で、565 のまま終わる子を使う確かめ (GUI の復元、KDEBUG=1 の像で `tri ge mask 63` にした 2048 B/行からの戻り) は今回は無し (そういう子が無い)。host で受ける。
- 実機の照合待ち (Ra266 の Trident): (a) GUI から同じ形式の子 (hello_gfx・gxfull) を 2 回起動して終える → 親の大きさ・色・窓・壁紙が元どおりで、98 の画面に切り替わらない。(b) GUI → CUI で 98 へ 1 回戻り、文字の面が GUI に入る前のまま。
- of_fb の最後の行の後ろの端数: 画素を控えないので退避・復元では写さない。gfx2_of_session で別に確かめた記録は無い。
- 明示の変更が無い初期の親が、実機の GUI で予約量になる道 (`gfx_policy_reeval`・`gfx_v86_return`) を通るかは調べていない (照合の範囲はどちらでも一致する)。
- DRAW 取得の後の確保不足で display_leave する道を確かめる登録検査は見つからない。
- V3_PLAN の GUI の行の実機の確かめ (Ra266 で GUI を 16・32 bit と 640×480 より大きい解像度で動かす) と、持越し台帳の GUI-DIRECT-APPS。
