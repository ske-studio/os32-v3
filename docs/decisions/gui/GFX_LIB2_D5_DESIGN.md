# gfx-lib2 詳細5　第6稿　保持型動画表示とカーソル

> 出所: gfx-lib2 の d5/DESIGN.final.md（2026-12-05、fable reviewer 全体承認、P1 0件）。
> 状態: **現行 (2026-12-05)** — 確定 (fixture 先行) (2026-12-05、境目の表 SHARED v4 に合わせた r6、sol の確かめ CHECK.r6、PM が末尾の行を反映)。実装の最初の段は host の fixture と変異だけ。

基点 main 3e9748338。[段0](GFX_LIB2_DESIGN.md) の A/B/C を用いる。

## r5→r6 の変更

- P1-1・2　DIRECT の台帳と発行・完了は [境目の表 v4](GFX_LIB2_SHARED.md) の S-I-6、S-F-4、S-F-5 に統一し、GF の二つの故障列を先行試験にした。
- P1-3・4　退出と旧 alias は [境目の表 v4](GFX_LIB2_SHARED.md) の S-O-2、S-O-3 を引き、実 park STOP と rebind の観測を分けた。
- P2-1　Trident の論理鍵・深度・clip と DAC の採用点を揃えた。
- P2-2　GF の flip 予算を入口で半周期未満に収めた。
- P2-3　3 loader と ABI 再生成の依存は 5b、装置表の実装・登録は 5e に置いた。
- 共有契約は [境目の表 v4](GFX_LIB2_SHARED.md) の末尾「確定」を含む該当行を用いる。製品コードに先立ち §5 の先行 fixture と変異を作る。

詳細1・2の部分確定と詳細4の整数標本化の上に、各 head 一枚の動画と一枚のカーソルを置く。

> 完了条件案　全6提供者の fixture で、部分 present → 重なった動画・カーソルの移動 → 色交換 → hide → 復帰の各時点に、指定 head の物理表示と独立に計算した期待画素が一致する。兄弟 head と未確定画素の番兵も照合する。

## 1　実物の確認

略記 V=sys/hal/gfx/v2、T=sys/dev/video/trident、G=sys/dev/video/geforce、O=sys/dev/video/of_fb、H=sdk/include/os32/os32_gfx2.h。W は unsigned long、I は int（ILP32）。段0で新設予定の GX、GXSurface、GXRect、GFX2_ExtHeader、native_screen/native_ops は [段0](GFX_LIB2_DESIGN.md) A/B。Frame/Ref/Blit、video_plan、video_sample_row は詳細4 の新設。以下の追加宣言・状態・照会細分は本票で新設する。

|役目|実物と差分|
|---|---|
|入口と caller|sdk/include/os32/os32_gfx2.h（GFX2_Caps・GFX2_HeadInfo・gfx2_cursor_image・gfx2_present）、sdk/kapi.json（gfx2_cursor_image・gfx2_cursor_show）、sys/hal/gfx/v2/display.c（gfx2_cursor_image・gfx2_cursor_show）。既存 image は caller 所有 sid、ARGB8888、装置 caps の寸法を検査し CPU 読取り後に hook を呼ぶ。move と show は直接委譲。共通の画像・位置・可視要求を head に保持する。|
|面と転送|sys/hal/gfx/v2/surface.c（gfx2_surf_get・gfx2_surf_destroy・gfx2_surface_create・gfx2_surface_desc）、sys/hal/gfx/v2/gfx2_int.h（gfx2_surf・GFX2_OWNER_SCREEN・gfx2_cpu_begin・gfx2_surf_quiesce） の gfx2_surf・lookup/free・CPU begin/end。sys/hal/gfx/v2/display.c（gfx2_present） の raw present は dirty 交差を扱う。段0 C の実書込み区間と、詳細1・2の確定画素を使う。sys/hal/gfx/v2/format.c（gfx2_px_read・gfx2_px_write・gfx2_to_argb・gfx2_from_argb・gfx2_yuv_argb） は LE 画素と整数変換。|
|カーソルの実装|sys/hal/gfx/gfx_hal2.h（GfxBackendV2） と sys/hal/gfx/v2/gfx2_v1_display.h（gfx2_display_cursor_image・gfx2_display_cursor_show） は KVA と v1 hook を要する。sys/dev/video/geforce/gf_v2_display.c（gf_v2_cursor_image・gf_v2_cursor_show） は head と ARGB 面を解決。sys/dev/video/geforce/display/cursor.c（cursor_position・gf4_cursor_apply・gf4_cursor_move・cursor_input・gf4_cursor_image） は位置・PM・32/64正方形・予約領域を検査し、非表示→画像転送→番地・位置設定。中間 alpha の補正あり。|
|9682 の実装|sys/dev/video/trident/backend_trident.c（publish_mode・tri_hal_cursor_image・tri_hal_cursor_show・diagnostics）、sys/dev/video/trident/cursor.c（cursor_supported・tri_cursor_init・cursor_pixel・tri_cursor_convert・tri_cursor_colors・tri_cursor_show）。予約成功・SW指定なし・8bpp mux 外。最大64×64、透明と不透明2色。色検証→source/mask→色・画像番地、負座標の原点補正。sys/dev/video/trident/trident.h（TRI_CURSOR_WIDTH・TRI_CURSOR_RESERVE_BYTES） は寸法・予約量。|
|保持型動画|sys/dev/video/trident/video.c（video_disable・tri_video_set_key・video_zoom・video_display・video_fill_key・video_doublescan・tri_video_put・tri_video_query）。sys/dev/video/trident/backend_trident.c（tri_hal_mode・diagnostics） は診断表への露出。公開 gfx2 には5eで接続する。tri_video_query/put/stop の対象は RV16・YUY2・YV12、上限1024、YV12 は CPU で packed 化。色鍵塗りは表示面を指し RAM fallback は client にも書く。既存 put のままでは独立した確定画像を保てない。|
|物理表示の境界|sys/platform/pc98/gfx_selector.c（g_backend_list）（x86 側5種の登録）、sys/dev/video/of_fb/backend_of_fb.c（saved・of_fb_bind・transfer・palette）、sys/dev/video/of_fb/of_fb_osri.inc（osri_transfer）。of_fb には保護行と OSRI の saved/visible がある。sys/dev/video/of_fb/of_fb_v2.c（of_fb_v2） の cursor 表は v1 に委譲する。|

### ハードの根拠と採用範囲

- NVIDIA 製品表 PureVideo Product Comparison p.1 の AGP 6200 は動画処理の製品分類。PCI 10de:0221 は envytools f102b82（MIT）docs/hw/pciid.rst:561、NVIDIA 著 xf86-video-nv 8234bce（MIT）src/nv_driver.c:325。refs/geforce6200/LICENSES.md:17 のとおり頭書きのない nv_video.c は挙動確認のみ。src/nv_video.c:290–309 の専用 overlay 選択条件から 022x は外れる。xf86-video-nouveau 4ee596fb3a3f（MIT）src/nouveau_xv.c:1927–1944 の専用面選択にも NV44A は入らない。src/nouveau_xv.c:2228–2230、src/nv40_xv_tex.c:211–242 の NV40 系 textured video は render target に描く。詳細4の VIDEO_BLIT は DRAW を更新し、表示は後の present。OS32 で専用面は未検出。0221 の保持型 overlay の hw/now_hw はともに0。[メーカー製品表](https://www.nvidia.com/docs/CP/11036/PureVideo_Product_Comparison.pdf)
- 同じ NVIDIA ドライバ src/nv_cursor.c:214–267 の ARGB 本体と sys/dev/video/geforce/display/cursor.c（gf4_cursor_image） の hide→予約画像へ転送→番地→再表示が GF の根拠。SW と量子化が一致する不透明色と透明画素を初版の HW 対象にする。半透明は共通整数式で出す。
- Trident は xf86-video-trident d72dd04c1969（MIT/X11）src/trident_dac.c:1046–1214 の色・位置・画像・有効化、src/trident_video.c:182–204,402–420,453–525,668–675,779–899,907–940,1071–1129 の形式、停止、鍵、8バイト番地、clip→確保→転送→鍵→表示を使う。OS32 の対応箇所は上表。9682 のメーカー資料で YUV 丸め・拡縮位相・cursor と video の優先順位を確定できていない。[docs/decisions/realhw/TRIDENT_V6_DESIGN.md](../realhw/TRIDENT_V6_DESIGN.md)（1. v5 からの変更点と実物の確認） の製品資料は Trident “ProVidia 9682, 64-Bit UMA Win95 and Video Accelerator”。本文は取得できず、レジスタと順序の出所は TRIDENT_FULL_DESIGN §7 の MIT 対応表。MIT PutImage は鍵塗り→表示（879–897）、DisplaySurface は表示→鍵塗り（1098–1105）。選択 front の鍵塗り後の同期は OS32 sys/dev/video/trident/video.c（video_fill_key） に従う。停止後の着地・drain と旧予約保持は OS32 の寿命規則 (§2.2)。等倍の実窓・色・層間順位は未確認。初版の選択は §2.2 に従う。[製品資料の所在](https://datasheet.datasheetarchive.com/originals/library/Datasheets-AS2/DSAAXSA0005239.pdf)

### x86 と PowerPC

|利用者の入口|PC-98（4面、PEGC、Cirrus、Trident、GF）|PowerMac G4（of_fb）|
|---|---|---|
|同じ GX で SET、image/move/show、部分 present、OFF|共通の画素と負 rc。最終出力だけを4面番号、DAC、packed front または検出済み HW 面へ送る。|同じ画素と負 rc。論理番号から固定 CLUT へ写し、保護行を除いて firmware FB へ送る。|

既存 HAL の caller と確定経路を両 CPU で共有する。専有4面の番号と端ビットは詳細1、packed/scan/flip と firmware FB は詳細2が所有する。詳細5は各装置の選択・モード設定を重複実装しない。

## 2　公開口、参照の寿命、能力

SDK、raw、WM の caller と権限は [境目の表 v4](GFX_LIB2_SHARED.md) の S-C-1、拡張入口の登録解決は S-R-1。head は現在 enabled の実 head 番号。raw cursor の image は世代・owner を判定できる内部口で画像を解決し、不正形式・不在 sid は INVAL、競合・失効・故障は §5 の実入口試験で照合する。

~~~c
int gfx2_draw_extended(GX *g, GXSurface *dst, GXSurface *src, GXSurface *aux, const GFX2_ExtHeader *cmd);
int gfx2_draw_cursor_image(GX *g,W head,const GXSurface *image);
int gfx2_draw_cursor_move(GX *g,W head,I x,I y);
int gfx2_draw_cursor_show(GX *g,W head,W show);
typedef struct { GFX2_ExtHeader h; W check; GFX2_VideoFrame f; W head;
                 GXRect src,target; W filter; } GFX2_VideoOverlaySet;
typedef struct { GFX2_ExtHeader h; W check,head; } GFX2_VideoOverlayOff;
~~~

公開 payload と拡張番号（[境目の表 v4](GFX_LIB2_SHARED.md) の S-L-4、S-L-5）は詳細4の os32_gfx2_video.h と sdk/rust/os32api/src/gfx2_video.rs に同名で置き、GX 4口は os32_gfx2_draw.h と Rust extern "C" に置く。SET は code@0,bytes@4,check@8,f@12（fmt,w,h,p[3]）、head@48、src@52、target@68、filter@84、OFF は head@12。C89/Rust repr(C)、native endian。check は0/1のみ。
SET/OFF は dst/src/aux をすべて NULL として呼ぶ。SET の元 plane は cmd 内の Frame の Ref から解決する。Rust 宣言は S-Q-3 に従う。
SET/OFF の wire と段別の正長・誤長は [境目の表 v4](GFX_LIB2_SHARED.md) の S-L-0、S-L-4、S-L-5、kernel の引数取得は S-I-5。SDK の check と実行の同期は [境目の表 v4](GFX_LIB2_SHARED.md) の S-Q-1、S-Q-2、公開 fence の判定は S-F-1〜S-F-4。cursor の三口は sdk/include/os32/os32_gfx2.h（gfx2_cursor_image・gfx2_cursor_show）、WM は段0 B の欄23–27。不正な矩形・show>1 は INVAL。実装済みの check=1 は HOW_NOSUPPORT/SW/HW=0/1/2、実行の同期成功は0。

SET は詳細4の全5形式、filter=1/2/3、src はフレーム内の非空矩形、target は符号付き原点・正寸法、幅高さは各65535以下。64bit端点で head の有効領域へ clip。空交差も有効な保持状態。座標の位相は clip 前の target 原点から算出する。移動・再生フレーム更新は同じ head に新しい SET。OFF は冪等。ほかの head には作用しない。

SET の plane 検証・保持・待ち・snapshot は [境目の表 v4](GFX_LIB2_SHARED.md) の S-I-1〜S-I-4。overlay_state は video_hold と video_read_view を一組所有する。元 plane の LOST で表示を停止した head には B と cursor を再表示する。consumer の結線と組の走査は [境目の表 v4](GFX_LIB2_SHARED.md) の S-I-7、S-O-1。

カーソルは 1..64 × 1..64 の任意矩形、ARGB8888 PM（LE の B,G,R,A、各色≤A）、原点が hotspot (0,0)。装置の物理上限と独立にこの範囲を両 CPU で提供し、sdk/include/os32/os32_gfx2.h（GFX2_Caps） の提供可能寸法・形式を更新。本人の通常面を同期読出しできることを確認し、最後の有効バイトまでを検査して行ごとに複製。画像は呼出し成功後 free 可。image は位置と可視要求を保持。初期は (0,0)、画像なし・非表示。move は全 i32 を受理、show(1) の画像なしは INVAL、show(0) は冪等。画面外では要求を保持して物理表示を消し、戻れば再表示する。
5d は sys/dev/video/of_fb/of_fb_v2.c（shim_caps） の通常 S 割当条件を ARGB8888 に広げ、sys/hal/gfx/v2/surface.c（gfx2_surf_new） の形式・pitch/bytes と S の CPU PUT/読取りを通す。scan/mode の適合条件は各提供者で判定。

slot 360 の番号・公開段・集計は [境目の表 v4](GFX_LIB2_SHARED.md) の S-R-2、S-R-3。既存80B命令の slot 361 に overlay の payload を渡さない。
head 無指定の各欄は独立に集約する。hw は adapter の検出・形式の根拠、now_hw/now_sw は enabled head に登録済みの該当経路の OR、exact は同一 head に厳密な経路が一つ以上あるかの OR。OFF の HW 経路は停止・着地確認が実装され対象 mode で物理 plane が利用可能な時だけ数える。
以下の固定値は対象 mode の enabled head に SW 登録済みの場合。各 head の経路は登録・現在 mode 適合の両方を要する。enabled 0件または全経路が登録途中・不適合なら hw は検出値のまま、残り3欄は0。片 head のみ有効ならその head の値だけを OR。対象 head が無効なら実面照会・実行は head 検証で INVAL、有効だが適合口なしなら OFF も NOSUPPORT。
|検出と実行経路|能力値と境界|
|---|---|
|4面、PEGC、Cirrus、of_fb、10de:0221|保持型 SET/OFF は 0/0/1/1。物理動画面の検出なし。カーソルは GF の適合画像に HW、ほかは SW。物理コネクタ・TV の検出は詳細2の値を維持。|
|9682、YUY2・nearest|active 9682 の識別と T/video.c の YUY2 専用面選択が hw=1 の根拠。SW 登録後 1/0/1/1。直接 YUY2 は初版全 mode で now_hw=0。実面 how=SW、実行は snapshot を整数変換する。|
|9682、他の14組・RV16 前処理|SW 登録後 0/0/1/1。CPU で RV16 に変換して専用面へ送れる場合も SET の how=SW。OFF の hw=1 は専用面 disable の証拠、初版 OFF は停止口だけ登録しても製品 RV16 mode が0件なので共通停止口公開時 1/0/1/1。退役確認済みの有効 mode と両経路の登録後は 1/1/1/1、実面は未設定・SW 表示中なら SW、RV16 plane 表示中だけ HW。|
|予約段|SET/OFF の check・能力は [境目の表 v4](GFX_LIB2_SHARED.md) の S-L-4、S-L-5、S-R-3。|
|実面・空交差・OFF|適法でも転送不能な plane は照会 NOSUPPORT／実行は NOSYS。空 SET は全 plane が適合すれば SW／snapshot 保持・出力0。OFF は HW 表示中なら HW／期限付き停止、SW 表示中なら SW／B 再描画、未設定なら SW／成功0・出力0。|

照会は既知の同世代 fault/LOST を IO とし、未完の fence を待たない。raw/WM 実行は適法な入力の依存 writer/scan/fence を同期し、再解決してから経路不適合 NOSYS を返す。依存故障は IO、発行・SW 再送0。
## 2.1　確定下絵と合成の境目

各 binding は一つの論理確定画像 B を所有する。DRAW と B の分離は詳細1・2の提供者が保証し、複数 head で同じ DRAW を参照しても B と可視状態は head 別。B は最終色変換前の確定番号または packed 画素。物理 front は B の表示先。4面は提供者内で番号を読み出し端ビットを保存する。of_fb は論理番号を持ち、固定 CLUT 変換と保護行の加算を出力時に一度行う。
詳細2 §2.4 の dirty bitset は binding が所有。共有 DRAW の成功通知（rows、unlock、submit の完了を含む）は同 backing を読む各 binding に面座標で反映し、clean は present 先の bitset のみ。bind/flip は選択 scan の backing 識別子・byte 範囲を全兄弟の現在および保留 scan と比較し、重複なら予約・物理発行前 BUSY。候補は着地または取消確認まで保留として扱う。
of_fb は全論理画面分の B と合成済み番号 saved を別に所有。front_row は変更 lane だけを saved に入れ、端の物理語は隣接 lane を saved から選んで CLUT 写像、保護・遮蔽 lane は現物、padding は保存。origin・保護行は詳細2 §2.4 の規則。新設 int of_fb_replay_saved(void *bind,const GXRect *r) は入力画像を受けず、OSRI 解除時に saved のみ再提示する。

提供者は bind と present の内部から共通合成器を呼ぶ。packed の登録元は [境目の表 v4](GFX_LIB2_SHARED.md) の S-R-5。描画用 rows(write=0) は DRAW の読取りに使う。
~~~c
/* 5b layer_private.h、新設の内部型。pages は §3 の owner/pfn/n と有効バイト数。 */
struct layer_pages { W owner,pfn,n,bytes; };
struct layer_video_params { GXRect src,target; W filter; }; /* SET 入力の値コピー */
struct overlay_state { struct video_hold hold; struct video_read_view image; struct layer_video_params params; };
struct layer_limits { u64 issue, work, end; }; /* 同じ単調時計の絶対時刻 */
struct layer_colors { W logical[256], dac[256], count; };
struct layer_res { void *device_res; W issued, landed, drained; };
struct layer_candidate { W mode, kind, how, visible; GXRect box,clip; struct layer_video_params params;
    I x,y; const struct layer_colors *colors; const struct video_read_view *video;
    const struct layer_pages *cursor; }; /* input は状態交換まで借用 */
struct layer_head { W a,ag,head; void *bind_ctx; const struct layer_io *io;
    struct layer_colors colors; struct layer_candidate current[2]; struct layer_res res[2];
    struct overlay_state *overlay; struct layer_pages *cursor; void *base_owner; };
struct layer_direct_head { struct layer_head *head; struct gfx2_surf *scan;
    struct layer_pages *stage; W access, mapped, publish_rw, stopped_layers; };
/* DIRECT の共用宣言は [境目の表 v4](GFX_LIB2_SHARED.md) の S-I-6。 */
struct layer_io { /* 内部表、提供者所有。bind_screen の ctx を各欄に渡す */
    W version, size; /* v1, sizeof(struct layer_io) */
    int (*bind)(void *provider,W head,void *bind_ctx,struct layer_head *h);
    void (*unbind)(void *bind_ctx);
    int (*colors)(void *bind_ctx,const struct layer_colors *,W phase,u64 until); /* PREPARE/APPLY/RESTORE */
    int (*check)(void *bind_ctx,const struct layer_candidate *,W *how);
    int (*prepare)(void *bind_ctx,const struct layer_candidate *,struct layer_res *,u64 until);
    int (*display)(void *bind_ctx,struct layer_res *,u64 deadline);
    int (*stop)(void *bind_ctx,struct layer_res *,u64 deadline);
    void (*release)(void *bind_ctx,struct layer_res *);
    int (*base_row)(void *,I x,I y,W n,void *out,u64 until);
    int (*front_row)(void *,I x,I y,W n,const void *in,u64 until);
};
int layer_present(struct layer_head *h,const GXRect *r,
                  const struct layer_io *io,const void *candidate,W pitch,const struct layer_limits *lim);
int layer_repaint(struct layer_head *h,const GXRect *r,const struct layer_io *io,const struct layer_limits *lim);
~~~
layer_colors は候補の論理表・実効 DAC 表と有効数、layer_candidate は head の mode/clip、色、snapshot、位置、可視要求、層種。check は純照会、colors(PREPARE) は未公開の写像を準備、APPLY は候補表を物理適用、RESTORE は旧表を物理復元、prepare は私有予約・転送のみ。layer_res は装置予約と発行済み・停止確認の状態を持つ。display/stop は同じ予約を取り期限までに着地を返し、release は未発行または停止・drain 確認後。SW 専用表は check=SW、物理操作は呼ばない。
色交換は同じ limits で全 head の PREPARE を完了後、各 head の APPLY と候補再表示を同期する。失敗した head を含む適用開始済みの全 head を RESTORE して旧表示を再提示する。全 head 成功後だけ論理表を公開する。
3 loader の接続先と layers の寿命は [境目の表 v4](GFX_LIB2_SHARED.md) の S-R-5（末尾「確定」を含む）。各部品の生成入力は §4 の 5b で揃える。

binding が layer_head と B を所有し、candidate の画像は遷移中の新組または head の現組が所有する。layer_present は選択済みの候補を同期合成し、提供者が成功単位の B を採用してから入口固有の dirty を消す。layer_repaint は B から再表示し dirty を変えない。

|確定入口|候補と成功時の clean 先|
|---|---|
|packed raw DISPLAY SHADOW|sys/hal/gfx/v2/display.c（gfx2_present） の旧 shadow/CLIENT 系の画素と対象 DISPLAY の raw dirty を使う。raw の範囲管理だけを更新。DIRECT の raw present は所有確認後0。|
|4面 raw|gfx2_present(DISPLAY) は所有確認後0、物理出力・B・dirty 不変。旧 gfx_present_dirty は CLIENT/旧 dirty から機種の端 bit 保存経路へ送り、旧 dirty のみ更新。|
|present_draw／これを用いる SDK・窓 COMMIT|選択 binding の DRAW/dirty の実交差から候補を採り、その binding の DRAW dirty だけ clean。|
packed は一行の連続 span ごとに取得→合成・同期→B 採用→clean。同じ x の前行が成功し次行内で IO なら、書込み停止確認後に失敗 span のみを旧 B/層で復元し、失敗 span と後続を dirty に残す。復元不能は IO・隔離。raw の旧外接 dirty は表現できる成功帯だけ縮める。4面の部分 store は着地期限内に開始した一区間を途中で打ち切らず、全4面の端 bit 更新→WP 復元→saved 採用→当該交差の成功応答まで完走、全面交差では詳細1の DP 発行前後の帰線・復元規則で成否を返す。全面 flip は詳細2 §2.5 に従い新 B/DRAW 領域を先に予約、旧 HW と旧合成を外し、新 scan 着地を確認して純粋な下絵を取り込み、現層を合成してから公開する。 4面では部分 store の物理端 bit に候補 B＋動画＋cursor、saved の同じ mask に候補 B だけを入れる。全面交差は旧 saved・色・層を保持し、WP=裏で全4面を候補 B＋現層から埋めてから DP を発行する。次の帰線確認後だけ saved に候補 B 全面を採用し clean。DP 前失敗は旧組を維持。DP 後失敗は grant を閉じ、詳細1の復元で旧 bank に旧 saved＋旧動画＋旧 cursor を全面出力し旧 DAC・DP/WP を復元。帰線と再表示完了後だけ新 sid と旧 grant を公開する。期限切れで復元完了なら TIMEOUT、装置故障は IO、復元不能なら IO・隔離。

下から B → 不透明動画 → cursor。動画の各行は詳細4 の video_sample_row に snapshot の view と src,target,filter を渡す。返った RGB を表示形式へ一度量子化。カーソルの下色はその位置の確定番号または動画の量子化済み画素を展開した RGB。各成分 out=min(255,pm+(under*(255−alpha)+127)/255)、整数除算。alpha=0 は元の番号・packed 値をそのまま保つ。INDEX8 と4面は session 色表で二乗距離最小・同点は小さい番号、他は詳細3の量子化。OSRI は of_fb 提供者の最終遮蔽で、合成済みの変更を saved へ送り、解除時に現内容が現れる。

SET は宛先 scan と backing が重なる入力を拒否する。取得には [境目の表 v4](GFX_LIB2_SHARED.md) の S-I-1〜S-I-4 を使い、元 src/target/filter を候補と overlay_state に値で保存する。present・色交換・親復帰ごとに元 target と現 head・要求域から clip を求め、保存した三値と補正なしで Blit を組む。共通 sampler は snapshot の詰めた行を読む。

レイヤー交換は操作層と経路・可視性の変わる全層の旧矩形と新矩形を個別に clip し、その和集合だけ再表示（重なりは一度）。同 head の残る層も毎回同じ順で重ねる。色変更は詳細2・8の全表更新の一部として、新表で全 enabled head の索引・cursor 色・動画色を再評価する。確定番号は保存、変更失敗は旧色と旧合成を復元してから負 rc。GX の GET は DRAW を返す。

DIRECT の入口は V/lock.c の lock/unlock と V/submit.c の面解決後・emit 前、出口は CPU end と V/fence.c の完了確認。DISPLAY alias、DIRECT で同 backing の CLIENT、flip で scan になった通常 sid を backing と範囲で判定。DRAW 等の独立面は通常経路。先行 writer/scan を待ち、現 scan と交差する面は該当する全 binding の排他を取る。
READONLY/RW は B の有効画素、DISCARD はゼロで staging を初期化し、padding・ページ末尾はゼロ。DONOTWAIT で未完 fence は BUSY。正常 RW は変更域（不明なら全面）を同期合成して B に採用する。転送失敗は停止後に旧 B と層を復元する。部分 map・unlock・alias revoke の残存記録は [境目の表 v4](GFX_LIB2_SHARED.md) の S-O-3、退出時に実行する既存入口は S-O-2。
DIRECT submit は全 op の src/dst を backing と byte 範囲で全 head に照合する。交差する現 binding を重複なく集め、読取り・書込み・停止する層・取得域を head 別に記録。全予約・排他・先行待ちを終え、全 head の該当 HW を停止し、読書き域、停止層の旧箱、完了後の取得域を純粋な B に戻してから最初の op を発行する。成功範囲が事前に限定できず全面取得し得る dst は範囲外の SW 層も含めて全面を戻す。途中準備失敗では準備済み head を復元して発行0。
DIRECT の発行台帳は [境目の表 v4](GFX_LIB2_SHARED.md) の S-I-6、装置の開始点は S-F-5、混在 refresh と失敗時の閉鎖は S-F-4。emit、commit 内 kick、束末 kick、依存待ち、finish 待ちを同じ故障処理へ結ぶ。成功 DRAW の dirty は共有する各 binding に面座標で通知する。
正常終了と後続の副作用前拒否は [境目の表 v4](GFX_LIB2_SHARED.md) の S-F-5 に従い prefix を確定し、正常完了した scan 書込みを head 別の取得域から候補 B に取り込む。読取り head は旧 B、完了 DRAW の通知は台帳に反映済み。全対象 head の層を再合成・再発行して同期後に B を採用し排他を解く。後続未発行なら元 rc と prefix の done/fence を返し、その更新を維持する。
発行後故障または prefix の kick/wait 故障では通常完了処理を打ち切る。遅延 store が停止したと確認するまで物理復元を始めない。全対象 head の旧 B＋層と旧 HW を復元し、不明な DRAW と共有 binding は隔離を維持する。詳細1/2 の旧確定画像で新 DRAW を bind し再描画を要求。停止／復元不能なら grant 失効、backing/AS/予約を drain まで保持。窓 COPY の復旧は [境目の表 v4](GFX_LIB2_SHARED.md) の S-C-2（末尾「確定」を含む）。

## 2.2　物理経路を使う条件と順序

- Trident の RV16 候補は RGB565 scan の可視矩形を詳細4で標本化して一度だけ量子化し、LE 2B/画素に詰める。採用には mode/timing ごとに CR86/88/8A/8C（vsync−2/+2 を含む）の実表示窓が clip と同じ半開区間、CR90=幅×2 が VRAM の16B丸め pitch と一致、8B 番地、偶数幅・寸法≤1024、scan の base/pitch と上下端・色の観測一致が必要。doublescan は対象外。製品資料と現行コードだけで実窓を確定できる mode は0件。初版の製品照会・実行は SW、確認済み mode を追加する段だけ専用面を選べる。直接 YUY2 も SW。
- sys/dev/video/trident/video.c（tri_video_stop・tri_video_put） と sys/dev/video/trident/vram.c（tri_vram_resize） の旧予約を解く resize/stop(true) を分解する。旧予約を保持したまま別ブロックを予約し upload。候補 VRAM 不足は発行前に SW を選び、必須 SW 用ページも取れなければ NOSPC、旧表示保持。旧 plane の disable と着地→旧箱を B/残る層から復元→初回は使用前の DAC 鍵・mask を binding に保存し RGB565 の DAC 比較鍵0と有効 mask を設定（sys/dev/video/trident/video.c（trident_video_reset・tri_video_stop・tri_video_set_key））→選択 front の箱だけに鍵0を書き同期→候補を表示。部分 present は重なる鍵を再出力。新表示成功・旧 scan drain 後に旧予約を解放。 RGB565 の index 50h/51h/52h/54h/55h/56h には順に 00/00/00/FF/FF/00h を書く。reset・set_key・交換・復元の全 writer を通じて装置が最後に全設定に成功した6バイトを控え、SW/OFF→RV16 の初回だけ使用前の控えを binding に保存する。A→B の交換はこの値を維持し、各変更の直前値を交換用に別途退避する。部分失敗は成功控えを更新せず直前の全6バイトを戻す。初期控えが無効なら HW を選ばない。 reset・set_key の論理鍵、深度、clip は候補に置き、6バイトと同じ成功点で採用する。復元は論理値と6バイトを一組で行い、確認不能なら控えを無効化する。次の put は無効な控えで鍵設定を省略できない。
- 最初の表示レジスタ書込みと同じ発行点で予約を「発行済み」にし、CR8E 後の DAC 失敗でも TRI_VIDEO_ON に依存せず disable する。sys/dev/video/trident/video.c（video_out・video_vblank） の vblank 待ち、同期、表示・停止の着地に絶対期限を渡す。disable の CR8E/91 書込み後に停止値を読戻し、新しい VSYNC low→high を観測し転送 idle/drain を確認する。読戻し・走査境界と fetch 退役の対応を mode ごとに確認できた場合だけ着地として扱う。OFF・SW 移行は停止確認後に binding の連続使用前の6バイトと下層を復元し、成功時だけ保存を終了する。旧予約を解放してもこの保存値は失わない。交換失敗時は直前の鍵・mask（部分 DAC 書込みなら全バイト）と旧 front・旧 plane を復元する。停止・drain を確認できなければ IO、grant 失効、旧・候補のうち参照され得る全予約を隔離し再利用を止める。 GE idle と帰線だけでは video fetch の退役を判定できない。disable 後に旧 VRAM を今後読まないと判定できる mode 固有の観測条件が実証されるまで製品 RV16 は全 mode で SW。fixture の fetch-active は試験模型の観測点とする。
- Trident はsys/dev/video/trident/cursor.c（cursor_supported） の cursor_supported を純照会と発行で共用し、予約済み・settings.sw_cursor が偽・8bpp mux 外、通常走査の INDEX8/RGB565/XRGB8888、透明または不透明で実装の二色変換が収まる画像。INDEX8 は各不透明 RGB について論理表の最近番号（同距離は小番号）と sys/dev/video/trident/cursor.c（cursor_pixel） の6bit DAC 展開からの最近番号が一致する時だけ HW。565 は共通量子化のビット列、XRGB は RGB24 の一致を照合。交差があれば負側 origin≤255・正側 position≤4095、他は SW。
- GF は enabled・DPMS ON・非 blank、通常走査の XRGB8888、32/64正方形・予約照合済み・位置は各軸 −32768..32767、透明または不透明 RGB 一致だけ HW。doublescan と他形式は SW。blank/電源断は要求を残して物理 hide、managed binding では sys/dev/video/geforce/display/dpms.c（gf4_dpms_set・gf4_blank_set）、sys/dev/video/geforce/display/transaction.c（tx_cursor）、sys/hal/gfx/v2/modeset.c（gfx2_mode_set）、sys/dev/video/geforce/display/cursor.c（gf4_cursor_image） の低層自動 show を抑え、電源・blank・mode・復元状態の確定後に共通口から一度だけ現 mode・色・位置で再判定し、適合した層だけ再発行。managed image は hide→画像転送→番地設定まで enable=0 を維持。共通口が位置を確定してから、現在の可視要求に従い最終 show を一度だけ行う。
- 優先順位を証明していない二つの HW plane が重なる時、または SW cursor が HW 動画の上に来る時は、動画を先に SW に移す。HW cursor が SW 動画の上に乗る場合はそのまま可。離れたら条件を再判定する。全画面外は HW を hide して負座標の切詰めによる偽画素を防ぐ。
- 遷移は全入力検証・新 snapshot/帯/参照確保→先行 fence 完了→旧 HW を上から停止→旧・新範囲を候補状態で下から再出力→新 HW image/位置/show→同期完了→状態交換・旧参照解放。副作用前の経路不適合だけ SW に選び直す。途中 IO は失敗した HW 操作を再送せず、旧 snapshot/位置/可視性/B を用いて旧表示を復元。復元不能は grant 失効・装置隔離、drain まで使用中の資源を保持。新規割当失敗は NOSPC で旧表示を維持する。 共通の時計は sys_time_now(&lo,&hi)（sys/kern/time/ktime.c（sys_time_now））。rc=0 の時だけ ((u64)hi<<32)|lo を単調 µs として使う。次項の専有4面の3入口を除く最外同期入口で t と予算 B を一度採る。GF の flip は B=min((u64)deadline_ms×1000, 0x7fffffff) µs として入口で半周期未満に制限し、他の flip は詳細2の有効 timeout、mode・通常 present・SET/OFF・cursor 三口・色交換は display/modeset と同じ 1000000 µs、DIRECT submit は GFX2_SUBMIT_DL、lock/unlock は GFX2_LOCK_DL_US、revoke/drain は GFX2_RELEASE_DL。親復帰・複数 head・内部呼出しには入口の limits を渡す。t と B から issue=t+B/4、work=t+B/2、end=t+B を一度だけ作る。prepare/upload・初回発行は issue、着地観測・色適用・front 行転送・再表示は work、失敗停止・復元は end。各 phase の callback、同期・DMA 待ち、CPU 行ループにも同じ絶対期限か残時間を渡す。後段の再発行もその phase 内で終える。再 poll で延長しない。期限内復元済みの時間超過は TIMEOUT、故障/復元不能は IO。 now と期限は同じ u64 µs、now>=limit でその phase の新規作業を止める。相対待ちを取る既存口には now<limit の時だけ limit−now を渡す。通常停止も work まで、復元だけが残り end−now を使用する。
- 専有4面の mode_set・present_draw・窓経由 copy_window は詳細1 §2.1 の入口で作った land_us=t+100000、end_us=t+200000 をそのまま渡す（layer_limits の issue=work=land_us、end=end_us）。窓の flush/unlock・COPY から present まで取り直さない。全面転送は各行前後と DP 前・次帰線で検査。部分 store は各成功単位の着手前に検査し、途中で land 到達ならその単位だけ WP 復元と saved 採用まで完走、次の単位は発行せず IO。全面 DP 前の期限切れは旧状態で TIMEOUT。DP 後の期限切れは旧表示復元・再公開で TIMEOUT、復元不能は IO。復元・再公開は §2.1 と詳細1 に従う。
- GF は callback 入口で共通時計から正の残量 limit−now（µs）を取り、gf_v2_deadline(ch,残量,&dl)（sys/dev/video/geforce/gf_v2_life.c（gf_v2_deadline））で装置時計 u32 の期限に一度換算し、同じ dl を cursor の符号付き差の判定（sys/dev/video/geforce/display/cursor.c（cursor_deadline））まで渡す。共通／装置時計の読出失敗は IO。副作用前なら新規発行0で候補のみ回収。発行後は通常作業を止め、元の end の残量を読める場合だけ停止・復元。停止／着地を確認できなければ受付を閉じ、使用中の backing・AS・予約・module pin を drain まで保持する。
- 親子切替では子を空の層から始める。親復帰時は mode・確定画素・色を戻し、新 binding の clip で親の層を再表示してから grant を公開する。明示 mode 変更でも現層を新 head に clip し、失敗なら旧 binding・層を復元する。
親休止時の overlay_state・cursor と B は親 session が保管し、新 binding が借りて再表示に成功した時だけ移管する。退出・休止組の照合は [境目の表 v4](GFX_LIB2_SHARED.md) の S-O-1〜S-O-4。

## 3　大きさの見積もり

共通核の合成・保持・検査 +3〜5 KiB、装置ごとの接続 +0.3〜1.2 KiB、SDK +0.4〜0.8 KiB が目安。動画標本化本体は詳細4に計上。head ごとに画像を設定した時だけ cursor 最大16 KiB、動画は詳細4の各 rowBytes×rows の和（640×480 YUY2 は600 KiB）。交換中は新旧二組、行作業は表示幅×（転送画素幅+4）程度。RV16 使用時は可視箱×2B と VRAM の行境界分を追加。B は詳細1・2の既存確定画像を共用し、最終出力と独立しない binding は bind 前に pitch×高さを予約。of_fb はさらに saved を全画面分持つ。present は交差の候補帯を持ち、旧 B が読めるので巻戻しコピーは0。MINIMAL の弱 stub は保持状態を割り当てない。両通常像、FD 空き≥64 KiB、vmkernel.lz4≤508 KiB、kdebug image/mem 各≤256 KiB は実装時の像で検査する。
画像・候補帯は sys/hal/gfx/v2/sysmem.c（gfx2_sysmem_alloc・gfx2_sysmem_free） と同じ owner 指定の連続ページ割当/解放を使い、192 KiB の kmalloc 枠に載せない。binding が B・saved・帯、overlay_state が snapshot、遷移中は候補が自身のページを所有。行末・pitch×rows・plane 合計・ページ切上げを u64 で求め、u32 bytes、int ページ数、アリーナに収まることを確認。形の桁外れは INVAL、確保不能は NOSPC。取得した(owner,pfn,n)を逆順に返し、旧組は成功交換後または停止確認後に回収する。

## 4　ファイル別の変更と段分け

各行の主機能を半日〜1日の単位に分ける。新 C は作成段で build/sources/ownership.mk と当該ソース集合に登録。共通核は build/sources/common.mk、装置は組込と module（build/trident-module.mk、build/geforce-module.mk）、SDK は build/libs.mk、両 CPU の最終リンク・SDK 配布に同時反映。 最初の実装段は §5 の先行表の host fixture と変異だけとし、続いて 5a〜5f で実入口に結線して再走する。

|段・依存|ファイル（新設は＋、概算行）と責任|
|---|---|
|5a、段0/L0・詳細4 wire 後|sdk/include/os32/os32_gfx2_draw.h と Rust の同型宣言 +25ずつ、userland/lib/gfx/v2/＋layers.c 45（GX wrapper）。拡張 dispatcher の4/5分岐 +10。|
|5a、[境目の表 v4](GFX_LIB2_SHARED.md) の S-Q-1、S-Q-2 と詳細4 4a に依存|build/ppc-user.mk（PPC_USER_LIBS・PPC_USER_APPS） で4a が用意する PPC archive に5a が layers.o を追加。利用側 object 後のリンクは4e、PC-98 の静的/共有/resident と PowerMac の静的な GX 結線は詳細8 L0、x86/PPC とも同じ wrapper シンボルを検査。|
|5b、詳細1・2 bind 後|V/＋layer_head.c 100（head 状態、停止、復帰）、＋layer_present.c 135（区間合成と巻戻し）、＋layer_private.h 40（内部境界）。各提供者の bind/present に base_row/front_row を結ぶ薄い接続各20–45行。同段の bind teardown で解除。 [境目の表 v4](GFX_LIB2_SHARED.md) の S-R-5 を Cirrus・Trident・GF の実 loader に結び、build/{cirrus,trident,geforce}-module.mk の各 *_DEF_SOURCES に共通候補・layer 表の ABI ヘッダを追加。3部品に試験表を渡す。|
|5b DIRECT|V/lock.c、submit.c、fence.c、owner_release.c と layer_present.c に現 scan 判定・staging・完了待ち・復元を接続。GF の bind/flip に兄弟の現/保留 backing 照合を追加。 退出は [境目の表 v4](GFX_LIB2_SHARED.md) の S-O-2、S-O-3 を詳細8の実入口で検査。|
|5c、5b・詳細4後|V/＋overlay.c 125（SET/OFF・snapshot・参照）、詳細4の planner の入力照会部分を共用、既存の video_hold/snapshot/sampler と LOST・owner drain へ layer を接続。登録は [境目の表 v4](GFX_LIB2_SHARED.md) の S-R-3。 この段の能力試験は公開 SW と enabled head の集約まで。|
|5d、5b後、5cと並列可|V/＋cursor_layer.c 100（画像・位置・可視性）、＋cursor_blend.c 40（整数 over）。V/display.c の3口を委譲、caps の提供寸法を更新し、O/of_fb_v2.c の通常 ARGB8888 S 割当・PUT を同段で接続。|
|5e、5c/d 後|T/＋layer_video.c 85（RV16 と front 鍵）、T/video.c の鍵出力を分離約20行。T/＋layer_cursor.c 40 と G/＋layer_cursor.c 45（実面適合）。装置表を実装し 5b の loader に登録。 停止口登録後の製品 OFF と試験 RV16 の能力・実面 how をここで照合。|
|5f、5e・詳細2/8後|色交換、mode/flip、owner 復帰、of_fb OSRI の最終出力を5bへ接続各15–30行。tests/support/fixtures/gfx2/ の合成・装置 fixture と tests/gfx/ の起動口を各機能の作成段に追加、tests/registry.toml に basis・入力・変異を登録する。|
|5f ゲスト、K0/詳細8の grant・GX と5aの wrapper 追加後|userland/diag/gxlayer.c（新設）を両 CPU 共通の試験本体にし、PC-98 の programs と PPC_USER_APPS に同じ gxlayer を登録、両起動像へ収録し shell から起動する。|

## 5　順序 + host の fixture の試験

最初の段では次の入力・観測と対応する変異を host に置く。既存入口を使い、新設部分は fixture の試験表で呼出し順を表す。ABI の増分ビルドと実 loader への投入は 5b 結線時に行う。製品経路での合格は結線段に実入口から同じ列を再走して判定する。

|結線段・順序|観測|落とす変異|
|---|---|---|
|5b　GF の同じ refresh で疎な DRAW の f1 が完了し、別 scan の f2 が故障。|故障応答の完了位置は f1。f1 の実区間通知→未完宛先閉鎖→f2 記録→LOST。通知時に二つの区間だけ dirty、穴は旧値、scan は確定不可。|完了採用を飛ばす／f1 も閉鎖。|
|5b　同じ先頭 op の emit で時計読出し直後と最初の設定書込み直後に同じ IO を注入。|前者の (done,fence) は (0,0)、後者は (0,失敗 f)。台帳の対象は [境目の表 v4](GFX_LIB2_SHARED.md) の S-I-6 の slot で照合する。|emit 呼出し時に started を立てる／戻り時だけ記録。|
|5b・詳細8　別 AS の PD 上で実 park STOP→CPL0 親への復帰→再 drain。通常 finish も対照とする。|[境目の表 v4](GFX_LIB2_SHARED.md) の S-O-2 の既存入口で CR3 を観測。別 PD で解除0、master PD で残ページ解除・最終 AS 解放各1、再 drain は各0。|STOP 中に unmap／slot 返却時に AS を解放。|
|5b　実 rebind の revoke で解除失敗→旧 sid の通常操作→別人・本人の unlock。正しい文脈で解除が再失敗する列も置く。|旧 sid の通常操作拒否、新 alias の公開0。本人だけ解除専用口に到達し失効分の転送0。再失敗後の sweep でも解放・再利用・再結線0。|失敗を無視して rebind／通常 lookup を先行／失敗後に staging を返す。|
|5e　Trident reset の DAC 書込み途中で IO→復元→次の put で別の鍵を塗る。復元の書込みも失敗させる。|復元成功時は旧論理鍵・深度・clip・全6バイト。次の鍵設定と front の塗り値が一致。復元確認不能時は控え無効、旧値一致による設定省略0。|reset 冒頭で論理鍵を採用／復元失敗でも控えを有効化。|
|5f　GF の長い flip（deadline_ms=U32_MAX）で発行直後に復元へ移る。別列で装置時計を wrap 直前から進める。|復元の残量は正で半周期未満。通常 wrap を越えても元 end までは即満了せず、end で満了する。|ms を u32 で乗算／上限 U32_MAX µs／復元で期限再生成。|
|5b　ABI ヘッダだけを変更して3部品を増分ビルドし、各実 loader に試験表を渡す。|各 ABI 生成規則が再実行され、3 loader が更新後の候補を判定する。Cirrus の NULL 表も対照にする。|いずれかの *_DEF_SOURCES からヘッダを外す。|

### 結線段の回帰試験


fixture は B/DRAW/front を別配列とし、HW plane 模型は鍵・座標・enable から物理出力を組み立てる。期待値の作成に製品の sampler/compositor を呼ばない。正常経路は raw/SDK/WM の実入口を通す。
4面、PEGC、Cirrus、Trident、GF、of_fb の各実 bind→native present→装置の出力関数をリンクし、fixture が置く fake は物理メモリ・レジスタ・時刻・失敗注入点。各提供者について対応する表行を実行し、その出力関数で変更区間を1画素ずらす変異を個別に落とす。兄弟 head は実際の複数 head 提供者で実行。

|段・順序／入力|合格の観測|落とす変異|
|---|---|---|
|5c 実動　全15組を caps→check→SET→OFF。無効末尾 plane、別 owner、古い gen、check=1も通す。|能力4欄・実面 how が検出と一致。拒否と照会は出力、参照数、転送・fence 件数不変。|NV44A の textured を保持型 hw に加える／末尾 plane 検査を飛ばす。|
|5c　enabled 0件→片 head のみ→SW 仮登録→SW 登録完了。SET 15組と OFF を照会。|hw は検出値を保持。now/exact は公開・適合する head の OR。適合 SW のみなら 0/1/1、未公開なら 0/0/0。|無効 head を OR／仮登録を公開済みと数える。|
|5a　両 CPU の C/Rust offset、所有・借用 GX と raw/WM で check=0/1、正長・8B・末尾不足を実 dispatcher に渡す。|戻り値とコピー回数は [境目の表 v4](GFX_LIB2_SHARED.md) の S-L-4、S-L-5、S-I-5。queue と dispatch 件数は S-Q-1、S-Q-2。5c は同じ payload で実行する。|header 再読／誤長で残部取得／照会で flush／同期失敗後に dispatch。|
|5c/d　有効世代で CPU begin または先行 fence 失敗、古い grant/gen と同時に fault。|前者 IO・新規発行と SW 再送0、後者 STALE。raw cursor も同結果。|wait の STALE をそのまま公開／IO で SW 再送。|
|5c/d　GX で 元登録の失敗 f と登録差替えの両方、raw/WM で未対応実面＋先行失敗。raw cursor に grant 未取得・記録済み失効・他 owner 画像・locked・本人 LOST。|GX は [境目の表 v4](GFX_LIB2_SHARED.md) の S-Q-2 で判定、raw/WM 実行 IO・発行0、照会は既知故障だけ IO。cursor は順に BUSY/STALE/BUSY/BUSY/IO。|GX が wait rc を直返し／先に NOSYS／grant 未取得を STALE／他 owner を INVAL。|
|5c　奇数の crop と負原点、5形式×3filter を SET。負原点・非既定 filter の SET 後に部分 present・色交換・親復帰を行い、元 src/target の位相を独立計算と比較。元 plane を書換え、同 sid 再 SET、OFF。|端の U/V 位相が詳細4の既知標本と一致。書換え後は旧画素、SET 後に新画素。free は保持中 BUSY、OFF 後成功。|clip 後を原点にする／復帰時 filter を nearest に固定／snapshot を live plane に置換。|
|5b　raw shadow/CLIENT と DRAW に別番兵。同じ x の前行成功→次行 span の途中 IO、離れた交差と穴も置く。raw・present_draw を個別実行。|入口ごとの元だけ現れ対応 dirty だけ更新。前行は新 B/front、失敗 span は旧 B/front、穴は不変。DRAW 再試行は残りのみ。|raw に DRAW を使う／前行も巻戻す／失敗 span を clean／離れた span 間の穴まで転送。|
|詳細8結線後　op 4 と82の窓 COPY に範囲不明 IO を入れ、隔離後の描き直しを記録。|旧 DRAW への present・再 COPY は0。issued・damage と新 grant の呼出し列を [境目の表 v4](GFX_LIB2_SHARED.md) の S-C-2 末尾「確定」と照合する。|82 を再送／4 の issued を取り消す。|
|詳細8結線後　実 COMMIT で離れた可視交差 A/B/C。交差 A 成功、交差 B の一行成功後に次行 IO、交差 C 未処理。穴に番兵を置き再要求。|issued から消えるのは A だけ。失敗交差の成功行だけ確定下絵と front に採用、失敗行・穴・C は旧値。再 COPY は B 全体と C、A は0、交差間の穴への転送0。|B の成功行を issued から消す／A を再 COPY／穴を外接で転送。|
|5b　4面 raw DISPLAY、旧 CLIENT、DRAW の部分 store と動画・cursor 表示中の全面 DP 成功と DP 前後の帰線失敗。|DISPLAY は0・出力0、旧 CLIENT と DRAW は固有番兵と端 bit を保存。DP 前は旧 sid、成功した裏 bank は新 B＋両層、saved は新 B のみ。DP 後失敗は旧 B＋両層・DAC・帰線完了後に新 sid/grant、復元不能は隔離。|raw DISPLAY で DRAW を出す／裏 bank に素 DRAW／saved に層を書込／復元の層出力前に grant 公開。|
|5b／詳細8結線後　専有 mode・present・窓 COPY の入口から時計を進め、部分 store 着手前・端 bit 更新中・次区間前、全面転送行境界・DP 直前／直後で land 到達。|同じ100/200 ms。未着手区間の WP/front/saved 不変、着手済みは WP 復元・saved・端 bit 一致。DP 前は旧 sid・TIMEOUT、DP 後は end までに旧組を復元して TIMEOUT、復元不能は grant 閉鎖・保持・IO。|窓で期限を更新／部分 store 中断／DP 後に復元予算延長。|
|5b　GF の2 head に同じ DRAW と別 scan。片方ずつ present。兄弟の現在・保留 scan と重なる通常 sid へ bind/flip。|片方の clean 後も兄弟は旧 B/front・dirty、二度目で更新。重複は BUSY・物理発行0。|dirty 一組を共用／保留 scan の比較を省く。|
|5b　DIRECT の R map 失敗、RW unlock 途中 IO、通常 sid と alias への遅延 fence、範囲不明 IO。|R は旧 B の番号、失敗時の表示・保持・排他は §2.1。遅延完了前は B 不変、戻り時は新 B と層。不明 IO で隔離・再送0。|staging を合成 front から読む／fence 待ち飛ばし。|
|5b　現 scan の通常 sid/alias で部分 map rollback、R/RW の unmap に失敗→明示 unlock・revoke・owner drain の各入口で再失敗→成功。|残存 PTE がある間 未成立でも再解除到達、AS・VA・stage・sid・排他保持、転送0。解除後、成立済みで有効な RW unlock のみ転送1。|LOCKED のみ再解除／drain の再失敗で記録を消去／失敗した map を RW 確定。|
|詳細8 結線後　§5 先行表の park STOP と rebind を実退出・実 alias で再走。|[境目の表 v4](GFX_LIB2_SHARED.md) の S-O-2、S-O-3 の入口で各回数一致。|残存中に AS を free／旧 sid で通常操作を許す。|
|5b　旧 fence 非0で予約・先行待ち拒否／先頭設定書込み後 IO／SW のみ。scan と別 DRAW 複数への束に遅延 DMA と未知範囲 IO。|順に (0,0)/(0,失敗f)/(受理数,0)。部分失敗は prefix と当該 f。後発 store 可能中は復元0、停止後に旧表示、全疑義 DRAW は再 bind まで確定不可。|旧 issued を返す／失敗先だけ隔離／遅延 store 前に復元。|
|5b　先頭 emit・commit 内 kick・束末 kick・依存待ちと finish 待ち（各 refresh 前後・backend fence_wait・failed f 検出） に別々に故障を注入。LOST 通知入口で未完宛先と参照を観測。|通知時点で未完 dst 全件の確定・再送不可、src/dst・AS pin 有効。対応する done/失敗 f。|発行記録を run_one 後へ移す／各故障点で閉鎖前に LOST を通知。|
|5b　同じ scan 番兵に先頭書込み、次が副作用前 NOSYS／次の emit 中 IO。|前者は新 B＋層、NOSYS・done=1・先頭 f、再送0。後者は停止まで復元0、その後旧 B＋層、IO・done=1・失敗 f。|未発行拒否で旧 B に戻す／故障を prefix 成功として採用。|
|5b　同束で同期 DRAW（疎な2区間）完了→別 backing の scan emit IO。別例は後続の不明書込みを同 DRAW に向ける。|通知入口で完了 DRAW の2区間だけ全共有 binding に dirty、穴不変。別 backing の例は scan のみ閉鎖、同 backing の例は DRAW の確定不可。|dirty 通知を finish 成功時まで遅延／全 backing を閉鎖。|
|5b　GF の別々の front に異なる層を置き head 0 scan→head 1 scan COPY。dst の操作域外に半透明 cursor、成功範囲不明を注入。|src の層を含まない番号を dst B に採用。両 head の層が再表示され、hide すると域外番兵が元に戻る。|dst だけ準備／全面取得前に操作域しか B に戻さない。|
|5c　表示中の構成 plane に部分 upload 故障を注入。|該当 overlay だけ消え、同じ head の cursor と B が残る。drain 後に旧参照数が戻り、LOST 面で再 SET できない。|LOST 通知で参照を先に外す。|
|5c/f　同 sid を再 SET、2 head で共有→片方 OFF→親を休止→復帰失敗→owner drain。|free は最後の hold 解除まで BUSY・状態不変、復帰失敗でも保管組の hold は有効。停止未確認なら隔離。|scan_ref を流用して CLOSING／親休止で hold を外す。|
|5d　1×64、64×1、半透明、65幅、不正 PM、負座標・i32 両端→画像交換→hide/show。|既知下色の PM over、透明の同色別番号、端 clip と復帰を確認。拒否後に旧画像・位置を保持。|alpha=0 を再量子化／端点を32bit加算。|
|5d　両 CPU の caps→通常 ARGB8888 S create→PUT→image→free→move。|同じ PM 画素・free 成功・移動先でも画像が有効。全6提供者の実出力で端と透明番号を照合。|of_fb の S を INDEX8 限定／画像を sid に借用。|
|5e　Trident で二色→第三色→二色、GF で32正方形→半透明→64正方形。|HW→SW→HW に残像・二重像なし。非対応座標・mode は MMIO 前に SW。|旧 HW の hide を省く／第三色も HW に送る。|
|5e　実 T/G ドライバの DAC/VRAM/MMIO fake。論理表と6bit DAC 最近番号が異なる近接色、blank/DPMS→色変更→復帰、doublescan。|番号不一致は SW。電源復帰は現要求で一度だけ表示、hide 要求なら残像なし。|DAC 照合を省く／旧 visible で自動 show。|
|5e/f　Trident の sw_cursor=1、GF の mode 成功・transaction 復元時に旧 visible と新要求を違える。|前者 SW・cursor MMIO 0、後者は画像転送直後・番地設定直後から位置確定まで enable=0、確定前 show 0、確定後は新要求が visible/HW の時だけ1。|SW 指定を除去／image ロードで旧 visible の自動 show／mode・復元で低層 show。|
|5e　実 T/video の fake で未確認 mode、幅×2≠16B丸め、doublescan、上下端に鍵色0。試験専用の実窓一致条件で RV16 を表示し、同位置 present→移動→SW cursor 重なり→OFF。|製品の未確認条件は MMIO 発行0・SW。試験条件では CR90、VRAM の行頭・量子化、実窓の上下番兵、鍵 sync→enable、OFF 後の B が一致。fake の合格は製品 mode 有効化の根拠に数えない。|pitch 丸めを無視／上下補正を無視／鍵を DRAW に書く。|
|5e　広い動画を狭い cursor が横切り、離れる。DIRECT は同じ HW 動画の一部だけ読む。|HW→SW→HW と DIRECT の各完了時に、交差外も含む箱全体の画素・鍵・plane enable が一致。|cursor 箱だけ再描画／DIRECT 後に停止 plane を再発行しない。|
|5e　旧 plane 動作中の候補 VRAM 不足、CR8E 成功直後の DAC IO、停止時 VSYNC 固着。|不足時は旧予約を保持して SW 準備。IO 時は候補を停止確認まで保持、固着では期限内 IO・隔離、対象ブロックを再割当不能。|ON フラグだけで停止判定／disable 発行だけで free／無期限待ち。|
|5e　旧 DAC 6バイトに非既定値、各バイトで IO。disable 読戻し・GE idle・帰線成立後も fetch-active を保持。|00/00/00/FF/FF/00h→front 鍵→sync→enable、復元可能時は全6バイトの旧 DAC・front・plane。停止着地不能時は期限内 IO・予約保持。|DAC 鍵を省く／GE idle＋帰線のみで free。|
|5e　非既定 DAC→RV16 A→B 成功・A 解放→OFF。別走で B の6バイト各途中失敗→A 復元→OFF。|B 成功後も OFF で使用前6バイト。B 失敗直後は A の鍵・front・plane、その後の OFF で使用前6バイト。|OFF で交換直前値を使う／A 解放で使用前値を捨てる。|
|5e　Trident 停止口登録後、製品 mode 0件／試験 RV16 適合 mode 1件で OFF を照会し実行。|OFF の hw/now_hw/now_sw/exact は 1/0/1/1 と 1/1/1/1。未設定／SW／RV16 表示中の OFF の how は SW/SW/HW。|製品 mode 0件でも now_hw=1／表示中の実経路を無視。|
|5b　実 Trident start(r,…)＋shim（v2_mod 空）と GF start の正常候補、別 module の表・範囲をまたぐ size・別 module の callback・activate 失敗・解除時の stop IO。|正常時は loader の r を pin し候補を一括公開。拒否後の動画照会と登録世代は [境目の表 v4](GFX_LIB2_SHARED.md) の S-R-5、停止失敗で受付閉鎖・ctx と module pin 保持。|別像の text を許可／停止前 unload。|
|5b　別登録への差替えを最初の検証で拒否し、動画照会と module pin を観測。その後正常候補で差替え、旧 GX の保存 f を待つ。|拒否判定時には照会が閉じ、旧 layers の pin 解放は停止・drain・unbind 後。正常差替えと旧 f の戻りは [境目の表 v4](GFX_LIB2_SHARED.md) の S-R-5、S-Q-2 の末尾「確定」。|拒否後に旧動画表を再公開／ag を据え置く／unbind 前に pin を外す。|
|5b　再生成した3部品を各 loader に渡し、layers 末端より1 byte 短い size を各々試す。正常対照は Cirrus の size 全長・layers=NULL。|短い候補は欄を読む前に拒否、拒否後の照会は [境目の表 v4](GFX_LIB2_SHARED.md) の S-R-5。正常 Cirrus は登録成功、共通 SW で部分 present の画素一致、HW layer 呼出0。|旧 display 末端で size 合格／NULL 表を登録拒否。|
|5f　色交換→一方の head で失敗→再試行、of_fb の OSRI 表示中に move・非整列部分 present（隣接 shadow に未確定番兵）→解除→OFF/hide。|旧色/旧層を全 head に復元。成功後は新色、of_fb の保護行不変、解除直後は saved の最新合成、隣接 lane に番兵なし、最後に B を復元。|旧色で cursor を量子化／解除で shadow を読む／saved と B を共用。|
|5f　flip 予約失敗・着地後失敗、途中の front 行失敗、停止不能、部分 present→動画と cursor 移動→親→子 STOP→親。|復元時は旧 B/dirty と旧画像、復元不能は IO と grant 失効、drain 前 free なし。子に親の層なし、親 grant 公開前に再表示済み。|途中失敗を SW 再送／停止前 free／子に旧画像を継承。|
|5f　通常 OFF の停止固着・巻戻し成功／不能を含め、fake 単調時計で prepare と候補 front 転送に予算を消費させ、work 到達で失敗、復元にも時間を課す。|issue 後に初回発行0、work 後は巻戻しだけ、end までに旧表示で TIMEOUT または IO・隔離。|通常 OFF に無期限 stop／work 後も通常作業／RESTORE で期限を取り直す。|
|5f　fake の共通 u64 と GF 装置 u32 を別原点（装置側は wrap 直前）に置く。共通入口・GF 換算・発行後の各読出失敗、復元時も失敗する例。|成功時は同じ残 µs で終了。発行前 IO・物理発行0、発行後は元 end 内で停止確認・復元、確認不能は IO・grant 閉鎖、pin 保持。|共通絶対時刻を u32 に切詰め／時計エラーを残量0の成功とする。|
|5f　PC-98 と PowerMac のゲストで共通列 SET→部分 present→move→hide→OFF→leave。|同じ戻り値・論理色、kdebug の可視面採取または画面採取で物理画素と CUI 復帰を確認。|present を全画面に置換（host でも検出）。|

## 6　既存検査と固定

|段|既存の入力・固定と追従|
|---|---|
|5a|gfx2_abi、gfx2_caps_size、gfx2_module_abi/text。既存 slot・caps サイズ、段0 native 表32B と WM 表の offset を保存。[境目の表 v4](GFX_LIB2_SHARED.md) の S-L-4、S-L-5 の長さ と C/Rust offset は新 fixture。|
|5b/d|tests/registry.toml の display.c を組む gfx2_present_retry、gfx2_scan_release、gfx2_register_twice、gfx2_quiesce、gfx2_modeset_failure、gfx2_rebind など。tests/support/gfx2_host.py（BACKING_SOURCES） の source 群にも新しい委譲先を同段でリンク。retry の bounds/failed/partial、scan/flip の復元・dirty 固定は新確定器を通す。|
|5b DIRECT|gfx2_submit_scan（V/submit.c・fence.c）、gfx2_cpu_end、gfx2_sync_lock、gfx2_map_rollback、gfx2_staging_failure/release、gfx2_paging_map（V/lock.c 等）。各 spec の source/input に委譲先を加え、既存 scan 保持・CPU end・map 巻戻しの変異を新 hook に追従。§5 の待ち飛ばし・front 読取り変異も登録する。|
|5c|gfx2_alloc_rollback、gfx2_alias_owner/update、gfx2_surface_state、gfx2_detach_failure、gfx2_owner_release、gfx2_free_order、gfx2_gart_visible、gfx2_backing_submit。free/drain の fixture に保持中の plane を足し、旧 owner の拒否条件を保存。|
|5e/f|trident_sync、gfx2_sync_publish、gfx2_shim、gfx2_gf_flip/home/palette/scan、gfx2_lost と module_text。装置 fake と module fixture に登録口を結び、既存の転送先・同期待ち・palette・隔離の変異を維持。OSRI と kdebug_display は最終画素の出所を確認。|
|各実装段|基点の spec/sources と tests/gfx の host 起動入力を変更ファイルで再抽出、変更・新規検査は --mutate。src_owner/build_sources/include_layers/link_layers、共通核は ppc_common_compile、対象両機種 make all を最後の変更後に完走。設計 r6 の受入は票の照合まで、装置の物理色・表示順は実装段の観測事項。|

## 既存の直し (台帳の候補)

- G/gf_v2_fence.c の poll 故障で内部の完了位置が出力されず、V/fence.c の refresh も故障時に完了を採用しない。[境目の表 v4](GFX_LIB2_SHARED.md) の S-F-4 を両側に適用する。
- V/fence.c の wait は既知失敗の判定前に refresh し、新 failed_upto を検出した refresh は成功を返す。[境目の表 v4](GFX_LIB2_SHARED.md) の S-F-1、S-F-2 に揃える。
- T/video.c の reset は DAC 成功前に論理鍵と深度を書き換える。§2.2 の採用点に揃え、次の put が誤った鍵で塗る経路を閉じる。
- V/v1_bridge.c の alias 更新は revoke の失敗を捨てる。[境目の表 v4](GFX_LIB2_SHARED.md) の S-O-3 に従って旧役割を非公開にし、残存 map がある間の再結線を止める。

## 段 0 への問い

0件。

## SHARED への問い

0件。

## 確定時の PM の反映 (sol の CHECK.r6 より)
- P2・§5（S-F-5）・fixture の行の追加。GF で先行 op に非零 f があり、次 op の最初の packet 前の先行 kick／GET 待ちが IO → 次 op の予約を破棄し、done と返却 f は prefix の値、次 op の面への f 登録0（S-F-5）。変異は次 op の予約 f を登録・返却。

**ユーザーの選択の反映 (2026-12-05)**　初期は保持表示・カーソルの拡張を予約し NOSYS とする。以下の5a〜5fは詳細4の再開後。装置別の実体は module に置く。
