# 詳細7　Curie 3D スタブ（r6）

> 出所: gfx-lib2 の d7/DESIGN.final.md（2026-12-05、fable reviewer 全体承認、P1 0件）。
> 状態: **現行 (2026-12-06)** — 2026-12-05 の版が確定 (fixture 先行) (境目の表 SHARED v4 に合わせた r6、sol の確かめ CHECK.r6、PM が末尾の行を反映)。 2026-12-06 にユーザー指示でシングルタスクの棚卸しをして本文を書き換えた（末尾の節）。承認と確定は 2026-12-05 の版に対する物。この版は sol のレビュー r1〜r4（要修正）の直しと 2026-12-06 のユーザー決定 3 件を反映した所で、確定は再レビューの後。

基点 main 3e9748338。

## r5→r6 の変更

- 5a・5c の SET/OFF の受入を [境目の表 v4](GFX_LIB2_SHARED.md) の S-L-0・S-L-4・S-L-5・S-R-3 に揃えた。
- WM の呼び手は表の取得口 gfx_table_get を通れた事で足りる。欄23・24 の thunk ごとの照合は置かない（[境目の表 v4](GFX_LIB2_SHARED.md) の S-C-1）。
- 4b の照会結線は [境目の表 v4](GFX_LIB2_SHARED.md) の S-R-2 を引く。359 の担当の型と命令の読み方は §2.1 に置く（[境目の表 v4](GFX_LIB2_SHARED.md) の S-I-5）。
- K0a の実入口は main に入った。§2.1 の試験は実 dispatcher に通す。D7a の製品変更後も同じ入力を使う。

段0 §A・§C の予約11命令と独立した二つの能力照会を、PC-98 の5提供者と PowerMac の of_fb で受け入れる。共有条件の出所は [境目の表 v4](GFX_LIB2_SHARED.md) とする。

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

gfx2_adapter_register は provider が NULL の登録を受けない。だから gfx2_reserved_caps は p を確かめない。

### 2.1　順序 + host の fixture の試験

USER wrapper と詳細8の WM 表（段0 §B の欄23・24）は同じ gfx2_extended_for / gfx2_ext_caps_for に接続する。extended.h の gfx2_ext_caller は struct caller_access access を値で持つ。

**呼び手。** USER は生成 wrapper が cmd の先頭8B（359）と out の16B（360）の範囲を確かめ、入口が caller_access_get_user で caller を組む。WM は表の取得口 gfx_table_get を通れた事で足りる。欄23・24 の thunk は caller を TRUSTED・LEDGER_OWNER_GSHELL で組み、*_for を呼ぶだけとする。thunk ごとに呼び手を照合しない。面の持ち主の一致（別の持ち主は BUSY）は [境目の表 v4](GFX_LIB2_SHARED.md) の S-C-1 に従う。

**359 の流れ。** 入口 gfx2_extended_for は次の順で進む。

1. adapter を [境目の表 v4](GFX_LIB2_SHARED.md) の S-R-1 の順で照合する。未登録は INVAL、gen 不一致は STALE、LOST・LOST_HELD は IO、非 ACTIVE は NOSYS。照合は入口の1回だけで、担当は繰り返さない。
2. header の8B を copy_caller_bytes で読む。読めなければ INVAL。
3. code で担当を選ぶ。payload の型が未定の予約番号（K0 の1〜7 と、32〜42）は、bytes が8なら NOSYS、他は INVAL。型を公開した段からは、その担当が正長だけを受ける。8 と未知の番号は INVAL（[境目の表 v4](GFX_LIB2_SHARED.md) の S-L-0・S-L-8・S-L-32〜S-L-42）。

担当の型は次の3引数とする（[境目の表 v4](GFX_LIB2_SHARED.md) の S-I-5）。

```c
typedef int (*gfx2_ext_command)(const struct gfx2_ext_caller *caller,
                                struct gfx2_adapter *adapter,
                                const GFX2_ExtHeader *cmd);
```

担当は cmd の先頭から自分の命令の正長（sizeof(local)）を copy_caller_bytes で local に写す。範囲の確かめはこの写しの中の1回で足りる。写せなければ INVAL。local の bytes が正長と違えば INVAL。どちらも待ち・発行の前に返す。以後は local を使う。呼出しの間アプリは走らないので、header を読み直しても値は変わらない。取得の回数と区間は決めない。

**360 の流れ。** 入口 gfx2_ext_caps_for は359と同じ順で adapter を照合し、code で担当を選ぶ。担当の型は int (const struct gfx2_ext_caller *, struct gfx2_adapter *, W code, GFX2_ExtCaps *tmp)。入口は結果を kernel 側の tmp に受け、成功した時だけ16B を copy_to_caller で out へ書く。失敗した時は out を変えない。8 と32〜42 は §2 の gfx2_reserved_caps を直に呼ぶ。

下の試験は実入口（sys/hal/gfx/v2/extended.c）に通す。登録名は gfx2_reserved_status（adapter の順・番号と長さ・副作用・能力の選び）と gfx2_kapi_guard（wrapper の範囲）。

|順序と期待の出所|host fixture の入力と観測|変異を検出する観測|
|---|---|---|
|USER wrapper の範囲検査 → 本体（段0 §A）|359/360 の入力・出力を正長、1B不足、NULL で渡す。正長だけ代理本体の17が戻る。不足・NULL は fault-kill 代理の -99、本体0回。出力番兵を照合する。|extent を各1B縮めると不足時にも本体に届く。|
|adapter の判定 → 予約・照会 → 成功出力（[境目の表 v4](GFX_LIB2_SHARED.md) の S-R-1）|A から B に切替え、A の旧世代・現世代を OK／LOST／LOST_HELD で、B を現役で、未登録番号も両口で試す。各 rc を同行に照合し、拒否時は 360 の出力16Bと前後の番兵は不変。|世代と故障の順を交換すると旧世代＋LOST の rc が違う。失敗前に out を零化すると番兵が変わる。|
|予約の番号と長さ（[境目の表 v4](GFX_LIB2_SHARED.md) の S-L-0・S-L-8・S-L-32〜S-L-42）|code=8,31,32,42,43 と bytes=7,8,9 の組を実359に渡す。32 と42 の bytes=8 だけ NOSYS、他は INVAL。header の8B だけが読める配置でも同じ結果。|42だけを範囲外にする、または bytes=9 を受理すると rc が違う。|
|予約は副作用なし（[境目の表 v4](GFX_LIB2_SHARED.md) の S-R-1）|code 32 の NOSYS の前後で header と adapter の状態（fence の issued・reserved・completed・failed_upto・last_sweep を含む）を直接比べる。|採番してから NOSYS にすると issued が変わる。|
|8 と35が独立、bit の選び（§2）|D7a の後、fixture の provider の (tiled, 3D mask) を (1,0) と (0,0x2AA) にする。各組で 8 と32〜42 を1回ずつ照会し、hw を §2 の式の値、残り3欄を0と照合する。|8 に texture bit を返す、または常に bit 0 を読むと hw が違う。|

次の物は繰り返さない。

- 32〜42 の11分類は同じ1行の枝で決まる。番号と長さは両端（32・42）と範囲外（31・43）で、副作用は1件（32）で確かめる。
- WM 経由では同じ試験を繰り返さない。欄23・24 が同じ *_for に繋がる事は、[詳細8](GFX_LIB2_D8_DESIGN.md) §2.1 の K0 の ABI 試験が1回確かめる。
- 命令の取得の回数と区間は数えない。正長の命令の末尾が読めない時に INVAL で画素が変わらない事は、その命令を持つ担当が自分の実行の結果で確かめる（§4 の担当の表）。

## 3　部品の大きさの見積もり

provider 末尾は ILP32 で8B増、PC-98 の5件で40B、of_fb の1件で8B。caps 選択と359の予約分岐は各 kernel の text 合計0.2〜0.5 KiB の見込み。動的メモリ・GPU context・shader・新しい module は0。K0 の入口とディスパッチを含む像にだけ計上し、起動 FD はその像の圧縮後の既存容量検査で確認する。MINIMAL の実際の組込みは既存の HAL 選択に従う。kdebug.bin の追加コードは0。host fixture は配布像に入らない。

## 4　ファイルごとの変更と登録

|段|ファイル|変更見込み|
|---|---|---|
|先行 fixture|tests/support/fixtures/gfx2/、tests/gfx/|§2.1 の host fixture と変異だけ。|
|K0 共通入口|sdk/kapi.json と生成物、SDK C/Rust、sys/hal/gfx/v2/extended.{c,h}（新設）|詳細8の K0a（版98）と同じ取り込みで359/360 と *_for。担当型と命令の読み方は §2.1（[境目の表 v4](GFX_LIB2_SHARED.md) の S-I-5）、登録は [境目の表 v4](GFX_LIB2_SHARED.md) の S-R-1。WM 表の末尾は [境目の表 v4](GFX_LIB2_SHARED.md) の S-P-3、PC-98 の shlib 包装と両 CPU の静的 ABIは [境目の表 v4](GFX_LIB2_SHARED.md) の S-P-1。|
|K0 Rust 型生成|sdk/kapi_rust_gen.py（TYPE_MAP・c_type_to_rust・generate_rust）、sdk/rust/os32api/src/gfx2.rs（新設）、同 lib.rs と kapi_generated.rs（再生成）|lib.rs で pub mod gfx2 を公開。gfx2.rs に #[repr(C)] の GFX2_ExtHeader（code, bytes）と GFX2_ExtCaps（hw, now_hw, now_sw, exact）を置き、各欄は pub の u32。JSON の W 引数は u32（C の typedef は sdk/include/os32/os32_kapi_shared.h（OS32_TICK_HZ））。TYPE_MAP に const GFX2_ExtHeader * → *const crate::gfx2::GFX2_ExtHeader と GFX2_ExtCaps * → *mut crate::gfx2::GFX2_ExtCaps を追加し、slot 274 (gfx2_submit) の ops も *const として生成し、SDK では *const GFX2_Op を公開する。359/360 の型付き欄を生成する。|
|K0 仮結線|sys/hal/gfx/v2/reserved_caps.{c,h}（新設）|§2 の gfx2_reserved_caps を両像の dispatcher にリンク。仮本体の期待値は [境目の表 v4](GFX_LIB2_SHARED.md) の S-R-1。|
|D7a 物理能力|sys/include/display_provider.h、sys/platform/pc98/gfx_selector.c|末尾2欄と GF 行の指定、各2行。of_fb を含む他の提供者は既存の初期化で0。|
|D7a 能力の組立て|sys/hal/gfx/v2/reserved_caps.c（約15行）|詳細7担当が仮本体を §2 の提供者参照に置換する。359 の枝・360 の呼出し・宣言は K0 で完成。同じ段で gfx2_reserved_status の fixture の provider を §2.1 の2組に替え、K0a で置いた期待 RED（提供者の能力が全0）を外す。両段で build/sources/ownership.mk（OWN_PLACEMENT・OWN_COMPILE_SET） の所属・C_SELECTED と build/sources/common.mk（C_COMMON_EXEC）、build/sources/order.mk（C_ORDER_LEGACY） の v2/*.c 自動登録を確認する。|
|D7b host 受入|tests/support/fixtures/gfx2/gfx2_reserved_3d.c、tests/gfx/gfx2_reserved_3d.py（新設）、tests/registry.toml|製品の提供者の表と能力関数をリンクし、§5 の「製品の6提供者」の行だけを確かめる。入口の順・番号と長さ・副作用は gfx2_reserved_status が持つので繰り返さない。新設した段で gfx2_reserved_3d を登録。公開入口のゲスト確認は詳細8の両像 gfxdiag に §5 の入力列を渡す。|

各担当段が extended.c の対応行を差し替える。次の試験はそれぞれの担当が実入口で受け入れる。

|担当関数|期待の出所|担当 fixture の入力・変異|
|---|---|---|
|359 の gfx2_plan_ext → run_masked / run_composite、360 の code 1・2 照会（詳細3）|[境目の表 v4](GFX_LIB2_SHARED.md) の S-L-0〜S-L-2・S-I-5|詳細3 C で各宣言の sizeof と正長±1を実359に通す。|
|gfx2_video_upload_exec・gfx2_video_blit_exec / gfx2_video_caps|[境目の表 v4](GFX_LIB2_SHARED.md) の S-L-3・S-L-7・S-R-2・S-I-5|4b の実360に補正付き BLIT の有効 filter=1 と隣の無効 filter=4 を渡し、全欄と番兵を照合。有効番号を未知に落とす変異を検出する。4c/4d は実行の画素と対応する照会を同じ構成で検査する。|
|gfx2_overlay_exec / gfx2_overlay_caps|[境目の表 v4](GFX_LIB2_SHARED.md) の S-L-0・S-L-4・S-L-5・S-R-3|5a の実359に SET/OFF それぞれで 8B、sizeof、sizeof±1、check=0/1 を入力。8B を予約正長に戻す変異を両番号で検出する。5a・5c の基本と細分を各段で照合し、5c は各有効組で caps → 実面 check → SET → OFF の how・画素・保持参照を検査する。|
|code 6 の予約の行（kernel に MPEG の実体は置かない。6a が正長を 412B に差し替える）|[境目の表 v4](GFX_LIB2_SHARED.md) の S-L-6・S-R-4|6a の実359に 8B・412B・412±1 を渡し、412B だけ NOSYS、ほかは INVAL。360 は S-R-1 の予約の値のまま。6e の後も同じ値。|

## 5　受入と変異

|受入|試験の合格条件|変異（該当の理由で RED）|
|---|---|---|
|製品の6提供者|製品の表をそのままリンクする。PC-98 は sys/platform/pc98/gfx_selector.c（g_backend_list）の5行、PowerMac は sys/platform/powermac/display_provider.c（display_provider_for）の of_fb を別の像で扱う。各行を display_provider_by_kind で引き、gfx2_reserved_caps に 8 と32〜42 を渡す。GF の行だけ hw=1、他の行は hw=0、残り3欄は全行で0（§1.2）。製品のマスクを fixture で再定義しない。選択と4面への退避の流れは既存の gfx_provider_boundary が持つので繰り返さない。GF の識別に失敗した時は現役が4面の行になり、その行の値が返る。359 は provider を読まないので、提供者ごとに繰り返さない。|製品 GF 行の bit 10 を消すと GF の42だけ hw=0 で RED。|
|8 と35が独立|§2.1 の非対称2組で各々の hw と残り3欄が一致。|8 に texture bit を返す。|
|linear の公開面|公開 create→desc で tiling=0、pitch×h=bytes。直後の GF の両入口を [境目の表 v4](GFX_LIB2_SHARED.md) の S-L-8・S-R-1 と照合。|8 の now_hw を hw からコピー、または359で8を NOSYS にする。|
|3D 予約と入力境界|§2.1 の番号と長さの組を実359で照合。header のみ readable なケースも同じ。共通のソースなので host は1構成、両機種の確かめは下の gfxdiag の行。|42だけを範囲外にする、または bytes=9 を受理。|
|世代・故障・出力境界|§2.1 の世代順、16B の成功時書戻し、未知 code の出力全体不変。|gen と LOST 判定の順を交換（旧 gen＋LOST が IO）、非 ACTIVE を gen より先に判定（旧 A が NOSYS）、予約を世代検査前に返す、または失敗前に out を零化。|
|実行副作用0|code 32 の NOSYS 直後に §2.1 の状態が一致。host は stub の直前直後を直接比べ、その間に公開 fence_query を挟まない。未完了 fence がそのまま残る。|採番してから NOSYS にする。|
|利用者入口が両像で一致|詳細8の gfxdiag は queue を空にし、flip・先行 fence の完了と sweep が済んだ時点で fence_query の基準値を採る。新規発行を挟まず現役世代→360(8,35,32..42)→359(8,32..42)→fence_query。四つ組・rc と completed/failed_upto の前後一致を両像で確認。|359/360 の交換は K0 の生成表検査で先に RED とする（§6）。|

先行 fixture 後、K0 の仮枝は §6 の同段検査で受け入れる。D7a は K0 の入口・型を受けて半日、D7b の実結合は D7a 後に半日〜1日を見込む。公開ゲスト入口の照合は詳細8が担当する。

## 6　既存の検査と固定

K0 の行の検査は K0a で main に入った。登録先は gfx2_draw_abi（[詳細8](GFX_LIB2_D8_DESIGN.md) §2.1、slot の結線・公開型・両 CPU）、gfx2_kapi_guard（wrapper の範囲）、gfx2_reserved_status（§2.1）。行の中の gfx2_ext_k0・gfx2_ext_abi_targets・gfx2_ext_kapi_x86・gfx2_ext_kapi_ppc は、この登録の中の同じ試験を指す。

|段・入力|回す既存検査と追従点|
|---|---|
|K0 実 dispatcher|gfx2_ext_k0 を registry に登録。実 extended.c と仮本体をリンクし、現役登録の 1・7 それぞれに 0/7/8/9/最大W を渡す。[境目の表 v4](GFX_LIB2_SHARED.md) の S-L-0・S-R-1 に rc・出力を照合し、両端の番号欠落・長さ9の受理を --mutate で検出。各担当の結線後は §4 の対応行を使う。|
|K0 結合|gfx2_abi は既存面記述子・80B命令等の固定を維持。gfx2_kapi_guard は生成ラッパーの入力/出力 extent に359/360を追加。既存の reserved HeadInfo と pointer extent の変異を維持（tests/registry.toml（gfx2_abi・gfx2_kapi_guard））。359 の in extent を8→7、360 の out extent を16→15と各々縮める変異を登録し、1B不足時の本体到達で RED。K0 の ABI 版・再生成・clean 後の両像ビルドは段0担当。|
|K0 公開型|既存 gfx2_abi の gcc -m32／qemu-i386 と終了処理を維持。gfx2_ext_abi_targets の linux-cross 構成行は x86=pc98、ppc=powermac。pc98 は i386-elf-gcc と i686-os32-none.json、powermac は powerpc-elf-gcc と powerpc-os32-none.json を使う（tests/infra/ci.py（prerequisites））。各行で共通 C TU を -std=gnu89 -Werror=incompatible-pointer-types -c、SDK bindings を使う同じ no_std assert crate を cargo check -Zjson-target-spec -Zbuild-std=core,alloc,compiler_builtins --target <各 JSON>（sdk/rust/os32api/src/lib.rs（no_std・extern crate alloc）、tests/support/kapi_layout.py（rust_layout）） する。両行を必須とし、対象行の Rust ツール・core ソース欠落は失敗。生成器・C/Rust 公開型・生成表・target JSON・fixture を sources に登録する。|
|K0 ABI の期待|各行の C/Rust で ExtHeader のサイズ8・offset 0,4、ExtCaps のサイズ16・offset 0,4,8,12、slot 359/360 と code 1..8・32..42 の名前と値を固定。C は §2 の型付き関数ポインタへ、Rust は unsafe extern "C" fn(u32,u32,*const GFX2_ExtHeader)->i32 と unsafe extern "C" fn(u32,u32,u32,*mut GFX2_ExtCaps)->i32 へ生成欄を代入してコンパイルする。|
|K0 公開型の変異|gfx2_ext_abi_targets に config=pc98 と config=powermac の別 ID を登録し、各 after_build で検査木の sdk/rust/os32api/src/gfx2.rs の ExtCaps の now_hw/now_sw の宣言順を交換する。verify は変更後の SDK で上記 C/Rust 検査を再実行。Rust の const assert は offset_of!(GFX2_ExtCaps, now_hw)==4 を「ExtCaps.now_hw offset」で診断し、当該診断を伴うコンパイル失敗で終了1、両登録の fail は同じ文字列。登録条件は tests/support/registry.py（validate）。|
|K0 実結線の入力|既存 kapi_abi の公開定義比較を維持する（tests/registry.toml（kapi_abi））。実行は gfx2_ext_kapi_x86（linux-cross、x86=pc98）と gfx2_ext_kapi_ppc（linux-ppc-cross、ppc=powermac）の両行を必須とする。両検査の sources に sdk/kapi.json、sdk/gen_kapi.py、sdk/kapi_abi_x86.py、sdk/kapi_target_ppc.py、sdk/target_profile.py、実行 fixture、公開ヘッダ、実初期化表 sys/kern/exec/exec_kapi_init.inc と wrapper sys/kapi/kapi_generated.c を登録する。両 fixture の初期化 TU は製品 sys/kern/exec/exec.c（exec_kapi_init） と同じ sys/kern/exec/exec_kapi_init.inc を明示的に include する。pc98 は同ツリーの wrapper、powermac は G/sys/kapi/kapi_generated.c、G の生成ヘッダ（G/sys/include/ppc_kapi_adapter_generated.h を含む）と sys/arch/ppc/kapi_call.c を組む。生成元に build/targets/ppc-powermac.mk と sys/conf/images/powermac.mk を加える。製品の include 探索とコンパイル規則は build/targets/ppc-powermac.mk（KB_INC・KB_FLAGS・$(KB_OUT)/%.o）。|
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
- fixture の行の追加・§4 の gfx2_overlay_exec の行・5a の SET/OFF を bytes=8 で実359に渡し、INVAL を照合する（S-L-0）。

**ユーザーの選択の反映 (2026-12-05)**　HAL 中心期は PowerMac の描画ライブラリを静的リンクする。PowerMac の shlib 立ち上げは arch 拡張として HAL 中心期の後に送る。

## シングルタスクの棚卸し (2026-12-06)
ユーザー指示 (2026-12-06)「設計書のシングルタスクで過剰な部分を訂正」による。本文は書き換え済み。

| 節 | 削った物 | 代わりに足りる物 |
|---|---|---|
| §2.1 | 359 の header を入口が一度だけ取得し、担当は残部だけを一度取得し、先頭の再読を0とする決まり。snapshot と original を受ける4引数の担当型と gfx2_ext_copy。 | 担当は3引数（caller・adapter・cmd）。正長を copy_caller_bytes で1回写し、その中の範囲の確かめで足りる。呼出しの間アプリは走らないので値は変わらない。 |
| §2.1 | 命令の取得の区間と回数を USER と WM で記録する fixture、担当の全長再読を殺す変異。 | 利用者に見える結果（rc と画素）を、命令を持つ担当が確かめる。 |
| §2.1・r5→r6 | WM thunk ごとの呼び手の照合、通常 shell と GUI handler の両方で固定した身元を照合する fixture、handler を shell の text で照合する変異。 | WM は表の取得口 gfx_table_get を通れた事。欄23・24 の結線は詳細8 §2.1 の K0 の ABI 試験の1回。 |
| §2.1 | adapter の照合を入口と担当の両方で持つ読み方、拒否時の担当0回の数え。 | 入口の1回。拒否は rc と out 不変で見える。 |
| §2.1・§5 | 359 の bytes=0,7,8,9,最大W と code=8,31,32〜42,43 の直積。 | 表の1行の規則なので、両端（32・42）と範囲外（8・31・43）に bytes=7,8,9。 |
| §2.1・§5 | 11分類それぞれで DRAW・front の画素、dirty、queue、面、装置の発行・待ち・poll 回数を比べる副作用の試験。 | code 32 の1件で header と adapter の状態（fence を含む）を比べる。 |
| §2.1 | 各 bit を単独で立てた11組での32〜42 の全走査。 | 非対称の2組 (1,0) と (0,0x2AA) で 8 と32〜42 を1回ずつ。 |
| §4・§5 | D7b で実 dispatcher をもう一度リンクして入口の順・長さ・副作用を確かめ直す事。6ケースを新規プロセスで選択から回し、各ケースで359 の11命令と360 の12照会を行う事。 | 入口は gfx2_reserved_status の1回。D7b は製品の表の行を引いて hw を照合する。選択と4面への退避は gfx_provider_boundary が持つ。 |
| 確定時の PM の反映 | SET/OFF の bytes=8 で残部取得0回を照合し、長さ判定より先に残部を読む変異を落とす事。 | INVAL が返る事。 |

### 埋めた欠け
- §2: gfx2_reserved_caps が provider の NULL を確かめるかが書かれていなかった → gfx2_adapter_register が NULL の登録を受けないので確かめない、と書いた。
- §2.1: 入口と担当のどちらが adapter の順（S-R-1）を持つかが書かれていなかった → 入口だけが持つ。
- §4: K0a の gfx2_reserved_status に置いた期待 RED（提供者の能力が全0）を外す持ち主が無かった → D7a の段で外す。
- §4・§5: D7b の新しい検査と K0a の gfx2_reserved_status の分担が無かった → 入口は gfx2_reserved_status、製品の表の行は gfx2_reserved_3d。
- §6: K0 の行が新設と書いた検査名が main の登録名と違っていた → 登録先（gfx2_draw_abi・gfx2_kapi_guard・gfx2_reserved_status）を書いた。

### 後で削る候補（実装済みのコードと試験）
コードと試験はこの棚卸しでは直していない。
- sys/hal/gfx/v2/extended.h の gfx2_ext_command（4 引数）と sys/hal/gfx/v2/extended.c の gfx2_ext_copy: snapshot と original を分けて渡す形。担当は 3 引数で正長を 1 回写せば足りる。
- sys/kern/exec/shell_service.c の wm_extended・wm_ext_caps: thunk ごとの wm_context の照合（持ち主は S-C-1、詳細8）。
- tests/registry.toml の gfx2_reserved_status: 変異 gfx2_reserved_status_reread_upload・gfx2_reserved_status_overlay_tail と、fixture の reads・tail_reads・input_reads・bad_copy の数え、USER/WM の 2 周、11 分類の loop。拒否した入力で提供者を呼ばない事を見る gfx2_reserved_status_rejected_provider_call は残す。
- tests/support/fixtures/gfx2/wm_endpoint.h の wm_identity と、gfx2_draw_abi の WM 欄 23・24 の 3 文脈の照合。
