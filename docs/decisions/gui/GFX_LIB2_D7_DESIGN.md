# 詳細7　Curie 3D スタブ（r6）

> 出所: gfx-lib2 の d7/DESIGN.final.md（2026-12-05、fable reviewer 全体承認、P1 0件）。
> 状態: **現行 (2026-12-05)** — 確定 (fixture 先行) (2026-12-05、境目の表 SHARED v4 に合わせた r6、sol の確かめ CHECK.r6、PM が末尾の行を反映)。実装の最初の段は host の fixture と変異だけ。

基点 main 3e9748338。

## r5→r6 の変更

- 5a・5c の SET/OFF の受入を [境目の表 v4](GFX_LIB2_SHARED.md) の S-L-0・S-L-4・S-L-5・S-R-3 に揃えた。
- WM の身元とコピー範囲は [境目の表 v4](GFX_LIB2_SHARED.md) の S-C-1 に従い、通常 shell と GUI handler のローカル入力を別々に試す。
- 4b の照会結線と各担当のコピー手順は [境目の表 v4](GFX_LIB2_SHARED.md) の S-R-2・S-I-5 を引く。
- 最初の実装段は §2.1 の host fixture と変異だけとする。K0 と D7a の製品変更後、同じ入力を実 dispatcher に通す。

段0 §A・§C の予約11命令と独立した二つの能力照会を、PC-98 の5提供者と PowerMac の of_fb で受け入れる。共有条件の出所は [境目の表 v4](GFX_LIB2_SHARED.md)（末尾「確定」の補いを優先）とする。

## 1　実物の確認

|対象|基点の実物と設計への引き継ぎ|
|---|---|
|公開面|sdk/include/os32/os32_gfx2.h（GFX2_SurfaceDesc・gfx2_surface_create・gfx2_surface_desc・gfx2_present） の GFX2_SurfaceDesc は32B。tiling は offset 15 の1B（tests/support/fixtures/gfx2/gfx2_abi.c（probe））。gfx2_surface_create の指定は幅・高さ・fmt・pool・usage まで。gfx2_surface_desc は記述子を返す。|
|実体|sys/hal/gfx/v2/gfx2_int.h（gfx2_surf） の struct gfx2_surf を sys/hal/gfx/v2/surface.c（surf_clear） で零初期化。gfx2_surf_new（sys/hal/gfx/v2/surface.c（gfx2_surf_new））は行バイトを整列した pitch と pitch×h を保持し、gfx2_surface_desc（sys/hal/gfx/v2/surface.c（gfx2_surface_desc））は tiling をそのまま返す。raw 面の現行 layout は linear=0。|
|装置との境目|sys/include/display_provider.h（gfx_provider） の struct gfx_provider を sys/hal/gfx/v2/backend_reg.c（gfx2_adapter_register） が struct gfx2_adapter に保持する。装置番号の解決は gfx2_adapter_get（sys/hal/gfx/v2/backend_reg.c（gfx2_adapter_get））、現役は gfx2_active（sys/hal/gfx/v2/backend_reg.c（gfx2_active））、世代・故障状態は sys/hal/gfx/v2/gfx2_int.h（GFX2_AD_OK・gfx2_adapter）。|
|装置の同定|sys/platform/pc98/geforce/resources.c（gf_production_identify） の gf_production_identify が PCI 一致を検査。sys/dev/video/geforce/diag/recover.h（RECOVER_GF_DEVICE） の RECOVER_GF_DEVICE、sys/dev/pci/pci_decode.h（PCI_DEVICE_NV44A） の PCI_DEVICE_NV44A が 10de:0221 を特定。PC-98 の登録表は sys/platform/pc98/gfx_selector.c（g_backend_list）、PowerMac の of_fb は sys/platform/powermac/display_provider.c（display_provider_for）。|
|現在の GF 経路|sys/dev/video/geforce/command.h（GF2_GR_CURIE） の GF2_GR_CURIE は 0x4497、sys/dev/video/geforce/gr.c（gf2_gr_object_new） の class 一覧にもある。gfx2 の実行表は sys/dev/video/geforce/gf_v2_ops.c（gf_backend_v2）。tile の低層操作は sys/dev/video/geforce/tile.c（tile_fb_program・tile_program） の tile_fb_program / tile_program、既存領域の同期は sys/dev/video/geforce/gr.c（copy_tiles） の copy_tiles。いずれも raw の tiled 面を作成する入口にはなっていない。|
|世代をまたぐ観察|sdk/include/os32/os32_gfx2.h（gfx2_fence_query） の gfx2_fence_query は completed と failed_upto を返す。sys/hal/gfx/v2/fence.c（gfx2_fence_query） は flip を poll し、完了更新と sweep を行う。未完了分は host で内部値を直接読む。|
|新設物|gfx2_extended、gfx2_ext_caps、GFX2_ExtHeader、GFX2_ExtCaps、全 GFX2_EXT_* は段0 §A で新設。§2 の provider 末尾2欄・内部関数は詳細7で新設する。|

### 1.1　10de:0221 に帰属する機能と上限

固定資料の根は ~/os32-tmp/refs/geforce6200/。N は NVIDIA 著 xf86-video-nv 8234bce の src、E は envytools f102b82、M は Mesa 633e786cbd68 の src/gallium/drivers/nouveau/nv30、X は xf86-video-nouveau 4ee596fb3a3f の src。いずれもここで用いる資料は MIT。下表の XML 行は E/rnndb/graph/nv30-40_3d.xml、Mesa 行は M/nv30_screen.c。

N/nv_driver.c:325 の製品 ID と E/docs/hw/pciid.rst:561、E/docs/hw/gpu.rst:221 を照合すると 0221 は NV44A、chipset は 0x4a。X/nv40_exa.c:572,584–590 の 4x mask は bit 10 を含み NV44_3D_CLASS を選ぶ。E/rnndb/fifo/nv_object.xml:202 の class 番号は 0x4497。メーカーの open-gpu-doc 9fdf5c406200 のclasses/host/cl446e.h:32–49 はチャネル DMA の定義。Curie 3D の method 定義はこの版の収録範囲外。M/nv30_screen.c:48,484–493 も chipset 0x4a を NV44 class に割り当てる。下表の実使用箇所は能力の根拠であり、359 の stub は装置操作を発行しない。

hw=1 はその分類で下記の機能を確認した意味。数値は資料が表す範囲（特記したものは Mesa の提供上限）。個別入力の適合判定や将来の payload の仕様には使わない。

|code・公開名（接頭辞 GFX2_EXT_）|NV44A で確認した内容と限界|出所|
|---|---|---|
|8 TILED_SURFACE|VRAM の tile 領域を FB と描画エンジンで共有。022x は PFB の region を PGRAPH に写す。OS32 は有効な VRAM slot・base・長さ・pitch を用意し、drain_pause 成功後、FB に limit、pitch、base\|ENABLE を書き addr を読み返し、GR に pitch、limit、addr を書く。raw の面割当・map・転送・layout の公開契約は linear のみ。|N/nv_hw.c:1316–1326、OS32 sys/dev/video/geforce/gr.c（copy_tiles）、sys/dev/video/geforce/tile.c（tile_fb_program・tile_program・tile_apply）（上記）|
|32 3D_DRAW|点・線・三角形と strip/fan、配列・16/32bit 索引。Mesa は固定 index restart を公開。装置は enable と PRIM_RESTART_INDEX を持ち、ドライバが restart 値を書き込む。|XML:471–487,637–638、Mesa:137–149、M/nv30_vbo.c:347–366,628–647|
|33 3D_RASTER|viewport 1、scissor、cull、clip、MSAA。Mesa はサンプル数1/2/4を扱い、MSAA は既定で無効、設定上限4。|XML:188–197,303–311,493–496,605–610、Mesa:110,308–318,525–529、M/nv30_miptree.c:417–432、M/nv30_state_validate.c:324–339|
|34 3D_VERTEX|属性配列と即値、頂点形式16欄。Mesa の属性 stride 上限2048B、4B 整列。instance divisor の提供なし。|XML:454–464,481、Mesa:63–64,111,132,158–159、M/nv30_vbo.c:213–225|
|35 3D_TEXTURE|2D、cube・volume、mip・wrap・filter、NPOT。2D 一辺4096、cube 13 levels、volume 10 levels、fragment sampler 16。異方性は off/2/4/6/8/10/12/16倍、texture array layers は0。linear texture でも利用する命令。|XML:105–114,526–553,572–584、Mesa:83–84,99–102,146–156,300、X/nv40_exa.c:240–259,293–297（linear texture の形式・pitch・サイズを設定）、M/nv30_fragtex.c:130–140|
|36 3D_PROGRAM|頂点・fragment program。Mesa の命令上限は各512・4096、temp は各32。予約はこの2段。geometry・tessellation・compute は今回の分類で提供しない。|XML:316–319,378、Mesa:59–85、M/nv30_vertprog.c:199–205、M/nv30_fragprog.c:116–120|
|37 3D_CONSTANT|頂点定数の index と vec4、fragment program の定数。Mesa の公開枠は各1 buffer、vec4 換算で頂点462（468枠から6を予約）・fragment 224。|XML:670–675、Mesa:65–67,79–81、M/nv30_vertprog.c:192–197、M/nv30_fragprog.c:91–97|
|38 3D_TARGET|color target と depth/stencil target の format・pitch・offset、MRT は最大4色面。|XML:139–170、Mesa:99、M/nv30_state_validate.c:117–173|
|39 3D_CLEAR|color 成分・depth・stencil の選択 clear、scissor を伴う clear。|XML:622–636、Mesa:128、M/nv30_clear.c:235–241|
|40 3D_DEPTH_STENCIL|深度比較・書込、表裏 stencil、深度境界の enable と最小・最大。Mesa の depth bounds 条件に 0x4497 が入る。|XML:231–239,266–268,360–362、Mesa:135–136、M/nv30_state.c:222–261|
|41 3D_BLEND|alpha test、src/dst 因子、RGB/alpha 別 equation、logic op、色 mask。Mesa では MRT ごとの独立 blend enable/func と dual source は提供しない。|XML:202–230,240–265、Mesa:146,151,154–155、M/nv30_state.c:88–109|
|42 3D_QUERY|occlusion の開始・結果取得。Mesa は occlusion・経過時間・timestamp を公開。分類の物理根拠は occlusion。予約時は query ID・結果を生成しない。|XML:134,465–470、Mesa:117–119、M/nv30_query.c:150–158,180–187|

### 1.2　両機種の利用者入口

359 の判定は [境目の表 v4](GFX_LIB2_SHARED.md) の S-L-8・S-L-32〜S-L-42、360 の段別結果は [境目の表 v4](GFX_LIB2_SHARED.md) の S-R-1 に従う。of_fb はファームウェアが提供する framebuffer として扱う。共通 HAL が現役 adapter の provider を参照し、装置固有の根拠は §1.1 と製品の選択経路で確認する。

## 2　照会と実行の境目

段0で新設する入口の署名（W は unsigned long、ILP32）。ヘッダは native endian の W code@0, bytes@4、出力は W hw@0, now_hw@4, now_sw@8, exact@12。

```c
int gfx2_extended(W a, W gen, const GFX2_ExtHeader *cmd); /* slot 359 */
int gfx2_ext_caps(W a, W gen, W code, GFX2_ExtCaps *out); /* slot 360 */
```

詳細7の内部表は読み取り専用。struct gfx_provider の末尾に次の2欄を新設する。登録済みの提供者が寿命を持ち、adapter は既存の provider ポインタを使う。段0 §B の native_ops に変更は要らない。

```c
u32 tiled_surface_hw; /* 0/1、code 8 */
u32 reserved_3d_hw;   /* bit (code - 32)、下位11bit */
```

PC-98 の静的 const 表の GF 行だけを (1,0x7ff) とする。他は末尾の集成体初期値 (0,0)。この値は GF 行の存在だけでは公開されない。

- 共通の資源識別は sys/platform/pc98/geforce/resources.c（gf_production_identify）。固定 BDF の vendor/device と subsys を照合し、各 BAR の属性、基底、整列、上限、RAM・除外領域・他 BAR との重複を検査する。sys/dev/video/geforce/geforce_platform.c（reserve） は成功した資源を platform に渡す。
- 組込記述子は sys/dev/video/geforce/backend_geforce.c（geforce_modes・gfx_backend_geforce）。probe（sys/dev/video/geforce/backend_geforce.c（geforce_probe））は bind 済み device と識別 callback の成功を要求する。基点で bind の実呼出しは sys/dev/video/geforce/geforce_body.c（geforce_module_init） にあり、組込記述子単独で未 bind なら probe=0。
- module は sys/dev/video/geforce/geforce_module.c（geforce_module_load） の platform を受け、sys/dev/video/geforce/geforce_body.c（identify・geforce_module_init） で取得済み資源の prepare と identity を結び、成功した候補だけを gfx_backend_geforce に公開する。両構成とも sys/platform/pc98/gfx_selector.c（display_provider_register_selected・display_provider_select） で明示指定の probe と mode 選択が成功して初めて GF が選ばれ、失敗時は4面に落ちる。選ばれた backend をsys/platform/pc98/gfx_selector.c（g_backend_list・display_provider_for） の製品レコードに戻し ACTIVE 登録する。照会はその adapter の確定値だけを読み、PCI・BAR を再検査しない。

```c
/* 新設。K0 の照会 dispatcher が 8 または 32..42 を選択した後に呼ぶ。 */
void gfx2_reserved_caps(const struct gfx_provider *p, u32 code, GFX2_ExtCaps *out)
{
    u32 hw = code == GFX2_EXT_TILED_SURFACE ? p->tiled_surface_hw
             : (p->reserved_3d_hw >> (code - GFX2_EXT_3D_DRAW)) & 1u;
    *out = (GFX2_ExtCaps){ hw, 0, 0, 0 };
}
```

### 2.1　順序 + host の fixture の試験

USER wrapper と詳細8の WM 表（段0 §B の欄23・24）は同じ gfx2_extended_for / gfx2_ext_caps_for に接続する。extended.h の gfx2_ext_caller は struct caller_access access を値で持つ。gfx2_ext_copy(caller, original, offset, dst, len) は original＋offset の ILP32 加算越境を検査して copy_caller_bytes を呼ぶ。WM thunk の身元・コピー境界は [境目の表 v4](GFX_LIB2_SHARED.md) の S-C-1、担当型は [境目の表 v4](GFX_LIB2_SHARED.md) の S-I-5 に従う。

最初の段では host に入力・番兵・呼出し記録と変異を用意し、代理担当で記録を照合する。製品を結線した段で同じ fixture を実入口に接続し、変異は該当の分岐に適用する。

|順序と期待の出所|host fixture の入力と観測|変異を検出する観測|
|---|---|---|
|USER wrapper の範囲検査 → 本体（段0 §A）|359/360 の入力・出力を正長、1B不足、NULL で渡す。正長だけ代理本体の17が戻る。不足・NULL は fault-kill 代理の -99、本体0回。出力番兵を照合する。|extent を各1B縮めると不足時にも本体に届く。|
|WM 文脈を確定 → 命令を取得 → 予約担当（[境目の表 v4](GFX_LIB2_SHARED.md) の S-C-1・S-I-5・S-L-32）|通常 shell と同一 service 世代の GUI handler が各自のスタックに code 32 の正長 header を置き、実際の WM 欄23から呼ぶ。両方で固定した caller の身元を S-C-1 と照合し、先頭取得1回、予約担当1回とその rc を確認する。|handler を通常 shell の呼出し元 text で照合する変異では handler だけが取得前に失敗する。|
|adapter の判定 → 予約・照会 → 成功出力（[境目の表 v4](GFX_LIB2_SHARED.md) の S-R-1・S-I-5）|A から B に切替え、A の旧世代・現世代を OK／LOST／LOST_HELD で、B を現役で、未登録番号も両口で試す。各 rc を同行に照合し、拒否時は担当0回、360 の出力16Bと前後の番兵は不変。|世代と故障の順を交換すると旧世代＋LOST の rc が違う。失敗前に out を零化すると番兵が変わる。|
|命令の取得 → 担当の処理（[境目の表 v4](GFX_LIB2_SHARED.md) の S-I-5）|USER と WM で命令の取得区間と回数を記録する。4c の有効 Upload で期待画素を照合し、末尾1B不足では待ち・転送・発行各0、全 plane 不変を確認する。|担当で元命令を全長再読すると先頭の取得が2回になる。|

360 では fixture の (tiled, 3D mask) を (1,0) と (0,1<<3) にし、8 と35を両順で照会する。各 bit を単独で立てた11組でも32〜42を全走査する。359 は header の直後を読めなくし、bytes=0,7,8,9,最大W と code=8,31,32〜42,43 の直積を [境目の表 v4](GFX_LIB2_SHARED.md) の S-L-0・S-L-8・S-L-32〜S-L-42 に照合する。

予約の前後で header、DRAW と front の既知画素、dirty、非空 queue の内容・件数、adapter と面の状態を直接比較する。fence の issued/reserved/completed/failed_upto/last_sweep と装置の発行・待ち・poll 回数も比較する。

## 3　部品の大きさの見積もり

provider 末尾は ILP32 で8B増、PC-98 の5件で40B、of_fb の1件で8B。caps 選択と359の予約分岐は各 kernel の text 合計0.2〜0.5 KiB の見込み。動的メモリ・GPU context・shader・新しい module は0。K0 の入口とディスパッチを含む像にだけ計上し、起動 FD はその像の圧縮後の既存容量検査で確認する。MINIMAL の実際の組込みは既存の HAL 選択に従う。kdebug.bin の追加コードは0。host fixture は配布像に入らない。

## 4　ファイルごとの変更と登録

|段|ファイル|変更見込み|
|---|---|---|
|先行 fixture|tests/support/fixtures/gfx2/、tests/gfx/|§2.1 の host fixture と変異だけ。|
|K0 共通入口|sdk/kapi.json と生成物、SDK C/Rust、sys/hal/gfx/v2/extended.{c,h}（新設）|詳細8の K0a（版98）と同じ取り込みで359/360 と *_for、担当型・コピーは [境目の表 v4](GFX_LIB2_SHARED.md) の S-I-5、登録は [境目の表 v4](GFX_LIB2_SHARED.md) の S-R-1。WM 表の末尾は [境目の表 v4](GFX_LIB2_SHARED.md) の S-P-3、PC-98 の shlib 包装と両 CPU の静的 ABIは [境目の表 v4](GFX_LIB2_SHARED.md) の S-P-1。|
|K0 Rust 型生成|sdk/kapi_rust_gen.py（TYPE_MAP・c_type_to_rust・generate_rust）、sdk/rust/os32api/src/gfx2.rs（新設）、同 lib.rs と kapi_generated.rs（再生成）|lib.rs で pub mod gfx2 を公開。gfx2.rs に #[repr(C)] の GFX2_ExtHeader（code, bytes）と GFX2_ExtCaps（hw, now_hw, now_sw, exact）を置き、各欄は pub の u32。JSON の W 引数は u32（C の typedef は sdk/include/os32/os32_kapi_shared.h（OS32_TICK_HZ））。TYPE_MAP に const GFX2_ExtHeader * → *const crate::gfx2::GFX2_ExtHeader と GFX2_ExtCaps * → *mut crate::gfx2::GFX2_ExtCaps を追加し、slot 274 (gfx2_submit) の ops も *const として生成し、SDK では *const GFX2_Op を公開する。359/360 の型付き欄を生成する。|
|K0 仮結線|sys/hal/gfx/v2/reserved_caps.{c,h}（新設）|§2 の gfx2_reserved_caps を両像の dispatcher にリンク。仮本体の期待値は [境目の表 v4](GFX_LIB2_SHARED.md) の S-R-1。|
|D7a 物理能力|sys/include/display_provider.h、sys/platform/pc98/gfx_selector.c|末尾2欄と GF 行の指定、各2行。of_fb を含む他の提供者は既存の初期化で0。|
|D7a 能力の組立て|sys/hal/gfx/v2/reserved_caps.c（約15行）|詳細7担当が仮本体を §2 の提供者参照に置換する。359 の枝・360 の呼出し・宣言は K0 で完成。両段で build/sources/ownership.mk（OWN_PLACEMENT・OWN_COMPILE_SET） の所属・C_SELECTED と build/sources/common.mk（C_COMMON_EXEC）、build/sources/order.mk（C_ORDER_LEGACY） の v2/*.c 自動登録を確認する。|
|D7b host 受入|tests/support/fixtures/gfx2/gfx2_reserved_3d.c、tests/gfx/gfx2_reserved_3d.py（新設、約140行・20行）、tests/registry.toml（約35行）|実 dispatcher と能力関数をリンクし、装置端だけを fixture にする。新設した段で gfx2_reserved_3d を登録。公開入口のゲスト確認は詳細8の両像 gfxdiag に §5 の入力列を渡す。|

各担当段が extended.c の対応行を差し替える。次の試験はそれぞれの担当が実入口で受け入れる。

|担当関数|期待の出所|担当 fixture の入力・変異|
|---|---|---|
|359 の gfx2_plan_ext → run_masked / run_composite、360 の code 1・2 照会（詳細3）|[境目の表 v4](GFX_LIB2_SHARED.md) の S-L-0〜S-L-2・S-I-5|詳細3 C で各宣言の sizeof と正長±1を実359に通す。|
|gfx2_video_upload_exec・gfx2_video_blit_exec / gfx2_video_caps|[境目の表 v4](GFX_LIB2_SHARED.md) の S-L-3・S-L-7・S-R-2・S-I-5|4b の実360に補正付き BLIT の有効 filter=1 と隣の無効 filter=4 を渡し、全欄と番兵を照合。有効番号を未知に落とす変異を検出する。4c/4d は実行の画素と対応する照会を同じ構成で検査する。|
|gfx2_overlay_exec / gfx2_overlay_caps|[境目の表 v4](GFX_LIB2_SHARED.md) の S-L-0・S-L-4・S-L-5・S-R-3|5a の実359に SET/OFF それぞれで 8B、sizeof、sizeof±1、check=0/1 を入力。8B を予約正長に戻す変異を両番号で検出する。5a・5c の基本と細分を各段で照合し、5c は各有効組で caps → 実面 check → SET → OFF の how・画素・保持参照を検査する。|
|gfx2_mpeg_exec / gfx2_mpeg_caps|[境目の表 v4](GFX_LIB2_SHARED.md) の S-L-6・S-R-4・S-I-5|6a と6e の同一入力を各段の期待で照合する。|

## 5　受入と変異

|受入|試験の合格条件|変異（該当の理由で RED）|
|---|---|---|
|製品の6提供者|PC-98 の5提供者と GF 識別失敗の計6ケースは各々新規プロセスで開始し、4枠と selector の初回列挙フラグを初期状態にする（sys/hal/gfx/v2/gfx2_int.h（GFX2_MAX_ADAPTERS）、sys/platform/pc98/gfx_selector.c（display_provider_register_selected））。各 fixture は gfx_selector.c をリンクし、装置端の probe/mode を制御してそのケースの backend を選択→display_provider_for→display_provider_register_selected。PowerMac 用は sys/platform/powermac/display_provider.c（display_provider_for） と of_fb 記述子を別の像にリンクし display_provider_for(&gfx_backend_of_fb)→gfx2_adapter_register(ACTIVE)。各ケースで選択した backend が期待値、製品レコードが非 NULL、登録 rc=0、gfx2_active() が存在してその provider が期待レコードと同一であることを先に確認。失敗ケースの期待は4面。現役の番号・世代に対して359 の11命令と360 の12照会を行い §1.2 を照合。製品のマスクを fixture で再定義しない。|製品 GF 行の bit 10 を消すと GF の42だけ hw=0 で RED。単独 bit 注入の全走査（§2.1）では常に bit 0 を読む変異を検出。|
|8 と35が独立|§2.1 の非対称2組で各々の hw と残り3欄が一致。|8 に texture bit を返す。|
|linear の公開面|公開 create→desc で tiling=0、pitch×h=bytes。直後の GF の両入口を [境目の表 v4](GFX_LIB2_SHARED.md) の S-L-8・S-R-1 と照合。|8 の now_hw を hw からコピー、または359で8を NOSYS にする。|
|3D 予約と入力境界|D7b の両機種で §2.1 の番号・長さの直積を照合。header のみ readable なケースも同じ。|42だけを範囲外にする、または bytes=9 を受理。|
|世代・故障・出力境界|§2.1 の世代順、16B の成功時書戻し、未知 code の出力全体不変。|gen と LOST 判定の順を交換（旧 gen＋LOST が IO）、非 ACTIVE を gen より先に判定（旧 A が NOSYS）、予約を世代検査前に返す、または失敗前に out を零化。|
|実行副作用0|11分類それぞれの NOSYS 直後に §2.1 の全状態が一致。host は stub の直前直後に直接 snapshot し、その間に公開 fence_query を挟まない。非空 queue と未完了 fence がそのまま残る。|stub が既存 fence を待つ、または採番してから NOSYS にする。|
|利用者入口が両像で一致|詳細8の gfxdiag は queue を空にし、flip・先行 fence の完了と sweep が済んだ時点で fence_query の基準値を採る。新規発行を挟まず現役世代→360(8,35,32..42)→359(8,32..42)→fence_query。四つ組・rc と completed/failed_upto の前後一致を両像で確認。|359/360 の交換は K0 の生成表検査で先に RED とする（§6）。|

先行 fixture 後、K0 の仮枝は §6 の同段検査で受け入れる。D7a は K0 の入口・型を受けて半日、D7b の実結合は D7a 後に半日〜1日を見込む。公開ゲスト入口の照合は詳細8が担当する。

## 6　既存の検査と固定

|段・入力|回す既存検査と追従点|
|---|---|
|K0 実 dispatcher|新設 gfx2_ext_k0 を registry に登録。実 extended.c と仮本体をリンクし、現役登録の 1・7 それぞれに 0/7/8/9/最大W を渡す。[境目の表 v4](GFX_LIB2_SHARED.md) の S-L-0・S-R-1 に rc・出力を照合し、両端の番号欠落・長さ9の受理を --mutate で検出。各担当の結線後は §4 の対応行を使う。|
|K0 結合|gfx2_abi は既存面記述子・80B命令等の固定を維持。gfx2_kapi_guard は生成ラッパーの入力/出力 extent に359/360を追加。既存の reserved HeadInfo と pointer extent の変異を維持（tests/registry.toml（gfx2_abi・gfx2_kapi_guard））。359 の in extent を8→7、360 の out extent を16→15と各々縮める変異を登録し、1B不足時の本体到達で RED。K0 の ABI 版・再生成・clean 後の両像ビルドは段0担当。|
|K0 公開型|既存 gfx2_abi の gcc -m32／qemu-i386 と終了処理を維持。新設 gfx2_ext_abi_targets の linux-cross 構成行は x86=pc98、ppc=powermac。pc98 は i386-elf-gcc と i686-os32-none.json、powermac は powerpc-elf-gcc と powerpc-os32-none.json を使う（tests/infra/ci.py（prerequisites））。各行で共通 C TU を -std=gnu89 -Werror=incompatible-pointer-types -c、SDK bindings を使う同じ no_std assert crate を cargo check -Zjson-target-spec -Zbuild-std=core,alloc,compiler_builtins --target <各 JSON>（sdk/rust/os32api/src/lib.rs（no_std・extern crate alloc）、tests/support/kapi_layout.py（rust_layout）） する。両行を必須とし、対象行の Rust ツール・core ソース欠落は失敗。生成器・C/Rust 公開型・生成表・target JSON・fixture を sources に登録する。|
|K0 ABI の期待|各行の C/Rust で ExtHeader のサイズ8・offset 0,4、ExtCaps のサイズ16・offset 0,4,8,12、slot 359/360 と code 1..8・32..42 の名前と値を固定。C は §2 の型付き関数ポインタへ、Rust は unsafe extern "C" fn(u32,u32,*const GFX2_ExtHeader)->i32 と unsafe extern "C" fn(u32,u32,u32,*mut GFX2_ExtCaps)->i32 へ生成欄を代入してコンパイルする。|
|K0 公開型の変異|gfx2_ext_abi_targets に config=pc98 と config=powermac の別 ID を登録し、各 after_build で検査木の sdk/rust/os32api/src/gfx2.rs の ExtCaps の now_hw/now_sw の宣言順を交換する。verify は変更後の SDK で上記 C/Rust 検査を再実行。Rust の const assert は offset_of!(GFX2_ExtCaps, now_hw)==4 を「ExtCaps.now_hw offset」で診断し、当該診断を伴うコンパイル失敗で終了1、両登録の fail は同じ文字列。登録条件は tests/support/registry.py（validate）。|
|K0 実結線の入力|既存 kapi_abi の公開定義比較を維持する（tests/registry.toml（kapi_abi））。実行は新設 gfx2_ext_kapi_x86（linux-cross、x86=pc98）と gfx2_ext_kapi_ppc（linux-ppc-cross、ppc=powermac）の両行を必須とする。両検査の sources に sdk/kapi.json、sdk/gen_kapi.py、sdk/kapi_abi_x86.py、sdk/kapi_target_ppc.py、sdk/target_profile.py、実行 fixture、公開ヘッダ、実初期化表 sys/kern/exec/exec_kapi_init.inc と wrapper sys/kapi/kapi_generated.c を登録する。両 fixture の初期化 TU は製品 sys/kern/exec/exec.c（exec_kapi_init） と同じ sys/kern/exec/exec_kapi_init.inc を明示的に include する。pc98 は同ツリーの wrapper、powermac は G/sys/kapi/kapi_generated.c、G の生成ヘッダ（G/sys/include/ppc_kapi_adapter_generated.h を含む）と sys/arch/ppc/kapi_call.c を組む。生成元に build/targets/ppc-powermac.mk と sys/conf/images/powermac.mk を加える。製品の include 探索とコンパイル規則は build/targets/ppc-powermac.mk（KB_INC・KB_FLAGS・$(KB_OUT)/%.o）。|
|K0 実結線の照合|各 target で実初期化を通した KernelAPI の slot 359/360 のアドレスを対応する実 wrap_* と照合。x86 は表から型付き呼出し。PPC は powerpc-elf-gcc の static fixture を qemu-ppc で実行し、PPC exit syscall で終了（tests/support/fixtures/input_policy/loader.py）。有効 USER caller と各 slot ごとの frame を用意し、gpr[0]=359/360、gpr[3..5]/[3..6] に相異なる引数を置く。arch_syscall.native に frame を渡し、arch_kapi_source → arch_kapi_read_block(first=0,count=3/4) 成功 → arch_kapi_invoke(実表の当該 wrapper, 抽出値, count) の順で代理本体の全引数・戻り値・各1回を照合する（sys/arch/ppc/kapi_call.c（arch_kapi_read_block・arch_kapi_invoke））。両構成の after_build は検査木の sys/kern/exec/exec_kapi_init.inc の359/360の代入2行を1組で交換する。各 RHS を (__typeof__(kapi->gfx2_extended))(void (*)(void))wrap_gfx2_ext_caps、(__typeof__(kapi->gfx2_ext_caps))(void (*)(void))wrap_gfx2_extended とし、製品の -Werror でも宛先欄の型で代入する（sdk/gen_kapi.py（header_content・inc_content））。verify は実表を再コンパイルし、359/360各欄を本来の同型 wrapper と比較してから初回呼出しに進む。一方でも不一致なら「slot 359/360 address mismatch」を出して終了1（両変異の fail）、wrapper 呼出し0回。|
|K0 PPC case 360 変異|build で TARGET=ppc-powermac、IMAGE=powermac の feature 値を使い、検査ツリー内の G=build/out/ppc-powermac/gen に生成を完了する（build/targets/ppc-powermac.mk（KB_OUT・KB_GEN・KB_GENERATED_OWNERS・$(KB_GEN)/stamp））。after_build の replace 先は build/out/ppc-powermac/gen/sys/include/ppc_kapi_adapter_generated.h。case 360 の gfx2_ext_caps 呼出しに限定し、第3引数 code の value[2] を value[1] に置換。verify は生成を呼ばず、毎回ソース木の初期化表と G の include・wrapper を使って kapi_call.c と fixture を再コンパイル・リンクする。正常時は両 slot 成功、変異時は表アドレスと359が一致した上で360の受信 code が gen に変わり、verify は終了1と登録 fail 文字列「slot 360 code mismatch」を返す（tests/infra/ci.py（mutate・failure））。|
|K0 の変更入力|sdk/kapi.json・公開生成物は kapi_abi、kapi_sync、input_policy_abi。JSON・sys/kapi/kapi_generated.c と生成ヘッダを読む input_exec_entry、pc98_loop_mount、pc98_loop_mount_regress、input_exec_command、install_replace も既存契約を照合する。exec_kapi_init.inc を読む wm_ime_guard も再生成後に回す（tests/registry.toml（wm_ime_guard））。実装差分確定時に registry の sources と各検査の直接入力を突き合わせる。|
|D7a provider ヘッダを sources に持つ検査|gfx2_enum_bounds、gfx2_present_retry、gfx2_scan_release、gfx2_register_twice、gfx2_owner_release、gfx2_caps_size、gfx2_shim、gfx2_module_abi、gfx2_module_text、gfx2_quarantine_owner、gfx2_sync_publish、gfx2_gart_visible、gfx2_backing_submit、input_exec_command、gfx_provider_boundary、wm_ime_guard。既存の owner、登録回数、固定サイズと module 接続を維持。gfx_selector.c の選択・poll の変異は tests/registry.toml（gfx_provider_boundary）。|
|D7a ビルド|両機種の make all、src_owner、build_sources、include_layers、link_layers、ppc_common_compile。K0/D7a の変更後の各像で実体を確認する。|
|D7b 登録|registry_fields、collection_contract、collection_contract_regress、test_registration。既存の gfx2_surface_state（tests/gfx/gfx2_surface_state.py（host_check））に加えて新規 gfx2_reserved_3d を --mutate で実行。basis はこの仕様の確定版 §2・§5。|

本稿は設計の r6。製品ビルド・登録検査・ゲスト確認は実装段の受入項目で、結果は未取得。

## 既存の直し (台帳の候補)

0件。

## 段0への問い

0件。

## SHARED への問い

0件。

## 確定時の PM の反映 (sol の CHECK.r6 より)
- fixture の行の追加・§4（124行）・5a の SET/OFF を bytes=8 で実359に渡し、INVAL に加えて残部取得0回を照合する。長さ判定より先に残部を読む変異を落とす（S-I-5、S-L-0）。

**ユーザーの選択の反映 (2026-12-05)**　HAL 中心期は PowerMac の描画ライブラリを静的リンクする。PowerMac の shlib 立ち上げは arch 拡張として HAL 中心期の後に送る。
