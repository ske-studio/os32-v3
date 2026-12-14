# gfx-lib2 詳細5　第6稿　保持型動画表示とカーソル

> 出所: gfx-lib2 の d5/DESIGN.final.md（2026-12-05、fable reviewer 全体承認、P1 0件）。
> 状態: **現行 (2026-12-06)** — 2026-12-05 の版が確定 (fixture 先行) (境目の表 SHARED v4 に合わせた r6、sol の確かめ CHECK.r6、PM が末尾の行を反映)。 2026-12-06 にユーザー指示でシングルタスクの棚卸しをして本文を書き換えた（末尾の節）。承認と確定は 2026-12-05 の版に対する物。この版は sol のレビュー r1〜r4（要修正）の直しと 2026-12-06 のユーザー決定 3 件を反映した所で、確定は再レビューの後。 2026-12-11 に、今の main（5868cf5）への埋め直しを入れた（sol の欠けの一覧 45 件。末尾の「今の main への埋め直し (2026-12-11)」）。枝番は §4、枝番ごとの受入は §5 の「枝番の受入（今の main）」。同じ日に sol の照合 r1（要修正。P1 3・P2 6）と r2（要修正。P1 5・P2 2）の直しを入れた（末尾の「照合 r1→r2 の変更」「照合 r2→r3 の変更」）。r3（要修正。P1 3・P2 1）の直しは、ユーザー決定（2026-12-11「4 回目で直して確定 (推奨)」）で往復を 1 回足して入れた（末尾の「照合 r3→r4 の変更」）。確定 (2026-12-11、sol 照合 4 回、ユーザー決定で 4 回目)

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
通常 S の ARGB8888 の割当（sys/hal/gfx/v2/surface.c（gfx2_surf_new））と S の CPU PUT/読取りは、詳細3 の段 C-2 で全機種に入る。5d は sys/dev/video/of_fb/of_fb_v2.c（shim_caps）を変えず、走査の形式は INDEX8 のまま。scan/mode の適合条件は各提供者で判定。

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
### 入口の門と段ごとの戻り（今の main）

§2 の本文を今の main（5868cf5）のコードに結ぶ。方針と公開の形は変えず、置き場・順・戻りを足す。略記を足す: U=userland/lib/gfx/v2、P=sys/platform/pc98/video、C=sys/dev/video/cirrus。断片の W・I は文書の記法で、kernel の中は u32・i32、公開ヘッダは unsigned long・int。枝番は §4、受入は §5 の「枝番の受入」。

**公開の型と宣言の置き場（5a-1）。**

- GFX2_VideoOverlaySet（88 B）・GFX2_VideoOverlayOff（16 B）は、詳細4 の 4a が作る os32_gfx2_video.h と gfx2_video.rs の末尾に足す。Frame は 4a の公開の型（GFX2_VideoFrame）、GXRect は sdk/include/os32/os32_gfx2_draw.h と sdk/rust/os32api/src/gfx2.rs の既存の型を使い、定義し直さない。size と offset の確かめは、今の sdk/include/os32/os32_gfx2.h の gfx2_chk_Caps と同じ形の typedef を 2 行。
- 番号（GFX2_EXT_OVERLAY_SET・GFX2_EXT_OVERLAY_OFF）は os32_gfx2.h と gfx2.rs に既にある。足さない。
- GX のカーソル 3 口の宣言は os32_gfx2_draw.h の末尾と、gfx2.rs の既存の extern "C" の並び。GX・GXSurface の Rust の型は gfx2.rs に既にある。
- gfx2_draw_extended の宣言は sdk/include/os32/os32_gfx2_ext2d.h と sdk/rust/os32api/src/gfx2_ext2d.rs に既にある（詳細3 の段 A）。5a は宣言を足さない。

**359 の code 4・5 の戻り。**

|段|入口の動き|
|---|---|
|5a-1|V/extended.c の正長の表に 4→88、5→16 を足す。順は adapter_status（未登録 INVAL→世代 STALE→LOST の IO→非 ACTIVE の NOSYS、S-R-1）→ header 8 B の写し（写せなければ INVAL）→ bytes が正長でなければ INVAL（8 B も）→ NOSYS。残部は読まず、check の値も見ない（実行未登録の NOSYS、S-L-0）。資源・queue・fence は不変。|
|5c-1|担当 gfx2_overlay_command（S-I-5 の 3 引数。詳細3 の C-3 が直した型）を結ぶ。担当が正長を copy_caller_bytes で 1 回写し、写せなければ INVAL。以後は下の「SET・OFF の門」。|

USER の生成 wrapper が範囲を見るのは header の 8 B まで（今の動き、S-C-1）。残部は wrapper が見ないので、正長を名乗って残部が読めない命令は、5a-1 では NOSYS、5c-1 からは担当の全体の写しが INVAL にする（USER も WM も同じ）。WM は sys/kern/exec/shell_service.c の wm_extended（詳細3 の C-3 が gfx2_wm_enter で包んだ形）から同じ gfx2_extended_for に入る。

**SET・OFF の門（5c-1。USER と WM で同じ順）。**

1. 正長の写し。check が 0・1 でなければ INVAL。
2. head が a->heads 以上か、提供者の enum_head で attached でなければ INVAL（無効な head）。
3. 呼び手が画面の持ち主でなければ BUSY。式は V/display.c の context の持ち主の判定と同じ（app_id が gfx_screen_owner() と違う、または DISPLAY_V1_PRESENT_OK() が偽）。呼び手は S-I-5 の caller の access から取る。
4. 形の検査（SET は fmt 1..5、filter 1..3、src は非空でフレームの中、target は正寸法、幅高さは 65535 以下）。外れは INVAL。
5. SET は video_plan_input（S-I-1）で Frame を 1 回解決する（世代は STALE、別の持ち主と lock 中は BUSY）。解決はこの 1 回で、以後の手順は解決済みの plan を使う。解決した各 plane の面が、その head の今の scan か保留の scan と backing で重なれば INVAL（§2.1「backing の照合」の layer_scan_head）。
6. check=1 はここで経路を判定して戻る。その head に binding が無いか、plan のどれかの plane が転送できない（詳細4 の planner が付ける経路が VIDEO_NONE）なら 0（HOW_NOSUPPORT）。ほかは layers の check（表が無ければ SW）の how を戻り値で返す（1 か 2）。待ち・確保・出力は 0。
7. check=0 の SET は、plan の各 plane を gfx2_cpu_begin（読取り、1000000 µs）で 1 回待つ。負なら IO（発行 0、SW の送り直し 0）。
8. 経路を 1 回判定する（手順 6 と同じ式）。HOW_NOSUPPORT になる物は NOSYS（待ちの失敗の IO が NOSYS より先）。
9. SET は、解決済みの plan から写しを取り（下の段落。layer_owner は LEDGER_OWNER_KERNEL。NOSPC は旧表示のまま）、layer_set（§2.1）で入れ替え、成功の後に旧 snapshot を video_drop_snapshot で返す。OFF は layer_set に「表示なし」を渡し、成功の後に snapshot を返す。未設定の OFF は 0・出力 0。返却の負は IO を返す（新しい表示は有効のまま）。

写しは解決をやり直さない。S-I-4 の video_snapshot は Frame を受けて中で解決するので、その中身を「解決」と「解決済みの plan から確保して写す部」に分け、SET は後者を video_snapshot_fill(&plan, &f, LEDGER_OWNER_KERNEL, &out) の形で呼ぶ（plan は手順 5 の解決の結果、f は SET の Frame、out は新しい overlay_state の image。待ちは手順 7 で済んでいる）。この口は詳細4 の 4b の持ち物（詳細4 の確定稿）。S-I-4 の署名は変えない（video_snapshot は、解決と待ちの後に同じ部を呼ぶ形で残る）。5c-1 は 4b の後に出す。動画の行は、overlay_state に SET の時に 1 回組んだ Blit（詳細4 の公開の型。code 7・148 B、f は SET の f、src・target は SET の値のまま、op=3、filter は SET の値、correct=0、dst は 0）を置き、合成器が video_sample_row(NULL, &image, &blit, x, y, count, argb) を呼ぶ（x・y は画面座標で、位相は clip 前の target の原点から数える。詳細4 の整数の式）。snapshot の行だけを読むので caller は NULL。この 2 点（caller が NULL でよい事、x・y が画面座標である事）は詳細4 の 4d の署名に属するので、これも詳細4 に送る。

**層を持つ head。** 層（動画とカーソルの組・B・layer_head）を持つのは、binding のある head（DRAW を取った head）だけ。bind する時点は今の 3 つのまま（S-O-4）で、SET とカーソルの口は bind しない。§2 の「SW 登録済み」の「登録」は、その head に binding がある事を指す。binding の無い head（raw だけで使う head）は次のとおり。

- SET・OFF: 照会は HOW_NOSUPPORT、実行は NOSYS。360 の now_sw・exact に数えない。
- raw のカーソル 3 口: 今のとおり装置の口（a->be の cursor_image・cursor_move・cursor_show）へ委譲する。寸法の検査は adapter の中の caps の値（今の V/display.c の式）。
- raw の present: 今のまま。

**360（5c-1）。** V/extended.c の gfx2_ext_caps_for が、code 4・5 と B(4,F,k) の 15 値を V/overlay.c の gfx2_overlay_caps へ渡す（5b までは今のとおり基本 4・5 は全 0、細分は INVAL）。

- hw: struct gfx_provider（sys/include/display_provider.h）に u8 overlay_hw を足す（kernel の側の提供者の表の欄で、詳細3 の ext2d_hw と同じ置き方。S-R-5 の「部品が渡す欄」には当たらない）。bit0 が YUY2・nearest の専用面、bit1 が停止口。sys/platform/pc98/gfx_selector.c の Trident の行だけ両方を立てる。B(4,1,1) の hw は bit0、ほかの 14 値は 0、基本 4 は bit0、基本 5 は bit1。5e の装置表を待たずに 5c-1 で入る。
- now_hw: attached で binding のある head について、layers の check が今の mode でその組に HW を返すかの OR（表が無ければ 0）。製品は 5e の後も全部 0（確認済みの mode が 0 件、§2.2）。
- now_sw・exact: attached で binding のある head が 1 つ以上あれば 1・1、無ければ 0・0。

**カーソルの 3 口（5d-1）。** 署名は今のまま（世代の引数を足さない）。binding のある head では V/cursor_layer.c が受ける。image の順は次のとおり。

1. V/display.c の context（持ち主の判定つき。今の順: 呼び手 → a・head の INVAL → 非 ACTIVE の NOSYS → LOST の IO → 持ち主でない BUSY）。世代の引数が無いので、LOST の間は入口の IO で、STALE は返さない（S-F-2）。
2. binding が無ければ装置へ委譲（上の段落）。
3. image の面の解決（cursor_layer.c の static の口。gfx2_surf_get は使わない）。sid が 0 は INVAL。枠が FREE か sid が違う（解放済み・世代違い）は STALE。alias は INVAL。owner が呼び手と違えば BUSY。LOCKED は BUSY。LOST は IO。CLOSING・QUAR は STALE。
4. 形式が ARGB8888 でない、adapter が違う、w・h が 1..64 の外は INVAL。
5. gfx2_cpu_begin（読取り、1000000 µs）。負なら IO。
6. 最後の有効バイトまで読み、どれかの画素で色の成分が A を超えれば INVAL（旧画像・位置・可視は不変）。
7. LEDGER_OWNER_KERNEL のページに行ごとに詰めて写し（NOSPC は旧画像のまま）、layer_set で入れ替え、旧ページを返す。

move は全 i32 を受ける。show は 0・1 のほか INVAL、画像なしの show(1) は INVAL、show(0) は冪等。公開の caps（V/caps.c の gfx2_caps が返す写し）は、5d-1 から cursor_w・cursor_h を 64、cursor_fmt を ARGB8888 の bit にする。adapter の中の caps は提供者の値のままで、binding の無い head の委譲の検査に使う。通常 S の ARGB8888 は詳細3 の段 C-2 で全機種に入っているので、of_fb の shim_caps は変えない（走査の形式は INDEX8 のまま。ARGB8888 の S を mode_set・flip に渡すと今のとおり INVAL）。PM の画素は B,G,R,A のバイト列で、両 CPU の探針はバイトの配列で渡す（W に詰めて渡さない）。

**GX の包み（5a-2）。**

- gfx2_draw_extended の実体は U/extended.c の 1 つ（詳細3 の F-3a）。5a-2 はそこに code 4・5 の枝を足す（約 12 行）。dst・src・aux のどれかが NULL でなければ INVAL。cmd の bytes が 88・16 でなければ INVAL。check（cmd の先頭から 8 B 目の W）が 1 なら flush も待ちもしない。0 なら gx_sync（flush → 保存 f を 1 回待つ → 成功で保存 f を 0、S-Q-1）。その後 GX_CALL(g, extended, g->a, g->ag, cmd) を 1 回呼び、戻りをそのまま返す（NOSYS を T に回さない。保持表示に GX の側の SW は無い）。gx_sync が負ならその rc を返し、dispatch は 0 回（S-Q-2。STALE の後に query で切り分けない）。code 3・7 は gfx2_draw_extended に枝を持たない。詳細4 の専用の入口（gfx2_video_upload・gfx2_video_blit）が受ける。
- 新設 U/layers.c（約 35 行）にカーソルの 3 口。gfx2_draw_cursor_image は、gx_live(g) → image が同じ所有 GX の通常面である事（gx_surface_live。screen は INVAL）→ gx_sync（image に積んだ描画を先に確定する）→ GX_CALL(g, cursor_image, g->a, head, image の sid) を 1 回。move・show は gx_live の後に GX_CALL を 1 回で、flush しない。戻りは kernel の戻りのまま（5d-2 までの WM は欄 25〜27 の予約の NOSYS、USER は今の装置への委譲の戻り）。
- Rust の宣言は S-Q-3 と同じ形（GX と面は *mut、cmd は *const、戻りは i32）。

## 2.1　確定下絵と合成の境目

各 binding は一つの論理確定画像 B を所有する。DRAW と B は別の像で、B と可視状態は head 別（置き場は下の「B の持ち主」）。B は最終色変換前の確定番号または packed 画素。物理 front は B の表示先。4面は提供者内で番号を読み出し端ビットを保存する。of_fb は論理番号を持ち、固定 CLUT 変換と保護行の加算を出力時に一度行う。
詳細2 §2.4 の dirty bitset は binding が所有。DRAW は head ごとに 1 枚で、成功通知（rows、submit の完了を含む）の先はその DRAW の binding の bitset の 1 つ。clean は present 先の bitset のみ。bind/flip は選択 scan の backing 識別子・byte 範囲を全兄弟の現在および保留 scan と比較し、重複なら予約・物理発行前 BUSY。候補は着地または取消確認まで保留として扱う。
of_fb は全論理画面分の B（HAL が持つ）と合成済み番号 saved（提供者が持つ今の 1 枚）を別に持つ。front_row は変更 lane だけを saved に入れ、端の物理語は隣接 lane を saved から選んで CLUT 写像、保護・遮蔽 lane は現物、padding は保存。origin・保護行は詳細2 §2.4 の規則。OSRI 解除時は saved のみ再提示する（今の sys/dev/video/of_fb/of_fb_osri.inc の osri_transfer の、binding があれば saved から出す枝。新しい口は足さない）。

共通合成器は HAL の確定の入口が呼び、提供者は行の出力口を渡す（標準4面だけは、組み込みの提供者の present が合成器の行の口を呼ぶ。下の「呼出しの向き」）。packed の登録元は [境目の表 v4](GFX_LIB2_SHARED.md) の S-R-5。描画用 rows(write=0) は DRAW の読取りに使う。
~~~c
/* 5b-1 V/layer_private.h、新設の内部型。宣言はこの順。pages は §3 の owner/pfn/n と有効バイト数。
 * 内部の型と表は版・size の欄を持たない。欄を足す時は宣言の末尾に足し、kernel と部品を作り直す。 */
struct gfx2_surf; struct gfx2_rect; struct gfx2_adapter; struct gfx2_binding;
struct video_read_view; struct overlay_state;   /* 中身は詳細4 の V/video.h と 5c-1 の V/overlay.h */
struct layer_pages { W owner,pfn,n,bytes; };
struct layer_video_params { GXRect src,target; W filter; }; /* SET 入力の値コピー */
struct layer_colors { W logical[256], dac[256], count; };
struct layer_res { void *device_res; W issued; }; /* issued: 最初の表示レジスタ書込みを済ませた */
struct layer_candidate { W mode, kind, how, visible; GXRect box,clip; struct layer_video_params params;
    I x,y; W w,h; const struct layer_colors *colors; const struct video_read_view *video;
    struct layer_pages cursor; }; /* video は状態交換まで借用。cursor はカーソルの画像のページ（n が 0 なら画像なし）、w・h はその寸法 */
struct layer_head;
struct layer_direct_head { struct layer_head *head; struct gfx2_surf *scan;
    struct layer_pages *stage; GXRect take; W access, mapped, publish_rw, stopped_layers; };
/* 1 回の lock または submit の間だけの作業域。heads は adapter の head 数まで。発行の台帳は持たない。 */
struct layer_direct { struct layer_direct_head heads[2]; W nheads; };
struct layer_io { /* 内部表、部品所有（HW の層）。bind_screen の ctx を各欄に渡す。dl_us は装置の待ちの上限 */
    void (*bind)(void *provider,W head,void *bind_ctx,struct layer_head *h);
    void (*unbind)(void *bind_ctx);
    int (*check)(void *bind_ctx,const struct layer_candidate *,W *how);
    int (*prepare)(void *bind_ctx,const struct layer_candidate *,struct layer_res *,W dl_us);
    int (*display)(void *bind_ctx,const struct layer_candidate *,struct layer_res *,W dl_us); /* 候補の画像・位置・可視で出す */
    int (*stop)(void *bind_ctx,struct layer_res *,W dl_us);
    void (*release)(void *bind_ctx,struct layer_res *);
};  /* 行の読み書き（base_row・front_row）は native_ops の末尾（下の「呼出しの向き」） */
struct layer_head { W a,ag,head; struct gfx2_binding *bind; void *bind_ctx; const struct layer_io *io;
    struct layer_pages base; W base_pitch,cpp; unsigned char *row; W done;
    /* base: packed の B（標準4面は n が 0）。row: 行の作業域。done: 直前の layer_present が B に採用した行数 */
    struct layer_colors colors; struct layer_candidate current[2]; struct layer_res res[2]; /* [0] 動画、[1] カーソル */
    struct overlay_state *overlay; W cursor_owner;   /* cursor_owner: image を呼んだ owner */
    struct layer_direct locked; struct gfx2_surf *locked_surf; };
    /* locked: DIRECT の lock から unlock までの作業域（項は 1 つ。add・begin・finish にそのまま渡す）。locked_surf: lock した面、NULL は空き */
int layer_head_new(struct gfx2_adapter *a,W head,struct gfx2_binding *next);
void layer_head_adopt(struct gfx2_binding *old,struct gfx2_binding *next);
void layer_head_free(struct gfx2_binding *b);
void gfx2_layer_lost(struct gfx2_adapter *a);
int layer_present(struct layer_head *h,const GXRect *r,const void *candidate,W pitch); /* candidate が NULL なら DRAW を rows で採る */
int layer_repaint(struct layer_head *h,const GXRect *r);
int layer_rows_hit(const struct layer_head *h,I y0,I y1);        /* 合成が要る箱（SW の層・HW の動画の鍵）が行の範囲に当たるか */
void layer_compose_row(struct layer_head *h,I x,I y,W n,unsigned char *px); /* B の形式の n 画素に層を重ねて書き戻す */
/* DIRECT。D2/3 が面ごとに add、最初の発行の前に begin、束の最後に finish を呼ぶ */
int layer_direct_add(struct layer_direct *d,struct gfx2_surf *s,const struct gfx2_rect *range,W access);
int layer_direct_begin(struct layer_direct *d,W dl_us);
int layer_direct_finish(struct layer_direct *d,int rc,W f,W dl_us); /* f: 待つ fence。無ければ 0 */
~~~
layer_colors は候補の論理表・実効 DAC 表と有効数、layer_candidate は head の mode/clip、色、snapshot、位置、可視要求、層種。check は純照会、prepare は私有予約・転送のみ。layer_res は装置予約と発行済みの印を持つ。display/stop は同じ予約を取り、dl_us までに着地を返す。release は未発行の時か、stop が成功した後に呼ぶ。stop が着地を確認できない時は装置の故障で、§2.2 のとおり adapter を LOST にし、予約を解放しない。行の読み書き（base_row・front_row）は native_ops の末尾の 2 欄で、全提供者が front_row を必ず持つ。layer_head.io は部品が渡した layers で、HW の層を持たない提供者では NULL。NULL の時は check を SW として扱い、物理操作は呼ばない。
色の適用は詳細2 §2.6 の口が行う。順は 1 つ。詳細2 が全対象 head の DAC・LUT を書く→本票が新表で全 enabled head の層を再評価して再表示する→その全部が成功してから、詳細2 が色の影・lease・通知を確定する。DAC・LUT の書込みと層の再表示のどちらの失敗も、詳細2 §2.6 のとおり成功通知0・IO で、adapter は LOST になる。本票は色の巻戻しの口と像を持たない。
layers の渡し方は [境目の表 v4](GFX_LIB2_SHARED.md) の S-R-5。部品（Trident・GF）は、詳細2 §2.1 の native_ops と同じく、既存の GfxBackend（sys/include/gfx_hal.h）の末尾に layers の欄を足して渡す。HW の層を持たない提供者（4面、PEGC、Cirrus、of_fb）は NULL で、共通の SW 合成だけを使う。layer_io は版・size の欄を持たない。部品の表は、読み込み時の module ABI の世代の照合（sys/kern/module/module_image.c の module_image_header、module_abi_gen と ops_version）を通った部品の物をそのまま使う。loader と受け手は、表ごとの版・size・全域・callback の text 番地を確かめない。世代の入力は §4 の 5b-1 で揃える（layer_private.h を Trident・GF の contracts と *_DEF_SOURCES に足す）。部品を外す時は既存の gfx2_adapter_unregister（sys/hal/gfx/v2/backend_reg.c）が adapter を LOST にし、以後は layer_io を呼ばない。layers のための module pin は持たない。

binding が layer_head と B を所有し、candidate の画像は遷移中の新組または head の現組が所有する。layer_present は選択済みの候補を同期合成し、成功した行の単位で B に採用する（packed は HAL の B、標準4面は提供者の saved）。入口は採用済みの行だけ dirty を消す。layer_repaint は B から再表示し dirty を変えない。

|確定入口|候補と成功時の clean 先|
|---|---|
|packed raw DISPLAY SHADOW|sys/hal/gfx/v2/display.c（gfx2_present） の旧 shadow/CLIENT 系の画素と対象 DISPLAY の raw dirty を使う。raw の範囲管理だけを更新。DIRECT の raw present は context・grant の後に DISPLAY の alias を探し、あれば 0、欠ければ今の INVAL（display.c の gfx2_present の順のまま）。|
|4面 raw|gfx2_present(DISPLAY) は grant が通った後、DISPLAY の alias があれば 0、欠けていれば今の INVAL（詳細1 §2.3）、物理出力・B・dirty 不変。旧 gfx_present_dirty は CLIENT/旧 dirty から機種の端 bit 保存経路へ送り、旧 dirty のみ更新。|
|present_draw／これを用いる SDK・窓 COMMIT|選択 binding の DRAW/dirty の実交差から候補を採り、その binding の DRAW dirty だけ clean。|
packed は一行の連続 span ごとに取得→合成・同期→B 採用→clean（合成が要る箱に当たらない行の帯は、提供者の今の present を矩形のまま 1 回呼び、成功の後に B へ写す。下の「確定の単位」）。front_row が失敗した時、下絵の span の扱いは詳細2 §2.4 に従う。本票は層のための復元を足さない。成功済みの行は B と clean に採用したまま、失敗 span と後続を dirty に残し、元の rc を返す。CPU が VRAM に直に書く提供者（4面、PEGC、of_fb など）の front_row は途中で失敗しない。装置の待ちを伴う提供者の IO は装置の故障で、既存の経路（sys/hal/gfx/v2/fence.c の gfx2_adapter_lost と failed_upto）で adapter が LOST になる。raw の旧外接 dirty は表現できる成功帯だけ縮める。4面の部分 store は開始した一区間を途中で打ち切らず、全4面の端 bit 更新→WP 復元→saved 採用まで完走する。全面交差の順は詳細1 §2.3 の手順3 に従う。binding を持つ head の公開 flip は BUSY（詳細2 §2.5）なので、層の側に flip の経路は無い。mode_set の後は、新しい binding の B（0 で始まる）に現層を合成する。 4面では部分 store の物理端 bit に候補 B＋動画＋cursor、saved の同じ mask に候補 B だけを入れる。全面交差は WP=裏で全4面を候補 B＋現層から埋め、既存の帰線待ちの後に DP を発行し、saved に候補 B 全面を採用して clean。4面は OUT と store だけで失敗しないので、本票は DP の前後の失敗と復元の経路を持たない。

下から B → 不透明動画 → cursor。動画の各行は詳細4 の video_sample_row に snapshot の view と src,target,filter を渡す。返った RGB を表示形式へ一度量子化。カーソルの下色はその位置の確定番号または動画の量子化済み画素を展開した RGB。各成分 out=min(255,pm+(under*(255−alpha)+127)/255)、整数除算。alpha=0 は元の番号・packed 値をそのまま保つ。INDEX8 と4面は session 色表で二乗距離最小・同点は小さい番号、他は詳細3の量子化。OSRI は of_fb 提供者の最終遮蔽で、合成済みの変更を saved へ送り、解除時に現内容が現れる。

SET は宛先 scan と backing が重なる入力を拒否する。取得には [境目の表 v4](GFX_LIB2_SHARED.md) の S-I-1〜S-I-4 を使い、元 src/target/filter を候補と overlay_state に値で保存する。present・色交換・親復帰ごとに元 target と現 head・要求域から clip を求め、保存した三値と補正なしで Blit を組む。共通 sampler は snapshot の詰めた行を読む。

レイヤー交換は操作層と経路・可視性の変わる全層の旧矩形と新矩形を個別に clip し、その和集合だけ再表示（重なりは一度）。同 head の残る層も毎回同じ順で重ねる。色変更は詳細2・8の全表更新の一部として、新表で全 enabled head の索引・cursor 色・動画色を再評価する。確定番号は保存。色の書込みの失敗は詳細2 §2.6 に従う。GX の GET は DRAW を返す。

DIRECT の入口は V/lock.c の lock/unlock と V/submit.c の面解決後・emit 前、出口は CPU end と V/fence.c の完了確認。DISPLAY alias、DIRECT で同 backing の CLIENT、flip で scan になった通常 sid を backing と範囲で判定。DRAW 等の独立面は通常経路。先行する writer・scan の fence は既存の待ち（gfx2_cpu_begin・gfx2_surf_quiesce）で待つ。口は同期で、戻った時に終わっているので、binding ごとの排他は持たない。lock から unlock までの間は、既存の面の状態（LOCKED）と、その head の layer_head の locked（取得域・止めた層・staging）を使う。面の LOCKED は sid ごとなので、同じ scan を指す別の sid（DISPLAY の alias と、flip で scan になった通常 sid）の lock は互いに見えない。そこで locked の隣に、lock した面の 1 欄（locked_surf。NULL は空き）を置く。locked_surf が NULL でない head に当たる DIRECT の lock は、物理に触る前に BUSY を返す。1 つの head の DIRECT の lock は同時に 1 つで、置き場は head ごとに 1 つで足りる。lock が開いている間は、その head の scan の backing に当たる DIRECT の submit も、走査1（発行の前）で BUSY にする。submit の面の LOCKED の判定（sys/hal/gfx/v2/submit.c）は sid ごとなので、別の sid から同じ scan に書けてしまい、unlock の時に古い staging がその書込みを上書きするため。判定は同じ locked_surf の 1 欄で、範囲は比べない。lock は add→begin の結果を locked に置き、locked_surf に面を入れて戻る。unlock は、面が locked_surf と同じ時だけ locked から finish して locked_surf を NULL にする。その面の強制の解除（owner の終了と leave の gfx2_lock_revoke）も、同じ面なら locked_surf を NULL にする（finish は呼ばない。止めた層は [境目の表 v4](GFX_LIB2_SHARED.md) の S-O-1 の片付けが扱う）。submit の束は呼出しの中で終わるので、スタックの struct layer_direct を使う。
READONLY/RW は B の有効画素、DISCARD はゼロで staging を初期化し、padding・ページ末尾はゼロ。DONOTWAIT で未完 fence は BUSY。正常 RW は変更域（不明なら全面）を同期合成して B に採用する。転送の失敗は present と同じ扱いで、旧 B への書き戻しはしない。map・unmap の失敗の扱いは [境目の表 v4](GFX_LIB2_SHARED.md) の S-O-3、退出時に実行する既存入口は S-O-2。
DIRECT submit は全 op の src/dst を layer_direct_add に渡す。layer_direct_add は面を backing と byte 範囲で全 head に照合し、交差する現 binding を重複なく集め、読取り・書込み・停止する層・取得域（take）を struct layer_direct に head 別に記録する。D3 は面座標の推定域を渡し、不明なら全面を渡す。layer_direct_begin は確保と先行する fence の待ちを先に済ませる。そのあと全 head の該当 HW を停止し、読書き域、停止層の旧箱、完了後の取得域を純粋な B に戻す。最初の op の発行はその後。成功範囲が事前に限定できず全面取得し得る dst は範囲外の SW 層も含めて全面を戻す。確保の失敗（NOSPC）と待ちの失敗は層を外す前なので、発行0でそのまま返す。層を外す途中の失敗は装置の故障で、IO を返して発行0。
DIRECT の束は発行の台帳を持たない。発行済みで未完の命令が触る面は、既存の面の last_read/last_write（sys/hal/gfx/v2/fence.c の gfx2_fence_commit が付ける）と scan 参照が、完了まで解放を止める。口が同期で戻った時に束は終わっているので、束ごとの記録は struct layer_direct で足りる。layer_direct_add・layer_direct_begin・layer_direct_finish の宣言は [境目の表 v4](GFX_LIB2_SHARED.md) の S-I-6、発行と失敗の戻りは S-F-4、S-F-5（詳細3 §2.3 の手順6）。emit、commit 内 kick、束末 kick、依存待ち、finish 待ちのどの故障も、既存の同じ経路（gfx2_fence_commit_fail・gfx2_adapter_lost）に入る。成功 DRAW の dirty はその DRAW の binding に通知する（今の gfx2_dirty_mark）。
layer_direct_finish は、引数 f（束の最後の fence）を既存の待ちで待つ。submit は実行の後の最新の発行済み f を渡し、unlock は 0 を渡す（待ちなし）。束の中の fence を layer_direct の側で覚える事はしない。正常終了と、後続の op が副作用前に拒否された時（emit の INVAL か NOSYS、詳細3 §2.3 の手順6）は、完了した scan 書込みを head 別の取得域から B に取り込む。読取りだけの head は旧 B のまま。全対象 head の層を再合成し、止めた HW 層を再発行する。後続未発行なら元 rc と prefix の done/fence を返し、その更新を維持する。
発行後の故障と、prefix の kick・待ちの故障は装置の故障で、adapter は既存の経路で LOST になる。未完の書込みがある面は gfx2_adapter_lost が LOST にする。layer_direct_finish は取り込み・再合成・復元をせず、元の rc と done/fence をそのまま返す。以後の口は IO か STALE を返す。DRAW ごとの隔離の状態と、新しい DRAW を bind し直して続ける経路は持たない。窓 COPY の失敗の扱いは [境目の表 v4](GFX_LIB2_SHARED.md) の S-C-2。

### 今の main での形（5b: 型・B・確定・DIRECT）

§2.1 の本文を今の main に結ぶ。持ち主・関数・順・戻りを足す。

**型の順と置き場（5b-1）。** V/layer_private.h は上の断片の順で宣言する（layer_direct_head は layer_head より前。video_read_view・overlay_state・gfx2_binding はポインタでしか持たないので前方宣言だけ）。5b は詳細4 のヘッダに依らない。overlay_state の中身は 5c-1 の V/overlay.h に置く（HAL の中だけが取り込む。部品は取り込まない）。Trident の層の表が snapshot の view を読む 5e-2 で、V/video.h を Trident の contracts と TRIDENT_DEF_SOURCES に足す（S-R-5 の規則）。

**B の持ち主。**

|提供者|B の置き場と形式|始まり|返す所|
|---|---|---|---|
|PEGC・Cirrus・Trident・GeForce・of_fb|HAL が layer_head の base に持つ。形式は transfer_fmt、pitch は幅×cpp（詰めた行）、bytes は pitch×高さ。ページは pgalloc_alloc_n_owner（V/sysmem.c の gfx2_sysmem_alloc と同じ引数。owner は LEDGER_OWNER_KERNEL）。|0|失効の手（gfx2_binding_invalidate）|
|標準4面|提供者の今の saved（4 面の形）。base の n は 0。|今のとおり bind の時の front の写し（P/planar_mode.c）|今の planar_release|

of_fb は、B を HAL が持ち、提供者の saved（O/backend_of_fb.c の今の 1 枚）は合成済みの論理番号として残す（端の lane・OSRI の解除・色の再表示が読む。持ち主は今のまま提供者）。行の作業域（候補の行・合成の行・動画の ARGB の行）は、layer_head_new が kmalloc で 1 回取る（幅×(2×cpp+4) B）。B と作業域の確保は bind の確保の並びに入り、失敗は物理を変える前の NOSPC（S-O-4）。

**呼出しの向き。** 部品（Cirrus・Trident・GF）は kernel と別リンクなので、部品から共通合成器を呼ぶ import は足さない。HAL が、今の native_ops と同じ向きで提供者を呼ぶ。足す欄は native_ops（V/draw_bind.h）の末尾の 2 つ。draw_bind.h は 3 部品の contracts に既に入っているので、宣言の変更は module ABI の世代に入る。

~~~c
int (*base_row)(void *ctx,I x,I y,W n,void *out);        /* 標準4面だけ。saved を 1 画素 1 番号で読む。ほかは NULL（HAL の B を読む） */
int (*front_row)(void *ctx,I x,I y,W n,const void *in);  /* 全提供者。transfer_fmt の n 画素を今の front の (x,y) へ出して同期する */
~~~

gfx2_adapter_register（V/backend_reg.c）の native 表の確かめに front_row を足す（5b-2）。

|提供者|front_row の中身|
|---|---|
|PEGC|gfxsync_write_rows（1 行）→ gfxsync_flush。今の present と同じ口。|
|Cirrus|wab_cirrus_wait_idle の後、線形の front（cirrus_display の front）の該当の番地へ CPU で n B。|
|Trident|T/present.c の tri_transfer の後半（VRAM の範囲の確かめ → tri_packed_sync → trident_sync_bind → gfxsync_write_rows → gfxsync_flush）を tri_front_rows に分け、tri_transfer と front_row の両方が呼ぶ。|
|GeForce|G/gf_draw_transfer.c の gf_draw_present の S の枝（front の形式の確かめ → 期限 → front の off があれば gf3_upload、home は gf_draw_home）を static の 1 関数に分け、gf_draw_present と front_row が呼ぶ。front は呼ぶたびに今の head の front を読む。|
|of_fb|O/backend_of_fb.c に of_fb_row を足す。saved の該当の行へ n B を写してから、今の transfer を 1 行で呼ぶ（lane・保護行・OSRI の遮蔽・CLUT の写像は今のまま通る）。|
|標準4面|HAL が 8 画素の境界に広げた区間で呼ぶ。番号を 4 面の byte に詰め、表示中の bank の該当の byte へそのまま書く（saved は書かない）。失敗しない。|

標準4面は kernel に組み込みの独立した提供者（票 §0 の Q1）なので、DRAW の確定だけは提供者の present（pc98_native_present）が今の形のまま受け、その中から共通合成器の行の口を呼ぶ（下の「標準4面」）。部品が渡す HW の層の表（GfxBackend の末尾の layers、S-R-5）は 5b-1 で欄だけ足し、Trident・GF の部品は 5e まで NULL のまま（HW の層なし＝SW）。5b の受入で非 NULL の表を渡すのは host fixture の模型の提供者で、製品の表の持ち主は 5e-2（Trident）・5e-3（GF）。

**head の寿命（5b-1）。**

|所|呼ぶ物|する事|
|---|---|---|
|gfx2_bind_prepare・gfx2_bind_draw（dirty と alias の確保の後・bind_screen の前）|layer_head_new|layer_head・B・行の作業域を取り 0 で埋める。寸法と形式は mode の w・h・fmt から決める（fmt が 0 の標準4面は B を取らず、行は 1 画素 1 B）。標準4面の bind_screen は中で物理の mode を変えるので、確保は必ずその前（gfx2_bind_draw では gfx_reinit_surface_roles の前）。失敗は作った物を返して NOSPC（物理は不変）。bind_screen が負なら、今の巻戻しの中の失効の手が返す。|
|gfx2_bind_commit・gfx2_bind_draw（旧 binding を失効させる前）|layer_head_adopt|旧 head の組（overlay と current の 2 つ。カーソルの画像のページは current の中）を新 head へ移す。旧の res は空（HW の層は切替の前に止めてある。§2.2「mode の切替」）。layers があれば bind を呼び、layer_head の io に入れる。|
|gfx2_binding_invalidate（失効の手）|layer_head_free|adapter が OK なら、発行済みの HW の層を上から stop → 成功で release（stop の失敗は gfx2_adapter_lost で、release は呼ばない）→ unbind。次に、残っている組の snapshot とカーソルのページを返し、B・行の作業域・layer_head を返す。adapter が OK でない時は layer_io を呼ばず、CPU の側の返却だけ。|
|gfx2_bind_abort|（gfx2_binding_invalidate の中）|公開前の新 binding は組を持たない。B と作業域を返すだけ。|
|gfx2_adapter_lost（V/fence.c。世代を進めた後）|gfx2_layer_lost|その adapter の全 head と保管中の組の snapshot・カーソルのページを返し、欄を NULL にする。layer_io は呼ばず、layer_res（装置の予約）は残す。以後の失効の手は返す物が無いので、二重に返さない。|
|gfx2_adapter_unregister|今の順のまま（LOST → 失効 → 返却）|LOST が先なので layer_io は呼ばれず、unbind も呼ばない。提供者の bind は、前の head の記録を無条件に置き換える。|

**確定の単位（5b-3）。** V/draw_dirty.c の present（gfx2_commit_bound が、全部 dirty の矩形か 1 行の区間ごとに呼ぶ今の形）が、提供者の present の代わりに layer_present(h, r, NULL, 0) を呼ぶ。layer_present は矩形を上から、合成が要る箱に当たらない行の帯と当たる行の帯に分ける（layer_rows_hit）。合成が要る箱は、SW で重ねる層の箱と、HW の動画の箱（front に比較の鍵を保つ。通常の present に通すと DRAW の画素が鍵を上書きする）。HW のカーソルの箱は入らない。

- 当たらない帯: 提供者の今の present を、その帯の矩形のまま 1 回呼ぶ（Cirrus の VRAM 内の複写、GeForce の V からの COPY は今のまま）。成功の後、packed は rows の読取りで同じ帯を B へ写す（S の DRAW は複写で失敗しない。V の DRAW は読戻し 1 回）。front を出した後のこの読取りの負は、rc の種類に依らず装置の故障として扱う（gfx2_adapter_lost、戻りは IO、その帯は done に数えない）。front だけが進んで B と clean が追いつかない状態は adapter の LOST で終わり、binding は失効して、回復の mode_set が B と DRAW を 0 から作る。標準4面は present の中で saved が更新済み。
- 当たる帯: 1 行ずつ、rows の読取りで DRAW の区間を候補の行に採る → 写しに layer_compose_row で層を重ねる → front_row → 成功した行の候補を B の行へ写す。

採用した行数を layer_head の done に置く。present は、戻りに依らず、矩形の上から done 行だけ dirty を消す（負なら、それより下は dirty のまま）。負 rc の扱いは今の式のまま（INVAL・NOSYS・BUSY・NOSPC 以外は gfx2_adapter_lost）。HW の動画の箱（current の how が HW の動画）には、合成器が鍵の値 0 を置く（全形式で 0。Trident の RV16 の比較鍵と同じ値）。層を持たない head と、層がどれも表示されていない head は、全部が「当たらない帯」で、足されるのは B への写しだけ。詳細3 の D-c が rows と present の前に置く gfx2_draw_wait は、今の位置のまま layer_present の前に 1 回。

**raw の present（5b-3）。** V/display.c の gfx2_present は、binding のある head では、出力の所（機種の push と gfxsync_write_rows）を layer_present(h, r, DISPLAY の alias の kva の該当の番地, alias の pitch) に替える（SHADOW の DISPLAY の alias は CLIENT の画素を指す。V/v1_bridge.c の今の形）。binding の無い head は今のまま。候補が非 NULL の時、layer_present は全部の行を 1 行ずつ front_row で出し、成功した行を B に採用する。raw の dirty は外接矩形 1 つで穴の情報が無いので、「穴は不変」は DRAW の bitset の経路だけの受入にする。途中で負になった時、成功した上の行は B と front に採用したまま。外接の dirty は、出した矩形が dirty の左右の全幅に当たり上辺から始まる時だけ、done 行ぶん上辺を縮める（今の「全幅の帯だけ縮める」規則のまま。ほかは不変）。負 rc の扱いは DRAW の経路と同じ。標準4面の raw は今のまま（0・出力 0）。

**標準4面（5b-5）。** P/planar_present.c の pc98_native_present の中で、行ごとに layer_rows_hit を見る。当たらない行は今のまま。当たる行は、区間を 8 画素の境界に広げ、mask の中は draw、外は saved から 1 画素 1 番号の行を作り、layer_compose_row で層を重ね、4 面の byte に詰めて front へ書く。saved には今のとおり mask の中の draw だけを入れる（層は入れない）。全面（DP の経路）は、裏の bank を draw で埋めた後、当たる行だけ同じ手で合成した byte を上書きし、今の帰線待ち → DP → saved に draw 全面、の順。層の移動・表示・消去（layer_repaint）は、HAL が 8 画素の境界に広げた区間で base_row（saved を番号で読む）→ 合成 → front_row。旧 present（P/gfx_vram.c の _flush_dirty_queue の binding のある枝）は、今のとおり CLIENT を front と saved に書いた後、書いた矩形ごとに layer_repaint を 1 回呼ぶ（層が当たる行だけ出し直す）。旧 API の側に足すのはこの 1 つ。

**layer_set と再評価（5b-4）。** 層を入れ替える口は V/layer_head.c の layer_set の 1 つで、5c-1 の SET・OFF と 5d-1 のカーソルが呼ぶ（5b-4 の受入は host fixture が直に呼ぶ。5b-3 の受入は fixture が layer_head の current に候補を直に置く）。

~~~c
int layer_set(struct layer_head *h,W kind,const struct layer_candidate *next,W dl_us); /* kind: 0 動画、1 カーソル */
int layer_reeval(struct layer_head *h,W dl_us);   /* 今の mode・色・位置で両方の層を layer_set し直す */
int gfx2_layer_recolor(struct gfx2_adapter *a,W first,W count,const W *effective);
~~~

layer_set の順は §2.2 の遷移の項のとおりで、今の組（current・res）は同期の成功まで書き換えない。(1) 候補の組を作る。current の写しの kind の側を next に替え、両方の層の経路を決め直す（表示なし・箱が空なら物理なし。layers があれば check、無ければ SW。§2.2 の優先順位の規則で動画を SW に選び直す。経路が変わる他方の層も同じ遷移に入れる）。(2) 候補が HW の層は必ず prepare を通す（副作用前の NOSPC・NOSYS は SW に選び直す）。予約が固定で取り直さない層（GeForce・Trident のカーソルの HW→HW の更新）も、ここで候補を検証する。その時は今の res の写しを渡し、prepare は検証だけして新しい予約を取らない。ここまでの負は、新しく取った予約を release して返す（表示と今の組は不変）。(3) HW でなくなる層と、別の予約に入れ替わる層の、発行済みの HW を上から stop → release。同じ予約を使い続ける HW→HW の層は止めない。(4) 旧箱と新箱を clip した和を、候補の組で出し直す（重なりは 1 回）。(5) 候補が HW の層を display（候補を渡す。同じ予約の更新は、display が候補の画像・位置・可視で出し直す）。(6) 全部が成功した後に、current と res を候補の組に入れ替えて 0 を返す。(3) から後（停止か出力に着手した後）の負は、rc の種類に依らず gfx2_adapter_lost で IO にする（stop・出し直しの front_row・display のどれも同じ）。旧の層を止めた後に旧の組だけが残る結果は無い。新しい像（snapshot・カーソルのページ）の持ち主は、layer_set が 0 を返すまで呼ぶ側（V/overlay.c・V/cursor_layer.c）。0 の後に呼ぶ側が layer_head の欄（overlay・cursor_owner）へ移し、旧い像を返す。負の時は呼ぶ側が新しい像を返す。旧い像は、(2) までの拒否なら今の組のまま、(3) から後の負なら LOST で gfx2_layer_lost が返し済み（current は候補に替わっていないので、返るのは旧い像だけで、新しい像と二重にならない）。合成の中身は組を引数に取る static の 1 つで、公開の layer_compose_row・layer_repaint は今の組を渡す包み。layer_repaint は、区間ごとに B の行（packed は base、標準4面は base_row）→ 合成 → front_row で、dirty と B を変えない。layer_reeval は、今の組を候補にして同じ遷移を 1 回通す。

色の更新は V/session_palette.c の gfx2_palette_update の 2 つの枝（提供者の apply_palette の枝と、be の palette の枝）で、装置の書込みが成功した後・色の影（gfx2_pal_set と palette_shadow_set）の前に gfx2_layer_recolor を呼ぶ。recolor は、binding のある各 head の layer_colors を「今の影に、渡された実効の表を重ねた物」にし（logical と dac は同じ表）、layer_reeval を呼ぶ。装置の書込みの後なので、recolor の負は rc の種類に依らず gfx2_adapter_lost で IO にする（色の影は旧のまま、成功の通知 0。§2.1 の本文の「DAC・LUT の書込みと層の再表示のどちらの失敗も IO・LOST」のとおり。新しい実色と旧い影のまま動き続ける結果は無い）。of_fb は、apply の中の今の saved の再表示の後に、層の箱が新しい番号で出し直される。この結線は 5b-4 に置く（詳細2 §2.6・詳細8 §2.5 が 5b の受入に送った物）。実際のカーソルと動画での通しは 5f-3。

**DRAW と dirty。** 今の main の DRAW は head ごとに 1 枚（各提供者の bind_screen）で、2 つの head が同じ DRAW を読む入口は無い。dirty の通知先はその DRAW の binding の 1 つ（今の gfx2_dirty_mark）で、複数の binding へ配る集約点は持たない。

**backing の照合（5b-6・5b-7）。** backing の識別は、詳細3 §2.3 手順3 の (空間, 先頭) の組をそのまま使う。head の今の scan は、scan_sid の面、無ければその head の DISPLAY の alias（固定 scan と home）。保留の scan は pend_sid の面。V/layer_head.c に次の 1 つを置く。

~~~c
/* s が、except 以外の head の今の scan か保留の scan と同じ空間で byte の範囲が交差すれば 1 と head。無ければ 0 */
int layer_scan_head(struct gfx2_adapter *a,const struct gfx2_surf *s,W except,W *head);
~~~

使う所は 3 つ。SET の入力の拒否（§2 の門の手順 5。except は「無し」で、当たれば INVAL）、layer_direct_add（当たった head に binding があれば作業域に入れる）、兄弟の scan の重なり（5b-7: V/modeset.c の gfx2_mode_set の固定でない scan の枝と V/display.c の gfx2_flip で、候補の面を except=自分の head で照合し、当たれば物理の発行の前に BUSY）。GF の側には足さない（scan の参照は HAL が持つ）。

**DIRECT の lock と unlock（5b-6）。** 対象は、layer_scan_head が binding のある head に当たる面（DISPLAY の alias、同じ backing の CLIENT、scan になった通常 sid）。当たらない面と、binding の無い head は今のまま。

- lock: 今の確かめ（状態・DONOTWAIT・gfx2_cpu_begin）の後、その head の locked_surf が NULL でなければ BUSY。staging は alias も通常 sid も同じ形で取る（今の alias の枝の確保を、当たった面の全部に広げる。持ち主は今のとおり呼び手の owner、置き場は面の staging の欄）。初期化は、READONLY・RW が B の行（層を含まない。今の gfxsync_read_rows の front の読みを替える）、DISCARD と padding・ページの末尾は 0。add（面、全面、access）→ begin の結果を layer_head の locked に置き、locked_surf に面を入れる。staging を使う lock は CPU が front に触らないので、begin は HW の層を止めず、front も戻さない。
- unlock: 先に unmap する（今の順を入れ替える）。unmap が負なら、今の印（role を外す・GFX2_SF_KEEP）のまま IO を返し、転送は 0、staging は返さない。finish は呼ばず、locked を空に、locked_surf を NULL にする（面は KEEP で使えない）。unmap が成功したら layer_direct_finish(&locked, 0, 0, GFX2_LOCK_DL_US) を 1 回呼ぶ。staging を持つ項の finish は scan からの取り込みをしない（front は合成済みなので、B に混ぜない）。RW の時だけ、staging を候補に layer_present(h, 全面, staging, staging の pitch) を 1 回呼んで合成し、B に採用する（B の採用はこの 1 度だけ。負は present と同じ扱い）。READONLY は何もしない。その後 gfx2_cpu_end、staging の返却、locked を空に、locked_surf を NULL。
- 強制の解除（gfx2_lock_revoke）: 同じ面なら locked_surf を NULL にする。転送も finish もしない。
- 本人の旧 sid の再解除（V/lock.c の gfx2_unlock の冒頭の、非公開の alias を旧 sid で解く枝）は外す（S-O-3 の本文のとおり。5b-6 が unlock を書き直す時に一緒に外す）。V/v1_bridge.c の rebind は、今の main で revoke の rc を返している（直し済み）。別 PD の退出（master PD の最初の入口）も今の main にある。5b-6 はどちらも変えない。

**DIRECT の submit（5b-7）。** 新設 V/layer_direct.c に S-I-6 の 3 口を置く。V/submit.c の gfx2_submit は次の順。

1. 走査 1 の後、命令ごとに面を add する。宛先は clip（面座標の書込み域）で W。元は、等寸の命令が clip を元の座標へ平行移動した矩形、拡縮（STRETCH・ALPHA）が元の矩形の全体、READBACK は元を clip で R。359 の拡張は、宛先が clip、元と mask がそれぞれの矩形。DRAW の role の面と、どの head の scan にも当たらない面は、add が何もせずに 0 を返す。当たった head の locked_surf が NULL でなければ BUSY（発行 0、done=0）。range が NULL の時は全面（今の呼び手は必ず矩形を渡す）。
2. 作業域に head が 1 つでもあれば begin(GFX2_SUBMIT_DL)。確保と先行の fence の待ちの負はそのまま返す（発行 0）。その後、当たった head の発行済みの HW の層を stop し（予約は残す）、読み書きの域・止めた層の旧箱・取得域を B から出し直す（layer_repaint を、層を外した状態で）。途中の負は装置の故障で IO・LOST。
3. 走査 2 と束末の kick（詳細3 の D-a の形）。
4. begin を呼んだ束は、戻る前に finish(d, rc, 最新の発行済み f, GFX2_SUBMIT_DL) を必ず 1 回。走査 1 で拒否した束（begin の前）は finish を呼ばない。

|束の結果（finish に入る時）|finish の動き|戻り|
|---|---|---|
|全部成功（rc=0、adapter は OK）|f を待つ → 書込みの head は取得域を scan から B へ取り込み、全対象 head の層を再合成し、止めた HW の層を display|0|
|後続が副作用前に拒否（rc が INVAL・NOSYS、adapter は OK）|同じ（prefix の書込みを取り込む）|元の rc。done と f は prefix の値|
|新しい故障・既知の失敗（adapter が OK でない）|何もしない|元の rc|
|finish の待ち・取り込み・再発行が負|取り込みを止める（adapter は既存の経路で LOST）|rc が 0 だった時だけ IO。ほかは元の rc|
|lock の項（staging を持つ。unlock が rc=0・f=0 で呼ぶ）|scan からの取り込みはしない。RW なら staging を候補に layer_present を 1 回、READONLY は何もしない|layer_present の戻り|

done と fence は gfx2_submit が今のとおり書く（finish は変えない）。取り込みは、scan の面の読取り（kva があれば複写、無ければ提供者の readback を完了まで）で、取得域だけ。

**窓の COMMIT（M2 の後）。** WM の COMMIT は、issued の断片ごとに欄29（gfx2_copy_window。rows → dirty）→ 欄22（gfx2_present_draw）を呼ぶ（userland/gshell の op_commit、詳細8 §2.6）。完了点は断片ごと・呼出しごとに別。ある断片の欄29 が途中で IO なら、その断片の欄22 は呼ばれず、その断片の front と B は不変。先に両方が成功した断片は、front と B に採用されたまま残る。ある断片の欄22 が途中で IO なら、その断片の上の行は B と front に採用、下は dirty のまま。どちらも adapter は LOST で、後ろの断片は呼ばれない。受入は 5b-3（§5）。

## 2.2　物理経路を使う条件と順序

- Trident の RV16 候補は RGB565 scan の可視矩形を詳細4で標本化して一度だけ量子化し、LE 2B/画素に詰める。採用には mode/timing ごとに CR86/88/8A/8C（vsync−2/+2 を含む）の実表示窓が clip と同じ半開区間、CR90=幅×2 が VRAM の16B丸め pitch と一致、8B 番地、偶数幅・寸法≤1024、scan の base/pitch と上下端・色の観測一致が必要。doublescan は対象外。製品資料と現行コードだけで実窓を確定できる mode は0件。初版の製品照会・実行は SW、確認済み mode を追加する段だけ専用面を選べる。直接 YUY2 も SW。
- sys/dev/video/trident/video.c（tri_video_stop・tri_video_put） と sys/dev/video/trident/vram.c（tri_vram_resize） の旧予約を解く resize/stop(true) を分解する。旧予約を保持したまま別ブロックを予約し upload。候補 VRAM 不足は発行前に SW を選び、必須 SW 用ページも取れなければ NOSPC、旧表示保持。旧 plane の disable と着地→旧箱を B/残る層から復元→初回は使用前の DAC 鍵・mask を binding に保存し RGB565 の DAC 比較鍵0と有効 mask を設定（sys/dev/video/trident/video.c（trident_video_reset・tri_video_stop・tri_video_set_key））→選択 front の箱だけに鍵0を書き同期→候補を表示。部分 present は重なる鍵を再出力。新表示成功・旧 scan drain 後に旧予約を解放。 RGB565 の index 50h/51h/52h/54h/55h/56h には順に 00/00/00/FF/FF/00h を書く。reset・set_key・交換・復元の全 writer を通じて装置が最後に全設定に成功した6バイトを控え、SW/OFF→RV16 の初回だけ使用前の控えを binding に保存する。A→B の交換はこの値を維持する。DAC の書込みの失敗は装置の故障で、IO を返して adapter は LOST になる。直前値への巻戻しと、控えの無効化の状態は持たない。 reset・set_key の論理鍵、深度、clip は候補に置き、6バイトと同じ成功点で採用する。
- 最初の表示レジスタ書込みと同じ発行点で予約を「発行済み」にし、CR8E 後の DAC 失敗でも TRI_VIDEO_ON に依存せず disable する。sys/dev/video/trident/video.c（video_out・video_vblank） の vblank 待ち、同期、表示・停止の着地は callback の dl_us で打ち切る。disable の CR8E/91 書込み後に停止値を読戻し、新しい VSYNC low→high を観測し転送 idle/drain を確認する。読戻し・走査境界と fetch 退役の対応を mode ごとに確認できた場合だけ着地として扱う。OFF・SW 移行は停止確認後に binding の連続使用前の6バイトと下層を復元し、成功時だけ保存を終了する。旧予約を解放してもこの保存値は失わない。停止・drain を確認できなければ装置の故障で、IO を返し、adapter を既存の gfx2_adapter_lost（sys/hal/gfx/v2/fence.c）で LOST にする。旧・候補の予約は解放しない。 GE idle と帰線だけでは video fetch の退役を判定できない。disable 後に旧 VRAM を今後読まないと判定できる mode 固有の観測条件が実証されるまで製品 RV16 は全 mode で SW。fixture の fetch-active は試験模型の観測点とする。
- Trident はsys/dev/video/trident/cursor.c（cursor_supported） の cursor_supported を純照会と発行で共用し、予約済み・settings.sw_cursor が偽・8bpp mux 外、通常走査の INDEX8/RGB565/XRGB8888、透明または不透明で実装の二色変換が収まる画像。INDEX8 は各不透明 RGB について論理表の最近番号（同距離は小番号）と sys/dev/video/trident/cursor.c（cursor_pixel） の6bit DAC 展開からの最近番号が一致する時だけ HW。565 は共通量子化のビット列、XRGB は RGB24 の一致を照合。交差があれば負側 origin≤255・正側 position≤4095、他は SW。
- GF は enabled・DPMS ON・非 blank、通常走査の XRGB8888、32/64正方形・予約照合済み・位置は各軸 −32768..32767、透明または不透明 RGB 一致だけ HW。doublescan と他形式は SW。blank/電源断は要求を残して物理 hide、managed binding では sys/dev/video/geforce/display/dpms.c（gf4_dpms_set・gf4_blank_set）、sys/dev/video/geforce/display/transaction.c（tx_cursor）、sys/hal/gfx/v2/modeset.c（gfx2_mode_set）、sys/dev/video/geforce/display/cursor.c（gf4_cursor_image） の低層自動 show を抑え、電源・blank・mode・復元状態の確定後に共通口から一度だけ現 mode・色・位置で再判定し、適合した層だけ再発行。managed image は hide→画像転送→番地設定まで enable=0 を維持。共通口が位置を確定してから、現在の可視要求に従い最終 show を一度だけ行う。
- 優先順位を証明していない二つの HW plane が重なる時、または SW cursor が HW 動画の上に来る時は、動画を先に SW に移す。HW cursor が SW 動画の上に乗る場合はそのまま可。離れたら条件を再判定する。全画面外は HW を hide して負座標の切詰めによる偽画素を防ぐ。
- 遷移は全入力検証・新 snapshot/帯/参照確保→先行 fence 完了→旧 HW を上から停止（止めるのは HW でなくなる層と、別の予約に入れ替わる層。同じ予約を使い続ける HW→HW の層は止めない）→旧・新範囲を候補状態で下から再出力→新 HW image/位置/show（display が候補で出す。固定の予約の層は、prepare が検証だけで、画像・色・位置の装置への反映は display）→同期完了→状態交換・旧参照解放。手順の細部は §2.1「layer_set と再評価」。副作用前の経路不適合だけ SW に選び直す。新規割当失敗は NOSPC で旧表示を維持する。副作用の後の装置の IO と待ちの期限切れは装置の故障で、失敗した HW 操作を送り直さず、旧表示の復元もしない。IO を返し、adapter を既存の gfx2_adapter_lost で LOST にする。使用中の資源は解放しない。 期限は既存の定数をそのまま使う。mode・通常 present・SET/OFF・cursor 三口・色交換は sys/hal/gfx/v2/modeset.c の GFX2_MODESET_DL と同じ 1000000 µs、DIRECT submit は GFX2_SUBMIT_DL、lock/unlock は GFX2_LOCK_DL_US、owner の終了は GFX2_RELEASE_DL、flip は詳細2 §2.5 の既存の期限。入口は装置の待ちを伴う callback（prepare・display・stop）と layer_direct_begin・layer_direct_finish に、この定数を dl_us として渡す。入口で採った絶対期限を低層へ引き回す仕組みと、発行・作業・復元の段ごとの期限は持たない。CPU の行ループは期限で打ち切らない。
- 専有4面の mode_set・present_draw・窓経由 copy_window の待ちは、詳細1 が持つ既存の帰線待ちだけ。本票は期限を足さない。部分 store の一単位は層の合成を含めて途中で打ち切らない。
- GF は callback に渡った dl_us を既存の gf_v2_deadline(ch,dl_us,&dl)（sys/dev/video/geforce/gf_v2_life.c（gf_v2_deadline））で装置時計 u32 の期限に一度換算し、同じ dl を cursor の符号付き差の判定（sys/dev/video/geforce/display/cursor.c（cursor_deadline））まで渡す。装置時計は u32 の µs で約 71.6 分で一周するので、符号付き差の比較は残す。装置時計の読出失敗は IO。副作用前なら新規発行0で候補のみ回収。発行後の失敗は上の遷移の項のとおり装置の故障で、adapter を LOST にする。
- 親子切替では子を空の層から始める。親復帰時は mode・色・DRAW の像を戻し（詳細2 §2.1）、新 binding の clip で親の層を再表示してから grant を公開する。明示 mode 変更では現層を新 head に clip する。切替の前の拒否は旧 binding・層のまま。mode_set が装置の故障で LOST になった時は binding が使えないので、その head の組は snapshot を drop する（LOST の後は装置口を呼ばない。HW の層は切替の前に止めてある）。旧 binding・層へ巻き戻す経路は無い（詳細2 §2.5 の表）。

層の組は head ごとに 1 つ（その head の overlay_state と cursor）。ほかに、全画面の子へ譲っている間だけ親 session が保管する 1 つがある。候補・隔離済みという別の組は持たない。SET の新しい snapshot は同じ呼出しの中で現行と入れ替わり、呼出しをまたいで残らない。協調切替で起きる順は次の 3 つだけ。

1. 全画面の子への譲渡。親の HW 層を stop し、親の overlay_state・cursor を親 session の組として保管する（B は保管しない。WM は譲る前に全部確定するので DRAW の像と同じで、復帰の全面の present が新 binding の B を作る。S-O-4）。snapshot は持ったまま。
2. 親への復帰。新 binding が保管した組を借りて再表示し、成功した時だけ新 binding へ移管する。失敗した時は親 session が保管を続ける。
3. 持ち主の終了（終了・kill）。overlay_state の owner（SET を呼んだ owner）が終了する owner と一致する組を、表示中の物も保管中の物も、HW 層の stop → 予約の release → snapshot の drop の順で 1 回片付ける。組を探す鍵はこの 1 欄で、面の owner や snapshot の alloc_owner（常駐の LEDGER_OWNER_KERNEL）では引かない。面の解放は既存の gfx2_owner_release（sys/hal/gfx/v2/owner_release.c）が fence と scan 参照を待つ。stop の失敗は装置の故障で、adapter が LOST になる。その時は release を呼ばず、装置の予約（layer_res の device_res）は残す。snapshot は CPU だけが読む写しなので、stop の成否によらず drop する。LOST の adapter の組は layer_io を呼ばず、drop だけを行う。

組ごとの受付の閉鎖、drain の待ち、停止不能の時の隔離は持たない。退出の入口と親の退避は [境目の表 v4](GFX_LIB2_SHARED.md) の S-O-1〜S-O-4。

### 今の main での形（終了・保管・mode・装置）

§2.2 の本文を今の main に結ぶ。

**持ち主の終了と LOST（5b-4・5c-1）。** S-I-7 の「layer の停止口」は V/layer_head.c の次の 1 つ。関数と 2 つの呼出しは 5b-4 が入れ（カーソルの部）、5c-1 が、SET を公開する同じ枝番で、動画の部（overlay_state の owner と snapshot の返却）を同じ関数と gfx2_layer_lost に足す。cursor_owner を書くのは 5d-1 の image。

~~~c
void gfx2_layer_owner_exit(W owner);   /* 全 adapter の全 head の表示中の組と、保管中の組を見る */
~~~

- 動画は overlay_state の owner、カーソルは cursor_owner（image を呼んだ owner。layer_head と保管の欄に 1 つずつ）が一致する物を片付ける。表示中の組は layer_set に「表示なし」を渡し（HW の層は stop → release、SW は B から出し直す。期限は GFX2_RELEASE_DL）、snapshot とカーソルのページを返す。保管中の組は返却だけ。adapter が OK でない時は返却だけ。返却の負は捨てる（ページは台帳に残る）。
- 呼ぶ所は 2 つ。V/owner_release.c の gfx2_owner_release の先頭（引数は as の owner）と、sys/kern/exec/shell_service.c の shell_service_retire（引数は LEDGER_OWNER_GSHELL。M2a が WM の面を片付ける呼出しを足した同じ所）。USER の終了は、先に gfx_exit_stop が binding を失効させるので（下の表）、ここに残るのは保管中の組だけになる。
- adapter の故障の時の即時の drop は gfx2_adapter_lost の中の gfx2_layer_lost（§2.1「head の寿命」）。欄を NULL にするので、後の owner の終了と失効の手は二重に返さない。

|出口|組を片付ける所|
|---|---|
|明示の leave・CUI への戻り・持ち主の終了（sys/hal/gfx/gfx_core.c の stop_display）|gfx2_binding_invalidate の中の layer_head_free（HW の層の stop → release → 返却）。カーソルだけの組も同じ。AS が生きている leave でもここで全部返る。|
|持ち主の終了で、組が保管中（全画面の子へ譲っている間の親）|gfx2_layer_owner_exit|
|adapter の LOST|gfx2_layer_lost（返却だけ）|
|部品の解除|LOST の後の失効の手（返す物は残っていない）|

**親の譲渡と復帰（5f-1）。** 保管するのは組（overlay_state と current の 2 つ）だけで、B は保管しない（WM は譲る前に全部確定するので B は DRAW の像と同じ。復帰の全面の present が新 binding の B を作る。S-O-4 の「像は DRAW の 1 枚」のまま）。置き場は V/layer_head.c の head 別の static の 1 欄で、session の像（parent_display）には入れない。

~~~c
int  gfx2_layer_park(struct gfx2_adapter *a);    /* 全 head: HW の層を stop → release。組を保管の欄へ移す。負は IO（LOST） */
int  gfx2_layer_unpark(struct gfx2_adapter *a);  /* 保管の組を候補に、binding のある head ごとに layer_set の (1)〜(5)。全 head が 0 なら res だけ head に置く。負は IO */
void gfx2_layer_unpark_done(struct gfx2_adapter *a); /* grant の公開の成功の後。current に入れ、像の持ち主を保管から head へ移して欄を空にする */
void gfx2_layer_park_drop(void);                 /* 保管の欄に残っている組を返して欄を空にする。空なら何もしない */
~~~

- sys/hal/gfx/gfx_core.c の capture_parent は、像の採取が全部成功した後に gfx2_layer_park を呼ぶ（負なら像を返して IO）。その後の stop_display の失効の手は、組が無いので返す物が無い。
- restore_parent・restore_packed_parent は、binding の全面の present の後・publish_display（grant の公開）の前に gfx2_layer_unpark を呼ぶ。負なら今の失敗の枝（binding を失効させて IO）へ進み、grant は公開しない。publish_display が成功した所で gfx2_layer_unpark_done を呼んでから 0 を返す。子は空の層から始まる。
- unpark は、head ごとに保管の組を候補にして layer_set の (1)〜(5) を行う。全 head が成功したら、発行済みの HW の層の res だけを layer_head に置く（失効の手が止められるように）。current は空のままで、像（overlay・カーソルのページ・cursor_owner）と候補は保管の欄に残す。(6) の入替えと像の移管は、grant の公開が成功した後の gfx2_layer_unpark_done が行い、欄を空にする。途中の head の負は着手の後なので IO・LOST で（§2.1「layer_set と再評価」）、gfx2_layer_lost が返すのは保管の側だけ（head の current は空なので、同じ像を二重に返さない）。巻き戻しは無い。grant の公開が失敗した時は、今の失敗の枝の失効の手が head の res の HW の層を stop → release するだけで、返す像は head に無い。像は保管の欄に残る。
- 復帰の失敗が装置の故障（LOST）の時は、gfx2_layer_lost が保管の組を返して欄を空にする（S-O-1 の「LOST の adapter の組は drop だけ」）。LOST でない失敗（unpark より前の mode・色・bind・present の失敗や、unpark の後の grant の公開の失敗）では、失敗の直後は保管の欄がそのまま残り、snapshot は有効（移管は grant の成功の後なので、失効の手は snapshot を返さない）。session が復帰を断念して像を返す時（sys/hal/gfx/gfx_core.c の drop_parent）に、gfx2_layer_park_drop で保管の組を 1 回返す。drop_parent は成功の後にも呼ばれるが、その時は欄が空で何もしない。静的な欄に前の親の組が残って、次の譲渡で上書きされる事は無い。session の失敗の経路の順は変えない。譲っている間に親が終了した時は、今のとおり gfx2_layer_owner_exit が返す。
- 起動の取消（session の start が負で restore へ戻る枝）も同じ unpark を通る。

**mode の切替（5f-2）。** V/modeset.c の gfx2_mode_set の、binding を持つ head の枝の順。

1. gfx2_bind_prepare（新 binding の DRAW・dirty・B・作業域の確保。BUSY・NOSPC は物理を変える前）。
2. 旧 head の発行済みの HW の層を stop → release（期限は GFX2_MODESET_DL）。負は装置の故障で LOST、新 binding を返して IO。
3. gfx2_mode_apply。切替の前の拒否（INVAL・NOSYS・BUSY・NOSPC）は、新 binding を返し、旧 head で layer_reeval（止めた層を出し直す）。装置の故障は、既存の経路で LOST になり、gfx2_layer_lost が組を返す（layer_io は呼ばない）。
4. 成功は gfx2_bind_commit（layer_head_adopt で組を新 head へ移す）→ 新 head で layer_reeval（新しい mode の clip と適合で、B の上に出す）。負は装置の故障で LOST、IO。

標準4面（gfx2_bind_draw の枝）は HW の層を持たないので、手順 2 は無く、bind の後に adopt と layer_reeval。DPMS は V/display.c の gfx2_dpms が、提供者の dpms の成功の後に layer_reeval を 1 回呼ぶ。公開の flip は層の経路を持たない。scan の参照を持つ head（GeForce・of_fb）に binding があれば今の BUSY、scan の参照を持たない head（標準4面など）は、それより先の今の INVAL（V/display.c の gfx2_flip の順のまま。S-H-3）。

**生のページ（5b-1・5c-1・5d-1）。** V/sysmem.c の 2 関数は gfx2_surf を受けるので、層のページには使わない。V/layer_head.c に、同じ pgalloc_alloc_n_owner・pgalloc_free_n_owner を layer_pages で包む static の 2 関数を置く（引数は gfx2_sysmem_alloc と同じ下限・上限・flags）。

|物|持ち主（owner）|確保と返却|
|---|---|---|
|B（packed）|LEDGER_OWNER_KERNEL|layer_head_new・layer_head_free|
|動画の snapshot|LEDGER_OWNER_KERNEL（詳細4 の video_snapshot の layer_owner）|SET・OFF・片付け|
|カーソルの画像（最大 16 KiB）|LEDGER_OWNER_KERNEL|image・片付け|
|DIRECT の staging|今のとおり呼び手の owner|V/lock.c|
|行の作業域|kmalloc|layer_head_new・layer_head_free|

V の外から呼ぶ新しい記号（gfx2_layer_park・gfx2_layer_unpark・gfx2_layer_unpark_done・gfx2_layer_park_drop・gfx2_layer_owner_exit・layer_rows_hit・layer_compose_row・layer_repaint）と、多くの検査が単独で組む V/fence.c から呼ぶ gfx2_layer_lost は、代替の定義（V/a0_weak.c）に弱い空の定義を足す（保持状態を割り当てない。戻りは 0）。

**Trident（5e-1・5e-2）。** 製品は全 mode で SW のまま（§2.2 の本文）。足すのは次の形。

- 鍵の 6 バイト: T/video.c に、index 50h/51h/52h/54h/55h/56h の 6 バイトを書いて成功の後に論理鍵を採用する 1 つの関数を置き、trident_video_reset・tri_video_set_key（今は 3 バイト）・層の表の全部がそれを通る（5e-1）。reset の採用点は、今の main で 6 バイトの成功の後になっている（直し済み）。旧 put の「同じ鍵なら書かない」省略と、旧の鍵塗り（video_fill_key）・tick は旧 API の物としてそのまま残す。
- 期限つきの待ち: 今の video_vblank は上限が無い。同じ読出しを T/video.c の時計（video_clock、ms）で dl_us（ms に切上げ）まで数える写しを足し、層の表だけが使う（5e-1）。
- 層の表（5e-2）: 新設 T/layer_video.c・T/layer_cursor.c。表は backend_trident.c が組む GfxBackend の layers に入れる。動画の予約は旧 put の予約（video の allocation）と別の block を tri_vram_alloc で取り、layer_res の device_res に置く。使用前の 6 バイトの控えは T/layer_video.c の static に 1 組（SW・OFF から RV16 への初回に取り、OFF・SW への移行の成功で戻して終える）。
- 確認済みの mode の表: 新設 T/layer_video_modes.c に、mode の識別・実窓の補正・fetch の退役を確かめる読出し（index・mask・期待値）の行の表と件数を置く。製品は 0 件（check は必ず SW で、prepare・display・stop に来ない）。host fixture は同名の別ファイルで 1 件の表に差し替える（詳細3 の GF の許可表と同じ形）。試験専用の注入口は製品に足さない。fetch-active は fixture の偽レジスタの値で、表の行の読出しがそれを読む。
- 発行済みの印: display は、CR8E の表示値を書く直前に layer_res の issued を立てる。その後の負は、TRI_VIDEO_ON に依らず issued を見て disable を発行し、IO を返す（HAL が LOST にする。予約は返さない）。stop は disable → CR8E・91 の読戻し → 新しい VSYNC の立上り → 表の行の読出し、を dl_us まで。release は tri_vram_free。
- front の鍵: 合成器が HW の動画の箱に鍵の値 0 を置き、front_row が出して同期する（§2.1「確定の単位」）。T の側に層のための鍵塗りは足さない。scan の番地と pitch は今の present と同じ device の mode の display。移動は新しい SET の layer_set（旧 stop → 箱の出し直し → 新 display）、DIRECT の後は finish の display が同じ予約で箱の全体を出し直す。
- カーソルの適合: T/cursor.c の cursor_supported と色の変換を、状態を書かない 2 つの口に分ける（予約・設定・mux を見る口と、256 色の実効の表・bpp・depth を引数に取る色の変換）。今の tri_cursor_convert はそれを呼んでから状態を書く。T/layer_cursor.c の check は、candidate の colors の実効の表で同じ口を呼び、§2.2 の条件（二色に収まる、INDEX8 は論理表の最近番号と 6 bit の DAC の最近番号が一致、座標の範囲）を見る。カーソルの予約は固定なので、prepare は検証だけで、装置にも状態（cursor の image・bg・fg）にも書かない。画像と色の装置への反映と状態への採用は display が行う（今の tri_cursor_convert → tri_cursor_colors → tri_cursor_image の順を display の中で。同じ画像なら位置と可視だけ）。

**GeForce（5e-3）。**

- managed の伝え方: 新設 G/layer_cursor.c の bind が、その head の表示の状態（G/display/api.h の gf4_head_image）に足す 1 欄 cursor_managed を立て、unbind が下ろす。
- 低層の自動 show を抑える所は 4 つ。G/display/cursor.c の gf4_cursor_image の末尾の再表示、G/display/dpms.c の gf4_dpms_set と gf4_blank_set の復帰の再表示、G/display/transaction.c の tx_cursor。どれも条件に「cursor_managed でない」を足す。
- 再評価の口: HAL を通る出来事（mode・DPMS・色・親の復帰）は HAL の layer_reeval の 1 回。HAL を通らない blank の解除と transaction の復元は、G/layer_cursor.c の 1 関数を呼ぶ: 層として発行済み（layer_res の issued）で、head が enabled・DPMS ON・非 blank・通常走査の時だけ、今の位置で show を 1 回。条件を外れていれば hide のまま（HAL の次の再評価が SW に移す）。
- prepare は検証まで（形式・寸法・PM・位置の範囲と、カーソルの VRAM の予約の照合。hide も VRAM への書込みもしない）。GeForce のカーソルの VRAM の予約は head に 1 つで、今の gf4_cursor_image は旧カーソルを隠して同じ予約へ書くので、prepare からは呼ばない。HW→HW の更新（画像の交換・移動・可視の切替）も、layer_set の手順 2 で同じ prepare を通って検証され、拒否なら旧の表示のまま SW に選び直される。display は候補を受ける。候補のページが前回の display の物と違う時（部品が layer_res の device_res に控える）は、hide → 画像の転送 → 番地の設定 → 位置の確定（ここまで enable=0。今の gf4_cursor_image の順で、末尾の再表示は managed では出ない）→ 可視の要求に従って show を 1 回。同じ画像なら、位置の確定と可視の切替だけ。
- 期限: prepare・display・stop は、受けた dl_us を gf_v2_deadline で装置時計の期限に 1 回換算し、同じ値を cursor の口まで渡す。「発行と同じ期限」を求めるのは 1 回の呼出しの中だけ。公開の flip が AGAIN で戻った後の poll（次の flip・vblank_wait・fence_query）は別の呼出しで、今のとおりその時点の期限を取る（S-H-3）。ms から µs への換算は今の main で飽和している（V/display.c）。

**of_fb（5b-2・5f-3）。** 合成済みの saved の持ち主は今のまま提供者（O/backend_of_fb.c の 1 枚）。OSRI の解除の再提示は、今の osri_transfer の「binding があれば saved から出す」枝をそのまま使う（新しい口は足さない）。OSRI の表示中の front_row は、saved を更新して遮蔽の lane の物理の書込みだけを飛ばす（今の transfer）。色の交換は、apply の中の saved の全面の再表示 → HAL の gfx2_layer_recolor（層の箱を新しい番号で出し直し、saved に入る）の順。binding の無い時の解除は今のまま（shadow から）。

## 3　大きさの見積もり

head ごとに画像を設定した時だけ cursor 最大16 KiB、動画は詳細4の各 rowBytes×rows の和（640×480 YUY2 は600 KiB）。交換中は新旧二組、行作業は表示幅×（転送画素幅+4）程度。RV16 使用時は可視箱×2B と VRAM の行境界分を追加。B は詳細1・2の既存確定画像を共用し、最終出力と独立しない binding は bind 前に pitch×高さを予約。of_fb はさらに saved を全画面分持つ。present は交差の候補帯を持ち、旧 B が読めるので巻戻しコピーは0。MINIMAL の弱 stub は保持状態を割り当てない。両通常像、FD 空き≥64 KiB、vmkernel.lz4≤508 KiB、kdebug image/mem 各≤256 KiB は実装時の像で検査する。
画像・候補帯は sys/hal/gfx/v2/sysmem.c（gfx2_sysmem_alloc・gfx2_sysmem_free） と同じ owner 指定の連続ページ割当/解放を使い、192 KiB の kmalloc 枠に載せない。binding が B・saved・帯、overlay_state が snapshot、遷移中は候補が自身のページを所有。行末・pitch×rows・plane 合計・ページ切上げを u64 で求め、u32 bytes、int ページ数、アリーナに収まることを確認。形の桁外れは INVAL、確保不能は NOSPC。取得した(owner,pfn,n)を逆順に返し、旧組は成功交換後または停止確認後に回収する。物ごとの owner と、確保と返却の口は §2.2「生のページ」。packed の B は bind の時に pitch×高さを取る（640×480 の XRGB8888 で 1,228,800 B。RAM で、像の大きさには入らない）。

## 4　ファイル別の変更と段分け

各行は半日〜1日の実装単位（段の中の枝番が 1 単位）。登録の規則は今の main で次のとおり。

- V（sys/hal/gfx/v2）の新しい .c は、build/sources/common.mk と build/sources/order.mk の wildcard で実行集合に入る。build/sources/ownership.mk に、今の V/draw_bind.c・V/session.c の行と同じ形の OWN_FILE の 1 行（共通実装、補助の欄は -）を足す。V は両機種で組まれるので ppc_common_compile も回す。
- T（Trident の部品）の新しい .c は、build/trident-module.mk の TRIDENT_PARTS に名前を足す（compile の規則は一覧から出る）。ownership.mk に、今の T/trident_draw.c と同じ形の OWN_FILE と OWN_COMPILE（pc98）の各 1 行。
- G（GeForce の部品）の新しい .c は、build/geforce-module.mk の GEFORCE_OBJS の一覧と、その下の compile の規則の一覧の 2 か所に足し、ownership.mk に今の G/gf_draw_bind.c と同じ形の OWN_COMPILE（pc98）の 1 行。
- 部品の contracts に足すヘッダは、tools/prototypes の *_imports.def の contracts と、build の *-module.mk の *_DEF_SOURCES の 2 か所（S-R-5）。詳細5 の枝番は部品から kernel の関数を import しない。
- U（userland/lib/gfx/v2）の新しい .c は、build/libs.mk の GFX2_SRC と build/ppc-user.mk の PPC_GFX2_SRC の wildcard で両 CPU の libos32gfx2.a に入る。ownership.mk に、今の U/queue.c と同じ形の OWN_COMPILE（pc98 と powermac）の 1 行。一般の PowerPC のアプリは archive を自動ではリンクしないので、記号の確かめは、Rust の宣言が gfx2_draw_abi の探針、C の実体が両機種のゲスト（5a-2 は詳細3 の gfx2ext、5f は gxlayer）のリンク。
- sdk/ と lib/ のヘッダは置き場の規則（ownership.mk の OWN_DIRECTORY）に入るので、行を足さない。
- host の fixture は tests/support/fixtures/gfx2/ に C、tests/gfx/ に runner、tests/registry.toml に検査。新設の検査の spec は、この文書の §5 の見出し「枝番の受入（今の main）」。V/draw_bind.c・V/draw_dirty.c を組む runner と、registry の sources にそれを持つ検査（§6 の 5b-3 の行の 16 本）には、V の新しいファイル（layer_head.c・layer_present.c・cursor_blend.c・layer_direct.c。5c から overlay.c、5d から cursor_layer.c）を、そのファイルを足す枝番で同時に足す。
- 触る検査は、段の差分に対して .claude/skills/os32-touched-checks/touched_checks.py を回して引く（§6 は 2026-12-11 の main で引いた一覧）。新設・変更した検査は --mutate も完走する。置換の元の文が無くなった変異は、同じ意味の新しい文へ付け替える（os32-test-basis）。各枝番の完了条件は、触った機種の make all と触った検査（ROLES §0「検査」）。

基点。段の順は M2 → 詳細4〜6 → R1。5a は詳細4 の 4a（公開の型のヘッダ）と詳細3 の C-3・F-2・F-3a の後。5b は詳細3 の D-a・D-c・D-d・F-1a・F-1b と M2 の後で、詳細4 には依らない。5c は詳細4 の 4b・4d の後。その SHA は依頼文に PM が書く。Trident の段 E（GE の経路）は持越しのままで、詳細5 は使わない。

先行する段（K1c・K1a・K1b・M2）は本票の新設の型と関数（layer_*、overlay、cursor_layer）を呼ばず、宣言も先取りしない。先行する段が持つのは、binding ごとの DRAW と dirty（詳細1・2）と、既存のカーソルの口（V/display.c の 3 口の装置への委譲。WM の欄 25〜27 は予約）だけ。SET/OFF は K0a の予約口（V/extended.c）が NOSYS を返す。B と layers の欄は 5b-1 が足す。

|枝番・依存|ファイル（新設は＋、概算行）と責任|
|---|---|
|先行 fixture（main に入っている）|§5 の先行表の 7 検査（gfx2_layer_completion・gfx2_layer_revoke・gfx2_layer_dac・gfx2_layer_deadline・gfx2_layer_issue・gfx2_layer_park・gfx2_layer_module_inputs）。作り直さない。今の受入から外れた期待 RED・変異は、§6 の「先行 fixture の追従」の枝番が外す。|
|5a-1　詳細4 の 4a・詳細3 の C-3 の後|os32_gfx2_video.h と gfx2_video.rs に SET・OFF の型（各 約 20 行）。os32_gfx2_draw.h と gfx2.rs にカーソル 3 口の宣言（各 3 行）。V/extended.c の正長の表に 2 行。製品の動きは、code 4・5 の正長が 8 B から 88・16 B に替わる事だけ（戻りは NOSYS のまま）。|
|5a-2　5a-1・詳細3 の F-2・F-3a の後|＋U/layers.c 約 35 行（カーソル 3 口）。U/extended.c に code 4・5 の枝 約 12 行。ownership.mk に U/layers.c の 1 行。詳細3 のゲスト gfx2ext.c に gfx2_draw_cursor_show(g,0,0) の呼出しを 1 つ足し、戻りを 1 行で出す（合否に入れない。両機種の C のリンクの確かめ）。|
|5b-1　詳細3 の D-d・F-1b と M2 の後|＋V/layer_private.h 約 60 行（§2.1 の断片）。＋V/layer_head.c 約 110 行（layer_head_new・layer_head_adopt・layer_head_free・gfx2_layer_lost・ページの 2 関数。layer_scan_head は 5b-6 へ移した (末尾の「5b-1 の像の削り」)）。V/draw_bind.h に native_ops の末尾の 2 欄と、gfx2_binding の末尾の struct layer_head *layers。V/draw_bind.c の prepare・bind_draw・commit・invalidate に §2.1「head の寿命」の呼出し（約 20 行）。V/fence.c の gfx2_adapter_lost に 1 行。sys/include/gfx_hal.h の GfxBackend の末尾に layers の欄。layer_private.h を tools/prototypes の trident_imports.def・geforce_imports.def の contracts と、build の trident-module.mk・geforce-module.mk の *_DEF_SOURCES に足す。V/a0_weak.c に弱い定義。この枝番は確定の画素を変えない（B は確保するが、まだ読まない）。|
|5b-2　5b-1 の後|6 提供者の front_row と標準4面の base_row（§2.1 の表）。P/pegc_draw.c 約 10 行、C/cirrus_draw.c 約 12 行、T/present.c と T/trident_draw.c 約 15 行（sys/dev/video/trident/trident.h に宣言）、G/gf_draw_transfer.c と G/gf_draw_bind.c 約 25 行、O/backend_of_fb.c と O/of_fb_draw.c 約 15 行（backend_of_fb.h に宣言）、P/planar_present.c と標準4面の native 表 約 40 行。V/backend_reg.c の native 表の確かめに front_row。この枝番も確定の画素を変えない（まだ呼ばない。受入は fixture が直に呼ぶ）。|
|5b-3　5b-2 の後|＋V/layer_present.c 約 150 行（layer_present・layer_repaint・layer_rows_hit・layer_compose_row）。＋V/cursor_blend.c 約 40 行（整数の over と量子化。式は §2.1、量子化は詳細3 の lib/gfx2_pixel.h と gfx2_session_colors）。V/draw_dirty.c の present 約 10 行、V/display.c の gfx2_present の出力の所 約 12 行（§2.1「確定の単位」「raw の present」）。動画の行の合成は 5c-1 が足す（この枝番の層はカーソルだけで、受入は fixture が layer_head の current に候補を直に置く）。|
|5b-4　5b-3 の後|V/layer_head.c に layer_set・layer_reeval・gfx2_layer_recolor・gfx2_layer_owner_exit（カーソルの部）約 110 行。V/session_palette.c の 2 つの枝に各 3 行、V/owner_release.c に 1 行、sys/kern/exec/shell_service.c の shell_service_retire に 1 行（§2.1「layer_set と再評価」、§2.2「持ち主の終了と LOST」）。依頼に添える送り項目: 止めるのは HW でなくなる層と別の予約に入れ替わる層だけで、同じ予約の HW→HW は prepare（検証）→ display（候補で出し直す）。|
|5b-5　5b-3 の後（5b-4 と並行可）|P/planar_present.c の部分 store と全面の DP に合成の行 約 45 行、P/gfx_vram.c の旧 present の binding の枝に layer_repaint の呼出し 約 6 行（§2.1「標準4面」）。|
|5b-6　5b-4 の後（5b-5 と並行可）|＋layer_scan_head（§2.1「backing の照合」、5b-1 から移した）。＋V/layer_direct.c 約 110 行（S-I-6 の 3 口）。V/lock.c の gfx2_lock・gfx2_unlock・gfx2_lock_revoke（§2.1「DIRECT の lock と unlock」。約 +50・−10 行。本人の旧 sid の再解除の枝を外す）。|
|5b-7　5b-6・詳細3 の D-a の後|V/submit.c に add・begin・finish 約 18 行、V/modeset.c と V/display.c の gfx2_flip に兄弟の scan の照合 各 3 行（§2.1「backing の照合」「DIRECT の submit」）。|
|5c-1　5a-1・5b-4・5b-5・5b-7・詳細4 の 4b・4d の後|＋V/overlay.c 約 140 行（gfx2_overlay_command・gfx2_overlay_caps）、＋V/overlay.h 約 15 行（overlay_state と 2 つの宣言）。V/extended.c に code 4・5 の担当と 360 の分岐 約 10 行。V/layer_present.c の合成に動画の行 約 30 行（video_sample_row → 量子化）。sys/include/display_provider.h に overlay_hw、sys/platform/pc98/gfx_selector.c の Trident の行に 1 行。V/layer_head.c の gfx2_layer_owner_exit と gfx2_layer_lost に動画の部（overlay_state の owner の照合と snapshot の返却）約 20 行（SET を公開する枝番で、回収も一緒に入れる。§2.2「持ち主の終了と LOST」）。|
|5d-1　5b-4・5b-5・5b-7 の後（5c と並行可）|＋V/cursor_layer.c 約 110 行（面の解決、画像の検査と写し、3 口の本体）。V/display.c の 3 口を「binding があれば cursor_layer、無ければ今の委譲」に分ける 約 9 行。V/caps.c の公開の写しに 3 行。image の成功で layer_head の cursor_owner に呼び手の owner を書く（片付けは 5b-4 が入れてある）。|
|5d-2　5d-1・M2 の後|sys/kern/exec/shell_service.c の欄 25〜27 を WM_THUNK に差し替え（3 行）。userland/gshell/src/gx.rs にカーソルの 3 つの口（gfx2_draw_cursor_image・move・show を呼ぶ）。userland/gshell/src/cursor.rs は、DRAW に下地を控えて描く形（get・mono・put）をやめ、起動と形の切替の時に ARGB8888 の S へ形を描いて image、移動は move、表示と非表示は show（約 −60・+40 行）。COMMIT の末尾の重ね物の描き直しからカーソルを外す。|
|5e-1　5c・5d の後|T/video.c に 6 バイトの鍵の書込みの 1 関数と期限つきの待ち（約 +25・−10 行）、sys/dev/video/trident/trident.h に宣言 2 行（§2.2「Trident」）。|
|5e-2　5e-1 の後|＋T/layer_video.c 約 95 行、＋T/layer_video_modes.c 約 12 行（製品は 0 件）、＋T/layer_cursor.c 約 45 行。T/cursor.c の純粋な口の分離 約 15 行。T/backend_trident.c の GfxBackend に layers。build/trident-module.mk の TRIDENT_PARTS に 3 つ。V/video.h を trident_imports.def の contracts と TRIDENT_DEF_SOURCES に足す。依頼に添える送り項目: カーソルの prepare は検証だけで、画像と色の装置への反映と状態への採用は display（§2.2「Trident」のカーソルの適合の項）。|
|5e-3　5d の後（5e-1・5e-2 と並行可）|＋G/layer_cursor.c 約 55 行。G/display/api.h の gf4_head_image に cursor_managed、G/display/cursor.c・dpms.c・transaction.c の 4 か所に条件（約 6 行）。G/backend_geforce.c の GfxBackend に layers。build/geforce-module.mk の 2 か所。|
|5f-1　5c-1・5d-1 の後|V/layer_head.c に gfx2_layer_park・gfx2_layer_unpark・gfx2_layer_unpark_done・gfx2_layer_park_drop 約 60 行。sys/hal/gfx/gfx_core.c の capture_parent・restore_parent・restore_packed_parent・drop_parent に呼出し 約 12 行（§2.2「親の譲渡と復帰」）。依頼に添える送り項目: 2 つ目の head の故障の走行は、1 つ目の head の current が空である事と、像を返した元が保管の欄である事を採点する（二重の返却の数えだけに頼らない。§5 の 5f-1）。|
|5f-2　5e の後|V/modeset.c の binding を持つ head の枝に HW の層の停止と再評価 約 12 行、V/display.c の gfx2_dpms に 3 行（§2.2「mode の切替」）。|
|5f-3　5f-1・5f-2 の後|製品の変更は無い。色の交換・OSRI・全提供者の通しの受入を、実際のカーソルと動画で走らせる（§5）。|
|5f-ゲスト　5f-3・詳細4 の 4e の後|＋userland/diag/gxlayer.c 約 150 行（両 CPU で同じソース。§5 の「ゲスト gxlayer」）。登録は詳細3 の gfx2ext と同じ形: x86 は build/programs.mk の DEFINE_TEST と除外・依存の並び、PowerPC は build/ppc-user.mk に userland/diag の compile の規則・PPC_USER_APPS・その .elf のリンクへ $(PPC_GFX2)。ownership.mk に OWN_COMPILE（pc98 と powermac）の 1 行、registry.toml の c_dialect と ring3_instructions の診断プログラムの一覧に 1 行ずつ。両起動像への収録は今の gfx2ext と同じ一覧。|
|各枝番と同時|tests/support/fixtures/gfx2/ に §5 の C、tests/gfx/ に runner、tests/registry.toml に sources・basis・mutations。host の故障の注入は製品の経路に入れない。|

## 5　順序 + host の fixture の試験

最初の段では次の入力・観測と対応する変異を host に置く（この先行表の 7 検査は main に入っている。作り直さない。今の受入から外れた期待 RED と変異を外す枝番は §6）。既存入口を使い、新設部分は fixture の試験表で呼出し順を表す。ABI の増分ビルドは 5b 結線時に layer 表のヘッダで再走する。製品経路での合格は結線段に実入口から同じ列を再走して判定する。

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
|5c/d　有効世代で CPU begin または先行 fence 失敗、古い grant/gen と同時に fault。|前者 IO・新規発行と SW 再送0、後者 STALE（世代の引数を持つ SET・OFF）。raw cursor は世代の引数が無いので、image の待ちの失敗は IO、LOST の間は入口の IO（S-F-2）。|wait の STALE をそのまま公開／IO で SW 再送。|
|5c/d　GX で先行の失敗 f、raw/WM で未対応実面＋先行失敗。raw cursor に grant 未取得・記録済み失効・他 owner 画像・locked・本人 LOST。|GX は [境目の表 v4](GFX_LIB2_SHARED.md) の S-Q-2 で判定、raw/WM 実行 IO・発行0、照会は既知故障だけ IO。cursor は順に BUSY/STALE/BUSY/BUSY/IO。|GX が STALE の後に query で切り分ける／先に NOSYS／grant 未取得を STALE／他 owner を INVAL。|
|5c　奇数の crop と負原点、5形式×3filter を SET。負原点・非既定 filter の SET 後に部分 present・色交換・親復帰を行い、元 src/target の位相を独立計算と比較。元 plane を書換え、同 sid 再 SET、OFF。|端の U/V 位相が詳細4の既知標本と一致。書換え後は旧画素、SET 後に新画素。SET の後の元面の free は成功し（層は snapshot の写しを持つ）、表示は同じ画素のまま。新しい面で再 SET すると新画素。|clip 後を原点にする／復帰時 filter を nearest に固定／snapshot を live plane に置換／SET の後の元面の free を BUSY にする。|
|5b　raw shadow/CLIENT と DRAW に別番兵。同じ x の前行成功→次行 span の途中 IO、離れた交差と穴も置く。raw・present_draw を個別実行。|入口ごとの元だけ現れ対応 dirty だけ更新。前行は新 B/front、失敗 span と後続は dirty のまま、穴は不変。|raw に DRAW を使う／前行も巻戻す／失敗 span を clean／離れた span 間の穴まで転送。|
|5b　4面 raw DISPLAY、旧 CLIENT、DRAW の部分 store と、動画・cursor 表示中の全面 DP。|DISPLAY は0・出力0、旧 CLIENT と DRAW は固有番兵と端 bit を保存。部分 store の端 bit は B＋両層、saved は B のみ。全面 DP の後の表 bank は新 B＋両層、saved は新 B のみ。|raw DISPLAY で DRAW を出す／裏 bank に素 DRAW／saved に層を書込。|
|5b　GF の 2 head にそれぞれの DRAW と別 scan。片方の DRAW だけ描いて present。兄弟の現在・保留 scan と重なる通常 sid へ mode_set/flip。|片方の clean 後も兄弟は旧 B/front・dirty のまま。重複は BUSY・物理発行0。|dirty の印を両 head に付ける／保留 scan の比較を省く。|
|5b　DIRECT の R lock、RW unlock、通常 sid と alias への遅延 fence。|R は旧 B の番号で、層を含まない。遅延完了前は B 不変、戻り時は新 B と層。|staging を合成 front から読む／fence 待ち飛ばし。|
|5b　現 scan の通常 sid/alias で部分 map の失敗と、R/RW の unmap の失敗。|map の失敗は RW 確定0・転送0。unmap の失敗は IO、AS・VA・stage・sid は解放されずに残り、転送0。|失敗した map を RW 確定／unmap の失敗後に stage を解放。|
|詳細8 結線後　§5 先行表の park STOP と rebind を実退出・実 alias で再走。|[境目の表 v4](GFX_LIB2_SHARED.md) の S-O-2、S-O-3 の入口で、結果が先行表と一致。|残存中に AS を free。|
|5b　scan と別 DRAW 複数への束で、途中の emit・kick・待ちに故障を注入。|戻りは詳細3 §2.3 の手順6 のとおり IO、adapter は LOST、後続の発行0。未完の宛先の面は LOST、完了済みの宛先は生存。B への取り込みと再合成は0。|故障の後に scan を B に取り込む。|
|5b　同じ scan 番兵に先頭書込み、次が副作用前の拒否（emit の INVAL か NOSYS）。|新 B＋層、元の rc・done=1・先頭 f、再送0。|未発行拒否で旧 B に戻す。|
|5b　GF の別々の front に異なる層を置き head 0 scan→head 1 scan COPY。dst の操作域外に半透明 cursor を置き、書込み範囲を事前に限定できない op も通す。|src の層を含まない番号を dst B に採用。両 head の層が再表示され、hide すると域外番兵が元に戻る。|dst だけ準備／全面取得前に操作域しか B に戻さない。|
|5c　表示中の構成 plane への upload に装置の故障を注入。|adapter は LOST。その adapter の組は drop され、snapshot のページが 1 回返る。LOST の adapter で再 SET できない。|drop を省く。|
|5c/f　同 sid を再 SET、2 head で共有→片方 OFF→親を休止→復帰失敗→owner 終了。|SET の後の元の面の free は成功し、表示は snapshot のまま変わらない。LOST でない復帰失敗の直後は、保管組の snapshot は有効で、session が復帰を断念して像を返す時に 1 回返る。復帰の失敗が LOST の時は、LOST の時に 1 回返る（別の走行。§5 の 5f-1）。owner 終了で表示中の組と、譲っている間の保管中の組が片付き、snapshot のページが各 1 回返る。|親休止で snapshot を drop する。|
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
|5f　binding を持つ head の公開 flip、部分 present→動画と cursor 移動→親→子 STOP→親。|flip は、scan の参照を持つ head（GF・of_fb）は副作用前の BUSY、scan の参照を持たない head（標準4面など）は今の INVAL が先（S-H-3）。どちらも旧 B/dirty と旧画像のまま。子に親の層なし、親 grant 公開前に再表示済み。|子に旧画像を継承／親の再表示の前に grant を公開。|
|5f　HW 層の stop の VSYNC 固着を含め、装置の待ちが dl_us に到達。|待ちは dl_us を越えない。IO を返し、新しい発行0、adapter は LOST。|通常 OFF に無期限 stop。|
|5f　PC-98 と PowerMac のゲストで共通列 SET→部分 present→move→hide→OFF→leave。|同じ戻り値・論理色、kdebug の可視面採取または画面採取で物理画素と CUI 復帰を確認。|present を全画面に置換（host でも検出）。|

### 枝番の受入（今の main）

上の 2 つの表（先行表と結線段の回帰試験）の行を、§4 の枝番に割り付ける。新設の検査の spec はこの見出し。期待の値は fixture が独立に計算し、製品の sampler・compositor を呼ばない（上の決まりのまま）。6 提供者の実物の経路は、今の main に登録済みの提供者ごとの検査に場合を足して通す: 標準4面は gfx2_pc98_pixels、PEGC は gfx2_pegc_draw、Cirrus は gfx2_cirrus_draw、Trident は gfx2_trident_draw、GeForce は gfx2_gf_transfer（front への転送）と gfx2_gf_display（2 つの head）、of_fb は gfx2_of_pixels と gfx2_of_session。fixture が置く fake は、今のとおり物理メモリ・レジスタ・時刻・失敗の注入点だけ。5b の間の層は fixture が置くカーソル（5b-3 は layer_head の current に直に、5b-4 から layer_set）で、動画を含む行は 5c-1 の後、公開の口からの通しは 5f-3 で走らせ直す。

|枝番|検査|入力と合格の観測|落とす変異|
|---|---|---|---|
|5a-1|gfx2_reserved_status（追従）、gfx2_draw_abi（追従）|code 4・5 に、正長（88・16 B）、8 B、正長でない bytes、正長を名乗って残部が読めない物、USER と WM、check=0・1。正長は NOSYS（残部が読めない物も。5a-1 は残部を読まない）、8 B と正長でない bytes は INVAL、資源・queue・fence は不変。C と Rust の SET・OFF の size と offset（check@8、f@12、head@48、src@52、target@68、filter@84、OFF の head@12）が両 CPU で一致。|正長の表の 88 を 8 に戻す（誤長を受理）。|
|5a-2|gfx2_draw_l0（場合を足す）、gfx2_draw_abi（探針に 3 口と SET の呼出し）|所有 GX と借用 GX で、先に描画を積んでから SET の check=1 と check=0。check=1 は flush 0・wait 0・dispatch 1。check=0 は flush → 保存 f の wait 1 → dispatch 1。保存 f が失敗の時は wait の rc（STALE）で dispatch 0。面を渡すと INVAL で dispatch 0。カーソルの image は flush → wait → 欄か KAPI を 1 回、move・show は 1 回だけ。|照会で flush する。同期の失敗の後に dispatch する。|
|5b-1|gfx2_layer_base（新設）、gfx2_layer_module_inputs（追従）、gfx2_pc98_bind（場合を足す）|模型の提供者（packed と、base_row を持つ物）と実物の HAL。bind で B と作業域が 0 で取れ、abort・失効で各 1 回返る。B の確保の失敗は NOSPC で、物理の設定は 0 回。標準4面の実物の bind で層の確保が失敗した時は、bind_screen が 0 回で、旧 mode の表示と色のまま。LOST の後の失効の手は、layers の口を呼ばずに B を返す。mode の切替の後に、fixture が current に置いた組が新 head へ移る。layer_private.h と draw_bind.h のどちらを変えても、Trident・GeForce の ABI の生成が再実行される（draw_bind.h は Cirrus も）。|失効の手で B を返さない。*_DEF_SOURCES からヘッダを外す（今の変異を 2 ヘッダに）。|
|5b-2|提供者ごとの 6 検査（場合を足す）|各提供者の実物の front_row を fixture が直に呼ぶ。奇数の x・端の 1 画素・最終行で、渡した区間だけが front（偽の VRAM・レジスタ）に出て、隣は不変。標準4面は 8 画素の境界の区間で byte が一致し、saved は不変。base_row は saved の番号を返す。of_fb は saved と物理の両方に入り、保護行と OSRI の遮蔽の lane の物理は不変。front_row の無い native 表の登録は INVAL。|提供者ごとに、出力の区間を 1 画素ずらす（6 件）。登録の確かめから front_row を外す。|
|5b-3|gfx2_layer_base、gfx2_packed_core、提供者ごとの検査（標準4面を除く 5 つ）、gfx2_layer_completion（追従）|結線段の表の「raw shadow/CLIENT と DRAW に別番兵」の行（穴は DRAW の経路だけ。raw は外接の矩形の全部が出て、途中の IO では上の行だけ B・front に入り、外接の dirty は §2.1 の規則でだけ縮む）。カーソルの箱に当たる行と当たらない行の混ざった部分 present で、当たらない帯は提供者の present が 1 回、当たる行は front_row が行ごと。B は成功した行だけ新しい値。層の無い head は今と同じ画素で、B だけが増える。窓の COMMIT（断片 2 つ）: 2 つ目の断片の欄29 の途中の IO は、その断片の欄22 が 0 回で front と B は不変、成功済みの 1 つ目の断片は front と B に採用されたまま。2 つ目の断片の欄22 の途中の IO は、その断片の上の行だけ採用。どちらも LOST。GeForce の V の DRAW で、COPY が成功し B への読戻しが負（IO と、拒否の rc の 2 通り）の時、どちらも IO・LOST で dirty は残る。gfx2_layer_completion は、成功した区間だけが clean で、その画素が実 binding の B に入る事と、故障の時の LOST を採点する。|raw に DRAW を使う。前の行も巻戻す。失敗した行を clean にする。離れた区間の間の穴まで転送する。当たらない帯で B への写しを省く。読戻しの拒否の rc をそのまま返す（LOST にしない）。|
|5b-4|gfx2_layer_base、gfx2_packed_core・gfx2_owner_release（追従）|結線段の表の「layers を渡す部品と渡さない部品」の行（模型の表で bind → check → prepare → display、入替えで stop → release の順。NULL の提供者は SW で画素一致・HW の口 0 回）。layer_set: 旧箱と新箱の和だけが出し直され、重なりは 1 回。prepare の NOSPC は SW に選び直す。stop の失敗は IO・LOST で release 0 回。色: 装置の書込み → 層の再表示 → 色の影、の順。層の再表示の失敗は IO・LOST で色の影は旧のまま。持ち主の終了と shell の交代でカーソルのページが 1 回返る。layer_set の途中の負（stop・出し直し・display。出し直しに拒否の rc を入れた時も）は、どれも IO・LOST で、current は旧のまま、新しい像は呼ぶ側が 1 回、旧い像は LOST の返却が 1 回返す。prepare までの拒否では表示と組は不変。色: 装置の書込みの後の再評価に拒否の rc（NOSPC）を入れても IO・LOST で、色の影は旧のまま。模型の表が動画に HW を返す head で、動画の箱を横切る部分 present の後、箱の中の front は鍵の 0 のまま、B は DRAW の値。|色の影を層の再表示の前に書く。stop の失敗の後に release する。NULL の表を登録で拒む。出し直しの拒否の rc をそのまま返す（LOST にしない）。再評価の拒否の rc をそのまま返す。|
|5b-5|gfx2_pc98_pixels（場合を足す）|結線段の表の「4面 raw DISPLAY、旧 CLIENT、DRAW の部分 store と全面 DP」の行。部分 store の端 bit は B と層、saved は B だけ。全面 DP の後の表の bank は新 B と層、saved は新 B だけ。旧 present の後、層の箱は出し直され saved は CLIENT の値。|裏の bank に素の DRAW だけを書く。saved に層を書く。旧 present の後の出し直しを省く。|
|5b-6|gfx2_layer_direct（新設）、gfx2_layer_revoke・gfx2_layer_park・gfx2_sync_lock・gfx2_staging_failure・gfx2_staging_release・gfx2_map_rollback・gfx2_rebind（追従）|先行表の「DISPLAY の alias を DIRECT で lock したまま…」の行の lock の部と「実 rebind の revoke で解除失敗」の行。結線段の表の「DIRECT の R lock、RW unlock」「部分 map の失敗と unmap の失敗」の行（R の staging は B の値で層を含まない。unmap の失敗は IO・転送 0・staging と面は残り、locked_surf は空く）。binding の無い head の lock は今のまま（front の読み・直接の map）。|staging を合成済みの front から読む。locked_surf を見ない。unmap の失敗の後に転送する。失敗の後に staging を返す。|
|5b-7|gfx2_layer_direct、gfx2_layer_issue（追従）、gfx2_submit_scan・gfx2_gf_flip・gfx2_scan_release（追従）、gfx2_gf_display|先行表の GF の 2 行（f1 完了・f2 故障、先頭 op の emit の IO）と、lock 中の submit の BUSY。結線段の表の「GF の 2 head…」「束で途中の emit・kick・待ちに故障」「先頭書込み、次が副作用前の拒否」「head 0 scan→head 1 scan COPY」の行。走査 1 の拒否は begin・finish とも 0 回。begin の後は finish が必ず 1 回。range が NULL の add は全面を戻す（fixture が直に呼ぶ）。|故障の後に scan を B に取り込む。未発行の拒否で旧 B に戻す。宛先だけ準備する。保留の scan の比較を省く。dirty の印を両 head に付ける。|
|5c-1|gfx2_overlay（新設）、gfx2_reserved_status・gfx2_owner_release・gfx2_session_exit（追従）、提供者ごとの検査（動画の行）|結線段の表の「全15組を caps→check→SET→OFF」「enabled 0件→片 head のみ…」「奇数の crop と負原点」の行と、「有効世代で CPU begin または先行 fence 失敗」「未対応実面＋先行失敗」の行の SET の部。門の順（§2）: 無効な head は INVAL、持ち主でなければ BUSY、scan と重なる入力は INVAL、binding の無い head と、転送できない plane を含む Frame は、照会 0・実行 NOSYS。待ちの失敗の IO は NOSYS より先。正長を名乗って残部が読めない命令は INVAL。Frame の解決（video_plan_input）は SET 1 回につき 1 回。回収: 結線段の表の「表示中の構成 plane への upload に装置の故障」の行と、SET の直後の LOST・SET の直後の leave（失効の手）・持ち主の終了のそれぞれで、snapshot のページが 1 回だけ返る（保管の部は 5f-1）。360 は Trident の hw が B(4,1,1)・基本 4・基本 5 で 1、ほかは 0。5a-1 と同じ payload が実行される。|NV44A の textured を保持型の hw に足す。末尾の plane の検査を飛ばす。無効な head を OR する。binding の無い head を数える。clip の後を原点にする。snapshot を live の plane に替える。先に NOSYS を返す。LOST の時の返却を省く。終了の時に overlay の owner を見ない。|
|5d-1|gfx2_cursor_layer（新設）、gfx2_caps_size（追従）、gfx2_of_pixels（ARGB8888 の S）|結線段の表の「1×64、64×1、半透明…」「両 CPU の caps→通常 ARGB8888 S…」の行と、cursor の拒否の順（grant なし BUSY・失効した sid STALE・他 owner BUSY・locked BUSY・本人 LOST は IO）。sid 0 と形式違いは INVAL。LOST の間は入口の IO。binding の無い head は装置の口が 1 回呼ばれ、層は 0。公開の caps は 64・64・ARGB8888、adapter の中の caps は不変。of_fb で ARGB8888 の S を mode_set に渡すと INVAL。|alpha=0 を再量子化する。端点を 32 bit で足す。画像を sid のまま借りる。他 owner を INVAL にする。binding の無い head でも層に入れる。|
|5d-2|gfx2_draw_abi（追従）、gshell_excl（追従）|欄 25〜27 が thunk になり、WM の文脈から 3 口が通る。予約の文脈の期待（表の中 NOSYS・外 INVAL）は、予約の欄が無くなるので照合と変異ごと外す。gshell は、移動で DRAW を描き直さない（get・put が 0 回）。PC-98 の GUI のカーソルの画面は、取り込みの後に PM が NP21/W で見る。|thunk を予約に戻す。|
|5e-1|gfx2_layer_dac（追従）、trident_sync・gfx2_trident_draw（追従）|先行表の「Trident reset の DAC 書込み途中で IO」の行。set_key が 6 バイトを書き、採用は成功の後。期限つきの待ちは、VSYNC が固着した偽レジスタで dl_us の内に負を返す。|reset の冒頭で論理鍵を採用する。深度を先に採用する。put で鍵の設定を省く。|
|5e-2|gfx2_trident_layer（新設）、gfx2_module_abi・gfx2_module_text（追従）|結線段の表の Trident の行（「二色→第三色→二色」「論理表と 6bit DAC」「sw_cursor=1」「未確認 mode、幅×2≠16B丸め…」「広い動画を狭い cursor が横切り」「候補 VRAM 不足、CR8E 成功直後の DAC IO、VSYNC 固着」「旧 DAC 6バイトに非既定値」「非既定 DAC→RV16 A→B」「停止口登録後」）。実物の T の video・cursor と、偽の DAC・VRAM・レジスタ。mode の表は fixture の 1 件。製品の表（0 件）では MMIO の発行 0・SW。HW の動画だけが出ている head で箱を横切る部分 present をしても、front の箱は鍵のまま（動画が消えない）。|pitch の丸めを見ない。鍵を DRAW に書く。ON の印だけで停止を判定する。disable の発行だけで返す。期限なしで待つ。DAC の照合を省く。OFF で交換の直前の値を使う。製品の 0 件でも now_hw を 1 にする。|
|5e-3|gfx2_gf_cursor_layer（新設）、gfx2_layer_deadline（追従）、gfx2_gf_display|結線段の表の GeForce の行（「32正方形→半透明→64正方形」「blank/DPMS→色変更→復帰、doublescan」「mode 成功・transaction 復元時に旧 visible と新要求を違える」）と、先行表の「GF の flip で deadline_ms が大きい時と…」の行。managed の head では、4 つの低層の所から show が出ない。画像の転送の直後から位置の確定まで enable=0。旧カーソルの表示中に、適合しない候補（半透明）と prepare の拒否を入れても、旧カーソルの VRAM と enable は不変（prepare の間の MMIO と VRAM の書込み 0）。HW→HW の更新: 画像の交換は display に渡した候補の画像と位置が VRAM と位置のレジスタに出る。移動だけの時は、stop が 0 回で、位置の書込みだけ。HW→HW でも prepare が 1 回呼ばれる。|低層の 4 か所の条件を 1 つずつ外す（4 件）。prepare で画像を転送する。同じ予約の更新で prepare を飛ばす。display が前回の画像と位置を使う。ms を u32 で掛ける。符号なしで比べる。|
|5f-1|gfx2_session_switch・gfx2_of_session（場合を足す）、gfx2_overlay|結線段の表の「同 sid を再 SET、2 head で共有→…親を休止→復帰失敗→owner 終了」の行の保管の部と、「部分 present→動画と cursor 移動→親→子 STOP→親」の行。子に親の層は無い。親の grant の公開の前に層が出ている。復帰の失敗は 2 つの走行に分ける。走行 1（LOST でない失敗。unpark の成功の後の grant の公開の失敗）: 失効の手は HW の層の stop を 1 回行うだけで、snapshot とカーソルのページを返さない。失敗の直後は snapshot が有効、session が像を返す時に保管の側から 1 回返り、その後の持ち主の終了では返らない。次の譲渡の欄は空から始まる。走行 2（LOST。2 つ目の head の再表示の故障）: IO で grant は公開されず、故障の時点で 1 つ目の head の current が空である事と、snapshot とカーソルのページを返した元が保管の欄である事を採点する。各 1 回だけ返り、像を返す時と終了では返らない。成功の走行では、grant の公開の後にだけ head の current に組が入る。|親の休止で snapshot を返す。子に旧画像を継ぐ。親の再表示の前に grant を公開する。2 つ目の head の成功の前に 1 つ目の head へ移す（早すぎる移管。保管の欄も一緒に空にする形でも、走行 2 の「current が空」「返した元が保管の欄」の採点で落ちる）。grant の公開の前に移す（走行 1 が、失効の手の返却で落とす）。像を返す時の保管の回収を省く。|
|5f-2|gfx2_modeset_failure・gfx2_quiesce・gfx2_gf_flip（追従）、gfx2_layer_base|mode の切替の 4 つの結果（確保の拒否・停止の故障・切替の前の拒否・成功）ごとに、層と B が §2.2 のとおり。切替の前の拒否の後は旧 head に層が出ている。flip は、GeForce・of_fb の binding のある head が BUSY、標準4面が INVAL、どちらも出力 0。結線段の表の「HW 層の stop の VSYNC 固着を含め…dl_us に到達」の行。DPMS の後に再評価が 1 回。|切替の前の拒否の後に層を出し直さない。LOST の後に stop を呼ぶ。通常の OFF に期限なしの stop。|
|5f-3|gfx2_of_session・gfx2_gf_palette・提供者ごとの 6 検査（場合を足す）|公開の口（raw・SDK・WM）から、完了条件の列（部分 present → 重なった動画・カーソルの移動 → 色の交換 → hide → 復帰）を 6 提供者で通し、各時点の物理の出力と独立に計算した画素を比べる。結線段の表の「色交換の後、of_fb の OSRI 表示中に move・非整列部分 present…」の行。|旧色で cursor を量子化する。解除で shadow を読む。saved と B を共用する。|
|5f-ゲスト|ゲスト gxlayer（下）|結線段の表の「PC-98 と PowerMac のゲストで共通列」の行。|present を全画面に置き換える（host の 5b-3 の「当たらない帯」と部分 present の行で検出）。|

### ゲスト gxlayer（5f-ゲスト）

- 入口は両機種で同じ。CUI のシェルから `gxlayer [秒数]`。引数の規則は gfx2draw と同じ（無しは 5 秒、1〜9999、採取点は秒数か 'n' の早い方、不正な引数は stage=args の FAIL）。GUI wire は使わない（全画面の所有 GX のアプリ）。M2 の後の像で、シェルから起動する。
- 列（head 0）。gfx2_draw_enter(0) → 画面の DRAW の全面を番号 1 で塗って全面の present［P1］→ 16×16 の ARGB8888 の S に PM の形（不透明の白の十字と半透明の縁。バイトの配列で put）→ cursor_image → move(100,100) → show(1)［P2］→ gfx2_video_create（YUY2、64×48）と upload（固定の縦縞）→ SET の check=1 → SET（target は (200,120) の 128×96、filter=1）［P3］→ DRAW の (190,110) の 150×120 を番号 2 で塗って同じ矩形だけ present［P4。動画とカーソルは上に残る］→ move(260,160)［P5。動画の上］→ show(0)［P6］→ OFF［P7］→ gfx2_draw_close。
- 出力は leave の後の CUI に、段ごとの rc の行と、最後の「gxlayer PASS rc=0 points=7」か「gxlayer FAIL stage=… rc=…」。文言は両機種で同じ。論理色の照合は、P4 の後に gfx2_draw_get で DRAW の (195,115) が 2、(10,10) が 1 である事（DRAW に層は入らない）。check=1 の戻りは 1（SW）。
- 物理の画素の採取は実装者が行わない。取り込みの後に PM が走らせる（PC-98 は NP21/W の画面採取、PowerMac は今の of_fb の受入と同じ採取口。P1〜P7 の図柄と、終了の後に CUI が戻る事）。host の検査は新設しない。

## 6　既存検査と固定

2026-12-11 の main の tests/registry.toml で、枝番が触るファイルを sources に持つ検査を引いた一覧。依頼の時は、段の差分で touched_checks.py を回して引き直す。

|枝番|触る既存の検査と追従|
|---|---|
|先行 fixture の追従|gfx2_layer_module_inputs は 5b-1（「three loader candidate tables」の予告と limits を外し、校正を layer_private.h と draw_bind.h の 2 ヘッダにする）。gfx2_layer_completion は 5b-3（期待 RED と通知の観測を外し、実 binding の画素で採点。空の sweep の wrap を外す。docs/tasks/DEFERRED_TESTS.md の GFX2-D5-COMPLETION-WIRE を閉じる）。gfx2_layer_revoke は 5b-6（変異 gfx2_layer_revoke_unlock_loses_stale・gfx2_layer_revoke_ordinary_lookup_first と、本人の再解除・sweep の後の列を外す）。gfx2_layer_park は 5b-6（再 drain の観測を外す。製品は変えない）。gfx2_layer_issue は 5b-7（期待 RED 3 件と started slot の注記・limits を外し、今の戻りを期待にする）。gfx2_layer_dac は 5e-1（期待 RED 2 件と二重故障の limits を外す）。gfx2_layer_deadline は 5e-3（期待 RED 2 件と limits を外す。変異は「ms を u32 で乗算」「符号なしで比較」と、1 回の flip の呼出しの中で発行と違う期限を渡す 1 件を残す）。|
|5a-1|gfx2_reserved_status（SET/OFF の 8 B の予約の期待 RED を外し、88・16 B の NOSYS と 8 B の INVAL に）、gfx2_draw_abi（8 B の予約を前提にした場合を正長へ）、gfx2_upload_copy・gfx2_mpeg_wait（V/extended.c を組む。期待は変えない）。gfx2_abi・gfx2_caps_size・gfx2_module_abi・gfx2_module_text は既存の slot・caps の大きさ・WM の表の offset が不変である事を見る。|
|5a-2|gfx2_draw_l0・gfx2_mpeg_prefix（U/queue.c と U の一覧を組む。U/layers.c は wildcard で入る）、gfx2_draw_abi。|
|5b-1|V/draw_bind.h を sources に持つ検査（121 本。宣言の末尾に足すだけで、期待は変えない）と sys/include/gfx_hal.h を持つ検査（56 本）。V/draw_bind.c を組む 16 本（下の 5b-3 の行と同じ）の runner と sources に V/layer_head.c を足す。gfx2_module_abi・gfx2_module_text・gfx2_register_twice（登録と ABI）。V/fence.c を組む検査（30 本）は gfx2_layer_lost の定義（製品か V/a0_weak.c の弱い定義）をリンクに足す。|
|5b-2|提供者ごとの検査（gfx2_pc98_pixels・gfx2_pegc_draw・gfx2_cirrus_draw・gfx2_trident_draw・gfx2_gf_transfer・gfx2_of_pixels）と、同じ提供者のファイルを組む gfx2_pc98_bind・gfx2_pc98_window・gfx2_gf_display・gfx2_gf_route・gfx2_of_session・trident_sync。V/backend_reg.c を組む検査（25 本）のうち、模型の native 表を登録する物は表に front_row を足す。|
|5b-3|V/draw_bind.c・V/draw_dirty.c を組む 16 本: gfx2_cirrus_draw・gfx2_draw_abi・gfx2_gf_detach・gfx2_gf_display・gfx2_gf_route・gfx2_mpeg_prefix・gfx2_of_session・gfx2_packed_core・gfx2_pc98_bind・gfx2_pc98_pixels・gfx2_pc98_window・gfx2_pegc_draw・gfx2_planar_budget・gfx2_planar_landing・gfx2_session_switch・gfx2_trident_draw。runner と sources に V/layer_present.c・V/cursor_blend.c を足す。V/display.c を組む検査（31 本。gfx2_present_retry の bounds・failed・partial の固定は、binding の無い head の今の経路なので変えない）。tests/support/gfx2_host.py の BACKING_SOURCES に製品の .c は足さない（詳細2 の決まりのまま。模型の節に空の定義を置く）。|
|5b-4|V/session_palette.c を組む 14 本（gfx2_packed_core・gfx2_session_switch・gfx2_present_retry ほか。層の無い head では順も値も今のまま）、V/owner_release.c を組む 15 本、sys/kern/exec/shell_service.c を組む 7 本。|
|5b-5|P/planar_present.c を組む 7 本（gfx2_pc98_bind・gfx2_pc98_pixels・gfx2_pc98_window と、同じ一覧を引く提供者の検査）。層の無い時の byte と saved は今のまま。|
|5b-6|V/lock.c を組む 26 本。gfx2_sync_lock・gfx2_map_rollback・gfx2_staging_failure・gfx2_staging_release・gfx2_paging_map・gfx2_rebind・gfx2_cpu_end は、binding の無い head の今の経路（front の読み、転送 → unmap の順）の固定をそのまま保つ。binding のある head の順（unmap → 転送）は gfx2_layer_direct が持つ。docs/tasks/DEFERRED_TESTS.md の GFX2-W0-DIRECT-RETRY は「再試行」を外して保持だけに書き換える。|
|5b-7|V/submit.c を組む 26 本（gfx2_submit_scan・gfx2_fault_submit・gfx2_backing_submit・gfx2_gart_visible ほか。runner と sources に V/layer_direct.c）、V/modeset.c を組む 24 本、gfx2_gf_flip・gfx2_scan_release・gfx2_modeset_failure。scan に当たらない面だけの束は add が何も積まないので、今の戻りと発行の数は不変。|
|5c-1|V/extended.c を組む 16 本（runner と sources に V/overlay.c と詳細4 の V/video_*.c）、gfx2_reserved_status、gfx2_video_order（詳細4 の代理。持ち主は詳細4）、gfx2_alloc_rollback・gfx2_alias_owner・gfx2_alias_update・gfx2_surface_state・gfx2_free_order（SET の後の元の面の free が通る事を足す）、gfx2_owner_release・gfx2_detach_failure・gfx2_session_exit・gfx2_lost（回収）。|
|5d-1|V/display.c を組む 31 本（binding の無い head の 3 口は今の委譲のまま）、V/caps.c を組む 11 本（gfx2_caps_size は大きさ不変、値は cursor の 3 欄だけ変わる）、gfx2_of_pixels・gfx2_shim。|
|5d-2|gfx2_draw_abi・gfx2_layer_park・gfx2_mpeg_prefix・gfx2_mpeg_wait・gfx2_pc98_bind・gfx2_pc98_window・gfx2_reserved_status（sys/kern/exec/shell_service.c を組む）、gshell_excl（userland/gshell/src/cursor.rs）。|
|5e-1・5e-2|trident_sync・gfx2_trident_draw・gfx2_layer_dac（T/video.c・T/cursor.c を組む）、gfx2_module_abi・gfx2_module_text。旧 put・旧 cursor の口の転送先・同期待ちの固定は変えない。|
|5e-3|gfx2_gf_display・gfx2_gf_flip・gfx2_gf_home・gfx2_gf_palette・gfx2_gf_scan・gfx2_lost・gfx2_layer_deadline・gfx2_gf_recover・gfx2_gf_pll・gfx2_tmds_budget（G の表示の層を組む）、gfx2_module_abi・gfx2_module_text。managed でない head（binding の無い head）の自動 show は今のまま。|
|5f-1・5f-2|sys/hal/gfx/gfx_core.c を組む 15 本（gfx2_session_switch・gfx2_session_exit・gfx2_planar_parent・gfx2_of_session・kdebug_display ほか）、V/modeset.c を組む 24 本、gfx2_sync_publish。層の無い親の退避と復帰は今のまま。|
|5f-3・5f-ゲスト|kdebug_display と gfx2_of_session は最終の画素の出所を確かめる。ゲストは c_dialect・ring3_instructions・src_owner・build_sources。|
|各枝番|src_owner・build_sources・include_layers・link_layers、V を触る枝番は ppc_common_compile、公開ヘッダを触る枝番は c_dialect。触った機種の make all を最後の変更の後に完走する。新設・変更した検査は --mutate。装置の物理の色・表示の順は実装段の観測事項。|

## 既存の直し (台帳の候補)

- T/video.c の reset は DAC 成功前に論理鍵と深度を書き換える。§2.2 の採用点に揃え、次の put が誤った鍵で塗る経路を閉じる。（済。今の main の trident_video_reset は 6 バイトの成功の後に採用する。set_key の 6 バイト化は 5e-1。）
- V/v1_bridge.c の alias 更新は revoke の失敗を捨てる。[境目の表 v4](GFX_LIB2_SHARED.md) の S-O-3 に従ってその IO を返し、再結線をしない。（済。今の main の v1_bridge_rebind は revoke の rc を返す。）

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
- §2.1: layer_present の引数 io と layer_head.io の関係、layers が NULL の提供者の行の読み書きが決まっていなかった → 引数 io は提供者の present の接続の表（base_row/front_row を必ず持つ）、layer_head.io は部品の layers（NULL は SW）と決めた。（2026-12-11 に、行の読み書きを native_ops の末尾の 2 欄へ移し、引数 io を外した。末尾の「今の main への埋め直し」。）
- §2.1: 部品が layers を渡す形が、詳細2 がやめた候補（packed_candidate）の末尾だった → 全提供者が持つ既存の GfxBackend の末尾の欄に決めた。
- §2.2: stop が着地を確認できない時の扱いが、grant 失効・隔離・受付閉鎖・drain 保持と箇所ごとに違い、持ち主が無かった → 既存の gfx2_adapter_lost で LOST にして予約を解放しない、の 1 つに決めた。
- §2.2: 親の休止・復帰・持ち主の終了で、組を誰がどの順で片付けるかが S-O-1 への参照だけだった → 3 つの順を本文に書いた。
- §2.1・§2.2: 持ち主の終了で組を探す鍵が無かった → overlay_state に SET を呼んだ owner の 1 欄を置き、それで引く。stop が失敗した時は装置の予約を残し、snapshot だけ drop する。
- §2.1: lock から unlock までの DIRECT の作業域の置き場と、finish が待つ f の出所が無かった → 置き場は layer_head の locked、f は finish の引数（submit は最新の発行済み f、unlock は 0）。同じ scan を指す別の sid の lock が locked を上書きしないよう、locked_surf の 1 欄で head ごとに 1 つに絞った（sol のレビュー r2）。lock が開いている間の同じ scan への DIRECT の submit も、同じ欄で BUSY にした（r3）。
- §2.1: 色の更新と層の再表示の前後と完了点 → DAC・LUT→層の再表示→色の影・lease・通知の確定、の 1 つ（詳細2 §2.6、詳細8 §2.5 と同じ）。
- §4: 先行する段（K1c・K1a・K1b・M2）が本票の何を使うかが書かれていなかった → 新設の型と関数は呼ばない。使うのは binding ごとの B と dirty、既存のカーソルの口、K0a の予約口の NOSYS だけ、と書いた。

### 後で削る候補（実装済みの試験）
コードと試験はこの棚卸しでは直していない。削る枝番は §6 の「先行 fixture の追従」の行（2026-12-11）。
- gfx2_layer_issue（tests/support/fixtures/gfx2/gfx2_layer_issue.c）: issue_failure と prefix_before_packet の期待 RED 3 件と「5b must read the product's started slot」の注記、registry の limits。開始位置で戻りを分けないので、今の戻りが正。
- gfx2_layer_completion: 期待 RED「no sparse completion notification before scan closure and failure record」、issue log の注記、__wrap_gfx2_dirty_add と confirmed[] の通知の観測、registry の limits。外す前に、成功した区間だけが clean になる事と、故障の時に adapter が LOST になる事を、5b の製品の接続（layer_present が書く実 binding の画素）の試験で採点する形へ移す。docs/tasks/DEFERRED_TESTS.md の GFX2-D5-COMPLETION-WIRE は、その持越しに書き換えてから閉じる。
- gfx2_layer_revoke: 変異 gfx2_layer_revoke_unlock_loses_stale・gfx2_layer_revoke_ordinary_lookup_first と、fixture の本人の再解除・sweep 後の列。sys/hal/gfx/v2/lock.c の、非公開の alias を旧 sid で再解除する枝（持ち主は S-O-3、詳細8）。
- gfx2_layer_park: 再 drain の観測（持ち主は S-O-2、詳細8）。
- gfx2_layer_dac: 期待 RED 2 件（reset の復元、失敗の後の同値 put）と registry の limits の二重故障。
- gfx2_layer_deadline: 期待 RED 2 件（半周期の上限、復元での期限の再生成）と registry の limits。
- gfx2_layer_module_inputs: 「three loader candidate tables」の後段の予告と registry の limits。ABI の増分の観測は残す。

## 今の main への埋め直し (2026-12-11)

この文書は 2026-12-05 の main 3e9748338 に合わせて書いた。その後 K1c・K1a・K1b（全提供者）・L0 と詳細3 の段 A・B-1 が main に入り、HAL・SDK・提供者の形が変わった。sol が読み取りだけで照合した「実装に出したら止まる所」45 件（~/os32-tmp/run/gfx2-d5-gaps/GAPS.md。リポジトリの外）を、設計者が今の main（5868cf5）のコードで確かめて 1 回で埋めた。ユーザー決定 2026-12-06（実装者に設計を埋めさせない）による。前の段（詳細3 の B-2〜F-3d、詳細8 の M2）は確定した設計の形を前提にした。確定本文の方針・ユーザー決定・境目の表の公開の形は変えていない。変えたのは HAL の内部の型と関数の形、呼出しの向き、段の割り付け、検査の追従で、下の表の「決めた事」のとおり。境目の表への問いは 0 件のまま（struct gfx_provider に足す overlay_hw は kernel の側の提供者の表の欄で、S-R-5 の「部品が渡す欄」には当たらない。native_ops・gfx2_binding・layer_private.h の型は HAL の内部）。ユーザーへの問いは 0 件。

指摘の文言より踏み込んで決めた所は次の 8 つ。

1. 呼出しの向き。本文は「提供者が present の中から共通合成器を呼ぶ」だったが、部品は別リンクで import が要るので、HAL が提供者の行の出力口（native_ops の末尾の front_row）を呼ぶ向きにした。layer_io から base_row・front_row を外し、layer_present・layer_repaint の引数 io を外した。標準4面だけは、組み込みの提供者の present が合成器の行の口を呼ぶ。
2. B の持ち主。packed は HAL が layer_head に持つ（0 で始まる）。標準4面は今の saved。of_fb は B が HAL、合成済みの saved が提供者。親の譲渡では B を保管しない（S-O-4 の「像は DRAW の 1 枚」に合わせた）。
3. 層を持つのは binding のある head だけ。raw だけの head の SET は NOSYS、raw のカーソルは今の装置への委譲のまま。
4. 合成が要る箱（SW の層と HW の動画の鍵）に当たらない行は、提供者の今の present を矩形のまま呼び、成功の後に B へ写す（行ごとの出力は箱に当たる行だけ）。
5. 2 つの head が同じ DRAW を読む場合を外した（今の main に入口が無い）。dirty の通知先は 1 つ。§5 の該当の行を head ごとの DRAW に書き換えた。
6. DIRECT の lock は、scan になった通常 sid も alias と同じ staging を使う。unlock は unmap を先にする。本人の旧 sid の再解除の枝を外す枝番を 5b-6 に決めた。
7. 5b の受入の層を fixture が置くカーソルにするため、整数の over（cursor_blend.c）を 5d から 5b-3 へ移した。色の再表示の結線を 5f から 5b-4 へ移した（詳細2・詳細8 の送りに合わせた）。
8. 5d-2 で gshell のカーソルを DRAW への描画から層へ切り替える（詳細8 §2.6 の「欄 25〜27 は 5d まで使わない」の受け皿）。

詳細4 に送る物（詳細4 の本文は直していない）: video_snapshot の中身を「解決」と「解決済みの plan から確保して写す部」に分けた口（§2「SET・OFF の門」の後の段落。5c-1 はその確定の後）、video_sample_row が snapshot の view を読む時に caller を使わない（NULL を受ける）事と、x・y が画面座標で位相を clip 前の target の原点から数える事（§2「SET・OFF の門」の後の段落）。4d の署名がこの 2 点と違う形で確定した時は、5c-1 の依頼の前に設計者が §2 の 1 段落を合わせる。

|GAPS|直した箇所|決めた事|
|---|---|---|
|01|§4 の表の先頭、§6「先行 fixture の追従」、後で削る候補|先行の 7 検査は登録済みで作り直さない。期待 RED・変異の削除を枝番に割り付けた（module_inputs は 5b-1、completion は 5b-3、revoke・park は 5b-6、issue は 5b-7、dac は 5e-1、deadline は 5e-3）。|
|02|§2「公開の型と宣言の置き場」、§4 5a-1|SET・OFF の型は詳細4 の 4a のヘッダと Rust の module の末尾。番号と GX の型は既存の定義を使い、二重に定義しない。GX の 3 口は os32_gfx2_draw.h と gfx2.rs の既存の extern の並び。|
|03|§2「359 の code 4・5 の戻り」、§5 5a-1|5a-1 は正長の表に 88・16 を足すだけで、残部は読まず check も見ない（NOSYS）。5c-1 の担当が正長を 1 回写す。USER の wrapper が見るのは header の 8 B までで、残部が読めない命令は 5a-1 が NOSYS、5c-1 が INVAL。WM は wm_extended から同じ入口。|
|04|§2「GX の包み」、§5 5a-2|依存は詳細3 の F-2。check=1 は flush 0・wait 0・dispatch 1、check=0 は gx_sync の後に dispatch 1。gx_sync の負はそのまま返して dispatch 0（STALE の後に query しない）。§5 の「GX が wait rc を直返し」の変異を外した。|
|05|§2「GX の包み」、§4 5a-2|gfx2_draw_extended の実体は U/extended.c の 1 つ（詳細3 の F-3a）で、5a-2 が code 4・5 の枝を足す。面は全部 NULL、NOSYS は T に回さない。U/layers.c はカーソルの 3 口だけ。|
|06|§4 の登録の規則、5a-2|U は両 CPU の wildcard と OWN_COMPILE の 1 行。記号の確かめは、Rust が gfx2_draw_abi の探針、C が両機種のゲスト gfx2ext への 1 呼出し（PowerPC のアプリは archive を自動でリンクしないため）。|
|07|§2.1「B の持ち主」、§3|packed の 5 提供者は HAL が layer_head に B を持つ（transfer_fmt、詰めた pitch、0 で始まる、失効の手で返す）。標準4面は今の saved。of_fb は B が HAL、saved が提供者。|
|08|§2.1 の断片と「型の順と置き場」|layer_direct_head を layer_head の前に宣言。video_read_view・overlay_state は前方宣言だけにして、5b は詳細4 に依らない。overlay_state は 5c-1 の V/overlay.h。Trident が view を読む 5e-2 で V/video.h を contracts に足す。|
|09|§2.1「呼出しの向き」「head の寿命」|HAL が提供者を呼ぶ。足すのは native_ops の末尾の base_row・front_row で、部品の import は無い。5b の非 NULL の layers は fixture の模型、製品の表は 5e-2・5e-3。|
|10|§2.1「head の寿命」の表|失効の手が、adapter が OK の時だけ stop → release → unbind を呼び、CPU の側を返す。LOST の時は gfx2_adapter_lost の中で返却だけ（layer_io は呼ばない）。部品の解除は今の順のままで、unbind は呼ばない。|
|11|§2.1「確定の単位」|span に切るのは今の V/draw_dirty.c のまま。layer_present が採用した行数を layer_head の done に置き、present がその行だけ clean にする。B の採用は行（当たる帯）か帯（当たらない帯）ごとに 1 回。|
|12|§2.1「raw の present」、§5 5b-3|binding のある head の raw は、機種の push と gfxsync の所を layer_present に替える（候補は DISPLAY の alias の画素）。穴の受入は DRAW だけ。raw の外接の dirty は、全幅で上辺から始まる時だけ成功した行ぶん縮む。|
|13|§2.1「標準4面」、§4 5b-5|DRAW の確定は提供者の present の中で、層に当たる行だけ合成する。saved には draw だけ。全面は裏の bank → 当たる行の上書き → 帰線 → DP → saved。旧 present は書いた後に layer_repaint を 1 回。|
|14|§2.1 の本文と「DRAW と dirty」、§5 の GF の 2 head の行|DRAW は head ごとに 1 枚で、共有する入口は無い。通知の集約点は持たない。受入を head ごとの DRAW に書き換えた。|
|15|§2.1「backing の照合」、§4 5b-1・5b-7|識別は詳細3 の (空間, 先頭)。今の scan は scan_sid の面か DISPLAY の alias、保留は pend_sid。照合の口は layer_scan_head の 1 つで、SET・add・mode_set・flip が使う。GF の側には足さない。|
|16|§2.1「DIRECT の lock と unlock」|通常 sid も alias も同じ staging（面の欄、呼び手の owner）。読みは B。unlock は unmap → 成功なら合成して B に採用。unmap の失敗は IO・転送 0・KEEP で、locked_surf は空ける。|
|17|同上、§6 5b-6、既存の直し|rebind の rc と master PD の退出は今の main に入っている（変えない）。本人の旧 sid の再解除の枝と、その変異 2 件を外すのは 5b-6。|
|18|§2.1「DIRECT の submit」の手順 1・4|命令ごとの元と宛先の矩形を決めた（等寸は平行移動、拡縮は元の全体、READBACK は元を R）。走査 1 の拒否は begin・finish とも呼ばない。begin の後は finish を必ず 1 回。|
|19|同上の表、§4 5b-7|依存は詳細3 の D-a。finish は adapter が OK で rc が 0・INVAL・NOSYS の時だけ取り込む。finish の中の負は、rc が 0 だった時だけ IO。done と fence は submit が今のとおり書く。|
|20|§2.1「窓の COMMIT」、§5 5b-3|欄29（COPY）と欄22（確定）は断片ごとに別の完了点。COPY の途中の IO はその断片の確定 0 回、確定の途中の IO は上の行だけ採用。成功済みの断片は残る。受入を 2 つに分けた。|
|21|§5「枝番の受入」の冒頭、§4 5b-3・5b-4|5b の層は fixture が置くカーソル（5b-3 は current に直に、5b-4 から layer_set）。動画の行は 5c-1、公開の口からの通しは 5f-3 で走らせ直す。|
|22|§5「枝番の受入」の冒頭と 5b-2・5b-3、§6|6 提供者は登録済みの提供者ごとの検査に場合を足す。completion の 2 点は 5b-3 で実 binding の画素に替える。ABI の校正は layer_private.h と draw_bind.h の 2 ヘッダ（5b-1）。|
|23|§2「SET・OFF の門」と後の段落|解決は門で 1 回（video_plan_input）、待ちは SET が 1 回。写しは解決済みの plan から取る（分けた口は詳細4 の 4b に送る）。sampler には SET の時に組んだ Blit を渡す。|
|24|§2「SET・OFF の門」|無効な head は INVAL、持ち主でなければ BUSY（display.c の context と同じ式）、binding の無い head と転送できない plane は照会 0（HOW_NOSUPPORT の成功）・実行 NOSYS。|
|25|§2「360」、§4 5c-1|15 細分と基本 4・5 は V/overlay.c の gfx2_overlay_caps。hw は提供者の表の overlay_hw（Trident の行）で 5c-1 に入る。now_hw は layers の check の結果で、製品は 0。|
|26|§2.2「持ち主の終了と LOST」|停止口は gfx2_layer_owner_exit(owner)。呼ぶのは gfx2_owner_release（as の owner）と shell_service_retire（WM の owner）。LOST の即時の返却は gfx2_adapter_lost の中。欄を NULL にして二重に返さない。返却の負は捨てる。|
|27|§2「層を持つ head」|層は binding のある head だけ。raw だけの head は SET が NOSYS、カーソルは今の委譲、能力に数えない。bind する時点は 3 つのまま。|
|28|§2「カーソルの 3 口」|世代の引数は足さない。LOST は入口の IO。面の解決は専用の static の口で、sid 0 は INVAL、解放済み・世代違いは STALE、他 owner と LOCKED は BUSY、本人の LOST は IO。§5 の「raw cursor も同結果」を直した。|
|29|§2「カーソルの 3 口」の末尾、§5 5d-1|通常 S の ARGB8888 は詳細3 の C-2 で入っているので、of_fb の shim_caps は変えない（走査は INDEX8 のまま）。公開の caps の cursor の 3 欄だけを替える。PM はバイトの配列で渡す。走査の拒否を受入に置いた。|
|30|§2「GX の包み」、§4 5d-2|5a-2 の包みは kernel の戻りのまま（WM は予約の NOSYS）。5d-2 が欄 25〜27 を thunk にし、gshell の cursor.rs を image・move・show に替える。|
|31|§2.2「持ち主の終了と LOST」の表|カーソルだけの組は layer_head の cursor_owner で引く。明示の leave は失効の手が全部返す（AS が生きていても）。|
|32|§2.2「生のページ」、§3|層のページは V/layer_head.c の static の 2 関数（pgalloc の owner 指定の口）。owner と返す所を表にした。V の外から呼ぶ記号は V/a0_weak.c に弱い定義。|
|33|§5 5a-1・5c-1・5d-1、§6|8 B の予約の期待は 5a-1 が gfx2_reserved_status と gfx2_draw_abi で正長へ。15 組と snapshot は新設の gfx2_overlay（5c-1）。両 CPU の ARGB の通しは gfx2_cursor_layer と gfx2_of_pixels（5d-1）。|
|34|§2.2「Trident」の鍵の項、§4 5e-1|reset の採用点は今の main で直っている。6 バイトの書込みを 1 つの関数にし、set_key と層の表が通る。旧 put の省略・旧の鍵塗り・tick は旧 API の物として残す。層の予約は別の block。|
|35|同上（mode の表・期限・発行済みの印）|確認済みの mode と fetch の退役の読出しは T/layer_video_modes.c の表（製品は 0 件、fixture が差し替える）。期限つきの待ちを T/video.c に足す。issued は CR8E の直前に立て、後の負は issued を見て disable。|
|36|同上（front の鍵）、§2.1「確定の単位」|合成器が HW の動画の箱に鍵の値 0 を置き、front_row が出す。scan は今の present と同じ display。移動は layer_set、DIRECT の後は finish の display が箱の全体を出し直す。|
|37|同上（カーソルの適合）、§4 5e-2|cursor_supported と色の変換を、状態を書かない 2 つの口に分ける。check は candidate の実効の表で呼ぶ。prepare は検証だけで、画像と色の反映と採用は display。|
|38|§2.2「GeForce」、§4 5e-3・5f-2|managed は表示の状態の 1 欄（bind が立てる）。抑える所は 4 つ。HAL を通る出来事は layer_reeval、blank と transaction は部品の中の 1 関数。|
|39|§2.2「GeForce」の期限の項、§6「先行 fixture の追従」|同じ期限を求めるのは 1 回の呼出しの中だけ。AGAIN の後の poll は今のまま。deadline の期待 RED 2 件を外し、変異 3 件を残す（5e-3）。|
|40|§5 5e-1〜5e-3、§6|Trident は新設の gfx2_trident_layer と trident_sync・gfx2_trident_draw、GeForce は新設の gfx2_gf_cursor_layer と gfx2_gf_display、module は gfx2_module_abi・gfx2_module_text、OSRI は gfx2_of_session。|
|41|§2.1「layer_set と再評価」の色の段落、§4 5b-4|担当は 5b-4（詳細2・詳細8 の送りのとおり）。2 つの枝とも、装置の書込みの後・色の影の前に gfx2_layer_recolor。渡す表は「今の影に実効の表を重ねた物」。通しは 5f-3。|
|42|§2.1 の of_fb の文、§2.2「of_fb」|saved の持ち主は今のまま提供者。解除は今の osri_transfer の枝（of_fb_replay_saved は足さない）。front_row は saved を更新してから今の transfer。|
|43|§2.2「親の譲渡と復帰」、§4 5f-1|保管は組だけで、置き場は V/layer_head.c の head 別の欄。capture の末尾で park、grant の前に unpark（負は IO で grant は出ない）、grant の成功の後に unpark_done が current に入れて保管から移す。LOST でない復帰の失敗の直後は欄が残り、session が像を返す時に返る。session の失敗の経路の順は変えない。|
|44|§2.2「mode の切替」、§5 の flip の行|順は、確保 → HW の層の停止 → 切替 → 成功は組を移して再評価。LOST の後は装置口を呼ばず返却だけ（本文の「stop して」を直した）。flip は GeForce・of_fb が BUSY、標準4面は先の INVAL。|
|45|§5「ゲスト gxlayer」、§4 5f-ゲスト|両機種で同じ `gxlayer [秒数]`。GUI wire は使わない。登録は詳細3 の gfx2ext と同じ形。論理色は DRAW の GET、物理の画素は取り込みの後に PM が採る。|

### 照合 r1→r2 の変更 (2026-12-11)

sol の照合 r1（要修正。P1 3・P2 6）の直し。方針・公開の形は変えていない。

- (a) §2.1「head の寿命」: 層と作業域の確保（layer_head_new）を bind_screen の前に移した。標準4面は bind_screen の中で物理の mode が変わるので、NOSPC は必ずその前。受入を 5b-1 に足した。
- (b) §2.1「layer_set と再評価」: 候補の組で出し直し、同期の成功の後にだけ current・res を入れ替える。新しい像の持ち主は 0 が返るまで呼ぶ側。経路が変わる他方の層も同じ遷移に入れた。受入を 5b-4 に足した。
- (c) §2.2「親の譲渡と復帰」: gfx2_layer_unpark を int にし、負は復帰元へ IO で返して grant を公開しない。保管から移すのは全 head の成功の後だけ。LOST の時は保管も gfx2_layer_lost が返す、と分けた。受入を 5f-1 に足した。
- (d) §2.1「確定の単位」: front を出した後の B への読戻しの負は、rc の種類に依らず装置の故障（LOST・IO）にした。受入と変異を 5b-3 に足した（下の反論）。
- (e) §2.1「確定の単位」と断片: 帯の分け目を「合成が要る箱」（SW の層と、HW の動画の鍵の箱）にした。HW の動画だけの部分 present の受入を 5b-4（模型）と 5e-2（Trident の実物）に足した。
- (f) §2「SET・OFF の門」: 経路の判定に、詳細4 の planner が付ける plane の経路（転送できない plane は照会 0・実行 NOSYS）を入れた。解決は門の 1 回で、写しは解決済みの plan から取る。分けた口は詳細4 の 4b に送り、5c-1 はその確定の後。
- (g) §2.1 の断片と「DIRECT の lock と unlock」: layer_head の locked を struct layer_direct にした。staging を持つ項の finish は scan からの取り込みをせず、RW の時だけ staging を 1 度 B に採用する。unmap の失敗は finish を呼ばない。
- (h) §2.1「窓の COMMIT」、§5 5b-3: 完了点を断片ごとにした。失敗した断片と成功済みの断片の期待を分けた。
- (i) §2「359 の code 4・5 の戻り」、§5 5a-1・5c-1: 正長を名乗って残部が読めない命令は、5a-1 が NOSYS、5c-1 の全体の写しが INVAL。

反論。

- (d) 読取りを先に済ませる順は採らなかった。先に B へ読むと、present が出力の前に拒否した時（無効な head の NOSYS など）に B だけが進み、層の出し直しが未確定の画素を front に出す。順は present → 読取りのままにし、指摘の状態（front だけが進む）は LOST で終わらせた。

### 照合 r2→r3 の変更 (2026-12-11)

sol の照合 r2（要修正。P1 5・P2 2）の直し。方針・公開の形は変えていない。枝番は 5c-2 を 5c-1 に畳んで 19 本。

- §2.1「layer_set と再評価」: 停止か出力に着手した後（手順 3 から後）の負は、rc の種類に依らず IO・LOST に揃えた。旧の層を止めた後に旧の組だけが残る結果は無い。受入と変異を 5b-4 に足した。
- §2.2「GeForce」: prepare は検証まで（hide も VRAM の書込みもしない）。画像の転送・番地・位置・show は、旧の層の停止の後の display が行う。受入と変異を 5e-3 に足した。
- §2.2「親の譲渡と復帰」: unpark は全 head の成功まで借りた像を current に入れない。途中の負は IO・LOST で、返すのは保管の側だけ。巻き戻しの手順を外した。
- 同じ節: LOST でない復帰の失敗の直後は保管を保ち、session が復帰を断念して像を返す時（drop_parent）に gfx2_layer_park_drop で返す。§5 の結線段の表の行も合わせた。
- §4・§5・§6: 動画の回収（gfx2_layer_owner_exit と gfx2_layer_lost の動画の部）を、SET を公開する 5c-1 に入れ、5c-2 を畳んだ。SET の直後の LOST・leave・終了で各 1 回の返却を 5c-1 の受入に置いた。
- §2.1 の色の段落: 装置の書込みの後の再評価の負は、rc の種類に依らず IO・LOST（§2.1 の本文と同じ）。受入と変異を 5b-4 に足した。
- §5 の 5f-1 と結線段の表: 復帰の失敗を、LOST でない走行と LOST の走行に分けた。変異に、早すぎる移管（二重の返却で落とす）と、像を返す時の回収の省略を足した。

反論は無い。

### 照合 r3→r4 の変更 (ユーザー決定で 4 回目、2026-12-11)

sol の照合 r3（要修正。P1 3・P2 1）の直し。ユーザー決定 2026-12-11「4 回目で直して確定 (推奨)」で往復を 1 回だけ足し、この直しで確定する（票 §0）。方針・公開の形は変えていない。

- §2.2「親の譲渡と復帰」: 像の移管を grant の公開の成功まで遅らせた（PM 決定。sol の推奨の案）。unpark は res だけを head に置き、grant の成功の後の gfx2_layer_unpark_done が current に入れて保管から移す。grant の失敗の時、失効の手は HW の層を止めるだけで、像は保管の欄に残り、drop_parent が返す。
- §2.1 の断片と「layer_set と再評価」、§2.2「GeForce」: display に候補を渡す（layer_io の display の引数）。HW の候補は、予約を取り直さない HW→HW の更新でも必ず prepare で検証する。同じ予約を使い続ける層は止めず、display が候補の画像・位置・可視で出し直す。受入と変異を 5e-3 に足した。
- §4: SET を公開する 5c-1 とカーソルを公開する 5d-1 の依存に、標準4面の合成を結線する 5b-5 を足した（標準4面で、次の DRAW の present が層を上書きしないように）。
- §4 5f-1・§5 5f-1: 送り項目として、2 つ目の head の故障の走行が「1 つ目の head の current が空」「返した元が保管の欄」を採点する、と書いた。早すぎる移管の変異は、保管の欄も空にする形でも落ちる。
- §2・§2.2: snapshot とカーソルの画像のページの owner を LEDGER_OWNER_KERNEL に揃えた（詳細4 の照合の指摘。DEVICE の種別の owner は pgalloc が RAM を拒む）。

反論は無い。

### 照合 r4 の後の直し (PM 決定 2026-12-11)

sol の照合 r4（r3 の 4 件は解消。残りは枝番の依存の表への追加）を直して確定とする。照合はもう回さない。

- §4: 5c-1 の依存に 5a-1 を足した（SET・OFF の型と 359 の正長の表は 5a-1 で入る）。
- §4: 5c-1 と 5d-1 の依存に 5b-7（5b-6 を含む）を足した。DIRECT の結線の前に層を公開すると、今の lock が合成済みの front を読み、unlock と submit が層を上書きするため。
- §2.2 の遷移の項と「Trident」のカーソルの適合、§4 5b-4・5e-2 の送り項目: 止めるのは HW でなくなる層と別の予約に入れ替わる層だけ、固定の予約の prepare は検証だけ、画像・色の装置への反映は display、に揃えた。
- §2「SET・OFF の門」の後の段落: 写しの呼出しを video_snapshot_fill(&plan, &f, LEDGER_OWNER_KERNEL, &out) と書いた（詳細4 の 4b の口）。
- §2「GX の包み」: code 3・7 は gfx2_draw_extended に枝を持たず、詳細4 の専用の入口（gfx2_video_upload・gfx2_video_blit）が受ける、に揃えた。
- **5a-2 の実装レビュー (sol、2026-12-14) で決めた 1 点** (PM が設計者として決定、sol の推奨のとおり): extended の code 4・5 の `check` は公開 payload の値域 (0・1) だけを受ける。GX は範囲外の check を、長さの誤りと同じ位置で (GX の生存の確かめより前に)、同期も dispatch もせずに INVAL で返す (5c-1 の kernel の門とは別に、GX でも公開の値域を守る)。5a の raw 359 の扱いは変えない。
- **5b-1 で決めた 1 点 (2026-12-14、PM が設計者として決定、astra の推奨案 A)**: §2.1 の `layer_io.bind` は失敗しない登録の処理とし、戻り型を `void` にする (`void (*bind)(void *provider,W head,void *bind_ctx,struct layer_head *h);`)。§2.1 の表「gfx2_adapter_unregister」の「提供者の bind は、前の head の記録を無条件に置き換える」と同じ考え方で、呼び出す layer_head_adopt (void) に失敗の経路を作らない。装置の確保など失敗し得る処理は prepare・display に置く。
- **5b-1 の像の削り (2026-12-14、PM が設計者として決定、sol の 5b-1 のレビューの P3 の案)**: 5b-1 の後、CI の build_identity の像 (build/out/r1/vmkernel.lz4) が 520,345 B になり、公開の上限 MAX_IMAGE_SIZE 520,192 B (U52 の段 1 で据え置き、上げるのは段 2 と Ra266 の移行の後) を 153 B 超えた。layer_scan_head (V/layer_head.c、5b-1 の製品には呼び出し元が無い) を、最初の呼び出し元がある段 (§2.1 の「backing の照合」の SET・add・mode_set・flip のうち、最も早く入る段。5b-6 の DIRECT の lock。§4 の順で SET の 5c-1 より先) へ移し、5b-1 の製品からは外す。5b-1 の断片の宣言と、その段の検査の期待はそれに合わせる。
