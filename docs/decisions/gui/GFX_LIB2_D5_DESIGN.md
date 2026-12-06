# gfx-lib2 詳細5　第6稿　保持型動画表示とカーソル

> 出所: gfx-lib2 の d5/DESIGN.final.md（2026-12-05、fable reviewer 全体承認、P1 0件）。
> 状態: **現行 (2026-12-06)** — 2026-12-05 の版が確定 (fixture 先行) (境目の表 SHARED v4 に合わせた r6、sol の確かめ CHECK.r6、PM が末尾の行を反映)。 2026-12-06 にユーザー指示でシングルタスクの棚卸しをして本文を書き換えた（末尾の節）。承認と確定は 2026-12-05 の版に対する物。この版は sol のレビュー r1〜r4（要修正）の直しと 2026-12-06 のユーザー決定 3 件を反映した所で、確定は再レビューの後。

基点 main 3e9748338。[段0](GFX_LIB2_DESIGN.md) の A/B/C を用いる。

## r5→r6 の変更

- P1-1・2　DIRECT の発行・完了は [境目の表 v4](GFX_LIB2_SHARED.md) の S-I-6、S-F-4、S-F-5 に統一し、GF の二つの故障列を先行試験にした。
- P1-3・4　退出と旧 alias は [境目の表 v4](GFX_LIB2_SHARED.md) の S-O-2、S-O-3 を引き、実 park STOP と rebind の観測を分けた。
- P2-1　Trident の論理鍵・深度・clip と DAC の採用点を揃えた。
- P2-2　GF の flip の期限は詳細2 §2.5 の既存の期限のまま使う。
- P2-3　3 loader と ABI 再生成の依存は 5b、装置表の実装・登録は 5e に置いた。
- 共有契約は [境目の表 v4](GFX_LIB2_SHARED.md) の該当行を用いる。製品コードに先立ち §5 の先行 fixture と変異を作る。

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

SET の plane 検証・待ち・snapshot は [境目の表 v4](GFX_LIB2_SHARED.md) の S-I-1〜S-I-4。overlay_state は snapshot（video_read_view）を 1 つ所有する。snapshot は全行の写しなので、SET の後は元の面に何も保持しない（詳細4）。面が LOST になるのは既存の gfx2_adapter_lost（sys/hal/gfx/v2/fence.c）の中だけで、その時は adapter も LOST になる。LOST の adapter の組は snapshot を drop するだけにし、再表示はしない。owner の終了の結線と組の走査は [境目の表 v4](GFX_LIB2_SHARED.md) の S-I-7、S-O-1。

カーソルは 1..64 × 1..64 の任意矩形、ARGB8888 PM（LE の B,G,R,A、各色≤A）、原点が hotspot (0,0)。装置の物理上限と独立にこの範囲を両 CPU で提供し、sdk/include/os32/os32_gfx2.h（GFX2_Caps） の提供可能寸法・形式を更新。本人の通常面を同期読出しできることを確認し、最後の有効バイトまでを検査して行ごとに複製。画像は呼出し成功後 free 可。image は位置と可視要求を保持。初期は (0,0)、画像なし・非表示。move は全 i32 を受理、show(1) の画像なしは INVAL、show(0) は冪等。画面外では要求を保持して物理表示を消し、戻れば再表示する。
5d は sys/dev/video/of_fb/of_fb_v2.c（shim_caps） の通常 S 割当条件を ARGB8888 に広げ、sys/hal/gfx/v2/surface.c（gfx2_surf_new） の形式・pitch/bytes と S の CPU PUT/読取りを通す。scan/mode の適合条件は各提供者で判定。

slot 360 の番号・公開段・集計は [境目の表 v4](GFX_LIB2_SHARED.md) の S-R-2、S-R-3。既存80B命令の slot 361 に overlay の payload を渡さない。
head 無指定の各欄は独立に集約する。hw は adapter の検出・形式の根拠、now_hw/now_sw は enabled head に登録済みの該当経路の OR、exact は同一 head に厳密な経路が一つ以上あるかの OR。OFF の HW 経路は停止・着地確認が実装され対象 mode で物理 plane が利用可能な時だけ数える。
以下の固定値は対象 mode の enabled head に SW 登録済みの場合。各 head の経路は登録・現在 mode 適合の両方を要する。enabled 0件または全経路が未登録か不適合なら hw は検出値のまま、残り3欄は0。片 head のみ有効ならその head の値だけを OR。対象 head が無効なら実面照会・実行は head 検証で INVAL、有効だが適合口なしなら OFF も NOSUPPORT。
|検出と実行経路|能力値と境界|
|---|---|
|4面、PEGC、Cirrus、of_fb、10de:0221|保持型 SET/OFF は 0/0/1/1。物理動画面の検出なし。カーソルは GF の適合画像に HW、ほかは SW。物理コネクタ・TV の検出は詳細2の値を維持。|
|9682、YUY2・nearest|active 9682 の識別と T/video.c の YUY2 専用面選択が hw=1 の根拠。SW 登録後 1/0/1/1。直接 YUY2 は初版全 mode で now_hw=0。実面 how=SW、実行は snapshot を整数変換する。|
|9682、他の14組・RV16 前処理|SW 登録後 0/0/1/1。CPU で RV16 に変換して専用面へ送れる場合も SET の how=SW。OFF の hw=1 は専用面 disable の証拠、初版 OFF は停止口だけ登録しても製品 RV16 mode が0件なので共通停止口公開時 1/0/1/1。退役確認済みの有効 mode と両経路の登録後は 1/1/1/1、実面は未設定・SW 表示中なら SW、RV16 plane 表示中だけ HW。|
|予約段|SET/OFF の check・能力は [境目の表 v4](GFX_LIB2_SHARED.md) の S-L-4、S-L-5、S-R-3。|
|実面・空交差・OFF|適法でも転送不能な plane は照会 NOSUPPORT／実行は NOSYS。空 SET は全 plane が適合すれば SW／snapshot 保持・出力0。OFF は HW 表示中なら HW／期限付き停止、SW 表示中なら SW／B 再描画、未設定なら SW／成功0・出力0。|

照会は既知の同世代 fault/LOST を IO とし、未完の fence を待たない。raw/WM 実行は入口で世代を 1 回確かめ、適法な入力の先行する writer・fence を既存の待ち（sys/hal/gfx/v2/fence.c（gfx2_cpu_begin・gfx2_surf_quiesce））で 1 回待つ。そのあと経路を 1 回判定し、不適合なら NOSYS を返す。待ちの前後で登録・世代を照合し直さない。待ちの失敗は IO で、発行と SW での送り直しは 0。
## 2.1　確定下絵と合成の境目

各 binding は一つの論理確定画像 B を所有する。DRAW と B の分離は詳細1・2の提供者が保証し、複数 head で同じ DRAW を参照しても B と可視状態は head 別。B は最終色変換前の確定番号または packed 画素。物理 front は B の表示先。4面は提供者内で番号を読み出し端ビットを保存する。of_fb は論理番号を持ち、固定 CLUT 変換と保護行の加算を出力時に一度行う。
詳細2 §2.4 の dirty bitset は binding が所有。共有 DRAW の成功通知（rows、unlock、submit の完了を含む）は同 backing を読む各 binding に面座標で反映し、clean は present 先の bitset のみ。bind/flip は選択 scan の backing 識別子・byte 範囲を全兄弟の現在および保留 scan と比較し、重複なら予約・物理発行前 BUSY。候補は着地または取消確認まで保留として扱う。
of_fb は全論理画面分の B と合成済み番号 saved を別に所有。front_row は変更 lane だけを saved に入れ、端の物理語は隣接 lane を saved から選んで CLUT 写像、保護・遮蔽 lane は現物、padding は保存。origin・保護行は詳細2 §2.4 の規則。新設 int of_fb_replay_saved(void *bind,const GXRect *r) は入力画像を受けず、OSRI 解除時に saved のみ再提示する。

提供者は bind と present の内部から共通合成器を呼ぶ。packed の登録元は [境目の表 v4](GFX_LIB2_SHARED.md) の S-R-5。描画用 rows(write=0) は DRAW の読取りに使う。
~~~c
/* 5b layer_private.h、新設の内部型。pages は §3 の owner/pfn/n と有効バイト数。
 * 内部の型と表は版・size の欄を持たない。欄を足す時は宣言の末尾に足し、kernel と部品を作り直す。 */
struct layer_pages { W owner,pfn,n,bytes; };
struct layer_video_params { GXRect src,target; W filter; }; /* SET 入力の値コピー */
struct overlay_state { struct video_read_view image; struct layer_video_params params; W owner; }; /* owner: SET を呼んだ owner */
struct layer_colors { W logical[256], dac[256], count; };
struct layer_res { void *device_res; W issued; }; /* issued: 最初の表示レジスタ書込みを済ませた */
struct layer_candidate { W mode, kind, how, visible; GXRect box,clip; struct layer_video_params params;
    I x,y; const struct layer_colors *colors; const struct video_read_view *video;
    const struct layer_pages *cursor; }; /* input は状態交換まで借用 */
struct layer_head { W a,ag,head; void *bind_ctx; const struct layer_io *io;
    struct layer_colors colors; struct layer_candidate current[2]; struct layer_res res[2];
    struct overlay_state *overlay; struct layer_pages *cursor; void *base_owner;
    struct layer_direct_head locked; struct gfx2_surf *locked_surf; };
    /* locked: DIRECT の lock から unlock までの作業域。locked_surf: lock した面、NULL は空き */
struct layer_direct_head { struct layer_head *head; struct gfx2_surf *scan;
    struct layer_pages *stage; GXRect take; W access, mapped, publish_rw, stopped_layers; };
/* 1 回の lock または submit の間だけの作業域。heads は adapter の head 数まで。発行の台帳は持たない。 */
struct layer_direct { struct layer_direct_head heads[2]; W nheads; };
struct layer_io { /* 内部表、提供者所有。bind_screen の ctx を各欄に渡す。dl_us は装置の待ちの上限 */
    int (*bind)(void *provider,W head,void *bind_ctx,struct layer_head *h);
    void (*unbind)(void *bind_ctx);
    int (*check)(void *bind_ctx,const struct layer_candidate *,W *how);
    int (*prepare)(void *bind_ctx,const struct layer_candidate *,struct layer_res *,W dl_us);
    int (*display)(void *bind_ctx,struct layer_res *,W dl_us);
    int (*stop)(void *bind_ctx,struct layer_res *,W dl_us);
    void (*release)(void *bind_ctx,struct layer_res *);
    int (*base_row)(void *,I x,I y,W n,void *out);
    int (*front_row)(void *,I x,I y,W n,const void *in);
};
int layer_present(struct layer_head *h,const GXRect *r,
                  const struct layer_io *io,const void *candidate,W pitch);
int layer_repaint(struct layer_head *h,const GXRect *r,const struct layer_io *io);
/* DIRECT。D2/3 が面ごとに add、最初の発行の前に begin、束の最後に finish を呼ぶ */
int layer_direct_add(struct layer_direct *d,struct gfx2_surf *s,const struct gfx2_rect *range,W access);
int layer_direct_begin(struct layer_direct *d,W dl_us);
int layer_direct_finish(struct layer_direct *d,int rc,W f,W dl_us); /* f: 待つ fence。無ければ 0 */
~~~
layer_colors は候補の論理表・実効 DAC 表と有効数、layer_candidate は head の mode/clip、色、snapshot、位置、可視要求、層種。check は純照会、prepare は私有予約・転送のみ。layer_res は装置予約と発行済みの印を持つ。display/stop は同じ予約を取り、dl_us までに着地を返す。release は未発行の時か、stop が成功した後に呼ぶ。stop が着地を確認できない時は装置の故障で、§2.2 のとおり adapter を LOST にし、予約を解放しない。layer_present の引数 io は提供者の present の接続が渡す表で、base_row/front_row を必ず持つ。layer_head.io は部品が渡した layers で、HW の層を持たない提供者では NULL。NULL の時は check を SW として扱い、物理操作は呼ばない。
色の適用は詳細2 §2.6 の口が行う。順は 1 つ。詳細2 が全対象 head の DAC・LUT を書く→本票が新表で全 enabled head の層を再評価して再表示する→その全部が成功してから、詳細2 が色の影・lease・通知を確定する。DAC・LUT の書込みと層の再表示のどちらの失敗も、詳細2 §2.6 のとおり成功通知0・IO で、adapter は LOST になる。本票は色の巻戻しの口と像を持たない。
layers の渡し方は [境目の表 v4](GFX_LIB2_SHARED.md) の S-R-5。部品（Trident・GF）は、詳細2 §2.1 の native_ops と同じく、既存の GfxBackend（sys/include/gfx_hal.h）の末尾に layers の欄を足して渡す。HW の層を持たない提供者（4面、PEGC、Cirrus、of_fb）は NULL で、共通の SW 合成だけを使う。layer_io は版・size の欄を持たない。部品の表は、読み込み時の module ABI の世代の照合（sys/kern/module/module_image.c の module_image_header、module_abi_gen と ops_version）を通った部品の物をそのまま使う。loader と受け手は、表ごとの版・size・全域・callback の text 番地を確かめない。世代の入力は §4 の 5b で揃える（layer_private.h を Trident・GF の contracts と *_DEF_SOURCES に足す）。部品を外す時は既存の gfx2_adapter_unregister（sys/hal/gfx/v2/backend_reg.c）が adapter を LOST にし、以後は layer_io を呼ばない。layers のための module pin は持たない。

binding が layer_head と B を所有し、candidate の画像は遷移中の新組または head の現組が所有する。layer_present は選択済みの候補を同期合成し、提供者が成功単位の B を採用してから入口固有の dirty を消す。layer_repaint は B から再表示し dirty を変えない。

|確定入口|候補と成功時の clean 先|
|---|---|
|packed raw DISPLAY SHADOW|sys/hal/gfx/v2/display.c（gfx2_present） の旧 shadow/CLIENT 系の画素と対象 DISPLAY の raw dirty を使う。raw の範囲管理だけを更新。DIRECT の raw present は context・grant の後に DISPLAY の alias を探し、あれば 0、欠ければ今の INVAL（display.c の gfx2_present の順のまま）。|
|4面 raw|gfx2_present(DISPLAY) は grant が通った後、DISPLAY の alias があれば 0、欠けていれば今の INVAL（詳細1 §2.3）、物理出力・B・dirty 不変。旧 gfx_present_dirty は CLIENT/旧 dirty から機種の端 bit 保存経路へ送り、旧 dirty のみ更新。|
|present_draw／これを用いる SDK・窓 COMMIT|選択 binding の DRAW/dirty の実交差から候補を採り、その binding の DRAW dirty だけ clean。|
packed は一行の連続 span ごとに取得→合成・同期→B 採用→clean。front_row が失敗した時、下絵の span の扱いは詳細2 §2.4 に従う。本票は層のための復元を足さない。成功済みの行は B と clean に採用したまま、失敗 span と後続を dirty に残し、元の rc を返す。CPU が VRAM に直に書く提供者（4面、PEGC、of_fb など）の front_row は途中で失敗しない。装置の待ちを伴う提供者の IO は装置の故障で、既存の経路（sys/hal/gfx/v2/fence.c の gfx2_adapter_lost と failed_upto）で adapter が LOST になる。raw の旧外接 dirty は表現できる成功帯だけ縮める。4面の部分 store は開始した一区間を途中で打ち切らず、全4面の端 bit 更新→WP 復元→saved 採用まで完走する。全面交差の順は詳細1 §2.3 の手順3 に従う。binding を持つ head の公開 flip は BUSY（詳細2 §2.5）なので、層の側に flip の経路は無い。mode_set の後は、新しい binding の B（0 で始まる）に現層を合成する。 4面では部分 store の物理端 bit に候補 B＋動画＋cursor、saved の同じ mask に候補 B だけを入れる。全面交差は WP=裏で全4面を候補 B＋現層から埋め、既存の帰線待ちの後に DP を発行し、saved に候補 B 全面を採用して clean。4面は OUT と store だけで失敗しないので、本票は DP の前後の失敗と復元の経路を持たない。

下から B → 不透明動画 → cursor。動画の各行は詳細4 の video_sample_row に snapshot の view と src,target,filter を渡す。返った RGB を表示形式へ一度量子化。カーソルの下色はその位置の確定番号または動画の量子化済み画素を展開した RGB。各成分 out=min(255,pm+(under*(255−alpha)+127)/255)、整数除算。alpha=0 は元の番号・packed 値をそのまま保つ。INDEX8 と4面は session 色表で二乗距離最小・同点は小さい番号、他は詳細3の量子化。OSRI は of_fb 提供者の最終遮蔽で、合成済みの変更を saved へ送り、解除時に現内容が現れる。

SET は宛先 scan と backing が重なる入力を拒否する。取得には [境目の表 v4](GFX_LIB2_SHARED.md) の S-I-1〜S-I-4 を使い、元 src/target/filter を候補と overlay_state に値で保存する。present・色交換・親復帰ごとに元 target と現 head・要求域から clip を求め、保存した三値と補正なしで Blit を組む。共通 sampler は snapshot の詰めた行を読む。

レイヤー交換は操作層と経路・可視性の変わる全層の旧矩形と新矩形を個別に clip し、その和集合だけ再表示（重なりは一度）。同 head の残る層も毎回同じ順で重ねる。色変更は詳細2・8の全表更新の一部として、新表で全 enabled head の索引・cursor 色・動画色を再評価する。確定番号は保存。色の書込みの失敗は詳細2 §2.6 に従う。GX の GET は DRAW を返す。

DIRECT の入口は V/lock.c の lock/unlock と V/submit.c の面解決後・emit 前、出口は CPU end と V/fence.c の完了確認。DISPLAY alias、DIRECT で同 backing の CLIENT、flip で scan になった通常 sid を backing と範囲で判定。DRAW 等の独立面は通常経路。先行する writer・scan の fence は既存の待ち（gfx2_cpu_begin・gfx2_surf_quiesce）で待つ。口は同期で、戻った時に終わっているので、binding ごとの排他は持たない。lock から unlock までの間は、既存の面の状態（LOCKED）と、その head の layer_head の locked（取得域・止めた層・staging）を使う。面の LOCKED は sid ごとなので、同じ scan を指す別の sid（DISPLAY の alias と、flip で scan になった通常 sid）の lock は互いに見えない。そこで locked の隣に、lock した面の 1 欄（locked_surf。NULL は空き）を置く。locked_surf が NULL でない head に当たる DIRECT の lock は、物理に触る前に BUSY を返す。1 つの head の DIRECT の lock は同時に 1 つで、置き場は head ごとに 1 つで足りる。lock が開いている間は、その head の scan の backing に当たる DIRECT の submit も、走査1（発行の前）で BUSY にする。submit の面の LOCKED の判定（sys/hal/gfx/v2/submit.c）は sid ごとなので、別の sid から同じ scan に書けてしまい、unlock の時に古い staging がその書込みを上書きするため。判定は同じ locked_surf の 1 欄で、範囲は比べない。lock は add→begin の結果を locked に置き、locked_surf に面を入れて戻る。unlock は、面が locked_surf と同じ時だけ locked から finish して locked_surf を NULL にする。その面の強制の解除（owner の終了と leave の gfx2_lock_revoke）も、同じ面なら locked_surf を NULL にする（finish は呼ばない。止めた層は [境目の表 v4](GFX_LIB2_SHARED.md) の S-O-1 の片付けが扱う）。submit の束は呼出しの中で終わるので、スタックの struct layer_direct を使う。
READONLY/RW は B の有効画素、DISCARD はゼロで staging を初期化し、padding・ページ末尾はゼロ。DONOTWAIT で未完 fence は BUSY。正常 RW は変更域（不明なら全面）を同期合成して B に採用する。転送の失敗は present と同じ扱いで、旧 B への書き戻しはしない。map・unmap の失敗の扱いは [境目の表 v4](GFX_LIB2_SHARED.md) の S-O-3、退出時に実行する既存入口は S-O-2。
DIRECT submit は全 op の src/dst を layer_direct_add に渡す。layer_direct_add は面を backing と byte 範囲で全 head に照合し、交差する現 binding を重複なく集め、読取り・書込み・停止する層・取得域（take）を struct layer_direct に head 別に記録する。D3 は面座標の推定域を渡し、不明なら全面を渡す。layer_direct_begin は確保と先行する fence の待ちを先に済ませる。そのあと全 head の該当 HW を停止し、読書き域、停止層の旧箱、完了後の取得域を純粋な B に戻す。最初の op の発行はその後。成功範囲が事前に限定できず全面取得し得る dst は範囲外の SW 層も含めて全面を戻す。確保の失敗（NOSPC）と待ちの失敗は層を外す前なので、発行0でそのまま返す。層を外す途中の失敗は装置の故障で、IO を返して発行0。
DIRECT の束は発行の台帳を持たない。発行済みで未完の命令が触る面は、既存の面の last_read/last_write（sys/hal/gfx/v2/fence.c の gfx2_fence_commit が付ける）と scan 参照が、完了まで解放を止める。口が同期で戻った時に束は終わっているので、束ごとの記録は struct layer_direct で足りる。layer_direct_add・layer_direct_begin・layer_direct_finish の宣言は [境目の表 v4](GFX_LIB2_SHARED.md) の S-I-6、発行と失敗の戻りは S-F-4、S-F-5（詳細3 §2.3 の手順6）。emit、commit 内 kick、束末 kick、依存待ち、finish 待ちのどの故障も、既存の同じ経路（gfx2_fence_commit_fail・gfx2_adapter_lost）に入る。成功 DRAW の dirty は共有する各 binding に面座標で通知する。
layer_direct_finish は、引数 f（束の最後の fence）を既存の待ちで待つ。submit は実行の後の最新の発行済み f を渡し、unlock は 0 を渡す（待ちなし）。束の中の fence を layer_direct の側で覚える事はしない。正常終了と、後続の op が副作用前に拒否された時（emit の INVAL か NOSYS、詳細3 §2.3 の手順6）は、完了した scan 書込みを head 別の取得域から B に取り込む。読取りだけの head は旧 B のまま。全対象 head の層を再合成し、止めた HW 層を再発行する。後続未発行なら元 rc と prefix の done/fence を返し、その更新を維持する。
発行後の故障と、prefix の kick・待ちの故障は装置の故障で、adapter は既存の経路で LOST になる。未完の書込みがある面は gfx2_adapter_lost が LOST にする。layer_direct_finish は取り込み・再合成・復元をせず、元の rc と done/fence をそのまま返す。以後の口は IO か STALE を返す。DRAW ごとの隔離の状態と、新しい DRAW を bind し直して続ける経路は持たない。窓 COPY の失敗の扱いは [境目の表 v4](GFX_LIB2_SHARED.md) の S-C-2。

## 2.2　物理経路を使う条件と順序

- Trident の RV16 候補は RGB565 scan の可視矩形を詳細4で標本化して一度だけ量子化し、LE 2B/画素に詰める。採用には mode/timing ごとに CR86/88/8A/8C（vsync−2/+2 を含む）の実表示窓が clip と同じ半開区間、CR90=幅×2 が VRAM の16B丸め pitch と一致、8B 番地、偶数幅・寸法≤1024、scan の base/pitch と上下端・色の観測一致が必要。doublescan は対象外。製品資料と現行コードだけで実窓を確定できる mode は0件。初版の製品照会・実行は SW、確認済み mode を追加する段だけ専用面を選べる。直接 YUY2 も SW。
- sys/dev/video/trident/video.c（tri_video_stop・tri_video_put） と sys/dev/video/trident/vram.c（tri_vram_resize） の旧予約を解く resize/stop(true) を分解する。旧予約を保持したまま別ブロックを予約し upload。候補 VRAM 不足は発行前に SW を選び、必須 SW 用ページも取れなければ NOSPC、旧表示保持。旧 plane の disable と着地→旧箱を B/残る層から復元→初回は使用前の DAC 鍵・mask を binding に保存し RGB565 の DAC 比較鍵0と有効 mask を設定（sys/dev/video/trident/video.c（trident_video_reset・tri_video_stop・tri_video_set_key））→選択 front の箱だけに鍵0を書き同期→候補を表示。部分 present は重なる鍵を再出力。新表示成功・旧 scan drain 後に旧予約を解放。 RGB565 の index 50h/51h/52h/54h/55h/56h には順に 00/00/00/FF/FF/00h を書く。reset・set_key・交換・復元の全 writer を通じて装置が最後に全設定に成功した6バイトを控え、SW/OFF→RV16 の初回だけ使用前の控えを binding に保存する。A→B の交換はこの値を維持する。DAC の書込みの失敗は装置の故障で、IO を返して adapter は LOST になる。直前値への巻戻しと、控えの無効化の状態は持たない。 reset・set_key の論理鍵、深度、clip は候補に置き、6バイトと同じ成功点で採用する。
- 最初の表示レジスタ書込みと同じ発行点で予約を「発行済み」にし、CR8E 後の DAC 失敗でも TRI_VIDEO_ON に依存せず disable する。sys/dev/video/trident/video.c（video_out・video_vblank） の vblank 待ち、同期、表示・停止の着地は callback の dl_us で打ち切る。disable の CR8E/91 書込み後に停止値を読戻し、新しい VSYNC low→high を観測し転送 idle/drain を確認する。読戻し・走査境界と fetch 退役の対応を mode ごとに確認できた場合だけ着地として扱う。OFF・SW 移行は停止確認後に binding の連続使用前の6バイトと下層を復元し、成功時だけ保存を終了する。旧予約を解放してもこの保存値は失わない。停止・drain を確認できなければ装置の故障で、IO を返し、adapter を既存の gfx2_adapter_lost（sys/hal/gfx/v2/fence.c）で LOST にする。旧・候補の予約は解放しない。 GE idle と帰線だけでは video fetch の退役を判定できない。disable 後に旧 VRAM を今後読まないと判定できる mode 固有の観測条件が実証されるまで製品 RV16 は全 mode で SW。fixture の fetch-active は試験模型の観測点とする。
- Trident はsys/dev/video/trident/cursor.c（cursor_supported） の cursor_supported を純照会と発行で共用し、予約済み・settings.sw_cursor が偽・8bpp mux 外、通常走査の INDEX8/RGB565/XRGB8888、透明または不透明で実装の二色変換が収まる画像。INDEX8 は各不透明 RGB について論理表の最近番号（同距離は小番号）と sys/dev/video/trident/cursor.c（cursor_pixel） の6bit DAC 展開からの最近番号が一致する時だけ HW。565 は共通量子化のビット列、XRGB は RGB24 の一致を照合。交差があれば負側 origin≤255・正側 position≤4095、他は SW。
- GF は enabled・DPMS ON・非 blank、通常走査の XRGB8888、32/64正方形・予約照合済み・位置は各軸 −32768..32767、透明または不透明 RGB 一致だけ HW。doublescan と他形式は SW。blank/電源断は要求を残して物理 hide、managed binding では sys/dev/video/geforce/display/dpms.c（gf4_dpms_set・gf4_blank_set）、sys/dev/video/geforce/display/transaction.c（tx_cursor）、sys/hal/gfx/v2/modeset.c（gfx2_mode_set）、sys/dev/video/geforce/display/cursor.c（gf4_cursor_image） の低層自動 show を抑え、電源・blank・mode・復元状態の確定後に共通口から一度だけ現 mode・色・位置で再判定し、適合した層だけ再発行。managed image は hide→画像転送→番地設定まで enable=0 を維持。共通口が位置を確定してから、現在の可視要求に従い最終 show を一度だけ行う。
- 優先順位を証明していない二つの HW plane が重なる時、または SW cursor が HW 動画の上に来る時は、動画を先に SW に移す。HW cursor が SW 動画の上に乗る場合はそのまま可。離れたら条件を再判定する。全画面外は HW を hide して負座標の切詰めによる偽画素を防ぐ。
- 遷移は全入力検証・新 snapshot/帯/参照確保→先行 fence 完了→旧 HW を上から停止→旧・新範囲を候補状態で下から再出力→新 HW image/位置/show→同期完了→状態交換・旧参照解放。副作用前の経路不適合だけ SW に選び直す。新規割当失敗は NOSPC で旧表示を維持する。副作用の後の装置の IO と待ちの期限切れは装置の故障で、失敗した HW 操作を送り直さず、旧表示の復元もしない。IO を返し、adapter を既存の gfx2_adapter_lost で LOST にする。使用中の資源は解放しない。 期限は既存の定数をそのまま使う。mode・通常 present・SET/OFF・cursor 三口・色交換は sys/hal/gfx/v2/modeset.c の GFX2_MODESET_DL と同じ 1000000 µs、DIRECT submit は GFX2_SUBMIT_DL、lock/unlock は GFX2_LOCK_DL_US、owner の終了は GFX2_RELEASE_DL、flip は詳細2 §2.5 の既存の期限。入口は装置の待ちを伴う callback（prepare・display・stop）と layer_direct_begin・layer_direct_finish に、この定数を dl_us として渡す。入口で採った絶対期限を低層へ引き回す仕組みと、発行・作業・復元の段ごとの期限は持たない。CPU の行ループは期限で打ち切らない。
- 専有4面の mode_set・present_draw・窓経由 copy_window の待ちは、詳細1 が持つ既存の帰線待ちだけ。本票は期限を足さない。部分 store の一単位は層の合成を含めて途中で打ち切らない。
- GF は callback に渡った dl_us を既存の gf_v2_deadline(ch,dl_us,&dl)（sys/dev/video/geforce/gf_v2_life.c（gf_v2_deadline））で装置時計 u32 の期限に一度換算し、同じ dl を cursor の符号付き差の判定（sys/dev/video/geforce/display/cursor.c（cursor_deadline））まで渡す。装置時計は u32 の µs で約 71.6 分で一周するので、符号付き差の比較は残す。装置時計の読出失敗は IO。副作用前なら新規発行0で候補のみ回収。発行後の失敗は上の遷移の項のとおり装置の故障で、adapter を LOST にする。
- 親子切替では子を空の層から始める。親復帰時は mode・色・DRAW の像を戻し（詳細2 §2.1）、新 binding の clip で親の層を再表示してから grant を公開する。明示 mode 変更では現層を新 head に clip する。切替の前の拒否は旧 binding・層のまま。mode_set が装置の故障で LOST になった時は binding が使えないので、その head の組は stop して snapshot を drop する。旧 binding・層へ巻き戻す経路は無い（詳細2 §2.5 の表）。

層の組は head ごとに 1 つ（その head の overlay_state と cursor）。ほかに、全画面の子へ譲っている間だけ親 session が保管する 1 つがある。候補・隔離済みという別の組は持たない。SET の新しい snapshot は同じ呼出しの中で現行と入れ替わり、呼出しをまたいで残らない。協調切替で起きる順は次の 3 つだけ。

1. 全画面の子への譲渡。親の HW 層を stop し、親の overlay_state・cursor と B を親 session が保管する。snapshot は持ったまま。
2. 親への復帰。新 binding が保管した組を借りて再表示し、成功した時だけ新 binding へ移管する。失敗した時は親 session が保管を続ける。
3. 持ち主の終了（終了・kill）。overlay_state の owner（SET を呼んだ owner）が終了する owner と一致する組を、表示中の物も保管中の物も、HW 層の stop → 予約の release → snapshot の drop の順で 1 回片付ける。組を探す鍵はこの 1 欄で、面の owner や snapshot の alloc_owner（常駐の LEDGER_OWNER_GFX）では引かない。面の解放は既存の gfx2_owner_release（sys/hal/gfx/v2/owner_release.c）が fence と scan 参照を待つ。stop の失敗は装置の故障で、adapter が LOST になる。その時は release を呼ばず、装置の予約（layer_res の device_res）は残す。snapshot は CPU だけが読む写しなので、stop の成否によらず drop する。LOST の adapter の組は layer_io を呼ばず、drop だけを行う。

組ごとの受付の閉鎖、drain の待ち、停止不能の時の隔離は持たない。退出の入口と親の退避は [境目の表 v4](GFX_LIB2_SHARED.md) の S-O-1〜S-O-4。

## 3　大きさの見積もり

共通核の合成・保持・検査 +3〜5 KiB、装置ごとの接続 +0.3〜1.2 KiB、SDK +0.4〜0.8 KiB が目安。動画標本化本体は詳細4に計上。head ごとに画像を設定した時だけ cursor 最大16 KiB、動画は詳細4の各 rowBytes×rows の和（640×480 YUY2 は600 KiB）。交換中は新旧二組、行作業は表示幅×（転送画素幅+4）程度。RV16 使用時は可視箱×2B と VRAM の行境界分を追加。B は詳細1・2の既存確定画像を共用し、最終出力と独立しない binding は bind 前に pitch×高さを予約。of_fb はさらに saved を全画面分持つ。present は交差の候補帯を持ち、旧 B が読めるので巻戻しコピーは0。MINIMAL の弱 stub は保持状態を割り当てない。両通常像、FD 空き≥64 KiB、vmkernel.lz4≤508 KiB、kdebug image/mem 各≤256 KiB は実装時の像で検査する。
画像・候補帯は sys/hal/gfx/v2/sysmem.c（gfx2_sysmem_alloc・gfx2_sysmem_free） と同じ owner 指定の連続ページ割当/解放を使い、192 KiB の kmalloc 枠に載せない。binding が B・saved・帯、overlay_state が snapshot、遷移中は候補が自身のページを所有。行末・pitch×rows・plane 合計・ページ切上げを u64 で求め、u32 bytes、int ページ数、アリーナに収まることを確認。形の桁外れは INVAL、確保不能は NOSPC。取得した(owner,pfn,n)を逆順に返し、旧組は成功交換後または停止確認後に回収する。

## 4　ファイル別の変更と段分け

各行の主機能を半日〜1日の単位に分ける。新 C は作成段で build/sources/ownership.mk と当該ソース集合に登録。共通核は build/sources/common.mk、装置は組込と module（build/trident-module.mk、build/geforce-module.mk）、SDK は build/libs.mk、両 CPU の最終リンク・SDK 配布に同時反映。 最初の実装段は §5 の先行表の host fixture と変異だけとし、続いて 5a〜5f で実入口に結線して再走する。

先行する段（K1c・K1a・K1b・M2）は本票の新設の型と関数（layer_*、overlay、cursor_layer）を呼ばず、宣言も先取りしない。先行する段が持つのは、binding ごとの B と dirty（詳細1・2 と §2.1 の最初の 2 段落）と、既存のカーソルの口（sys/hal/gfx/v2/display.c の gfx2_cursor_image・gfx2_cursor_move・gfx2_cursor_show、WM は段0 B の欄23–27、装置への直接の委譲のまま）だけ。SET/OFF は K0a の予約口（sys/hal/gfx/v2/extended.c）が NOSYS を返す。5b が各提供者の bind と present の中に共通合成器の呼出しを足すまで、提供者は B をそのまま front へ出す。layers の欄は 5b が GfxBackend（sys/include/gfx_hal.h）の末尾に足す。

|段・依存|ファイル（新設は＋、概算行）と責任|
|---|---|
|5a、段0/L0・詳細4 wire 後|sdk/include/os32/os32_gfx2_draw.h と Rust の同型宣言 +25ずつ、userland/lib/gfx/v2/＋layers.c 45（GX wrapper）。拡張 dispatcher の4/5分岐 +10。|
|5a、[境目の表 v4](GFX_LIB2_SHARED.md) の S-Q-1、S-Q-2 と詳細4 4a に依存|build/ppc-user.mk（PPC_USER_LIBS・PPC_USER_APPS） で4a が用意する PPC archive に5a が layers.o を追加。利用側 object 後のリンクは4e、PC-98 の静的/共有/resident と PowerMac の静的な GX 結線は詳細8 L0、x86/PPC とも同じ wrapper シンボルを検査。|
|5b、詳細1・2 bind 後|V/＋layer_head.c 100（head 状態、停止、復帰）、＋layer_present.c 135（区間合成）、＋layer_private.h 40（内部境界）。各提供者の bind/present に base_row/front_row を結ぶ薄い接続各20–45行。同段の bind teardown で解除。 [境目の表 v4](GFX_LIB2_SHARED.md) の S-R-5 の layers の欄を、詳細2 §2.1 の native_ops と同じ渡し方で GfxBackend（sys/include/gfx_hal.h）の末尾に足し、Trident・GF の module が組む GfxBackend に入れる。layer_private.h を tools/prototypes の trident_imports.def・geforce_imports.def の contracts と、build の trident-module.mk・geforce-module.mk の *_DEF_SOURCES に追加する。宣言の変更は module ABI の世代に入り、loader は表ごとの検証を足さない。|
|5b DIRECT|V/lock.c、submit.c、fence.c、owner_release.c と layer_present.c に現 scan 判定・staging・完了待ち・B への取り込みを layer_direct_add・layer_direct_begin・layer_direct_finish で接続。GF の bind/flip に兄弟の現/保留 backing 照合を追加。 退出は [境目の表 v4](GFX_LIB2_SHARED.md) の S-O-2、S-O-3 を詳細8の実入口で検査。|
|5c、5b・詳細4後|V/＋overlay.c 125（SET/OFF・snapshot・参照）、詳細4の planner の入力照会部分を共用、詳細4の video_snapshot・video_drop_snapshot と sampler を使い、gfx2_owner_release（sys/hal/gfx/v2/owner_release.c）に layer の停止口を結ぶ（S-I-7）。照会の結線は [境目の表 v4](GFX_LIB2_SHARED.md) の S-R-3。 この段の能力試験は公開 SW と enabled head の集約まで。|
|5d、5b後、5cと並列可|V/＋cursor_layer.c 100（画像・位置・可視性）、＋cursor_blend.c 40（整数 over）。V/display.c の3口を委譲し、同じ段で WM の表の欄 25〜27 を thunk に差し替え（詳細8 §2.3 の表。それまでは予約のまま）、caps の提供寸法を更新し、O/of_fb_v2.c の通常 ARGB8888 S 割当・PUT を同段で接続。|
|5e、5c/d 後|T/＋layer_video.c 85（RV16 と front 鍵）、T/video.c の鍵出力を分離約20行。T/＋layer_cursor.c 40 と G/＋layer_cursor.c 45（実面適合）。装置表を実装し 5b の loader に登録。 停止口登録後の製品 OFF と試験 RV16 の能力・実面 how をここで照合。|
|5f、5e・詳細2/8後|色交換の後の再評価、mode/flip、owner 復帰、of_fb OSRI の最終出力を5bへ接続各15–30行。tests/support/fixtures/gfx2/ の合成・装置 fixture と tests/gfx/ の起動口を各機能の作成段に追加、tests/registry.toml に basis・入力・変異を登録する。|
|5f ゲスト、K0/詳細8の grant・GX と5aの wrapper 追加後|userland/diag/gxlayer.c（新設）を両 CPU 共通の試験本体にし、PC-98 の programs と PPC_USER_APPS に同じ gxlayer を登録、両起動像へ収録し shell から起動する。|

## 5　順序 + host の fixture の試験

最初の段では次の入力・観測と対応する変異を host に置く。既存入口を使い、新設部分は fixture の試験表で呼出し順を表す。ABI の増分ビルドは 5b 結線時に layer 表のヘッダで再走する。製品経路での合格は結線段に実入口から同じ列を再走して判定する。

|結線段・順序|観測|落とす変異|
|---|---|---|
|5b　GF の同じ refresh で通常 V 宛の f1 が完了し、別 scan 宛の f2 が故障。|故障応答の完了位置は f1。wait(f1) は 0、f2 は STALE、adapter は LOST（DRAW 宛の命令は同期で f を持たないので、通常面で観測する）。|完了採用を飛ばす／f1 も失敗区間に入れる。|
|5b　同じ先頭 op の emit で時計読出し直後と最初の設定書込み直後に同じ IO を注入。|どちらも IO、後続の発行0、adapter は LOST（今の sys/hal/gfx/v2/submit.c の戻り、詳細3 §2.3 の手順6）。開始位置で戻りを分けない。|IO を成功として返す／時計の失敗を無視。|
|5b・詳細8　別 AS の PD 上で実 park STOP→CPL0 親への復帰。通常 finish も対照とする。|[境目の表 v4](GFX_LIB2_SHARED.md) の S-O-2 の既存入口で CR3 を観測。別 PD で解除0、master PD で残ページ解除・最終 AS 解放各1。|STOP 中に unmap／slot 返却時に AS を解放。|
|5b　DISPLAY の alias を DIRECT で lock したまま、同じ scan を指す通常 sid で lock、次に同じ通常 sid 宛の submit。lock を解いてからもう一度 submit。|開いている間は lock も submit も BUSY で発行0、scan の画素は不変。unlock の後の submit は成功し、staging の上書き0。|locked_surf を lock だけで見る、sid の LOCKED だけで判定する。|
|5b　実 rebind の revoke で解除失敗。|IO を返す。新 alias の公開0。面・staging・AS は解放されずに残る。|失敗を無視して rebind／失敗後に staging を返す。|
|5e　Trident reset の DAC 書込み途中で IO→次の put で別の鍵を塗る。|IO の時、論理鍵・深度・clip は旧値のまま（採用は 6 バイトの成功の後）。次の put の鍵設定と front の塗り値が一致。|reset 冒頭で論理鍵を採用／深度を先に採用／put で鍵設定を省く。|
|5f　GF の flip で deadline_ms が大きい時と、装置時計が wrap 直前の時。|ms から µs への換算があふれない。装置時計の wrap を越えても元の期限までは満了せず、期限で満了する。完了待ちは発行と同じ期限を使う。|ms を u32 で乗算／符号なしで比較／完了待ちに別の期限を渡す。|
|5b　ABI ヘッダだけを変更して3部品を増分ビルドする。|各 ABI 生成規則が再実行され、宣言の変更が module ABI の世代に入る。|いずれかの *_DEF_SOURCES からヘッダを外す。|

### 結線段の回帰試験


fixture は B/DRAW/front を別配列とし、HW plane 模型は鍵・座標・enable から物理出力を組み立てる。期待値の作成に製品の sampler/compositor を呼ばない。正常経路は raw/SDK/WM の実入口を通す。
4面、PEGC、Cirrus、Trident、GF、of_fb の各実 bind→native present→装置の出力関数をリンクし、fixture が置く fake は物理メモリ・レジスタ・時刻・失敗注入点。各提供者について対応する表行を実行し、その出力関数で変更区間を1画素ずらす変異を個別に落とす。兄弟 head は実際の複数 head 提供者で実行。

|段・順序／入力|合格の観測|落とす変異|
|---|---|---|
|5c 実動　全15組を caps→check→SET→OFF。無効末尾 plane、別 owner、古い gen、check=1も通す。|能力4欄・実面 how が検出と一致。拒否と照会は出力、参照数、転送・fence 件数不変。|NV44A の textured を保持型 hw に加える／末尾 plane 検査を飛ばす。|
|5c　enabled 0件→片 head のみ→SW 未登録→SW 登録済み。SET 15組と OFF を照会。|hw は検出値を保持。now/exact は適合する head の OR。適合 SW のみなら 0/1/1、未登録なら 0/0/0。|無効 head を OR／未登録の経路を数える。|
|5a　両 CPU の C/Rust offset、所有・借用 GX と raw/WM で check=0/1、正長・8B・末尾不足を実 dispatcher に渡す。|戻り値は [境目の表 v4](GFX_LIB2_SHARED.md) の S-L-4、S-L-5。queue と dispatch 件数は S-Q-1、S-Q-2。5c は同じ payload で実行する。|誤長を受理／照会で flush／同期失敗後に dispatch。|
|5c/d　有効世代で CPU begin または先行 fence 失敗、古い grant/gen と同時に fault。|前者 IO・新規発行と SW 再送0、後者 STALE。raw cursor も同結果。|wait の STALE をそのまま公開／IO で SW 再送。|
|5c/d　GX で先行の失敗 f、raw/WM で未対応実面＋先行失敗。raw cursor に grant 未取得・記録済み失効・他 owner 画像・locked・本人 LOST。|GX は [境目の表 v4](GFX_LIB2_SHARED.md) の S-Q-2 で判定、raw/WM 実行 IO・発行0、照会は既知故障だけ IO。cursor は順に BUSY/STALE/BUSY/BUSY/IO。|GX が wait rc を直返し／先に NOSYS／grant 未取得を STALE／他 owner を INVAL。|
|5c　奇数の crop と負原点、5形式×3filter を SET。負原点・非既定 filter の SET 後に部分 present・色交換・親復帰を行い、元 src/target の位相を独立計算と比較。元 plane を書換え、同 sid 再 SET、OFF。|端の U/V 位相が詳細4の既知標本と一致。書換え後は旧画素、SET 後に新画素。SET の後の元面の free は成功し（層は snapshot の写しを持つ）、表示は同じ画素のまま。新しい面で再 SET すると新画素。|clip 後を原点にする／復帰時 filter を nearest に固定／snapshot を live plane に置換／SET の後の元面の free を BUSY にする。|
|5b　raw shadow/CLIENT と DRAW に別番兵。同じ x の前行成功→次行 span の途中 IO、離れた交差と穴も置く。raw・present_draw を個別実行。|入口ごとの元だけ現れ対応 dirty だけ更新。前行は新 B/front、失敗 span と後続は dirty のまま、穴は不変。|raw に DRAW を使う／前行も巻戻す／失敗 span を clean／離れた span 間の穴まで転送。|
|5b　4面 raw DISPLAY、旧 CLIENT、DRAW の部分 store と、動画・cursor 表示中の全面 DP。|DISPLAY は0・出力0、旧 CLIENT と DRAW は固有番兵と端 bit を保存。部分 store の端 bit は B＋両層、saved は B のみ。全面 DP の後の表 bank は新 B＋両層、saved は新 B のみ。|raw DISPLAY で DRAW を出す／裏 bank に素 DRAW／saved に層を書込。|
|5b　GF の2 head に同じ DRAW と別 scan。片方ずつ present。兄弟の現在・保留 scan と重なる通常 sid へ bind/flip。|片方の clean 後も兄弟は旧 B/front・dirty、二度目で更新。重複は BUSY・物理発行0。|dirty 一組を共用／保留 scan の比較を省く。|
|5b　DIRECT の R lock、RW unlock、通常 sid と alias への遅延 fence。|R は旧 B の番号で、層を含まない。遅延完了前は B 不変、戻り時は新 B と層。|staging を合成 front から読む／fence 待ち飛ばし。|
|5b　現 scan の通常 sid/alias で部分 map の失敗と、R/RW の unmap の失敗。|map の失敗は RW 確定0・転送0。unmap の失敗は IO、AS・VA・stage・sid は解放されずに残り、転送0。|失敗した map を RW 確定／unmap の失敗後に stage を解放。|
|詳細8 結線後　§5 先行表の park STOP と rebind を実退出・実 alias で再走。|[境目の表 v4](GFX_LIB2_SHARED.md) の S-O-2、S-O-3 の入口で、結果が先行表と一致。|残存中に AS を free。|
|5b　scan と別 DRAW 複数への束で、途中の emit・kick・待ちに故障を注入。|戻りは詳細3 §2.3 の手順6 のとおり IO、adapter は LOST、後続の発行0。未完の宛先の面は LOST、完了済みの宛先は生存。B への取り込みと再合成は0。|故障の後に scan を B に取り込む。|
|5b　同じ scan 番兵に先頭書込み、次が副作用前の拒否（emit の INVAL か NOSYS）。|新 B＋層、元の rc・done=1・先頭 f、再送0。|未発行拒否で旧 B に戻す。|
|5b　GF の別々の front に異なる層を置き head 0 scan→head 1 scan COPY。dst の操作域外に半透明 cursor を置き、書込み範囲を事前に限定できない op も通す。|src の層を含まない番号を dst B に採用。両 head の層が再表示され、hide すると域外番兵が元に戻る。|dst だけ準備／全面取得前に操作域しか B に戻さない。|
|5c　表示中の構成 plane への upload に装置の故障を注入。|adapter は LOST。その adapter の組は drop され、snapshot のページが 1 回返る。LOST の adapter で再 SET できない。|drop を省く。|
|5c/f　同 sid を再 SET、2 head で共有→片方 OFF→親を休止→復帰失敗→owner 終了。|SET の後の元の面の free は成功し、表示は snapshot のまま変わらない。復帰失敗でも保管組の snapshot は有効。owner 終了で表示中と保管中の組が片付き、snapshot のページが各 1 回返る。|親休止で snapshot を drop する。|
|5d　1×64、64×1、半透明、65幅、不正 PM、負座標・i32 両端→画像交換→hide/show。|既知下色の PM over、透明の同色別番号、端 clip と復帰を確認。拒否後に旧画像・位置を保持。|alpha=0 を再量子化／端点を32bit加算。|
|5d　両 CPU の caps→通常 ARGB8888 S create→PUT→image→free→move。|同じ PM 画素・free 成功・移動先でも画像が有効。全6提供者の実出力で端と透明番号を照合。|of_fb の S を INDEX8 限定／画像を sid に借用。|
|5e　Trident で二色→第三色→二色、GF で32正方形→半透明→64正方形。|HW→SW→HW に残像・二重像なし。非対応座標・mode は MMIO 前に SW。|旧 HW の hide を省く／第三色も HW に送る。|
|5e　実 T/G ドライバの DAC/VRAM/MMIO fake。論理表と6bit DAC 最近番号が異なる近接色、blank/DPMS→色変更→復帰、doublescan。|番号不一致は SW。電源復帰は現要求で一度だけ表示、hide 要求なら残像なし。|DAC 照合を省く／旧 visible で自動 show。|
|5e/f　Trident の sw_cursor=1、GF の mode 成功・transaction 復元時に旧 visible と新要求を違える。|前者 SW・cursor MMIO 0、後者は画像転送直後・番地設定直後から位置確定まで enable=0、確定前 show 0、確定後は新要求が visible/HW の時だけ1。|SW 指定を除去／image ロードで旧 visible の自動 show／mode・復元で低層 show。|
|5e　実 T/video の fake で未確認 mode、幅×2≠16B丸め、doublescan、上下端に鍵色0。試験専用の実窓一致条件で RV16 を表示し、同位置 present→移動→SW cursor 重なり→OFF。|製品の未確認条件は MMIO 発行0・SW。試験条件では CR90、VRAM の行頭・量子化、実窓の上下番兵、鍵 sync→enable、OFF 後の B が一致。fake の合格は製品 mode 有効化の根拠に数えない。|pitch 丸めを無視／上下補正を無視／鍵を DRAW に書く。|
|5e　広い動画を狭い cursor が横切り、離れる。DIRECT は同じ HW 動画の一部だけ読む。|HW→SW→HW と DIRECT の各完了時に、交差外も含む箱全体の画素・鍵・plane enable が一致。|cursor 箱だけ再描画／DIRECT 後に停止 plane を再発行しない。|
|5e　旧 plane 動作中の候補 VRAM 不足、CR8E 成功直後の DAC IO、停止時 VSYNC 固着。|不足時は旧予約を保持して SW 準備。CR8E の後の IO では TRI_VIDEO_ON に依らず disable を発行し、adapter は LOST。固着では期限内に IO、adapter は LOST、対象ブロックは解放されない。|ON フラグだけで停止判定／disable 発行だけで free／無期限待ち。|
|5e　旧 DAC 6バイトに非既定値。disable 読戻し・GE idle・帰線成立後も fetch-active を保持。|00/00/00/FF/FF/00h→front 鍵→sync→enable。停止着地不能時は期限内に IO、adapter は LOST、予約は解放されない。|DAC 鍵を省く／GE idle＋帰線のみで free。|
|5e　非既定 DAC→RV16 A→B 成功・A 解放→OFF。|B 成功後も OFF で使用前6バイト。|OFF で交換直前値を使う／A 解放で使用前値を捨てる。|
|5e　Trident 停止口登録後、製品 mode 0件／試験 RV16 適合 mode 1件で OFF を照会し実行。|OFF の hw/now_hw/now_sw/exact は 1/0/1/1 と 1/1/1/1。未設定／SW／RV16 表示中の OFF の how は SW/SW/HW。|製品 mode 0件でも now_hw=1／表示中の実経路を無視。|
|5b　layers を渡す部品（Trident・GF）と渡さない部品（Cirrus、NULL）を登録。|前者は bind 成功時に layers が layer_head.io に入り、HW 層の callback が bind_ctx で呼ばれる。後者は登録成功、共通 SW で部分 present の画素一致、HW layer 呼出0。|NULL 表を登録拒否。|
|5f　色交換の後、of_fb の OSRI 表示中に move・非整列部分 present（隣接 shadow に未確定番兵）→解除→OFF/hide。|色交換の後は全 head の層が新色。of_fb の保護行不変、解除直後は saved の最新合成、隣接 lane に番兵なし、最後に B を復元。|旧色で cursor を量子化／解除で shadow を読む／saved と B を共用。|
|5f　binding を持つ head の公開 flip、部分 present→動画と cursor 移動→親→子 STOP→親。|flip は副作用前の BUSY で、旧 B/dirty と旧画像のまま。子に親の層なし、親 grant 公開前に再表示済み。|子に旧画像を継承／親の再表示の前に grant を公開。|
|5f　HW 層の stop の VSYNC 固着を含め、装置の待ちが dl_us に到達。|待ちは dl_us を越えない。IO を返し、新しい発行0、adapter は LOST。|通常 OFF に無期限 stop。|
|5f　PC-98 と PowerMac のゲストで共通列 SET→部分 present→move→hide→OFF→leave。|同じ戻り値・論理色、kdebug の可視面採取または画面採取で物理画素と CUI 復帰を確認。|present を全画面に置換（host でも検出）。|

## 6　既存検査と固定

|段|既存の入力・固定と追従|
|---|---|
|5a|gfx2_abi、gfx2_caps_size、gfx2_module_abi/text。既存 slot・caps サイズと WM 表の offset を保存。[境目の表 v4](GFX_LIB2_SHARED.md) の S-L-4、S-L-5 の長さ と C/Rust offset は新 fixture。|
|5b/d|tests/registry.toml の display.c を組む gfx2_present_retry、gfx2_scan_release、gfx2_register_twice、gfx2_quiesce、gfx2_modeset_failure、gfx2_rebind など。tests/support/gfx2_host.py（BACKING_SOURCES） の source 群にも新しい委譲先を同段でリンク。retry の bounds/failed/partial、scan/flip の復元・dirty 固定は新確定器を通す。|
|5b DIRECT|gfx2_submit_scan（V/submit.c・fence.c）、gfx2_cpu_end、gfx2_sync_lock、gfx2_map_rollback、gfx2_staging_failure/release、gfx2_paging_map（V/lock.c 等）。各 spec の source/input に委譲先を加え、既存 scan 保持・CPU end・map 巻戻しの変異を新 hook に追従。§5 の待ち飛ばし・front 読取り変異も登録する。|
|5c|gfx2_alloc_rollback、gfx2_alias_owner/update、gfx2_surface_state、gfx2_detach_failure、gfx2_owner_release、gfx2_free_order、gfx2_gart_visible、gfx2_backing_submit。free/drain の fixture に保持中の plane を足し、旧 owner の拒否条件を保存。|
|5e/f|trident_sync、gfx2_sync_publish、gfx2_shim、gfx2_gf_flip/home/palette/scan、gfx2_lost と module_text。装置 fake と module fixture に登録口を結び、既存の転送先・同期待ち・palette・隔離の変異を維持。OSRI と kdebug_display は最終画素の出所を確認。|
|各実装段|基点の spec/sources と tests/gfx の host 起動入力を変更ファイルで再抽出、変更・新規検査は --mutate。src_owner/build_sources/include_layers/link_layers、共通核は ppc_common_compile、対象両機種 make all を最後の変更後に完走。設計 r6 の受入は票の照合まで、装置の物理色・表示順は実装段の観測事項。|

## 既存の直し (台帳の候補)

- T/video.c の reset は DAC 成功前に論理鍵と深度を書き換える。§2.2 の採用点に揃え、次の put が誤った鍵で塗る経路を閉じる。
- V/v1_bridge.c の alias 更新は revoke の失敗を捨てる。[境目の表 v4](GFX_LIB2_SHARED.md) の S-O-3 に従ってその IO を返し、再結線をしない。

## 段 0 への問い

0件。

## SHARED への問い

0件。

## 確定時の PM の反映 (sol の CHECK.r6 より)
- P2・§5・fixture の行。GF で先行 op に非零 f があり、次 op の最初の packet 前の先行 kick／GET 待ちが IO → 今の sys/hal/gfx/v2/submit.c のとおり IO を返し、adapter は LOST。done と返却 f は prefix の値。開始位置で戻りを分けない（詳細3 §2.3 の手順6）。変異は次 op の予約 f を prefix の f の代わりに返す。

**ユーザーの選択の反映 (2026-12-05)**　初期は保持表示・カーソルの拡張を予約し NOSYS とする。以下の5a〜5fは詳細4の再開後。装置別の実体は module に置く。

## シングルタスクの棚卸し (2026-12-06)
ユーザー指示 (2026-12-06)「設計書のシングルタスクで過剰な部分を訂正」による。本文は書き換え済み。

| 節 | 削った物 | 代わりに足りる物 |
|---|---|---|
| §2 | 実行の待ちの後の再解決。能力の「登録途中・仮登録」の状態。元 plane の LOST の後の B と cursor の再表示 | 入口の世代 1 回→既存の待ち 1 回→経路の判定 1 回。登録は 1 回の呼出しで終わる。LOST の組は drop だけ |
| §2.1 | layer_io の version/size。loader の表ごとの版・size・全域・callback の text 番地の検証。layers の module pin | 部品の読み込み時の module ABI の世代の照合。部品は既存の GfxBackend の末尾の欄で渡し、型のヘッダを contracts に足す。外す時は既存の gfx2_adapter_unregister の LOST |
| §2.1 | DIRECT の発行台帳（layer_issue_log・layer_issue_op、束ごとの slot の予約、start/complete/close、故障時の未完宛先の閉鎖と pin の移管） | 既存の面の last_read/last_write と scan 参照、gfx2_adapter_lost。束の作業域は struct layer_direct と add/begin/finish の 3 口 |
| §2.1 | binding ごとの排他。失敗 span を旧 B で書き戻す復元。DIRECT の故障の後の旧 B＋層の復元、DRAW の隔離、新 DRAW の再 bind。4面の DP 後の復元への層の出力と隔離 | 口は同期で、lock の間は既存の面の LOCKED。装置の IO は adapter の LOST。4面は OUT と store だけで失敗しない |
| §2.1・§2.2 | 期限の 3 段（layer_limits の issue/work/end）。共通の u64 時計と絶対期限の引き回し。CPU の行ループの期限。復元用の残り時間。GF の flip の半周期の上限 | 既存の定数の期限（GFX2_MODESET_DL・GFX2_SUBMIT_DL・GFX2_LOCK_DL_US・GFX2_RELEASE_DL）を、装置の待ちの口に dl_us で渡す |
| §2.1 | 色交換の PREPARE/APPLY/RESTORE と全 head の巻戻し、layer_io の colors の口 | 色の適用は詳細2 §2.6。失敗は IO で LOST。成功の後に層を再評価する |
| §2.2 | layer_res の landed/drained。停止不能の時の grant 失効・予約の隔離・受付の閉鎖・drain までの保持。遷移の途中 IO の後の旧表示の復元 | stop の失敗は装置の故障で adapter の LOST。予約は解放しない |
| §2.2 | Trident の DAC 6 バイトの部分失敗の巻戻し、交換用の直前値の退避、控えの無効化の状態 | DAC の失敗は IO で LOST。採用点（6 バイトの成功の後）と、OFF の時の使用前の値の復元は残した |
| §2.1・§2.2 | overlay_state の video_hold と、元 plane の LOST を組へ届ける stop_lost | snapshot は全行の写しで、SET の後は元の面に依存しない（詳細4）。LOST の組は drop だけ |
| §2.2 | 組の列挙（候補・隔離済み）。組ごとの受付閉鎖→停止・drain→drop→hold 解除と、停止不能の時の隔離 | 組は head ごとの現行 1 つと親 session の保管 1 つ。協調切替の 3 つの順（譲渡・復帰・持ち主の終了） |
| §4 | 5b の「3 部品に試験表を渡す」、layer_present の巻戻し、5b DIRECT の復元 | 上の各行のとおり |
| §5 先行表 | 台帳の slot の照合。開始位置で戻りを分ける観測。f1 の実区間の通知の順。unmap 失敗の再解除と sweep。park の再 drain。DAC の復元。loader への試験表 | 今のコードの戻り（IO・LOST・後続 0）と、採用点・画素の観測 |
| §5 結線段 | 8 行を削除（窓 COPY の範囲不明 IO の 2 行、故障点ごとの閉鎖、故障時の dirty 通知、4面の期限、登録差替えと module pin、短い size、共通 u64 と GF u32 の時計）。残した行からも復元・隔離・再読・コピー回数・仮登録の観測と変異を外した | 利用者に見える画素と返り値の行 |
| §6 | 5a の「段0 native 表32B の保存」 | 内部の表のバイト数は固定しない |

### 埋めた欠け
- §2.1: S-I-6 の署名に出る struct layer_direct の宣言がどこにも無かった → §2.1 に宣言を置いた。head 別の作業域で、取得域の欄 take を足した。
- §2.1: 詳細2・3 が DIRECT の面と推定域を本票に渡す口が、台帳の start だけだった → layer_direct_add（面・範囲・access）に決めた。
- §2.1: layer_present の引数 io と layer_head.io の関係、layers が NULL の提供者の行の読み書きが決まっていなかった → 引数 io は提供者の present の接続の表（base_row/front_row を必ず持つ）、layer_head.io は部品の layers（NULL は SW）と決めた。
- §2.1: 部品が layers を渡す形が、詳細2 がやめた候補（packed_candidate）の末尾だった → 全提供者が持つ既存の GfxBackend の末尾の欄に決めた。
- §2.2: stop が着地を確認できない時の扱いが、grant 失効・隔離・受付閉鎖・drain 保持と箇所ごとに違い、持ち主が無かった → 既存の gfx2_adapter_lost で LOST にして予約を解放しない、の 1 つに決めた。
- §2.2: 親の休止・復帰・持ち主の終了で、組を誰がどの順で片付けるかが S-O-1 への参照だけだった → 3 つの順を本文に書いた。
- §2.1・§2.2: 持ち主の終了で組を探す鍵が無かった → overlay_state に SET を呼んだ owner の 1 欄を置き、それで引く。stop が失敗した時は装置の予約を残し、snapshot だけ drop する。
- §2.1: lock から unlock までの DIRECT の作業域の置き場と、finish が待つ f の出所が無かった → 置き場は layer_head の locked、f は finish の引数（submit は最新の発行済み f、unlock は 0）。同じ scan を指す別の sid の lock が locked を上書きしないよう、locked_surf の 1 欄で head ごとに 1 つに絞った（sol のレビュー r2）。lock が開いている間の同じ scan への DIRECT の submit も、同じ欄で BUSY にした（r3）。
- §2.1: 色の更新と層の再表示の前後と完了点 → DAC・LUT→層の再表示→色の影・lease・通知の確定、の 1 つ（詳細2 §2.6、詳細8 §2.5 と同じ）。
- §4: 先行する段（K1c・K1a・K1b・M2）が本票の何を使うかが書かれていなかった → 新設の型と関数は呼ばない。使うのは binding ごとの B と dirty、既存のカーソルの口、K0a の予約口の NOSYS だけ、と書いた。

### 後で削る候補（実装済みの試験）
コードと試験はこの棚卸しでは直していない。
- gfx2_layer_issue（tests/support/fixtures/gfx2/gfx2_layer_issue.c）: issue_failure と prefix_before_packet の期待 RED 3 件と「5b must read the product's started slot」の注記、registry の limits。開始位置で戻りを分けないので、今の戻りが正。
- gfx2_layer_completion: 期待 RED「no sparse completion notification before scan closure and failure record」、issue log の注記、__wrap_gfx2_dirty_add と confirmed[] の通知の観測、registry の limits。外す前に、成功した区間だけが clean になる事と、故障の時に adapter が LOST になる事を、5b の製品の接続（layer_present が書く実 binding の画素）の試験で採点する形へ移す。docs/tasks/DEFERRED_TESTS.md の GFX2-D5-COMPLETION-WIRE は、その持越しに書き換えてから閉じる。
- gfx2_layer_revoke: 変異 gfx2_layer_revoke_unlock_loses_stale・gfx2_layer_revoke_ordinary_lookup_first と、fixture の本人の再解除・sweep 後の列。sys/hal/gfx/v2/lock.c の、非公開の alias を旧 sid で再解除する枝（持ち主は S-O-3、詳細8）。
- gfx2_layer_park: 再 drain の観測（持ち主は S-O-2、詳細8）。
- gfx2_layer_dac: 期待 RED 2 件（reset の復元、失敗の後の同値 put）と registry の limits の二重故障。
- gfx2_layer_deadline: 期待 RED 2 件（半周期の上限、復元での期限の再生成）と registry の limits。
- gfx2_layer_module_inputs: 「three loader candidate tables」の後段の予告と registry の limits。ABI の増分の観測は残す。
