# gfx-lib2 詳細5　第6稿　保持型動画表示とカーソル

> 出所: gfx-lib2 の d5/DESIGN.final.md（2026-12-05、fable reviewer 全体承認、P1 0件）。
> 状態: **確定 (2026-12-15)** — U71・U72 の直し (astra 起草、sol との往復 3 回、記録 ~/os32-tmp/run/d5-u71/ と d5-u71-rv/)。
> 2026-12-15 改訂。main 4f3611af9 の確定稿に U71・U72 を反映。2026-12-11 の埋め直しと照合の経緯は同版の履歴を参照。§4 が段分け、§5 が受入。既済段の試験記録は残りの段での故障注入を求めない。

基点 main 3e9748338。[段0](GFX_LIB2_DESIGN.md) の A/B/C を用いる。

## r5→r6 の変更

- P1-1・2　DIRECT の発行・完了は [境目の表 v4](GFX_LIB2_SHARED.md) の S-I-6、S-F-4、S-F-5 に統一した。
- P1-3・4　退出と旧 alias は [境目の表 v4](GFX_LIB2_SHARED.md) の S-O-2、S-O-3 を引き、実 park STOP と rebind の観測を分けた。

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
|保持型動画|sys/dev/video/trident/video.c（video_disable・tri_video_set_key・video_zoom・video_display・video_fill_key・video_doublescan・tri_video_put・tri_video_query）。sys/dev/video/trident/backend_trident.c（tri_hal_mode・diagnostics） は診断表への露出。旧 put は公開 gfx2 に接続しない。tri_video_query/put/stop の対象は RV16・YUY2・YV12、上限1024、YV12 は CPU で packed 化。色鍵塗りは表示面を指し RAM fallback は client にも書く。既存 put のままでは独立した確定画像を保てない。|
|物理表示の境界|sys/platform/pc98/gfx_selector.c（g_backend_list）（x86 側5種の登録）、sys/dev/video/of_fb/backend_of_fb.c（saved・of_fb_bind・transfer・palette）、sys/dev/video/of_fb/of_fb_osri.inc（osri_transfer）。of_fb には保護行と OSRI の saved/visible がある。sys/dev/video/of_fb/of_fb_v2.c（of_fb_v2） の cursor 表は v1 に委譲する。|

### ハードの根拠と採用範囲

- NVIDIA 製品表 PureVideo Product Comparison p.1 の AGP 6200 は動画処理の製品分類。PCI 10de:0221 は envytools f102b82（MIT）docs/hw/pciid.rst:561、NVIDIA 著 xf86-video-nv 8234bce（MIT）src/nv_driver.c:325。refs/geforce6200/LICENSES.md:17 のとおり頭書きのない nv_video.c は挙動確認のみ。src/nv_video.c:290–309 の専用 overlay 選択条件から 022x は外れる。xf86-video-nouveau 4ee596fb3a3f（MIT）src/nouveau_xv.c:1927–1944 の専用面選択にも NV44A は入らない。src/nouveau_xv.c:2228–2230、src/nv40_xv_tex.c:211–242 の NV40 系 textured video は render target に描く。詳細4の VIDEO_BLIT は DRAW を更新し、表示は後の present。OS32 で専用面は未検出。0221 の保持型 overlay の hw/now_hw はともに0。[メーカー製品表](https://www.nvidia.com/docs/CP/11036/PureVideo_Product_Comparison.pdf)
- 同じ NVIDIA ドライバ src/nv_cursor.c:214–267 の ARGB 本体と sys/dev/video/geforce/display/cursor.c（gf4_cursor_image） の hide→予約画像へ転送→番地→再表示が GF の根拠。SW と量子化が一致する不透明色と透明画素を初版の HW 対象にする。半透明は共通整数式で出す。
- Trident は xf86-video-trident d72dd04c1969（MIT/X11）src/trident_dac.c:1046–1214 の色・位置・画像・有効化を参照。動画の専用面は Ra266 で適合 mode が確認できるまで対象外。

### x86 と PowerPC

|利用者の入口|PC-98（4面、PEGC、Cirrus、Trident、GF）|PowerMac G4（of_fb）|
|---|---|---|
|同じ GX で SET、image/move/show、部分 present、OFF|共通の画素と負 rc。最終出力だけを4面番号、DAC、packed front または検出済み HW 面へ送る。|同じ画素と負 rc。論理番号から固定 CLUT へ写し、保護行を除いて firmware FB へ送る。|

既存 HAL の caller と確定経路を両 CPU で共有する。専有4面の番号と端ビットは詳細1、packed/scan/flip と firmware FB は詳細2が所有する。詳細5は各装置の選択・モード設定を重複実装しない。

## 2　公開口、参照の寿命、能力

SDK、raw、WM の caller と権限は [境目の表 v4](GFX_LIB2_SHARED.md) の S-C-1、拡張入口の登録解決は S-R-1。head は現在 enabled の実 head 番号。raw cursor の image の解決と戻りは本節「カーソルの 3 口」の手順に従う。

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

gfx2_ext_caps の番号・公開段・集計は [境目の表 v4](GFX_LIB2_SHARED.md) の S-R-2、S-R-3。既存80B命令の gfx2_check_actual に overlay の payload を渡さない。
head 無指定の各欄は独立に集約する。hw は adapter の検出・形式の根拠、now_hw/now_sw は enabled head に登録済みの該当経路の OR、exact は同一 head に厳密な経路が一つ以上あるかの OR。OFF の HW 経路は停止・着地確認が実装され対象 mode で物理 plane が利用可能な時だけ数える。
以下の固定値は対象 mode の enabled head に SW 登録済みの場合。各 head の経路は登録・現在 mode 適合の両方を要する。enabled 0件または全経路が未登録か不適合なら hw は検出値のまま、残り3欄は0。片 head のみ有効ならその head の値だけを OR。対象 head が無効なら実面照会・実行は head 検証で INVAL、有効だが適合口なしなら OFF も NOSUPPORT。
|検出と実行経路|能力値と境界|
|---|---|
|4面、PEGC、Cirrus、of_fb、10de:0221|保持型 SET/OFF は 0/0/1/1。物理動画面の検出なし。カーソルは GF の適合画像に HW、ほかは SW。物理コネクタ・TV の検出は詳細2の値を維持。|
|9682、YUY2・nearest|active 9682 の識別と T/video.c の YUY2 専用面選択が hw=1 の根拠。SW 登録後 1/0/1/1。直接 YUY2 は初版全 mode で now_hw=0。実面 how=SW、実行は snapshot を整数変換する。|
|9682、他の14組・OFF|他の SET は 0/0/1/1、OFF は 1/0/1/1。hw の根拠は下の「gfx2_ext_caps」。|
|予約段|SET/OFF の check・能力は [境目の表 v4](GFX_LIB2_SHARED.md) の S-L-4、S-L-5、S-R-3。|
|実面・空交差・OFF|適法でも転送不能な plane は照会 NOSUPPORT／実行は NOSYS。空 SET は全 plane が適合すれば SW／snapshot 保持・出力0。OFF は SW 表示中なら SW／B 再描画、未設定なら SW／成功0・出力0。|

照会は既知の同世代 fault/LOST を IO とし、未完の fence を待たない。raw/WM 実行は入口で世代を 1 回確かめ、適法な入力の先行する writer・fence を既存の待ち（sys/hal/gfx/v2/fence.c（gfx2_cpu_begin・gfx2_surf_quiesce））で 1 回待つ。そのあと経路を 1 回判定し、不適合なら NOSYS を返す。待ちの前後で登録・世代を照合し直さない。待ちの失敗は IO で、発行と SW での送り直しは 0。
### 入口の門と段ごとの戻り（今の main）

§2 の本文を今の main（5868cf5）のコードに結ぶ。方針と公開の形は変えず、置き場・順・戻りを足す。略記を足す: U=userland/lib/gfx/v2、P=sys/platform/pc98/video、C=sys/dev/video/cirrus。断片の W・I は文書の記法で、kernel の中は u32・i32、公開ヘッダは unsigned long・int。枝番は §4、受入は §5 の「枝番の受入」。

**公開の型と宣言の置き場（5a-1）。**

- GFX2_VideoOverlaySet（88 B）・GFX2_VideoOverlayOff（16 B）は、詳細4 の 4a が作る os32_gfx2_video.h と gfx2_video.rs の末尾に足す。Frame は 4a の公開の型（GFX2_VideoFrame）、GXRect は sdk/include/os32/os32_gfx2_draw.h と sdk/rust/os32api/src/gfx2.rs の既存の型を使い、定義し直さない。size と offset の確かめは、今の sdk/include/os32/os32_gfx2.h の gfx2_chk_Caps と同じ形の typedef を 2 行。
- 番号（GFX2_EXT_OVERLAY_SET・GFX2_EXT_OVERLAY_OFF）は os32_gfx2.h と gfx2.rs に既にある。足さない。
- GX のカーソル 3 口の宣言は os32_gfx2_draw.h の末尾と、gfx2.rs の既存の extern "C" の並び。GX・GXSurface の Rust の型は gfx2.rs に既にある。
- gfx2_draw_extended の宣言は sdk/include/os32/os32_gfx2_ext2d.h と sdk/rust/os32api/src/gfx2_ext2d.rs に既にある（詳細3 の段 A）。5a は宣言を足さない。

**gfx2_extended の code 4・5 の戻り。**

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
5. SET は video_plan_input（S-I-1）で Frame を 1 回解決する（世代は STALE、別の持ち主と lock 中は BUSY）。解決はこの 1 回で、以後の手順は解決済みの plan を使う。
6. check=1 はここで経路を判定して戻る。その head に binding が無いか、plan のどれかの plane が転送できない（詳細4 の planner が付ける経路が VIDEO_NONE）なら 0（HOW_NOSUPPORT）。ほかは layers の check（表が無ければ SW）の how を戻り値で返す（1 か 2）。待ち・確保・出力は 0。
7. check=0 の SET は、plan の各 plane を gfx2_cpu_begin（読取り、1000000 µs）で 1 回待つ。負なら IO（発行 0、SW の送り直し 0）。
8. 経路を 1 回判定する（手順 6 と同じ式）。HOW_NOSUPPORT になる物は NOSYS（待ちの失敗の IO が NOSYS より先）。
9. SET は、解決済みの plan から写しを取り（下の段落。layer_owner は LEDGER_OWNER_KERNEL。NOSPC は旧表示のまま）、layer_set（§2.1）で入れ替え、成功の後に旧 snapshot を video_drop_snapshot で返す。OFF は layer_set に「表示なし」を渡し、成功の後に snapshot を返す。未設定の OFF は 0・出力 0。返却の負は IO を返す（新しい表示は有効のまま）。

写しは解決をやり直さない。S-I-4 の video_snapshot は Frame を受けて中で解決するので、その中身を「解決」と「解決済みの plan から確保して写す部」に分け、SET は後者を video_snapshot_fill(&plan, &f, LEDGER_OWNER_KERNEL, &out) の形で呼ぶ（plan は手順 5 の解決の結果、f は SET の Frame、out は新しい overlay_state の image。待ちは手順 7 で済んでいる）。この口は詳細4 の 4b の持ち物（詳細4 の確定稿）。S-I-4 の署名は変えない（video_snapshot は、解決と待ちの後に同じ部を呼ぶ形で残る）。5c-1 は 4b の後に出す。動画の行は、overlay_state に SET の時に 1 回組んだ Blit（詳細4 の公開の型。code 7・148 B、f は SET の f、src・target は SET の値のまま、op=3、filter は SET の値、correct=0、dst は 0）を置き、合成器が video_sample_row(NULL, &image, &blit, x, y, count, argb) を呼ぶ（x・y は画面座標で、位相は clip 前の target の原点から数える。詳細4 の整数の式）。snapshot の行だけを読むので caller は NULL。この 2 点（caller が NULL でよい事、x・y が画面座標である事）は詳細4 の 4d の署名に属するので、これも詳細4 に送る。

**層を持つ head。** 層（動画とカーソルの組・B・layer_head）を持つのは、binding のある head（DRAW を取った head）だけ。bind する時点は今の 3 つのまま（S-O-4）で、SET とカーソルの口は bind しない。§2 の「SW 登録済み」の「登録」は、その head に binding がある事を指す。binding の無い head（raw だけで使う head）は次のとおり。

- SET・OFF: 照会は HOW_NOSUPPORT、実行は NOSYS。gfx2_ext_caps の now_sw・exact に数えない。
- raw のカーソル 3 口: 今のとおり装置の口（a->be の cursor_image・cursor_move・cursor_show）へ委譲する。寸法の検査は adapter の中の caps の値（今の V/display.c の式）。
- raw の present: 今のまま。

**gfx2_ext_caps（5c-1）。** V/extended.c の gfx2_ext_caps_for が、code 4・5 と B(4,F,k) の 15 値を V/overlay.c の gfx2_overlay_caps へ渡す（5b までは今のとおり基本 4・5 は全 0、細分は INVAL）。

- hw: struct gfx_provider（sys/include/display_provider.h）に u8 overlay_hw を足す（kernel の側の提供者の表の欄で、詳細3 の ext2d_hw と同じ置き方。S-R-5 の「部品が渡す欄」には当たらない）。bit0 が YUY2・nearest の専用面、bit1 が停止口。sys/platform/pc98/gfx_selector.c の Trident の行だけ両方を立てる。B(4,1,1) の hw は bit0、ほかの 14 値は 0、基本 4 は bit0、基本 5 は bit1。
- now_hw は保持型 SET・OFF とも全 mode で 0。5e の装置表はカーソルだけを HW の候補にする。
- now_sw・exact: attached で binding のある head が 1 つ以上あれば 1・1、無ければ 0・0。

**カーソルの 3 口（5d-1）。** 署名は今のまま（世代の引数を足さない）。binding のある head では V/cursor_layer.c が受ける。image の順は次のとおり。

1. V/display.c の context（持ち主の判定つき。今の順: 呼び手 → a・head の INVAL → 非 ACTIVE の NOSYS → LOST の IO → 持ち主でない BUSY）。世代の引数が無いので、LOST の間は入口の IO で、STALE は返さない（S-F-2）。
2. binding が無ければ装置へ委譲（上の段落）。
3. 詳細4 と同じ gfx2_surf_get の解決を使う。本人以外は BUSY、解放済みを含む無効な sid は STALE。解決後は alias・別 adapter が INVAL、RO/RW lock 中が BUSY、その他の非 IDLE が STALE。
4. 形式が ARGB8888 でない、w・h が 1..64 の外は INVAL。
5. gfx2_cpu_begin（読取り、1000000 µs）。負なら IO。 成功後は同期読取り用の KVA が無ければ INVAL（GeForce の V 面を含む）。begin 成功時は以後の全経路で読取り終了時に gfx2_cpu_end を 1 回呼ぶ。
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
layer_colors は候補の論理表・実効 DAC 表と有効数、layer_candidate は head の mode/clip、色、snapshot、位置、可視要求、層種。check は純照会、prepare は私有予約・転送のみ。layer_res は装置予約と発行済みの印を持つ。display/stop は同じ予約を取り、dl_us までに着地を返す。release は未発行の時か、stop が成功した後に呼ぶ。stop が着地を確認できない時は装置の故障で、既存の遷移で adapter を LOST にし、予約を解放しない。行の読み書き（base_row・front_row）は native_ops の末尾の 2 欄で、全提供者が front_row を必ず持つ。layer_head.io は部品が渡した layers で、HW の層を持たない提供者では NULL。NULL の時は check を SW として扱い、物理操作は呼ばない。
色の適用順は下の「layer_set と再評価」と詳細2 §2.6 に従う。色の巻戻しの口と像は持たない。
layers の渡し方は [境目の表 v4](GFX_LIB2_SHARED.md) の S-R-5。部品（Trident・GF）は、詳細2 §2.1 の native_ops と同じく、既存の GfxBackend（sys/include/gfx_hal.h）の末尾に layers の欄を足して渡す。HW の層を持たない提供者（4面、PEGC、Cirrus、of_fb）は NULL で、共通の SW 合成だけを使う。layer_io は版・size の欄を持たない。部品の表は、読み込み時の module ABI の世代の照合（sys/kern/module/module_image.c の module_image_header、module_abi_gen と ops_version）を通った部品の物をそのまま使う。loader と受け手は、表ごとの版・size・全域・callback の text 番地を確かめない。世代の入力は §4 の 5b-1 で揃える（layer_private.h を Trident・GF の contracts と *_DEF_SOURCES に足す）。部品を外す時は既存の gfx2_adapter_unregister（sys/hal/gfx/v2/backend_reg.c）が adapter を LOST にし、以後は layer_io を呼ばない。layers のための module pin は持たない。

binding が layer_head と B を所有し、candidate の画像は遷移中の新組または head の現組が所有する。layer_present は選択済みの候補を同期合成し、成功した行の単位で B に採用する（packed は HAL の B、標準4面は提供者の saved）。入口は採用済みの行だけ dirty を消す。layer_repaint は B から再表示し dirty を変えない。

|確定入口|候補と成功時の clean 先|
|---|---|
|packed raw DISPLAY SHADOW|sys/hal/gfx/v2/display.c（gfx2_present） の旧 shadow/CLIENT 系の画素と対象 DISPLAY の raw dirty を使う。raw の範囲管理だけを更新。DIRECT の raw present は context・grant の後に DISPLAY の alias を探し、あれば 0、欠ければ今の INVAL（display.c の gfx2_present の順のまま）。|
|4面 raw|gfx2_present(DISPLAY) は grant が通った後、DISPLAY の alias があれば 0、欠けていれば今の INVAL（詳細1 §2.3）、物理出力・B・dirty 不変。旧 gfx_present_dirty は CLIENT/旧 dirty から機種の端 bit 保存経路へ送り、旧 dirty のみ更新。|
|present_draw／これを用いる SDK・窓 COMMIT|選択 binding の DRAW/dirty の実交差から候補を採り、その binding の DRAW dirty だけ clean。|
packed の採用単位は下の「確定の単位」に従う。front_row が失敗した時、下絵の span の扱いは詳細2 §2.4 に従う。本票は層のための復元を足さない。成功済みの行は B と clean に採用したまま、失敗 span と後続を dirty に残し、元の rc を返す。CPU が VRAM に直に書く提供者（4面、PEGC、of_fb など）の front_row は途中で失敗しない。装置の待ちを伴う提供者の IO は装置の故障で、既存の経路（sys/hal/gfx/v2/fence.c の gfx2_adapter_lost と failed_upto）で adapter が LOST になる。raw の旧外接 dirty は表現できる成功帯だけ縮める。4面の部分 store は開始した一区間を途中で打ち切らず、全4面の端 bit 更新→WP 復元→saved 採用まで完走する。全面交差の順は詳細1 §2.3 の手順3 に従う。4面の合成は下の「標準4面」に従う。

下から B → 不透明動画 → cursor。動画の各行は詳細4 の video_sample_row に snapshot の view と src,target,filter を渡す。返った RGB を表示形式へ一度量子化。カーソルの下色はその位置の確定番号または動画の量子化済み画素を展開した RGB。各成分 out=min(255,pm+(under*(255−alpha)+127)/255)、整数除算。alpha=0 は元の番号・packed 値をそのまま保つ。INDEX8 と4面は session 色表で二乗距離最小・同点は小さい番号、他は詳細3の量子化。OSRI は of_fb 提供者の最終遮蔽で、合成済みの変更を saved へ送り、解除時に現内容が現れる。

SET の取得には [境目の表 v4](GFX_LIB2_SHARED.md) の S-I-1〜S-I-4 を使い、元 src/target/filter を候補と overlay_state に値で保存する。標本化は §2 の Blit を使う。

レイヤー交換の再表示は下の layer_set の手順 4 に従う。色変更でも確定番号は保存する。GX の GET は DRAW を返す。

DIRECT の入口は V/lock.c の lock/unlock と V/submit.c の面解決後・emit 前、出口は CPU end と V/fence.c の完了確認。DISPLAY alias、DIRECT で同 backing の CLIENT、flip で scan になった通常 sid を backing と範囲で判定。DRAW 等の独立面は通常経路。先行する writer・scan の fence は既存の待ち（gfx2_cpu_begin・gfx2_surf_quiesce）で待つ。口は同期で、戻った時に終わっているので、binding ごとの排他は持たない。lock から unlock までの間は、既存の面の状態（LOCKED）と、その head の layer_head の locked（取得域・止めた層・staging）を使う。面の LOCKED は sid ごとなので、同じ scan を指す別の sid（DISPLAY の alias と、flip で scan になった通常 sid）の lock は互いに見えない。そこで locked の隣に、lock した面の 1 欄（locked_surf。NULL は空き）を置く。同じ scan を別 sid から更新すると unlock 時に staging が上書きするため、下の「DIRECT の lock と unlock」「DIRECT の submit」でこの欄を照合する。submit の作業域はスタックに置く。
DONOTWAIT で未完 fence は BUSY。map・unmap の失敗の扱いは [境目の表 v4](GFX_LIB2_SHARED.md) の S-O-3、退出時に実行する既存入口は S-O-2。
DIRECT submit は全 op の src/dst を layer_direct_add に渡す。layer_direct_add は面を backing と byte 範囲で全 head に照合し、交差する現 binding を重複なく集め、読取り・書込み・停止する層・取得域（take）を struct layer_direct に head 別に記録する。D3 は面座標の推定域を渡し、不明なら全面を渡す。全面取得し得る dst は範囲外の SW 層も含めて全面を戻す。
DIRECT の束は発行の台帳を持たない。発行済みで未完の命令が触る面は、既存の面の last_read/last_write（sys/hal/gfx/v2/fence.c の gfx2_fence_commit が付ける）と scan 参照が、完了まで解放を止める。口が同期で戻った時に束は終わっているので、束ごとの記録は struct layer_direct で足りる。layer_direct_add・layer_direct_begin・layer_direct_finish の宣言は [境目の表 v4](GFX_LIB2_SHARED.md) の S-I-6、発行と失敗の戻りは S-F-4、S-F-5（詳細3 §2.3 の手順6）。emit、commit 内 kick、束末 kick、依存待ち、finish 待ちのどの故障も、既存の同じ経路（gfx2_fence_commit_fail・gfx2_adapter_lost）に入る。成功 DRAW の dirty はその DRAW の binding に通知する（今の gfx2_dirty_mark）。
finish の待ちと取り込みは下の「DIRECT の submit」の結果表に従う。読取りだけの head は旧 B のまま。
発行後の故障と、prefix の kick・待ちの故障は装置の故障で、adapter は既存の経路で LOST になる。未完の書込みがある面は gfx2_adapter_lost が LOST にする。layer_direct_finish は取り込み・再合成・復元をせず、元の rc と done/fence をそのまま返す。以後の口は IO か STALE を返す。DRAW ごとの隔離の状態と、新しい DRAW を bind し直して続ける経路は持たない。窓 COPY の失敗の扱いは [境目の表 v4](GFX_LIB2_SHARED.md) の S-C-2。

### 今の main での形（5b: 型・B・確定・DIRECT）

§2.1 の本文を今の main に結ぶ。持ち主・関数・順・戻りを足す。

**型の順と置き場（5b-1）。** V/layer_private.h は上の断片の順で宣言する（layer_direct_head は layer_head より前。video_read_view・overlay_state・gfx2_binding はポインタでしか持たないので前方宣言だけ）。5b は詳細4 のヘッダに依らない。overlay_state の中身は 5c-1 の V/overlay.h に置く（HAL の中だけが取り込む。部品は取り込まない）。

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
|gfx2_bind_commit・gfx2_bind_draw（5e-共通 で案 A を適用）|layer_head_adopt|旧 res は空。adopt は overlay・current[2]（画像を含む）・cursor_owner を移し旧欄を空にする。続いて旧 invalidate（有効な ctx で旧 unbind）→旧 binding の release→新 binding を恒久欄に設置→layers があれば新 bind で io を結線する。h->bind は恒久欄を指す。|
|gfx2_binding_invalidate（失効の手）|layer_head_free|adapter が OK なら、発行済みの HW の層を上から stop → 成功で release（stop の失敗は gfx2_adapter_lost で、release は呼ばない）→ unbind。次に、残っている組の snapshot とカーソルのページを返し、B・行の作業域・layer_head を返す。adapter が OK でない時は layer_io を呼ばず、CPU の側の返却だけ。|
|gfx2_bind_abort|（gfx2_binding_invalidate の中）|公開前の新 binding は組を持たず、未結線なので unbind しない。B と作業域を返すだけ。|
|gfx2_adapter_lost（V/fence.c。世代を進めた後）|gfx2_layer_lost|その adapter の全 head と保管中の組の snapshot・カーソルのページを返し、欄を NULL にする。layer_io は呼ばず、layer_res（装置の予約）は残す。以後の失効の手は返す物が無いので、二重に返さない。|
|gfx2_adapter_unregister|今の順のまま（LOST → 失効 → 返却）|LOST が先なので layer_io は呼ばれず、unbind も呼ばない。提供者の bind は、前の head の記録を無条件に置き換える。|

**確定の単位（5b-3）。** V/draw_dirty.c の present（gfx2_commit_bound が、全部 dirty の矩形か 1 行の区間ごとに呼ぶ今の形）が、提供者の present の代わりに layer_present(h, r, NULL, 0) を呼ぶ。layer_present は矩形を上から、合成が要る箱に当たらない行の帯と当たる行の帯に分ける（layer_rows_hit）。合成が要る箱は、SW で重ねる層の箱と、HW の動画の箱（front に比較の鍵を保つ。通常の present に通すと DRAW の画素が鍵を上書きする）。HW のカーソルの箱は入らない。

- 当たらない帯: 提供者の今の present を、その帯の矩形のまま 1 回呼ぶ（Cirrus の VRAM 内の複写、GeForce の V からの COPY は今のまま）。成功の後、packed は rows の読取りで同じ帯を B へ写す（S の DRAW は複写で失敗しない。V の DRAW は読戻し 1 回）。front を出した後のこの読取りの負は、rc の種類に依らず装置の故障として扱う（gfx2_adapter_lost、戻りは IO、その帯は done に数えない）。front だけが進んで B と clean が追いつかない状態は adapter の LOST で終わり、binding は失効して、回復の mode_set が B と DRAW を 0 から作る。標準4面は present の中で saved が更新済み。
- 当たる帯: 1 行ずつ、rows の読取りで DRAW の区間を候補の行に採る → 写しに layer_compose_row で層を重ねる → front_row → 成功した行の候補を B の行へ写す。

採用した行数を layer_head の done に置く。present は、戻りに依らず、矩形の上から done 行だけ dirty を消す（負なら、それより下は dirty のまま）。負 rc の扱いは今の式のまま（INVAL・NOSYS・BUSY・NOSPC 以外は gfx2_adapter_lost）。HW の動画の箱（current の how が HW の動画）には、合成器が鍵の値 0 を置く（全形式で 0）。層を持たない head と、層がどれも表示されていない head は、全部が「当たらない帯」で、足されるのは B への写しだけ。詳細3 の D-c が rows と present の前に置く gfx2_draw_wait は、今の位置のまま layer_present の前に 1 回。

**raw の present（5b-3）。** V/display.c の gfx2_present は、binding のある head では、出力の所（機種の push と gfxsync_write_rows）を layer_present(h, r, DISPLAY の alias の kva の該当の番地, alias の pitch) に替える（SHADOW の DISPLAY の alias は CLIENT の画素を指す。V/v1_bridge.c の今の形）。binding の無い head は今のまま。候補が非 NULL の時、layer_present は全部の行を 1 行ずつ front_row で出し、成功した行を B に採用する。raw の dirty は外接矩形 1 つで穴の情報が無いので、「穴は不変」は DRAW の bitset の経路だけの受入にする。途中で負になった時、成功した上の行は B と front に採用したまま。外接の dirty は、出した矩形が dirty の左右の全幅に当たり上辺から始まる時だけ、done 行ぶん上辺を縮める（今の「全幅の帯だけ縮める」規則のまま。ほかは不変）。負 rc の扱いは DRAW の経路と同じ。標準4面の raw は今のまま（0・出力 0）。

**標準4面（5b-5）。** P/planar_present.c の pc98_native_present の中で、行ごとに layer_rows_hit を見る。当たらない行は今のまま。当たる行は、区間を 8 画素の境界に広げ、mask の中は draw、外は saved から 1 画素 1 番号の行を作り、layer_compose_row で層を重ね、4 面の byte に詰めて front へ書く。saved には今のとおり mask の中の draw だけを入れる（層は入れない）。全面（DP の経路）は、裏の bank を draw で埋めた後、当たる行だけ同じ手で合成した byte を上書きし、今の帰線待ち → DP → saved に draw 全面、の順。層の移動・表示・消去（layer_repaint）は、HAL が 8 画素の境界に広げた区間で base_row（saved を番号で読む）→ 合成 → front_row。旧 present（P/gfx_vram.c の _flush_dirty_queue の binding のある枝）は、今のとおり CLIENT を front と saved に書いた後、書いた矩形ごとに layer_repaint を 1 回呼ぶ（層が当たる行だけ出し直す）。旧 API の側に足すのはこの 1 つ。

**layer_set と再評価（5b-4）。** 層を入れ替える口は V/layer_head.c の layer_set の 1 つで、5c-1 の SET・OFF と 5d-1 のカーソルが呼ぶ（5b-4 の受入は host fixture が直に呼ぶ。5b-3 の受入は fixture が layer_head の current に候補を直に置く）。

~~~c
int layer_set(struct layer_head *h,W kind,const struct layer_candidate *next,W dl_us); /* kind: 0 動画、1 カーソル */
int layer_reeval(struct layer_head *h,W dl_us);   /* 今の mode・色・位置で両方の層を layer_set し直す */
int gfx2_layer_recolor(struct gfx2_adapter *a,W first,W count,const W *effective);
~~~

layer_set の順は次のとおりで、今の組（current・res）は同期の成功まで書き換えない。(1) 候補の組を作る。current の写しの kind の側を next に替え、両方の層の経路を決め直す（表示なし・箱が空なら物理なし。layers があれば check、無ければ SW。§2.2 の優先順位の規則で動画を SW に選び直す。経路が変わる他方の層も同じ遷移に入れる）。(2) 候補が HW の層は必ず prepare を通す（副作用前の NOSPC・NOSYS は SW に選び直す）。予約が固定で取り直さない層（GeForce・Trident のカーソルの HW→HW の更新）も、ここで候補を検証する。その時は今の res の写しを渡し、prepare は検証だけして新しい予約を取らない。ここまでの負は、新しく取った予約を release して返す（表示と今の組は不変）。(3) HW でなくなる層と、別の予約に入れ替わる層の、発行済みの HW を上から stop → release。同じ予約を使い続ける HW→HW の層は止めない。(4) 操作層と経路・可視性が変わる全層の旧箱と新箱を個別に clip した和を、候補の組で出し直す（重なりは 1 回）。(5) 候補が HW の層を display（候補を渡す。同じ予約の更新は、display が候補の画像・位置・可視で出し直す）。(6) 全部が成功した後に、current と res を候補の組に入れ替えて 0 を返す。(3) から後（停止か出力に着手した後）の負は、rc の種類に依らず gfx2_adapter_lost で IO にする（stop・出し直しの front_row・display のどれも同じ）。旧の層を止めた後に旧の組だけが残る結果は無い。新しい像（snapshot・カーソルのページ）の持ち主は、layer_set が 0 を返すまで呼ぶ側（V/overlay.c・V/cursor_layer.c）。0 の後に呼ぶ側が layer_head の欄（overlay・cursor_owner）へ移し、旧い像を返す。負の時は呼ぶ側が新しい像を返す。旧い像は、(2) までの拒否なら今の組のまま、(3) から後の負なら LOST で gfx2_layer_lost が返し済み（current は候補に替わっていないので、返るのは旧い像だけで、新しい像と二重にならない）。合成の中身は組を引数に取る static の 1 つで、公開の layer_compose_row・layer_repaint は今の組を渡す包み。layer_repaint は、区間ごとに B の行（packed は base、標準4面は base_row）→ 合成 → front_row で、dirty と B を変えない。layer_reeval は、今の組を候補にして同じ遷移を 1 回通す。

色の更新は V/session_palette.c の gfx2_palette_update の 2 つの枝（提供者の apply_palette の枝と、be の palette の枝）で、装置の書込みが成功した後・色の影（gfx2_pal_set と palette_shadow_set）の前に gfx2_layer_recolor を呼ぶ。recolor は、binding のある各 head の layer_colors を「今の影に、渡された実効の表を重ねた物」にし（logical と dac は同じ表）、layer_reeval を呼ぶ。装置の書込みの後なので、recolor の負は rc の種類に依らず gfx2_adapter_lost で IO にする（色の影は旧のまま、成功の通知 0。新しい実色と旧い影のまま動き続ける結果は無い）。of_fb は、apply の中の今の saved の再表示の後に、層の箱が新しい番号で出し直される。この結線は 5b-4 に置く（詳細2 §2.6・詳細8 §2.5 が 5b の受入に送った物）。実際のカーソルと動画での通しは 5f-3。

**DRAW と dirty。** 今の main の DRAW は head ごとに 1 枚（各提供者の bind_screen）で、2 つの head が同じ DRAW を読む入口は無い。dirty の通知先はその DRAW の binding の 1 つ（今の gfx2_dirty_mark）で、複数の binding へ配る集約点は持たない。

**backing の照合（5b-6・5b-7）。** backing の識別は、詳細3 §2.3 手順3 の (空間, 先頭) の組をそのまま使う。head の今の scan は、scan_sid の面、無ければその head の DISPLAY の alias（固定 scan と home）。保留の scan は pend_sid の面。V/layer_head.c に次の 1 つを置く。

~~~c
/* s が、except 以外の head の今の scan か保留の scan と同じ空間で byte の範囲が交差すれば 1 と head。無ければ 0 */
int layer_scan_head(struct gfx2_adapter *a,const struct gfx2_surf *s,W except,W *head);
~~~

使う所は 2 つ。layer_direct_add（当たった head に binding があれば作業域に入れる）、兄弟の scan の重なり（5b-7: V/modeset.c の gfx2_mode_set の固定でない scan の枝と V/display.c の gfx2_flip で、候補の面を except=自分の head で照合し、当たれば物理の発行の前に BUSY）。GF の側には足さない（scan の参照は HAL が持つ）。

**DIRECT の lock と unlock（5b-6）。** 対象は、layer_scan_head が binding のある head に当たる面（DISPLAY の alias、同じ backing の CLIENT、scan になった通常 sid）。当たらない面と、binding の無い head は今のまま。

- lock: 今の確かめ（状態・DONOTWAIT・gfx2_cpu_begin）の後、その head の locked_surf が NULL でなければ BUSY。staging は alias も通常 sid も同じ形で取る（今の alias の枝の確保を、当たった面の全部に広げる。持ち主は今のとおり呼び手の owner、置き場は面の staging の欄）。初期化は、READONLY・RW が B の行（層を含まない。今の gfxsync_read_rows の front の読みを替える）、DISCARD と padding・ページの末尾は 0。add（面、全面、access）→ begin の結果を layer_head の locked に置き、locked_surf に面を入れる。staging を使う lock は CPU が front に触らないので、begin は HW の層を止めず、front も戻さない。
- unlock: 先に unmap する（今の順を入れ替える）。unmap が負なら、今の印（role を外す・GFX2_SF_KEEP）のまま IO を返し、転送は 0、staging は返さない。finish は呼ばず、locked を空に、locked_surf を NULL にする（面は KEEP で使えない）。unmap が成功したら layer_direct_finish(&locked, 0, 0, GFX2_LOCK_DL_US) を 1 回呼ぶ。staging を持つ項の finish は scan からの取り込みをしない（front は合成済みなので、B に混ぜない）。RW の時だけ、staging を候補に layer_present(h, 全面, staging, staging の pitch) を 1 回呼んで合成し、B に採用する（B の採用はこの 1 度だけ。負は present と同じ扱い）。READONLY は何もしない。その後 gfx2_cpu_end、staging の返却、locked を空に、locked_surf を NULL。
- 強制の解除（gfx2_lock_revoke）: 同じ面なら locked_surf を NULL にする。転送も finish もしない。
- 本人の旧 sid の再解除（V/lock.c の gfx2_unlock の冒頭の、非公開の alias を旧 sid で解く枝）は外す（S-O-3 の本文のとおり。5b-6 が unlock を書き直す時に一緒に外す）。V/v1_bridge.c の rebind は、今の main で revoke の rc を返している（直し済み）。別 PD の退出（master PD の最初の入口）も今の main にある。5b-6 はどちらも変えない。

**DIRECT の submit（5b-7）。** 新設 V/layer_direct.c に S-I-6 の 3 口を置く。V/submit.c の gfx2_submit は次の順。

1. 走査 1 の後、命令ごとに面を add する。宛先は clip（面座標の書込み域）で W。元は、等寸の命令が clip を元の座標へ平行移動した矩形、拡縮（STRETCH・ALPHA）が元の矩形の全体、READBACK は元を clip で R。gfx2_extended の拡張は、宛先が clip、元と mask がそれぞれの矩形。DRAW の role の面と、どの head の scan にも当たらない面は、add が何もせずに 0 を返す。当たった head の locked_surf が NULL でなければ BUSY（発行 0、done=0）。range が NULL の時は全面（今の呼び手は必ず矩形を渡す）。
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

- Trident はsys/dev/video/trident/cursor.c（cursor_supported） の cursor_supported を純照会と発行で共用し、予約済み・settings.sw_cursor が偽・8bpp mux 外、通常走査の INDEX8/RGB565/XRGB8888、透明または不透明で実装の二色変換が収まる画像。INDEX8 は各不透明 RGB について論理表の最近番号（同距離は小番号）と sys/dev/video/trident/cursor.c（cursor_pixel） の6bit DAC 展開からの最近番号が一致する時だけ HW。565 は共通量子化のビット列、XRGB は RGB24 の一致を照合。交差があれば負側 origin≤255・正側 position≤4095、他は SW。
- GF は enabled・DPMS ON・非 blank、通常走査の XRGB8888、32/64正方形・予約照合済み・位置は各軸 −32768..32767、透明または不透明 RGB 一致だけ HW。doublescan と他形式は SW。blank/電源断は要求を残して物理 hide。再表示の順は下の「GeForce」。
- 優先順位を証明していない二つの HW plane が重なる時、または SW cursor が HW 動画の上に来る時は、動画を先に SW に移す。HW cursor が SW 動画の上に乗る場合はそのまま可。離れたら条件を再判定する。全画面外は HW を hide して負座標の切詰めによる偽画素を防ぐ。
- 新 snapshot 等の確保の失敗は NOSPC で旧表示を維持する。遷移は §2.1「layer_set と再評価」に従う。期限は既存の定数をそのまま使う。mode・通常 present・SET/OFF・cursor 三口・色交換は sys/hal/gfx/v2/modeset.c の GFX2_MODESET_DL と同じ 1000000 µs、DIRECT submit は GFX2_SUBMIT_DL、lock/unlock は GFX2_LOCK_DL_US、owner の終了は GFX2_RELEASE_DL、flip は詳細2 §2.5 の既存の期限。入口は装置の待ちを伴う callback（prepare・display・stop）と layer_direct_begin・layer_direct_finish に、この定数を dl_us として渡す。入口で採った絶対期限を低層へ引き回す仕組みと、発行・作業・復元の段ごとの期限は持たない。CPU の行ループは期限で打ち切らない。
- 専有4面の mode_set・present_draw・窓経由 copy_window の待ちは、詳細1 が持つ既存の帰線待ちだけ。本票は期限を足さない。部分 store の一単位は層の合成を含めて途中で打ち切らない。
- GF の装置時計は µs 単位の u32 で約 71.6 分で一周するため、cursor_deadline の符号付き差で比較する。換算は下の「GeForce」。

層の組は head ごとに 1 つ（その head の overlay_state と cursor）。ほかに、全画面の子へ譲っている間だけ親 session が保管する 1 つがある。候補・隔離済みという別の組は持たない。SET の新しい snapshot は同じ呼出しの中で現行と入れ替わり、呼出しをまたいで残らない。

組ごとの受付の閉鎖、drain の待ち、停止不能の時の隔離は持たない。退出の入口と親の退避は [境目の表 v4](GFX_LIB2_SHARED.md) の S-O-1〜S-O-4。

### 今の main での形（終了・保管・mode・装置）

**持ち主の終了と LOST（5b-4・5c-1）。** S-I-7 の「layer の停止口」は V/layer_head.c の次の 1 つ。関数と 2 つの呼出しは 5b-4 が入れ（カーソルの部）、5c-1 が、SET を公開する同じ枝番で、動画の部（overlay_state の owner と snapshot の返却）を同じ関数と gfx2_layer_lost に足す。cursor_owner を書くのは 5d-1 の image。

~~~c
void gfx2_layer_owner_exit(W owner);   /* 全 adapter の全 head の表示中の組を見る */
~~~

- 動画は overlay_state の owner、カーソルは cursor_owner（image を呼んだ owner）が一致する物を片付ける。表示中の組は layer_set に「表示なし」を渡し（HW の層は stop → release、SW は B から出し直す。期限は GFX2_RELEASE_DL）、snapshot とカーソルのページを返す。adapter が OK でない時は返却だけ。返却の負は捨てる（ページは台帳に残る）。
- 呼ぶ所は 2 つ。V/owner_release.c の gfx2_owner_release の先頭（引数は as の owner）と、sys/kern/exec/shell_service.c の shell_service_retire（引数は LEDGER_OWNER_GSHELL。M2a が WM の面を片付ける呼出しを足した同じ所）。
- adapter の故障の時の即時の drop は gfx2_adapter_lost の中の gfx2_layer_lost（§2.1「head の寿命」）。欄を NULL にするので、後の owner の終了と失効の手は二重に返さない。

|出口|組を片付ける所|
|---|---|
|明示の leave・CUI への戻り・持ち主の終了（sys/hal/gfx/gfx_core.c の stop_display）|gfx2_binding_invalidate の中の layer_head_free（HW の層の stop → release → 返却）。カーソルだけの組も同じ。AS が生きている leave でもここで全部返る。|
|adapter の LOST|gfx2_layer_lost（返却だけ）|
|部品の解除|LOST の後の失効の手（返す物は残っていない）|

**親の譲渡と復帰（5f-1）。** 保管するのは組（overlay_state の所有ポインタ、current[2] の両候補とカーソル画像、cursor_owner）だけで、B は保管しない（WM は譲る前に全部確定するので B は DRAW の像と同じ。復帰の全面の present が新 binding の B を作る。S-O-4 の「像は DRAW の 1 枚」のまま）。置き場は V/layer_head.c の head 別の static の 1 欄で、session の像（parent_display）には入れない。

~~~c
int  gfx2_layer_park(struct gfx2_adapter *a);    /* 全 head: HW の層を stop → release。組を保管の欄へ移す。負は IO（LOST） */
int  gfx2_layer_unpark(struct gfx2_adapter *a);  /* 再表示と移管。成功は 0、失敗は IO */
void gfx2_layer_park_drop(void);                 /* 保管の欄に残っている組を返して欄を空にする。空なら何もしない */
~~~

- sys/hal/gfx/gfx_core.c の capture_parent は、像の採取が全部成功した後に gfx2_layer_park を呼ぶ（負なら像を返して IO）。park は移した直後に元の overlay・current 両欄と画像参照・cursor_owner を空にする。その後の stop_display の失効の手は、組が無いので返す物が無い。
- restore_parent・restore_packed_parent は、binding の全面の present の後・publish_display（grant の公開）の前に gfx2_layer_unpark を呼ぶ。子は空の層から始まる。
- 5f-1 で §2.1 の layer_set の候補作成後を、両候補を受ける共通処理に切り出す。通常は片方を置換し、unpark は各 binding の空の組に対し保管中の両候補を同時に渡す。両層を変更対象として元の要求から clip・経路を決め、再合成と current・res の交換まで一度の遷移で行う。成功まで像は保管欄が所有する。成功直後に新 head の current[1] にある画像の所有権と overlay・cursor_owner を引き渡し、同じ head の保管欄の overlay・current[2]（画像参照を含む）・cursor_owner をすべて空にする。全 head の移管後に grant を公開する。
- unpark に入る前に復帰を断念した時は drop_parent の gfx2_layer_park_drop が残る像を返す。成功後の drop_parent では欄は空。unpark 以降の失敗は IO・LOST とし、移した像と残った像の返却は §2.1「head の寿命」の gfx2_layer_lost に一本化する。移管を巻き戻さない。
- 起動の取消（session の start が負で restore へ戻る枝）も同じ unpark を通る。

**mode の切替（5e-共通 で導入、5f-2 で全経路を確認）。** V/modeset.c の gfx2_mode_set の、binding を持つ head の枝の順。

1. gfx2_bind_prepare（新 binding の DRAW・dirty・B・作業域の確保。BUSY・NOSPC は物理を変える前）。
2. 旧 head の発行済みの HW の層を stop → release（期限は GFX2_MODESET_DL）。
3. gfx2_mode_apply。切替の前の拒否（INVAL・NOSYS・BUSY・NOSPC）は、新 binding を返し、旧 head で layer_reeval（止めた層を出し直す）。
4. 成功は gfx2_bind_commit（layer_head_adopt で組を新 head へ移す）→ 新 head で layer_reeval（新しい mode の clip と適合で、B の上に出す）。再評価では旧表示域で切った箱を入力にせず、動画は params.target、カーソルは要求位置と画像寸法から新しい表示域との交差を求める。親の復帰も同じ。

標準4面（gfx2_bind_draw の枝）は HW の層を持たないので、手順 2 は無く、§2.1 の adopt → 旧解除 → 新設置・結線の後に layer_reeval。DPMS は V/display.c の gfx2_dpms が、提供者の dpms の成功の後に layer_reeval を 1 回呼ぶ。公開の flip は層の経路を持たない。scan の参照を持つ head（GeForce・of_fb）に binding があれば今の BUSY、scan の参照を持たない head（標準4面など）は、それより先の今の INVAL（V/display.c の gfx2_flip の順のまま。S-H-3）。

**生のページ（5b-1・5c-1・5d-1）。** V/sysmem.c の 2 関数は gfx2_surf を受けるので、層のページには使わない。V/layer_head.c に、同じ pgalloc_alloc_n_owner・pgalloc_free_n_owner を layer_pages で包む static の 2 関数を置く（引数は gfx2_sysmem_alloc と同じ下限・上限・flags）。

|物|持ち主（owner）|確保と返却|
|---|---|---|
|B（packed）|LEDGER_OWNER_KERNEL|layer_head_new・layer_head_free|
|動画の snapshot|LEDGER_OWNER_KERNEL（詳細4 の video_snapshot の layer_owner）|SET・OFF・片付け|
|カーソルの画像（最大 16 KiB）|LEDGER_OWNER_KERNEL|image・片付け|
|DIRECT の staging|今のとおり呼び手の owner|V/lock.c|
|行の作業域|kmalloc|layer_head_new・layer_head_free|

V の外から呼ぶ新しい記号（gfx2_layer_park・gfx2_layer_unpark・gfx2_layer_park_drop・gfx2_layer_owner_exit・layer_rows_hit・layer_compose_row・layer_repaint）と、多くの検査が単独で組む V/fence.c から呼ぶ gfx2_layer_lost は、代替の定義（V/a0_weak.c）に弱い空の定義を足す（保持状態を割り当てない。戻りは 0）。

**Trident（5e-2）。**

- T/backend_trident.c の GfxBackend.layers に T/layer_cursor.c の表を登録する。動画は SW に通す。

- カーソルの適合: T/cursor.c の cursor_supported と色の変換を、状態を書かない 2 つの口に分ける（予約・設定・mux を見る口と、256 色の実効の表・bpp・depth を引数に取る色の変換）。今の tri_cursor_convert はそれを呼んでから状態を書く。T/layer_cursor.c の check は、candidate の colors の実効の表で同じ口を呼び、上の Trident の条件を見る。カーソルの予約は固定なので、prepare は検証だけで、装置にも状態（cursor の image・bg・fg）にも書かない。画像と色の装置への反映と状態への採用は display が行う（今の tri_cursor_convert → tri_cursor_colors → tri_cursor_image の順を display の中で。同じ画像なら位置と可視だけ）。

**GeForce（5e-3）。**

- G/display/api.h の gf4_ctx に head 別の借用参照 struct layer_head *cursor_layer[2]（初期 NULL）を置く。G/layer_cursor.c の bind が受けた h を該当欄に結線し、unbind が bind_ctx から同じ ctx と head を引いて NULL にする。案 A の旧 unbind → 新 bind 順。非 NULL が managed の判定で、表示状態の写し next には載せない。
- managed の対象 head は gf4_cursor_image 末尾、gf4_dpms_set、gf4_blank_set、tx_cursor とそれに先立つ gf4_set_mode の直接 show をすべて抑える。mode は §2.2 の旧または新 head、DPMS は成功後の対象 head を HAL が changing 解除後に一度再評価する。色も HAL、親復帰は unpark が確定する。管理外の動作は維持する。
- transaction が一時 hide した対象外の managed head は tx_cursor で個別に戻す。gf4_blank_set も解除成功後の直接 show の位置で同じ内部口を呼ぶ。内部口は ctx と head 番号から cursor_layer[head] を引き、その場で res[1] と current[1] を読む。changing 中に拒否される公開 gf4_cursor_show は通さず、現行の layer_res が issued で要求が可視・HW、enabled・DPMS ON・非 blank・通常走査の時だけ現位置で一度 show する。それ以外は hide を保つ。保存した旧 visible から再表示しない。
- prepare は検証まで（形式・寸法・PM・位置の範囲と、カーソルの VRAM の予約の照合。hide も VRAM への書込みもしない）。GeForce のカーソルの VRAM の予約は head に 1 つで、今の gf4_cursor_image は旧カーソルを隠して同じ予約へ書くので、prepare からは呼ばない。HW→HW の更新（画像の交換・移動・可視の切替）も、layer_set の手順 2 で同じ prepare を通って検証され、拒否なら旧の表示のまま SW に選び直される。display は候補を受ける。候補のページが前回の display の物と違う時（部品が layer_res の device_res に控える）は、hide → 画像の転送 → 番地の設定 → 位置の確定（ここまで enable=0。今の gf4_cursor_image の順で、末尾の再表示は managed では出ない）→ 可視の要求に従って show を 1 回。同じ画像なら、位置の確定と可視の切替だけ。
- 期限: prepare・display・stop は、受けた dl_us を gf_v2_deadline で装置時計の期限に 1 回換算し、同じ値を cursor の口まで渡す。「発行と同じ期限」を求めるのは 1 回の呼出しの中だけ。公開の flip が AGAIN で戻った後の poll（次の flip・vblank_wait・fence_query）は別の呼出しで、今のとおりその時点の期限を取る（S-H-3）。公開 gfx2_flip は全 u32 の deadline_ms を受け、V/display.c で min((u64)deadline_ms × 1000, 0x7fffffff) µs を quiesce と装置に渡す。GF は now にこの予算を u32 で加え、(i32)(now − end) >= 0 で満了とする。

**of_fb（5b-2・5f-3）。** 合成済みの saved の持ち主は今のまま提供者（O/backend_of_fb.c の 1 枚）。OSRI の解除の再提示は、今の osri_transfer の「binding があれば saved から出す」枝をそのまま使う（新しい口は足さない）。OSRI の表示中の front_row は、saved を更新して遮蔽の lane の物理の書込みだけを飛ばす（今の transfer）。色の交換は、apply の中の saved の全面の再表示 → HAL の gfx2_layer_recolor（層の箱を新しい番号で出し直し、saved に入る）の順。binding の無い時の解除は今のまま（shadow から）。

## 3　大きさの見積もり

head ごとに画像を設定した時だけ cursor 最大16 KiB、動画は詳細4の各 rowBytes×rows の和（640×480 YUY2 は600 KiB）。交換中は新旧二組。行作業と B は §2.1「B の持ち主」に従う。present は交差の候補帯を持ち、旧 B が読めるので巻戻しコピーは0。MINIMAL の弱 stub は保持状態を割り当てない。両通常像、FD 空き≥64 KiB、vmkernel.lz4 は boot/boot_defs.h の MAX_IMAGE_SIZE 以下（現行 638 KiB）、kdebug image/mem 各≤256 KiB は実装時の像で検査する。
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
|先行 fixture（main に入っている）|登録済みの先行 6 検査（gfx2_layer_completion・gfx2_layer_revoke・gfx2_layer_deadline・gfx2_layer_issue・gfx2_layer_park・gfx2_layer_module_inputs）。作り直さない。今の受入から外れた期待 RED・変異は、§6 の「先行 fixture の追従」の枝番が外す。|
|5a-1　詳細4 の 4a・詳細3 の C-3 の後|os32_gfx2_video.h と gfx2_video.rs に SET・OFF の型（各 約 20 行）。os32_gfx2_draw.h と gfx2.rs にカーソル 3 口の宣言（各 3 行）。V/extended.c の正長の表に 2 行。製品の動きは、code 4・5 の正長が 8 B から 88・16 B に替わる事だけ（戻りは NOSYS のまま）。|
|5a-2　5a-1・詳細3 の F-2・F-3a の後|＋U/layers.c 約 35 行（カーソル 3 口）。U/extended.c に code 4・5 の枝 約 12 行。ownership.mk に U/layers.c の 1 行。詳細3 のゲスト gfx2ext.c に gfx2_draw_cursor_show(g,0,0) の呼出しを 1 つ足し、戻りを 1 行で出す（合否に入れない。両機種の C のリンクの確かめ）。|
|5b-1　詳細3 の D-d・F-1b と M2 の後|＋V/layer_private.h 約 60 行（§2.1 の断片）。＋V/layer_head.c 約 110 行（layer_head_new・layer_head_adopt・layer_head_free・gfx2_layer_lost・ページの 2 関数。layer_scan_head は 5b-6 へ移した (末尾の「5b-1 の像の削り」)）。V/draw_bind.h に native_ops の末尾の 2 欄と、gfx2_binding の末尾の struct layer_head *layers。V/draw_bind.c の prepare・bind_draw・commit・invalidate に §2.1「head の寿命」の呼出し（約 20 行）。V/fence.c の gfx2_adapter_lost に 1 行。sys/include/gfx_hal.h の GfxBackend の末尾に layers の欄。layer_private.h を tools/prototypes の trident_imports.def・geforce_imports.def の contracts と、build の trident-module.mk・geforce-module.mk の *_DEF_SOURCES に足す。V/a0_weak.c に弱い定義。この枝番は確定の画素を変えない（B は確保するが、まだ読まない）。|
|5b-2　5b-1 の後|6 提供者の front_row と標準4面の base_row（§2.1 の表）。P/pegc_draw.c 約 10 行、C/cirrus_draw.c 約 12 行、T/present.c と T/trident_draw.c 約 15 行（sys/dev/video/trident/trident.h に宣言）、G/gf_draw_transfer.c と G/gf_draw_bind.c 約 25 行、O/backend_of_fb.c と O/of_fb_draw.c 約 15 行（backend_of_fb.h に宣言）、P/planar_present.c と標準4面の native 表 約 40 行。V/backend_reg.c の native 表の確かめに front_row。この枝番も確定の画素を変えない（まだ呼ばない。受入は fixture が直に呼ぶ）。|
|5b-3　5b-2 の後|＋V/layer_present.c 約 150 行（layer_present・layer_repaint・layer_rows_hit・layer_compose_row）。＋V/cursor_blend.c 約 40 行（整数の over と量子化。式は §2.1、量子化は詳細3 の lib/gfx2_pixel.h と gfx2_session_colors）。V/draw_dirty.c の present 約 10 行、V/display.c の gfx2_present の出力の所 約 12 行（§2.1「確定の単位」「raw の present」）。動画の行の合成は 5c-1 が足す（この枝番の層はカーソルだけで、受入は fixture が layer_head の current に候補を直に置く）。|
|5b-4　5b-3 の後|V/layer_head.c に layer_set・layer_reeval・gfx2_layer_recolor・gfx2_layer_owner_exit（カーソルの部）約 110 行。V/session_palette.c の 2 つの枝に各 3 行、V/owner_release.c に 1 行、sys/kern/exec/shell_service.c の shell_service_retire に 1 行（§2.1「layer_set と再評価」、§2.2「持ち主の終了と LOST」）。依頼に添える送り項目: 止めるのは HW でなくなる層と別の予約に入れ替わる層だけで、同じ予約の HW→HW は prepare（検証）→ display（候補で出し直す）。|
|5b-5　5b-3 の後（5b-4 と並行可）|P/planar_present.c の部分 store と全面の DP に合成の行 約 45 行、P/gfx_vram.c の旧 present の binding の枝に layer_repaint の呼出し 約 6 行（§2.1「標準4面」）。|
|5b-6　5b-4 の後（5b-5 と並行可）|＋layer_scan_head（§2.1「backing の照合」、5b-1 から移した）。＋V/layer_direct.c 約 110 行（S-I-6 の 3 口）。V/lock.c の gfx2_lock・gfx2_unlock・gfx2_lock_revoke（§2.1「DIRECT の lock と unlock」。約 +50・−10 行。本人の旧 sid の再解除の枝を外す）。|
|5b-7　5b-6・詳細3 の D-a の後|V/submit.c に add・begin・finish 約 18 行、V/modeset.c と V/display.c の gfx2_flip に兄弟の scan の照合 各 3 行（§2.1「backing の照合」「DIRECT の submit」）。|
|5c-1　5a-1・5b-4・5b-5・5b-7・詳細4 の 4b・4d の後|＋V/overlay.c 約 140 行（gfx2_overlay_command・gfx2_overlay_caps）、＋V/overlay.h 約 15 行（overlay_state と 2 つの宣言）。V/extended.c に code 4・5 の担当と gfx2_ext_caps の分岐 約 10 行。V/layer_present.c の合成に動画の行 約 30 行（video_sample_row → 量子化）。sys/include/display_provider.h に overlay_hw、sys/platform/pc98/gfx_selector.c の Trident の行に 1 行。V/layer_head.c の gfx2_layer_owner_exit と gfx2_layer_lost に動画の部（overlay_state の owner の照合と snapshot の返却）約 20 行（SET を公開する枝番で、回収も一緒に入れる。§2.2「持ち主の終了と LOST」）。|
|5d-1　5b-4・5b-5・5b-7 の後（5c と並行可）|＋V/cursor_layer.c 約 110 行（面の解決、画像の検査と写し、3 口の本体）。V/display.c の 3 口を「binding があれば cursor_layer、無ければ今の委譲」に分ける 約 9 行。V/caps.c の公開の写しに 3 行。image の成功で layer_head の cursor_owner に呼び手の owner を書く（片付けは 5b-4 が入れてある）。|
|5f-1　5c-1・5d-1 の後|V/layer_head.c に 両候補の共通遷移と gfx2_layer_park・gfx2_layer_unpark・gfx2_layer_park_drop。sys/hal/gfx/gfx_core.c の capture_parent・restore_parent・restore_packed_parent・drop_parent に呼出し 約 12 行（§2.2「親の譲渡と復帰」）。|
|5d-2　5d-1・M2・5f-1 の後|sys/kern/exec/shell_service.c の欄 25〜27 を WM_THUNK に差し替え（3 行）。userland/gshell/src/gx.rs にカーソルの 3 つの口（gfx2_draw_cursor_image・move・show を呼ぶ）。userland/gshell/src/cursor.rs は、DRAW に下地を控えて描く形（get・mono・put）をやめ、起動と形の切替の時に ARGB8888 の S へ形を描いて image、移動は move、表示と非表示は show（約 −60・+40 行）。handler.rs の COMMIT 前半の交差時 hide と末尾の下地用 hide・再描画・カーソル用 present を外す。lib.rs の初回と switch_cui の設定保存失敗後の gx::enter 成功時はパレット設定後、初回合成前に画像を設定する。restore_screen の gx::rebind 成功時は unpark 済みの画像を使い、window_bind::after_restore 後に排他がなければ入力を待たず move・show(1) で矢印を戻す。新規 enter 時は一時 S の確保または image の画像確保が NOSPC なら、未設定・shown=false で下地だけを表示し gshell は起動を続ける。未設定中は移動先だけ記録し show しない。交換時の同じ失敗では形・位置・可視と画面を旧状態に保つ。形の記録は image 成功後だけ更新。取得済み S は成功・失敗とも一度返し、未取得なら返却なし。§5 の試験用 gxcur（Plain）と gxfull（FullScreen と判定されるヘッダを付ける）を userland/diag/ の同名 .c に置き、5f-ゲストの gxlayer と同じ両 CPU の登録・収録手順をこの段で行う。|
|5e-共通　5c・5d の後|V/draw_bind.c・layer_head.c に案 A と元の要求からの再評価、V/modeset.c に旧層の停止・解放と切替後の再評価、V/display.c に DPMS 成功後の再評価を入れる。|
|5e-2　5e-共通 の後（旧 5e-1 は廃止）|＋T/layer_cursor.c 約 45 行、T/cursor.c の純粋な口の分離 約 15 行。T/backend_trident.c に layers、TRIDENT_PARTS に layer_cursor を追加。§2.2「Trident」に従う。|
|5e-3　5e-共通 の後（5e-2 と並行可）|＋G/layer_cursor.c 約 55 行。G/display/api.h の gf4_ctx に cursor_layer[2]、G/display/cursor.c・dpms.c・transaction.c・modeset.c の自動 show 抑止と内部適用。V/display.c の flip 予算を同時に入れる。G/backend_geforce.c の GfxBackend に layers。build/geforce-module.mk の 2 か所。|
|5f-2　5e の後|5e-共通 の mode・DPMS 結線を全提供者で確認し、縮小→拡大と公開 flip の入口を検証する。|
|5f-3　5f-1・5f-2 の後|製品の変更は無い。色の交換・OSRI・全提供者の通しの受入を、実際のカーソルと動画で走らせる（§5）。|
|5f-ゲスト　5f-3・詳細4 の 4e の後|＋userland/diag/gxlayer.c 約 150 行（両 CPU で同じソース。§5 の「ゲスト gxlayer」）。登録は詳細3 の gfx2ext と同じ形: x86 は build/programs.mk の DEFINE_TEST と除外・依存の並び、PowerPC は build/ppc-user.mk に userland/diag の compile の規則・PPC_USER_APPS・その .elf のリンクへ $(PPC_GFX2)。ownership.mk に OWN_COMPILE（pc98 と powermac）の 1 行、registry.toml の c_dialect と ring3_instructions の診断プログラムの一覧に 1 行ずつ。両起動像への収録は今の gfx2ext と同じ一覧。|
|各枝番と同時|tests/support/fixtures/gfx2/ に §5 の C、tests/gfx/ に runner、tests/registry.toml に sources・basis・mutations。装置故障の走行・変異は残る段の受入と追従から外す。|

## 5　順序 + host の fixture の試験

最初の段では次の入力・観測と対応する変異を host に置く（先行検査は main に入っている。作り直さない。今の受入から外れた期待 RED と変異を外す枝番は §6）。既存入口を使い、新設部分は fixture の試験表で呼出し順を表す。ABI の増分ビルドは 5b 結線時に layer 表のヘッダで再走する。製品経路での合格は結線段に実入口から同じ列を再走して判定する。

|結線段・順序|観測|落とす変異|
|---|---|---|
|5b・詳細8　別 AS の PD 上で実 park STOP→CPL0 親への復帰。通常 finish も対照とする。|[境目の表 v4](GFX_LIB2_SHARED.md) の S-O-2 の既存入口で CR3 を観測。別 PD で解除0、master PD で残ページ解除・最終 AS 解放各1。|STOP 中に unmap／slot 返却時に AS を解放。|
|5b　DISPLAY の alias を DIRECT で lock したまま、同じ scan を指す通常 sid で lock、次に同じ通常 sid 宛の submit。lock を解いてからもう一度 submit。|開いている間は lock も submit も BUSY で発行0、scan の画素は不変。unlock の後の submit は成功し、staging の上書き0。|locked_surf を lock だけで見る、sid の LOCKED だけで判定する。|
|5e-3　公開 flip の 2147483、2147484、4294968、U32_MAX ms と、別に now=0xffffff00 で 1 ms。|先頭は 2147483000 µs、後の三つは 2147483647 µs で開始時未満了。短い方は一周後の 743 まで未満了、744 で満了。通常完了する flip で時計を進め、発行と同じ呼出し内の待ちの絶対期限が一致する。|u32 乗算／符号なし比較／待ちで期限を再生成。|
|5b　ABI ヘッダだけを変更して3部品を増分ビルドする。|各 ABI 生成規則が再実行され、宣言の変更が module ABI の世代に入る。|いずれかの *_DEF_SOURCES からヘッダを外す。|

### 結線段の回帰試験

fixture は B/DRAW/front を別配列とし、HW plane 模型は鍵・座標・enable から物理出力を組み立てる。期待値の作成に製品の sampler/compositor を呼ばない。正常経路は raw/SDK/WM の実入口を通す。
4面、PEGC、Cirrus、Trident、GF、of_fb の各実 bind→native present→装置の出力関数をリンクし、fixture が置く fake は物理メモリ・レジスタ・時刻・確保の成否。各提供者について対応する表行を実行し、その出力関数で変更区間を1画素ずらす変異を個別に落とす。兄弟 head は実際の複数 head 提供者で実行。

|段・順序／入力|合格の観測|落とす変異|
|---|---|---|
|5c 実動　全15組を caps→check→SET→OFF。無効末尾 plane、別 owner、古い gen、check=1も通す。|能力4欄・実面 how が検出と一致。拒否と照会は出力、参照数、転送・fence 件数不変。|NV44A の textured を保持型 hw に加える／末尾 plane 検査を飛ばす。|
|5c　enabled 0件→片 head のみ→SW 未登録→SW 登録済み。SET 15組と OFF を照会。|hw は検出値を保持。now/exact は適合する head の OR。適合 SW のみなら 0/1/1、未登録なら 0/0/0。|無効 head を OR／未登録の経路を数える。|
|5a　両 CPU の C/Rust offset、所有・借用 GX と raw/WM で check=0/1、正長・8B・末尾不足を実 dispatcher に渡す。|戻り値は [境目の表 v4](GFX_LIB2_SHARED.md) の S-L-4、S-L-5。queue と dispatch 件数は S-Q-1、S-Q-2。5c は同じ payload で実行する。|誤長を受理／照会で flush。|
|5c　奇数の crop と負原点、5形式×3filter を SET。負原点・非既定 filter の SET 後に部分 present・色交換・親復帰を行い、元 src/target の位相を独立計算と比較。元 plane を書換え、同 sid 再 SET、OFF。|端の U/V 位相が詳細4の既知標本と一致。書換え後は旧画素、SET 後に新画素。SET の後の元面の free は成功し（層は snapshot の写しを持つ）、表示は同じ画素のまま。新しい面で再 SET すると新画素。|clip 後を原点にする／復帰時 filter を nearest に固定／snapshot を live plane に置換／SET の後の元面の free を BUSY にする。|
|5b　raw shadow/CLIENT と DRAW に別番兵。離れた交差と穴を置き raw・present_draw を個別実行。|各入口の元だけが B/front に現れ、転送区間だけ clean。DRAW の穴は不変。|raw に DRAW を使う／穴まで転送。|
|5b　4面 raw DISPLAY、旧 CLIENT、DRAW の部分 store と、動画・cursor 表示中の全面 DP。|DISPLAY は0・出力0、旧 CLIENT と DRAW は固有番兵と端 bit を保存。部分 store の端 bit は B＋両層、saved は B のみ。全面 DP の後の表 bank は新 B＋両層、saved は新 B のみ。|raw DISPLAY で DRAW を出す／裏 bank に素 DRAW／saved に層を書込。|
|5b　GF の 2 head にそれぞれの DRAW と別 scan。片方の DRAW だけ描いて present。兄弟の現在・保留 scan と重なる通常 sid へ mode_set/flip。|片方の clean 後も兄弟は旧 B/front・dirty のまま。重複は BUSY・物理発行0。|dirty の印を両 head に付ける／保留 scan の比較を省く。|
|5b　DIRECT の R lock、RW unlock、通常 sid と alias への遅延 fence。|R は旧 B の番号で、層を含まない。遅延完了前は B 不変、戻り時は新 B と層。|staging を合成 front から読む／fence 待ち飛ばし。|
|5b　現 scan の通常 sid/alias で部分 map の確保不足。|RW 確定0・転送0。|失敗した map を RW 確定。|
|詳細8 結線後　通常の park STOP と rebind を実退出・実 alias で再走。|旧 alias が失効し、新 binding に旧 lock が残らない。|旧 alias を残す。|
|5b　同じ scan 番兵に先頭書込み、次が副作用前の拒否（emit の INVAL か NOSYS）。|新 B＋層、元の rc・done=1・先頭 f、再送0。|未発行拒否で旧 B に戻す。|
|5b　GF の別々の front に異なる層を置き head 0 scan→head 1 scan COPY。dst の操作域外に半透明 cursor を置き、書込み範囲を事前に限定できない op も通す。|src の層を含まない番号を dst B に採用。両 head の層が再表示され、hide すると域外番兵が元に戻る。|dst だけ準備／全面取得前に操作域しか B に戻さない。|
|5c/f　同 sid を再 SET、2 head で共有→片方 OFF→親を休止→復帰→owner 終了。|元の面を free しても snapshot で表示。休止中は保持し、復帰後の終了でsnapshot とカーソルの画像を各 1 回返す。|休止時に snapshot を返す。|
|5d　1×64、64×1、半透明、65幅、不正 PM、負座標・i32 両端→画像交換→hide/show。|既知下色の PM over、透明の同色別番号、端 clip と復帰を確認。拒否後に旧画像・位置を保持。|alpha=0 を再量子化／端点を32bit加算。|
|5d　両 CPU の caps→通常 ARGB8888 S create→PUT→image→free→move。|同じ PM 画素・free 成功・移動先でも画像が有効。全6提供者の実出力で端と透明番号を照合。|of_fb の S を INDEX8 限定／画像を sid に借用。|
|5e　Trident で二色→第三色→二色、GF で32正方形→半透明→64正方形。|HW→SW→HW に残像・二重像なし。非対応座標・mode は MMIO 前に SW。|旧 HW の hide を省く／第三色も HW に送る。|
|5e　実 T/G ドライバの DAC/VRAM/MMIO fake。論理表と6bit DAC 最近番号が異なる近接色、blank/DPMS→色変更→復帰、doublescan。|番号不一致は SW。電源復帰は現要求で一度だけ表示、hide 要求なら残像なし。|DAC 照合を省く／旧 visible で自動 show。|
|5e　Trident の sw_cursor=1。GF の両 head に HW を出し実入口で片方の mode 変更、DPMS OFF→ON、blank→解除。対象・他方をそれぞれ非表示・SW にした場合も通す。|T は SW・MMIO 0。GF の対象は位置確定まで enable=0、HAL 確定時（blank 解除は内部適用時）だけ可視 HW を一度表示。他方は一時 hide 時だけ可視 HW を一度復元し、操作後も表示を維持。|SW 指定を無視／対象の早期 show／他方の復元省略・公開 show 使用・旧 visible 使用。|
|5b　layers を渡す部品（Trident・GF）と渡さない部品（Cirrus、NULL）を登録。|前者は bind 成功時に layers が layer_head.io に入り、HW 層の callback が bind_ctx で呼ばれる。後者は登録成功、共通 SW で部分 present の画素一致、HW layer 呼出0。|NULL 表を登録拒否。|
|5f　色交換の後、of_fb の OSRI 表示中に move・非整列部分 present（隣接 shadow に未確定番兵）→解除→OFF/hide。|色交換の後は全 head の層が新色。of_fb の保護行不変、解除直後は saved の最新合成、隣接 lane に番兵なし、最後に B を復元。|旧色で cursor を量子化／解除で shadow を読む／saved と B を共用。|
|5f　binding を持つ head の公開 flip、部分 present→動画と cursor 移動→親→子 STOP→親。|flip は、scan の参照を持つ head（GF・of_fb）は副作用前の BUSY、scan の参照を持たない head（標準4面など）は今の INVAL が先（S-H-3）。どちらも旧 B/dirty と旧画像のまま。子に親の層なし、親 grant 公開前に再表示済み。|子に旧画像を継承／親の再表示の前に grant を公開。|
|5f　PC-98 と PowerMac のゲストで共通列 SET→部分 present→move→hide→OFF→leave。|同じ戻り値・論理色、kdebug の可視面採取または画面採取で物理画素と CUI 復帰を確認。|present を全画面に置換（host でも検出）。|

### 枝番の受入（今の main）

上の 2 つの表（先行表と結線段の回帰試験）の行を、§4 の枝番に割り付ける。新設の検査の spec はこの見出し。期待の値は fixture が独立に計算し、製品の sampler・compositor を呼ばない（上の決まりのまま）。6 提供者の実物の経路は、今の main に登録済みの提供者ごとの検査に場合を足して通す: 標準4面は gfx2_pc98_pixels、PEGC は gfx2_pegc_draw、Cirrus は gfx2_cirrus_draw、Trident は gfx2_trident_draw、GeForce は gfx2_gf_transfer（front への転送）と gfx2_gf_display（2 つの head）、of_fb は gfx2_of_pixels と gfx2_of_session。fixture が置く fake は、今のとおり物理メモリ・レジスタ・時刻・確保の成否だけ。5b の間の層は fixture が置くカーソル（5b-3 は layer_head の current に直に、5b-4 から layer_set）で、動画を含む行は 5c-1 の後、公開の口からの通しは 5f-3 で走らせ直す。

5f-2 は上記の実提供者に V/modeset.c・display.c と実 binding を結線し、次の分担で §2.2 の順・画素・回数を照合する。各 mode 担当で有効な設定の成功、無効な mode の切替前拒否、bind_prepare に届く設定での確保不足を採点する。同一設定の即時成功を再結線と数えない。固定寸法では縮小を作らず、入口で止まる拒否と stop 後の拒否（5e-共通）を区別する。

|提供者|mode 担当と追加列|DPMS|
|---|---|---|
|標準4面|gfx2_pc98_pixels（bind_draw の確保不足は gfx2_pc98_bind、複数寸法で縮小→拡大）|未提供時は再評価 0|
|PEGC|gfx2_pegc_draw（固定寸法は現設定）|同左の検査で未提供時は再評価 0|
|Cirrus|gfx2_cirrus_draw（異なる寸法がある構成で縮小→拡大）|同検査で未提供時は再評価 0|
|Trident|gfx2_trident_draw（異なる寸法がある構成で縮小→拡大）|同検査で OFF→ON|
|GeForce|gfx2_gf_display（縮小→拡大と他 head）、gfx2_gf_transfer で front の画素|gfx2_gf_display で OFF→ON|
|of_fb|gfx2_of_session（固定寸法の scan 交換）、gfx2_of_pixels で画素|gfx2_of_session で未提供時は再評価 0|


|枝番|検査|入力と合格の観測|落とす変異|
|---|---|---|---|
|5a-1|gfx2_reserved_status（追従）、gfx2_draw_abi（追従）|code 4・5 に、正長（88・16 B）、8 B、正長でない bytes、正長を名乗って残部が読めない物、USER と WM、check=0・1。正長は NOSYS（残部が読めない物も。5a-1 は残部を読まない）、8 B と正長でない bytes は INVAL、資源・queue・fence は不変。C と Rust の SET・OFF の size と offset（check@8、f@12、head@48、src@52、target@68、filter@84、OFF の head@12）が両 CPU で一致。|正長の表の 88 を 8 に戻す（誤長を受理）。|
|5a-2|gfx2_draw_l0（場合を足す）、gfx2_draw_abi（探針に 3 口と SET の呼出し）|所有 GX と借用 GX で、先に描画を積んでから SET の check=1 と check=0。check=1 は flush 0・wait 0・dispatch 1。check=0 は flush → 保存 f の wait 1 → dispatch 1。面を渡すと INVAL で dispatch 0。カーソルの image は flush → wait → 欄か KAPI を 1 回、move・show は 1 回だけ。|照会で flush する。|
|5b-1|gfx2_layer_base（新設）、gfx2_layer_module_inputs（追従）、gfx2_pc98_bind（場合を足す）|模型の提供者（packed と、base_row を持つ物）と実物の HAL。bind で B と作業域が 0 で取れ、abort・失効で各 1 回返る。B の確保の失敗は NOSPC で、物理の設定は 0 回。標準4面の実物の bind で層の確保が失敗した時は、bind_screen が 0 回で、旧 mode の表示と色のまま。mode の切替の後に、fixture が current に置いた組が新 head へ移る。layer_private.h と draw_bind.h のどちらを変えても、Trident・GeForce の ABI の生成が再実行される（draw_bind.h は Cirrus も）。|失効の手で B を返さない。*_DEF_SOURCES からヘッダを外す（今の変異を 2 ヘッダに）。|
|5b-2|提供者ごとの 6 検査（場合を足す）|各提供者の実物の front_row を fixture が直に呼ぶ。奇数の x・端の 1 画素・最終行で、渡した区間だけが front（偽の VRAM・レジスタ）に出て、隣は不変。標準4面は 8 画素の境界の区間で byte が一致し、saved は不変。base_row は saved の番号を返す。of_fb は saved と物理の両方に入り、保護行と OSRI の遮蔽の lane の物理は不変。front_row の無い native 表の登録は INVAL。|提供者ごとに、出力の区間を 1 画素ずらす（6 件）。登録の確かめから front_row を外す。|
|5b-3|gfx2_layer_base、gfx2_packed_core、提供者ごとの検査（標準4面を除く 5 つ）、gfx2_layer_completion（追従）|結線段の表の「raw shadow/CLIENT と DRAW に別番兵」の行（穴は DRAW の経路だけ。raw は外接の矩形の全部が出て）。交差しない帯は present 1 回、交差行は front_row が行ごと。層なしでも画素一致。窓 COMMIT の両断片と GF の V 宛 COPY 後の読戻しを実 binding で照合し、転送区間だけ clean で B に入る。|raw に DRAW を使う。穴まで転送する。非交差帯の B 更新を省く。|
|5b-4|gfx2_layer_base、gfx2_packed_core・gfx2_owner_release（追従）|結線段の表の「layers を渡す部品と渡さない部品」の行（模型の表で bind → check → prepare → display、入替えで stop → release の順。NULL の提供者は SW で画素一致・HW の口 0 回）。layer_set: 旧箱と新箱の和だけが出し直され、重なりは 1 回。prepare の NOSPC は SW に選び直す。色: 装置の書込み → 層の再表示 → 色の影、の順。持ち主の終了と shell の交代でカーソルのページが 1 回返る。prepare までの拒否では表示と組は不変。模型の表が動画に HW を返す head で、動画の箱を横切る部分 present の後、箱の中の front は鍵の 0 のまま、B は DRAW の値。|色の影を層の再表示の前に書く。NULL の表を登録で拒む。|
|5b-5|gfx2_pc98_pixels（場合を足す）|結線段の表の「4面 raw DISPLAY、旧 CLIENT、DRAW の部分 store と全面 DP」の行。部分 store の端 bit は B と層、saved は B だけ。全面 DP の後の表の bank は新 B と層、saved は新 B だけ。旧 present の後、層の箱は出し直され saved は CLIENT の値。|裏の bank に素の DRAW だけを書く。saved に層を書く。旧 present の後の出し直しを省く。|
|5b-6|gfx2_layer_direct（新設）、gfx2_layer_revoke・gfx2_layer_park・gfx2_sync_lock・gfx2_staging_failure・gfx2_staging_release・gfx2_map_rollback・gfx2_rebind（追従）|先行表の「DISPLAY の alias を DIRECT で lock したまま…」の行の lock の部と通常の rebind。結線段の表の「DIRECT の R lock、RW unlock」「部分 map の失敗」の行（R の staging は B の値で層を含まない）。binding の無い head の lock は今のまま（front の読み・直接の map）。|staging を合成済みの front から読む。locked_surf を見ない。部分 map で転送する。|
|5b-7|gfx2_layer_direct、gfx2_submit_scan・gfx2_gf_flip・gfx2_scan_release（追従）、gfx2_gf_display|lock 中の submit の BUSY。結線段の表の「GF の 2 head…」「先頭書込み、次が副作用前の拒否」「head 0 scan→head 1 scan COPY」の行。走査 1 の拒否は begin・finish とも 0 回。begin の後は finish が必ず 1 回。range が NULL の add は全面を戻す（fixture が直に呼ぶ）。|未発行の拒否で旧 B に戻す。宛先だけ準備する。保留の scan の比較を省く。dirty の印を両 head に付ける。|
|5c-1|gfx2_overlay（新設）、gfx2_reserved_status・gfx2_owner_release・gfx2_session_exit（追従）、提供者ごとの検査（動画の行）|結線段の表の「全15組を caps→check→SET→OFF」「enabled 0件→片 head のみ…」「奇数の crop と負原点」の行。門の順（§2）: 無効な head は INVAL、持ち主でなければ BUSY、binding の無い head と、転送できない plane を含む Frame は、照会 0・実行 NOSYS。正長を名乗って残部が読めない命令は INVAL。Frame の解決（video_plan_input）は SET 1 回につき 1 回。回収: SET の直後の leave（失効の手）・持ち主の終了のそれぞれで、snapshot のページが 1 回だけ返る（保管の部は 5f-1）。gfx2_ext_caps は Trident の hw が B(4,1,1)・基本 4・基本 5 で 1、ほかは 0。5a-1 と同じ payload が実行される。|NV44A の textured を保持型の hw に足す。末尾の plane の検査を飛ばす。無効な head を OR する。binding の無い head を数える。clip の後を原点にする。snapshot を live の plane に替える。終了の時に overlay の owner を見ない。|
|5d-1|gfx2_cursor_layer（新設）、gfx2_caps_size（追従）、gfx2_of_pixels（ARGB8888 の S）|結線段の表の「1×64、64×1、半透明…」「両 CPU の caps→通常 ARGB8888 S…」の行。実 image で異なる形に交換し画素を確認する。初回と可視・非表示中の交換で画像確保不足は NOSPC、初回は像なし、交換は旧形・位置・可視を保持。面の解決は §2 の手順 3。解放済みは STALE、形式違いと KVA の無い ARGB8888 V 面は INVAL。binding の無い head は装置の口が 1 回呼ばれ、層は 0。公開の caps は 64・64・ARGB8888、adapter の中の caps は不変。of_fb で ARGB8888 の S を mode_set に渡すと INVAL。|alpha=0 を再量子化する。端点を 32 bit で足す。画像を sid のまま借りる。binding の無い head でも層に入れる。|
|5d-2|gfx2_draw_abi（追従）、gshell_excl（追従）|欄 25〜27 が thunk になり、WM の文脈から 3 口が通る。予約の文脈の期待（表の中 NOSYS・外 INVAL）は、予約の欄が無くなるので照合と変異ごと外す。gshell は、移動で DRAW を描き直さない（get・put が 0 回）。初回・GX 再入場と交換で一時 S・画像の確保不足を別々に通し §4 の画面・状態・返却数を確認。PM は両機種とも起動像の gfx2ext と同じ場所に置いた gxcur を gshell の Start → Run... から起動。前面の客領域 160×96 の左右を白黒に分け、中央境界を左から右へ横切り、右半分で静止。Space で白黒を交換し COMMIT、Enter で in2_acquire(IN2_EXCL_MOUSE) 成功と非表示を確認。Esc で明示解除せず通常終了し、移動入力の前に同じ位置で矢印の再表示を確認してから左へ移動。次に同じ場所の gxfull を Start → Run... で起動し、 DRAW を取得し、Esc で子を通常終了。親の画面と静止した矢印が戻り、移動元にも残像がないこと。形の交換は 5d-1。|thunk を予約に戻す。S の返却を省く。静止時の show を省く。|
|5e-共通|gfx2_layer_base（実 HAL・模型の HW 層）|表示中の mode_set で確保不足なら旧表示のまま stop 0、prepare 成功なら stop→release→apply。切替前拒否は abort→旧 head、成功は adopt→旧 unbind→新 bind→新 head で現要求を一度再評価。DPMS 成功時も一度。|stop を遅らせる。拒否時の再表示を省く。bind 順を逆にする。|
|5e-2|gfx2_trident_layer（新設）、gfx2_module_abi・gfx2_module_text（追従）|実物の T/cursor.c と T/layer_cursor.c、偽の DAC・VRAM・レジスタで結線段の二色→第三色→二色、最近番号の不一致、sw_cursor=1 を通す。二色の HW 表示中に実 mode_set で別設定へ切り替え、旧予約の返却前に hide、新予約で位置確定後に一度再表示する。prepare 中に書込みがなく、display で画像と色を採用する。|旧 HW の hide を省く。第三色を HW に送る。DAC 照合を省く。SW 指定を無視する。|
|5e-3|gfx2_gf_cursor_layer（新設）、gfx2_layer_deadline（追従）、gfx2_gf_display|結線段の表の GeForce の行（「32正方形→半透明→64正方形」「blank/DPMS→色変更→復帰、doublescan」「GF の両 head」）と先行表の公開 flip。同じ head の再 bind 後も cursor_layer が新 h、最終 unbind 後は NULL、他方の参照は不変。画像の転送の直後から位置の確定まで enable=0。旧カーソルの表示中に、適合しない候補（半透明）は SW に移る。prepare 中の MMIO と VRAM の書込みは 0。HW→HW の更新: 画像の交換は display に渡した候補の画像と位置が VRAM と位置のレジスタに出る。移動だけの時は、stop が 0 回で、位置の書込みだけ。HW→HW でも prepare が 1 回呼ばれる。|低層の 5 か所の条件を個別に外す。他方を戻さない。旧 unbind を新 bind の後にする。prepare で画像を転送する。同じ予約の更新で prepare を飛ばす。display が前回の画像と位置を使う。ms を u32 で掛ける。符号なしで比べる。|
|5f-1|gfx2_session_switch・gfx2_of_session（場合を足す）、gfx2_overlay|結線段の同 sid の保管と親→子（通常終了と STOP を別々に）→親。通常終了は 5d-2 と同じ全画面譲渡で、親の非表示要求と画像を保持し、復帰後の move・show で矢印が戻る。両層を一度の遷移で戻し、grant 公開時には各 head の overlay・current 両欄・画像・cursor_owner が元の値（箱は再 clip）、保管欄は全項空。復帰後の shell_service_retire で両像を各 1 回返す。復帰時の bind の確保不足で unpark 前に断念すると、drop_parent で保管した各ページを 1 回返し、次の譲渡は空から始まる。|休止で snapshot を返す。子に旧画像を継ぐ。再表示前に grant を公開する。park_drop を省く。cursor_owner を移さない。|
|5f-2|本節の実提供者別の分担表、gfx2_gf_flip（追従）、gfx2_layer_base（通常の入口で確保不足・切替前の拒否・成功を確認）|mode の切替の 3 つの結果（確保の拒否・切替の前の拒否・成功）ごとに、層と B が §2.2 のとおり。切替の前の拒否の後は旧 head に層が出ている。flip は、GeForce・of_fb の binding のある head が BUSY、標準4面が INVAL、どちらも出力 0。小さい mode で一部または全部が隠れた層を大きい mode に戻すと元の要求範囲が現れる。DPMS の後に再評価が 1 回。|拒否後に層を出し直さない。旧 clip を再利用する。|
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
|先行 fixture の追従|gfx2_layer_module_inputs は 5b-1（「three loader candidate tables」の予告と limits を外し、校正を layer_private.h と draw_bind.h の 2 ヘッダにする）。gfx2_layer_completion は 5b-3（期待 RED と通知の観測を外し、実 binding の画素で採点。空の sweep の wrap を外す。docs/tasks/DEFERRED_TESTS.md の GFX2-D5-COMPLETION-WIRE を閉じる）。gfx2_layer_revoke は 5b-6（変異 gfx2_layer_revoke_unlock_loses_stale・gfx2_layer_revoke_ordinary_lookup_first と、本人の再解除・sweep の後の列を外す）。gfx2_layer_park は 5b-6（再 drain の観測を外す。製品は変えない）。gfx2_layer_issue は 5b-7 で正常な成功 prefix の照合を残し、故障走行と対応する変異・expect・limits の記述を登録と fixture から外す。gfx2_layer_deadline は 5e-3 で先行表の正常な換算・一周・発行と待ちだけに更新し、期待 RED と limits を外す。recovery_end_changed は別呼出しの poll 変更から同一 flip 内の待ちの期限再生成に付け替える。|
|5a-1|gfx2_reserved_status（SET/OFF の 8 B の予約の期待 RED を外し、88・16 B の NOSYS と 8 B の INVAL に）、gfx2_draw_abi（8 B の予約を前提にした場合を正長へ）、gfx2_upload_copy・gfx2_mpeg_wait（V/extended.c を組む。期待は変えない）。gfx2_abi・gfx2_caps_size・gfx2_module_abi・gfx2_module_text は既存の slot・caps の大きさ・WM の表の offset が不変である事を見る。|
|5a-2|gfx2_draw_l0・gfx2_mpeg_prefix（U/queue.c と U の一覧を組む。U/layers.c は wildcard で入る）、gfx2_draw_abi。|
|5b-1|V/draw_bind.h を sources に持つ検査（121 本。宣言の末尾に足すだけで、期待は変えない）と sys/include/gfx_hal.h を持つ検査（56 本）。V/draw_bind.c を組む 16 本（下の 5b-3 の行と同じ）の runner と sources に V/layer_head.c を足す。gfx2_module_abi・gfx2_module_text・gfx2_register_twice（登録と ABI）。V/fence.c を組む検査（30 本）は gfx2_layer_lost の定義（製品か V/a0_weak.c の弱い定義）をリンクに足す。|
|5b-2|提供者ごとの検査（gfx2_pc98_pixels・gfx2_pegc_draw・gfx2_cirrus_draw・gfx2_trident_draw・gfx2_gf_transfer・gfx2_of_pixels）と、同じ提供者のファイルを組む gfx2_pc98_bind・gfx2_pc98_window・gfx2_gf_display・gfx2_gf_route・gfx2_of_session・trident_sync。V/backend_reg.c を組む検査（25 本）のうち、模型の native 表を登録する物は表に front_row を足す。|
|5b-3|V/draw_bind.c・V/draw_dirty.c を組む 16 本: gfx2_cirrus_draw・gfx2_draw_abi・gfx2_gf_detach・gfx2_gf_display・gfx2_gf_route・gfx2_mpeg_prefix・gfx2_of_session・gfx2_packed_core・gfx2_pc98_bind・gfx2_pc98_pixels・gfx2_pc98_window・gfx2_pegc_draw・gfx2_planar_budget・gfx2_planar_landing・gfx2_session_switch・gfx2_trident_draw。runner と sources に V/layer_present.c・V/cursor_blend.c を足す。V/display.c を組む検査（31 本。gfx2_present_retry の bounds・failed・partial の固定は、binding の無い head の今の経路なので変えない）。tests/support/gfx2_host.py の BACKING_SOURCES に製品の .c は足さない（詳細2 の決まりのまま。模型の節に空の定義を置く）。|
|5b-4|V/session_palette.c を組む 14 本（gfx2_packed_core・gfx2_session_switch・gfx2_present_retry ほか。層の無い head では順も値も今のまま）、V/owner_release.c を組む 15 本、sys/kern/exec/shell_service.c を組む 7 本。|
|5b-5|P/planar_present.c を組む 7 本（gfx2_pc98_bind・gfx2_pc98_pixels・gfx2_pc98_window と、同じ一覧を引く提供者の検査）。層の無い時の byte と saved は今のまま。|
|5b-6|V/lock.c を組む 26 本。gfx2_sync_lock・gfx2_map_rollback・gfx2_staging_failure・gfx2_staging_release・gfx2_paging_map・gfx2_rebind・gfx2_cpu_end は、binding の無い head の今の経路（front の読み、転送 → unmap の順）の固定をそのまま保つ。binding のある head の順（unmap → 転送）は gfx2_layer_direct が持つ。|
|5b-7|V/submit.c を組む 26 本（gfx2_submit_scan・gfx2_fault_submit・gfx2_backing_submit・gfx2_gart_visible ほか。runner と sources に V/layer_direct.c）、V/modeset.c を組む 24 本、gfx2_gf_flip・gfx2_scan_release。scan に当たらない面だけの束は add が何も積まないので、今の戻りと発行の数は不変。|
|5c-1|V/extended.c を組む 16 本（runner と sources に V/overlay.c と詳細4 の V/video_*.c）、gfx2_reserved_status、gfx2_video_order（詳細4 の代理。持ち主は詳細4）、gfx2_alloc_rollback・gfx2_alias_owner・gfx2_alias_update・gfx2_surface_state・gfx2_free_order（SET の後の元の面の free が通る事を足す）、gfx2_owner_release・gfx2_session_exit（回収）。|
|5d-1|V/display.c を組む 31 本（binding の無い head の 3 口は今の委譲のまま）、V/caps.c を組む 11 本（gfx2_caps_size は大きさ不変、値は cursor の 3 欄だけ変わる）、gfx2_of_pixels・gfx2_shim。|
|5d-2|gfx2_draw_abi・gfx2_layer_park・gfx2_mpeg_prefix・gfx2_mpeg_wait・gfx2_pc98_bind・gfx2_pc98_window・gfx2_reserved_status（sys/kern/exec/shell_service.c を組む）、gshell_excl（userland/gshell/src/cursor.rs）。fixture は move・show の記録で静止復帰を検出し、skip_hidden_stationary_cursor は新しい同座標判定から shown 条件を除く変異、skip_static_cursor は excl.rs の復帰呼出しを省く変異として両方を維持する。|
|5e-共通|V/draw_bind.c・layer_head.c・modeset.c・display.c を組む登録検査。gfx2_layer_base で案 A と切替順を固定。|
|5e-2|gfx2_trident_draw・gfx_provider_boundary・gfx2_module_abi・gfx2_module_text。旧 cursor の口の転送先と同期待ちは維持する。|
|5e-3|V/display.c を組む検査と gfx2_gf_cursor_layer、gfx2_gf_display・gfx2_gf_flip・gfx2_gf_home・gfx2_gf_palette・gfx2_gf_scan・gfx2_lost・gfx2_layer_deadline・gfx2_gf_recover・gfx2_gf_pll・gfx2_tmds_budget（G の表示の層を組む）、gfx2_module_abi・gfx2_module_text。managed でない head（binding の無い head）の自動 show は今のまま。|
|5f-1・5f-2|sys/hal/gfx/gfx_core.c を組む 15 本（gfx2_session_switch・gfx2_session_exit・gfx2_planar_parent・gfx2_of_session・kdebug_display ほか）、V/modeset.c を組む 24 本、gfx2_sync_publish。5f-2 の採点担当は §5 の実提供者別の分担表。層の無い親の退避と復帰は今のまま。|
|5f-3・5f-ゲスト|kdebug_display と gfx2_of_session は最終の画素の出所を確かめる。ゲストは c_dialect・ring3_instructions・src_owner・build_sources。|
|各枝番|src_owner・build_sources・include_layers・link_layers、V を触る枝番は ppc_common_compile、公開ヘッダを触る枝番は c_dialect。触った機種の make all を最後の変更の後に完走する。新設・変更した検査は --mutate。装置の物理の色・表示の順は実装段の観測事項。|

## 段 0 への問い

0件。

## SHARED への問い

0件。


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
- gfx2_layer_completion は実 binding の B と clean 区間を照合する（§5、5b-3）。
- gfx2_layer_park: 再 drain の観測（持ち主は S-O-2、詳細8）。

- gfx2_layer_deadline は §6 の 5e-3 で追従する。
- gfx2_layer_module_inputs: 「three loader candidate tables」の後段の予告と registry の limits。ABI の増分の観測は残す。

## 先行段の補足（2026-12-14）

- **5a-2 の実装レビュー (sol、2026-12-14) で決めた 1 点** (PM が設計者として決定、sol の推奨のとおり): extended の code 4・5 の `check` は公開 payload の値域 (0・1) だけを受ける。GX は範囲外の check を、長さの誤りと同じ位置で (GX の生存の確かめより前に)、同期も dispatch もせずに INVAL で返す (5c-1 の kernel の門とは別に、GX でも公開の値域を守る)。5a の raw gfx2_extended の扱いは変えない。
- **5b-1 で決めた 1 点 (2026-12-14、PM が設計者として決定、astra の推奨案 A)**: §2.1 の `layer_io.bind` は失敗しない登録の処理とし、戻り型を `void` にする (`void (*bind)(void *provider,W head,void *bind_ctx,struct layer_head *h);`)。§2.1 の表「gfx2_adapter_unregister」の「提供者の bind は、前の head の記録を無条件に置き換える」と同じ考え方で、登録処理（5e-共通 で adopt から分離） に失敗の経路を作らない。装置の確保など失敗し得る処理は prepare・display に置く。
- **5b-1 の像の削り (2026-12-14、PM が設計者として決定、sol の 5b-1 のレビューの P3 の案)**: 5b-1 の後、CI の build_identity の像 (build/out/r1/vmkernel.lz4) が 520,345 B になり、当時の公開の上限 MAX_IMAGE_SIZE 520,192 B (U52 の段 1 で据え置き、上げるのは段 2 と Ra266 の移行の後) を 153 B 超えた。layer_scan_head (V/layer_head.c、5b-1 の製品には呼び出し元が無い) を、最初の呼び出し元がある段 (§2.1 の「backing の照合」の add・mode_set・flip のうち、最も早く入る段。5b-6 の DIRECT の lock) へ移し、5b-1 の製品からは外す。5b-1 の断片の宣言と、その段の検査の期待はそれに合わせる。

## レビュー対応表

|回|指摘|反映先|
|---|---|---|
|r1|P1 と PM 決定 A|§2.1・2.2、§4〜6 の 5e-3・5f-2 で bind 順と両 head の再表示を確定|
|r1|終了|§2.2、5f-1 で両層と owner を移し復帰後に回収|
|r1|確保不足・通常操作|§4・5 の 5d-1・2 で交換と両機種の操作を分担|
|r1|公開 flip|§2.2、§5・6 の 5e-3 で飽和と一周を別々に確認|
|r1|像の上限・削除候補|§3 は boot 定義を参照。§5・6 と補足から対象の走行・変異を削除し、5f-1 の bind 確保不足を維持|
|r2|P1 終了|§4・5 の 5f-1 → 5d-2、通常終了と GX 再入場|
|r2|P1 mode|§2.1・2.2、§4〜6 の 5e-共通 → 5e-2・3、Trident 実切替|
|r2|P2 他 head|§2.2・5 の gf4_ctx の参照と blank 解除|
|r2|P2 引数|§2・5 の共有解決と KVA|
|r2|P2 操作|§4〜6 の gxcur と静止復帰の変異|
|r2|P3 分担|§5・6 の 5f-2 実提供者別の採点表|
