# 詳細7　Curie 3D の予約口と物理能力

> 状態: **現行 (2026-12-16)** — 確定 (sol r3 Approve)

2026-12-16、main 27d68a89e 基点。ユーザー決定により L1 は D7 を待たない。D7a → D7b を旧23口の引退（R1）前までに入れる。

## 1　公開する範囲

[境目の表](GFX_LIB2_SHARED.md) S-L-8、S-L-32〜42、S-R-1 に従う。アプリは gfx2_ext_caps で装置にある機能と今使える機能を区別できる。両機種とも 3D は予約のまま。描画、ソフト代行、query の結果、tiled 面の作成、payload の定義は追加しない。この節の予約の期待は 2026-12-16 の段の物 (今は 32〜42 の単独指定は INVAL、束は [GFX3D_DESIGN](GFX3D_DESIGN.md) §4.1)。

K0a（1dbd216c5）の SDK C/Rust 型、生成 wrapper、WM 表、共通入口は導入済み。sdk/include/os32/os32_gfx2.h の GFX2_ExtHeader は code, bytes の8B、GFX2_ExtCaps は hw, now_hw, now_sw, exact の16B。各欄は native endian の32bit。KAPI 版、公開構造体、module の操作表は変えない。

### 1.1　10de:0221 に帰属する機能と上限

固定資料の根は ~/os32-tmp/refs/geforce6200/。N は NVIDIA 著 xf86-video-nv 8234bce の src、E は envytools f102b82、M は Mesa 633e786cbd68 の src/gallium/drivers/nouveau/nv30、X は xf86-video-nouveau 4ee596fb3a3f の src。いずれもここで用いる資料は MIT。下表の XML 行は E/rnndb/graph/nv30-40_3d.xml、Mesa 行は M/nv30_screen.c。

N/nv_driver.c:325 の製品 ID と E/docs/hw/pciid.rst:561、E/docs/hw/gpu.rst:221 を照合すると 0221 は NV44A、chipset は 0x4a。X/nv40_exa.c:572,584–590 の 4x mask は bit 10 を含み NV44_3D_CLASS を選ぶ。E/rnndb/fifo/nv_object.xml:202 の class 番号は 0x4497。メーカーの open-gpu-doc 9fdf5c406200 のclasses/host/cl446e.h:32–49 はチャネル DMA の定義。Curie 3D の method 定義はこの版の収録範囲外。M/nv30_screen.c:48,484–493 も chipset 0x4a を NV44 class に割り当てる。下表の実使用箇所は能力の根拠であり、gfx2_extended の stub は装置操作を発行しない。

レビューで固定資料から 0221 → NV44A → 0x4497 と Mesa の代表的な上限を照合した。全資料の再照合と実機測定は未実施。

hw=1 はその分類で下記の機能を確認した意味。数値は資料が表す範囲（特記したものは Mesa の提供上限）。個別入力の適合判定や将来の payload の仕様には使わない。

|code・公開名（接頭辞 GFX2_EXT_）|NV44A で確認した内容と限界|出所|
|---|---|---|
|8 TILED_SURFACE|VRAM の tile 領域を FB と描画エンジンで共有。022x は PFB の region を PGRAPH に写す。OS32 は有効な VRAM slot・base・長さ・pitch を用意し、drain_pause 成功後、FB に limit、pitch、base\|ENABLE を書き addr を読み返し、GR に pitch、limit、addr を書く。raw の面割当・map・転送・layout の公開契約は linear のみ。|N/nv_hw.c:1316–1326、OS32 sys/dev/video/geforce/gr.c（copy_tiles）、sys/dev/video/geforce/tile.c（tile_fb_program・tile_program・tile_apply）（上記）|
|32 3D_DRAW|点・線・三角形と strip/fan、配列・16/32bit 索引。Mesa は固定 index restart を公開。装置は enable と PRIM_RESTART_INDEX を持ち、ドライバが restart 値を書き込む。|XML:471–487,637–638、Mesa:137–149、M/nv30_vbo.c:347–366,628–647|
|33 3D_RASTER|viewport 1（Mesa の公開値）、scissor、cull、clip、MSAA。Mesa はサンプル数1/2/4を扱い、MSAA は既定で無効、設定上限4。|XML:188–197,303–311,493–496,605–610、Mesa:110,308–318,525–529、M/nv30_miptree.c:417–432、M/nv30_state_validate.c:324–339|
|34 3D_VERTEX|属性配列と即値、頂点形式16欄。Mesa の属性 stride 上限2048B、4B 整列。instance divisor の提供なし。|XML:454–464,481、Mesa:63–64,111,132,158–159、M/nv30_vbo.c:213–225|
|35 3D_TEXTURE|2D、cube・volume、mip・wrap・filter、NPOT。Mesa の公開値は 2D 一辺4096、cube 13 levels、volume 10 levels、fragment sampler 16。異方性は off/2/4/6/8/10/12/16倍、texture array layers は0。linear texture でも利用する命令。|XML:105–114,526–553,572–584、Mesa:83–84,99–102,146–156,300、X/nv40_exa.c:240–259,293–297（linear texture の形式・pitch・サイズを設定）、M/nv30_fragtex.c:130–140|
|36 3D_PROGRAM|頂点・fragment program。Mesa の命令上限は各512・4096、temp は各32。予約はこの2段。geometry・tessellation・compute は今回の分類で提供しない。|XML:316–319,378、Mesa:59–85、M/nv30_vertprog.c:199–205、M/nv30_fragprog.c:116–120|
|37 3D_CONSTANT|頂点定数の index と vec4、fragment program の定数。Mesa の公開枠は各1 buffer、vec4 換算で頂点462（468枠から6を予約）・fragment 224。|XML:670–675、Mesa:65–67,79–81、M/nv30_vertprog.c:192–197、M/nv30_fragprog.c:91–97|
|38 3D_TARGET|color target と depth/stencil target の format・pitch・offset。Mesa の公開値は MRT 最大4色面。|XML:139–170、Mesa:99、M/nv30_state_validate.c:117–173|
|39 3D_CLEAR|color 成分・depth・stencil の選択 clear、scissor を伴う clear。|XML:622–636、Mesa:128、M/nv30_clear.c:235–241|
|40 3D_DEPTH_STENCIL|深度比較・書込、表裏 stencil、深度境界の enable と最小・最大。Mesa の depth bounds 条件に 0x4497 が入る。|XML:231–239,266–268,360–362、Mesa:135–136、M/nv30_state.c:222–261|
|41 3D_BLEND|alpha test、src/dst 因子、RGB/alpha 別 equation、logic op、色 mask。Mesa では MRT ごとの独立 blend enable/func と dual source は提供しない。|XML:202–230,240–265、Mesa:146,151,154–155、M/nv30_state.c:88–109|
|42 3D_QUERY|occlusion の開始・結果取得。Mesa は occlusion・経過時間・timestamp を公開。分類の物理根拠は occlusion。予約時は query ID・結果を生成しない。|XML:134,465–470、Mesa:117–119、M/nv30_query.c:150–158,180–187|

### 1.2　現役の提供者と利用者入口

gfx2_ext_caps の四つ組は (hw, now_hw, now_sw, exact) 順。code 8 と32〜42 の計12件について、基点の仮本体では全提供者で全12件が (0,0,0,0)。D7a 以降は GeForce の全12件が (1,0,0,0)、他の全提供者の全12件が (0,0,0,0)。D7b でも D7a と同じ値を使う。gfx2_extended の結果は全段共通。

|機種と製品表|LEDGER_SF_ 以下（driver）|D7a・D7b のgfx2_ext_caps の code 8 と 32〜42 各々|gfx2_extended の code 8 / 32〜42（8B）|
|---|---|---|---|
|PC-98、sys/platform/pc98/gfx_selector.c の g_backend_list|PC98（pc98、4面）|0,0,0,0|INVAL / NOSYS|
|同、packed|PEGC（pegc）、CIRRUS（cirrus）、TRIDENT（trident）|0,0,0,0|INVAL / NOSYS|
|同、GeForce|GEFORCE（geforce）|1,0,0,0|INVAL / NOSYS|
|PowerMac、sys/platform/powermac/display_provider.c の display_provider_for 内の of|OF_FB（of_fb）|0,0,0,0|INVAL / NOSYS|

hw はこの提供者で裏付けがある分類だけを示す。of_fb は firmware framebuffer として扱う。unsupported は kind がなく登録対象外。PC-98 の sys/platform/pc98/geforce/resources.c の gf_production_identify が固定 BDF の device・subsys と BAR を検査する。選択は既存の display_provider_select、登録は display_provider_register_selected に任せる。GF を指定しても4面に退避したら pc98 の値を返す。照会で PCI を読み直さない。mode 切替後は現役と世代を取り直す。

## 2　D7a の能力の組立て

sys/include/display_provider.h の struct gfx_provider の apply_palette の後に次の内部欄を置く。PC-98 の GEFORCE 行だけ .tiled_surface_hw = 1u, .reserved_3d_hw = 0x7ffu と指定する。ほかは静的初期化の0を使う。ext2d_hw、ext2d_now、overlay_fmt、overlay_filter と共有しない。

```c
u32 tiled_surface_hw; /* code 8 */
u32 reserved_3d_hw;   /* bit 0 = DRAW, bit 10 = QUERY */
```

sys/hal/gfx/v2/reserved_caps.c に display_provider.h を include し、既存の gfx2_reserved_caps の仮本体を次で置き換える。reserved_caps.h の宣言はそのまま。

```c
u32 hw = code == GFX2_EXT_TILED_SURFACE ? provider->tiled_surface_hw
         : (provider->reserved_3d_hw >> (code - GFX2_EXT_3D_DRAW)) & 1u;
*out = (GFX2_ExtCaps){ .hw = hw };
```

製品の gfx2_reserved_caps は provider 非 NULL を前提とする。backend_reg.c の gfx2_adapter_register が NULL を拒否し、adapter に provider を保持する。extended.c が番号を限定するのでシフトは0〜10。8 は35（TEXTURE）から独立。surface.c の gfx2_surf_new と gfx2_surface_desc は従来通り通常面で tiling=0、bytes=pitch×h。hw=1 でも配置・map・転送を変えない。

### 2.1　順序 + host の fixture の試験

以下の INVAL と判定の優先順は extended.c 本体のもの。公開 USER のgfx2_extended/gfx2_ext_caps では生成 wrapper が先に範囲を検査し、gfx2_extended のヘッダを読めない場合やgfx2_ext_caps の出力範囲に書けない場合は本体に入らず終了する。

USER の gfx2_extended / gfx2_ext_caps は caller_access_get_user に失敗すれば INVAL。WM と共有する *_for では gfx2_adapter_get → adapter_status の順に未登録 INVAL、世代違い STALE、OK 以外（LOST、LOST_HELD）IO、非 ACTIVE NOSYS を判定する。以下の略号は OS32_ERR_*。この順を担当内で繰り返さない。

- gfx2_extended は copy_caller_bytes で header を読み、読めない、command_bytes と不一致、reserved_command が偽なら INVAL。有効な呼出し文脈で状態検査を通った後、8 と未知番号は常に INVAL。32〜42 は bytes=8 のみ末尾の NOSYS。provider の能力に依存せず、面・queue・fence・入力を変えず、確保、待ち、発行をしない。
- gfx2_ext_caps は8と32〜42だけを gfx2_reserved_caps(adapter->provider, code, &caps) に渡す。成功した四つ組を copy_to_caller で書き戻して0、コピー失敗は INVAL。未知番号は INVAL。入口の拒否で出力を書かない。
- tests/support/fixtures/gfx2/gfx2_reserved_status.c と tests/gfx/gfx2_reserved_status.py の実 dispatcher 試験を維持する。observe の旧世代と状態の優先順、番兵、side_effects の未完了 fence を含む直接比較、overlay_length を残す。既存の32〜42の正長試験に加え、D7a でgfx2_extended の8・31・32・42・43と長さ7・8・9の組のうち未確認の組を追加する。32・42 の8B は NOSYS、残りは INVAL。rc 不一致は fixture の終了値1（FAIL reserved command status or input reads）とする。内部比較の間に poll する fence_query を呼ばない。
- fixture の __wrap_gfx2_reserved_caps は queries++ と seen_provider・seen_code の記録の直後に `if (!p) return;` を置く。NULL では実関数も注入も通さない。拒否時の呼出しは observe(2, 0, OS32_ERR_INVAL) でも queries の超過として終了値2で検出できる。
- provider_routing の EXPECTED_RED を外す。既存の零 provider と注入値 (3,5,7,9) による転送確認を残し、注入を切って adapters[1].provider を静的な二例 (1,0)、(0,0x2aa) に順に替える。実gfx2_ext_capsで8と32〜42を各一巡し、前者は8のみ、後者は33,35,37,39,41のみ hw=1、他の欄はすべて0。失敗は既存の5。終了時に元の provider に戻す。不要になった expected_red.h の直接 include と登録入力を整理する。

## 3　段と規模

D7a・D7b の製品期待値は §1.2 に従う。両段とも §6 で close 前の info.driver を記録する。D7a で gfx2_reserved_status の limits・expect とgfx2_extended の変異も更新する。

行数は変更・追加の概算。登録の依存ファイル列も含む。

|段|変更するファイルと見込み|検査と変異|ゲストの受入|
|---|---|---|---|
|D7a 物理能力と照会|§2 の display_provider.h、gfx_selector.c、reserved_caps.c 計10〜18行、§2.1 の C fixture 30〜45行、tests/registry.toml 5〜15行、userland/system/gfxdiag.c 45〜70行。計90〜148行|gfx2_reserved_status の既存変異と §5 の追加、gfx_provider_boundary、gfx2_surface_state、gfx2_gfxdiag_image|§6 の 3d を両通常像に同時に入れ、4面・of_fb で受ける。GF 現役時は1も確認|
|D7b 製品表の照合|tests/support/fixtures/gfx2/gfx2_reserved_3d.c 60〜100行、tests/gfx/gfx2_reserved_3d.py 25〜45行を新設、tests/registry.toml 50〜100行。計135〜245行。製品欄の追加なし|新規 gfx2_reserved_3d の両構成と §5 の変異、登録検査|同じ 3d を両像で再確認。packed と GF の実行環境、退避時の現役を記録。新コマンドなし|

ILP32 で提供者1件あたり8B、PC-98 の表40B、PowerMac の of と unsupported 合計16B が構造体上の増分。動的な能力表、GPU context、浮動小数点、kdebug の追加なし。

## 4　既存の分担

K1c・K1a・K1b、L0、詳細3、M2c-1〜7、詳細4〜6 が入った基点の extended.c を維持する。1・2 は gfx2_ext_2d、3・7 は gfx2_ext_video_upload / gfx2_ext_video_blit、4・5 は gfx2_overlay_command。単独の 6 は INVAL。gfx2_ext_caps の1・2は ext2d の欄、overlay と video の基本・細分は gfx2_overlay_caps / gfx2_video_caps、6 は now_sw = exact = 1。1〜7を8Bの仮命令に戻さない。gfx2_check_actual、実面の計画、session、palette、画面の保持・解放には手を入れない。gfx2_draw_abi と gfx2_kapi_guard が扱う ABI と wrapper の再実装も不要。

## 5　製品表の照合と変異

D7b は tests/gfx/gfx_provider_boundary.py の main / run_host に合わせ、host の2構成を別々にリンクする。両方に実 reserved_caps.c、pc98 に gfx_selector.c、powermac に display_provider.c を入れる。各構成の include 順と gc_sections、データ節分離は同 runner に合わせる。表が参照する backend、sync、palette 等の外部シンボルだけを fixture で補い、表、検索関数、能力関数は代用しない。

§1.2 の各 kind を display_provider_by_kind で引き、非 NULL、kind と driver の一致、8と32〜42の全四つ組を照合する。期待は §1.2 の D7a・D7b 共通の四つ組。製品の bit mask を写さない。gfx_provider_boundary の選択・4面退避は Cirrus 等の既存 fixture の範囲で、GeForce の識別・退避は実行しない。GeForce 指定時の選択と退避は §6 の受入記録に帰属する。入口は §2.1 が担当。host の表照合で実機の識別や実行成功を主張しない。

tests/registry.toml の gfx 群で L2、spec は本書の §2.1（既存見出しを保持）と §5（新規）。sources に各実入力、提供者定義、公開型、fixture、依存ヘッダを含める。新規 runner は verify で再コンパイルし、以下は after_build で各々独立に変更する。

D7a で gfx2_reserved_status の limits から「予約の提供者の能力全0は D7a の期待 RED」を削除し、overlay の制限は残す。expect に「gfx2_extended の番号・長さの境界と、注入なしの実gfx2_ext_capsで提供者の独立した能力欄から得る全12件の四つ組を照合」を追記する。既存の gfx2_reserved_status_rejected_provider_call は §2.1 の wrapper で計数し、終了値2、FAIL reserved query status or output writes を要求する。

|登録 id / config|追加する変異 id と変更|期待する失敗|
|---|---|---|
|gfx2_reserved_status / pc98|gfx2_reserved_status_accept_tile で extended.c のgfx2_extended の reserved_command 判定から code 8 を除外し、8B を NOSYS に通す|終了値1、FAIL reserved command status or input reads|
|gfx2_reserved_status / pc98|gfx2_reserved_status_bad_3d_length でgfx2_extended の code 32〜42 に限り command_bytes との比較を省き、7・9B を NOSYS に通す|終了値1、FAIL reserved command status or input reads|
|gfx2_reserved_status / pc98|gfx2_reserved_status_bit0 で常に bit 0、gfx2_reserved_status_now で now_hw に hw を複写|各 FAIL provider capability routing。既存 gfx2_reserved_status_texture_alias は8を35に変える経路を引き続き検出|
|gfx2_reserved_3d / pc98|gfx2_reserved_3d_query で GF の 0x7ffu を 0x3ffu にする|42の hw が欠けて FAIL GeForce reserved caps|
|gfx2_reserved_3d / powermac|gfx2_reserved_3d_of で of の tiled_surface_hw を1にする|8の hw が立ち FAIL OF reserved caps|

実装時は段ごとに lint、変更した登録の --mutate、registry_fields、collection_contract、collection_contract_regress、test_registration と変更ファイルが入力の通常検査を回す。D7a は両機種の make all、src_owner、build_sources、include_layers、link_layers、ppc_common_compile も行う。週次専用は PM に伝える。

## 6　両機種のゲスト受入

D7a で userland/system/gfxdiag.c の main の許可項目と usage の末尾に 3d を加える。既定の display と child、mpeg は維持。gfx2_draw_enter → run → gfx2_draw_close を使い、run で ACTIVE の gfx2_adapter_info を得た直後、session_info・head_info・INDEX8 制限の前に専用関数 reserved_3d(a, &info) へ分岐する。OS 内部の kind 定数に依存せず、enum.c が返す info.driver を §1.2 と照合する。未知の driver は失敗とする。

1. PM が先行描画と flip の完了した通常像のシェルで `gfxdiag 3d` を実行する。新規 GX で描画を積まない。公開 gfx2_surface_create で小さい INDEX8、SYSMEM、STAGING 面を作り、gfx2_surface_desc で §2 の linear 条件を照合する。作成成功後は照合失敗でも gfx2_surface_free する。確保・解放失敗は失敗として返す。
2. gfx2_adapter_gen で現世代を取得。gfx2_fence_query で poll・更新・sweep 後の completed と failed_upto を保存する。先行発行の完了は試験の前提で、query 自体は待ちではない。
3. api->gfx2_ext_capsに8、32〜42（35も一度）を渡して rc=0 と全欄を照合。次に api->gfx2_extendedへ同じ番号順で bytes=sizeof(GFX2_ExtHeader) を渡し §1.2 の rc を照合。最後に gfx2_fence_query の成功と両値の前後一致を確認する。間に描画・表示・モード変更・ログ出力を挟まない。
4. 最後の fence_query の比較後、gfx2_draw_close の前に、今回の ACTIVE の info.driver を使って両機種共通の行 `gfxdiag 3d driver=%s` を改行まで組み立て、main に戻っても残るバッファに保存する。途中失敗でも取得済みなら照会を打ち切った時点で同じ行を保存する。取得前の失敗では行を作らない。
5. 既存の gfx2_draw_close と終了処理を通す。close の成否にかかわらず、保存した行があれば close 後に既存の OK/FAIL と同じ print で結果行の直前に出す。両機種とも成功は `gfxdiag 3d OK` と終了0、不一致は rc=1、予期しない API エラーはその rc を残し `gfxdiag 3d FAIL rc=…` と終了1。usage 違反は2。

PM は段・機種・像・指定した提供者・期待する現役の driver を実行前に記録し、実行ごとに上記の driver 行・結果と終了値を残す。gfx2_draw_enter で表示を開始し直し、close 後は親に戻り得るため、シェルの設定や終了後の表示から現役を推定しない。

- GeForce 現役を期待する構成では `driver=geforce`・OK・終了0 の組だけを合格とする。`driver=pc98` は OK でも不合格とし、退避の成功に振り替えない。
- 4面への退避を期待する構成では、当該起動で実際に適用された指定が GeForce であることと、その像・機器構成で GeForce が成立しなかったこと（未リンク、probe 不成立、モード選択失敗など）を既存の設定・観測で確認し、両方の根拠を残す。この二点が確認でき、かつ `driver=pc98`・OK・終了0 が揃った場合だけ退避を合格とする。指定の予定と結果行だけでは退避未確認とする。

packed 各種を含め確認できた構成を列挙し、GeForce 現役・退避のうち未実施のものは明記する。

前景1本・協調切替を前提とする。並行変更の検出、悪意ある入力への防御、世代の一周、装置故障からの復旧を加えない。既存の状態エラーは §2.1 のまま返す。
