# gfx-lib2 詳細4　動画面・拡縮　第6稿

> 出所: gfx-lib2 の d4/DESIGN.final.md（2026-12-05、fable reviewer 全体承認、P1 0件）。
> 状態: **現行 (2026-12-06)** — 2026-12-05 の版が確定 (fixture 先行) (境目の表 SHARED v4 に合わせた r6、sol の確かめ CHECK.r6、PM が末尾の行を反映)。 2026-12-06 にユーザー指示でシングルタスクの棚卸しをして本文を書き換えた（末尾の節）。承認と確定は 2026-12-05 の版に対する物。この版は sol のレビュー r1〜r4（要修正）の直しと 2026-12-06 のユーザー決定 3 件を反映した所で、確定は再レビューの後。

基点 main 3e9748338。段0は [公開 ABI・内部の表・不変条件](GFX_LIB2_DESIGN.md)、境目は [境目の表 v4](GFX_LIB2_SHARED.md)。

## r5→r6 の変更

- 4b の動画ヘッダ、コピー、部品 ABI、照会番号、GX 同期を [境目の表 v4](GFX_LIB2_SHARED.md) の行参照にした。
- 4a の前に host fixture と変異だけの段を置き、旧失敗 fence と新故障が重なる呼出しを対照にした。
- 5c の snapshot 割当先、4b に追従する既存検査を明記した。
- 現行 fence.c の公開 wait と refresh の欠けを台帳候補に分けた。

対象は PLAN_DETAILS の14・16。詳細3の転送・量子化と詳細1・2の DRAW/rows を使い、詳細5に標本化と snapshot、詳細6に Frame の型と動画面の割当を渡す。

> 完了の基準案　5入力の有効25組を能力照会→実面照会→実行で照合し、両機種で同じ既知フレームから同じ論理画素を得る。無効な最終 plane、部分 present を独立した fixture で判別する。

## 1　実物と設計の境目

以下の V は sys/hal/gfx/v2、H は sdk/include/os32/os32_gfx2.h、GF は sys/dev/video/geforce。新しい名前は §2 以降で「新設」とした型・欄・数式・照会番号。W は段0の unsigned long、I は int、各4B。

|基点にある物|使う境目|
|---|---|
|sdk/include/os32/os32_gfx2.h（GFX2_OP_STRETCH・GFX2_F_FILTER・GFX2_FMT_PLANAR4・GFX2_Op・GFX2_SurfaceDesc・gfx2_check_op・gfx2_submit）。STRETCH の FILTER は1 bit、YUY2=9/UYVY=10、GFX2_Op は80B。GFX2_SurfaceDesc は単一 pitch/bytes。|raw の既存命令を維持。複数 plane と3番目のフィルタは新設動画 payload に載せる。|
|sys/hal/gfx/v2/surface.c（gfx2_surf_get・gfx2_surf_new・gfx2_surf_destroy・gfx2_surface_create・gfx2_surface_desc） の gfx2_surf_get/new/destroy、gfx2_surface_create/free/desc。sys/hal/gfx/v2/gfx2_int.h（gfx2_surf・GFX2_OWNER_SCREEN） は sid・世代・backing の所有者。sys/hal/gfx/v2/caps.c（gfx2_caps_from_v1） と sys/dev/video/geforce/gf_v2_ops.c（caps） は packed 面の集合。|各 plane に既存の packed 面を1枚割当て、動画命令中はセルのバイト列として扱う。単一 cpp の式に420全体を渡さない。|
|sys/hal/gfx/v2/submit.c（range・surface・check_one） の USER 範囲・owner・view・転送寸法、sys/hal/gfx/v2/gfx2_int.h（gfx2_cpu_begin・gfx2_surf_quiesce） の gfx2_cpu_begin/end・gfx2_surf_quiesce、sys/hal/gfx/v2/lock.c（gfx2_lock・gfx2_unlock） の gfx2_lock/unlock。|全 operand を先に検証。時系列の完了には既存 fence と CPU 所有移行を使う。動画照会は待ちや lock 取得を行わない。|
|sys/hal/gfx/v2/sw_stretch.c（sample・blend・gfx2_sw_stretch） は422の偶奇、中心座標、8 bit 重み、2段の丸め。sys/hal/gfx/v2/format.c（gfx2_px_read・gfx2_px_write・gfx2_from_argb・gfx2_yuv_argb） は LE の packed 画素、量子化、整数 YUV→RGB。|422→対応 RGB の最近傍・双線形の採色・補間が一致する。同形式 nearest の raw コピーと INDEX8 の量子化は別経路（sys/hal/gfx/v2/sw_stretch.c（gfx2_sw_stretch）、sys/hal/gfx/v2/format.c（gfx2_from_argb））。packed 動画セルの隙間・上位バイトを色変換で消さない。|
|sys/dev/video/geforce/gf_v2_ops.c（caps・supported_surface・check・emit） と sys/dev/video/geforce/accel_scale.c（gf3_scale_emit） は形式制約のある SIFM。STRETCH が exact から外れる。sys/dev/video/trident/video.c（tri_video_query） は表示用 YUY2。|GF の RGB 加速、Trident の表示 hook を厳密 VIDEO_BLIT の now_hw に算入しない。|

### x86 と PowerPC

PC-98 の提供者列は sys/platform/pc98/gfx_selector.c（g_backend_list）、PowerMac の表示は sys/dev/video/of_fb/backend_of_fb.c（saved・of_fb_bind）。画面の提供者を選んだ後は、SDK→同じ拡張口→共通 HAL の planner・整数標本化→現 DRAW の転送→部分 present。機種別の動画面 API は増やさない。画素バイト順は両 CPU とも sys/hal/gfx/v2/format.c（gfx2_fmt_info・gfx2_px_read・gfx2_px_write） に従う。可変 DAC と of_fb の固定 CLUT は詳細2の論理色で照合する。
sys/dev/video/of_fb/of_fb_v2.c（shim_caps） は fmt_surface まで INDEX8 に制限する。4a は sys/hal/gfx/v2/surface.c（gfx2_surf_new） の通常 S 判定に共通セル集合 INDEX8/RGB565/XRGB8888 を加え、caps の通常面集合は装置集合との和にする。V/G の割当には元の装置集合を使い、SCANOUT 使用時は fmt_scanout を別途必須とする。of_fb の mode/scanout は INDEX8。詳細3の通常 S 用形式追加と同じ判定を使う。

### 10de:0221 の能力の出所と採否

E は envytools f102b82、X は xf86-video-nouveau 4ee596fb3a3f、N は xf86-video-nv 8234bce（E は MIT、X・N はファイル別）。E/docs/hw/pciid.rst:561 と gpu.rst:93,221、N/src/nv_driver.c:325 により AGP 6200 = 0221 = NV44A、Curie の選択は X/src/nv40_exa.c:572–590。NVIDIA 製品表 p.1 の AGP GeForce 6200 列はForceWare v158.18 以降の製品単位で、同じ6200名の別 PCI ID もある（E/docs/hw/pciid.rst:527,1769）。行名だけで0221の物理能力を立てない。[NVIDIA PureVideo Support Table](https://www.nvidia.com/docs/CP/11036/PureVideo_Product_Comparison.pdf)
X/src の引用ファイルの頭書きは nv40_exa.c:1–21 と nv_accel_common.c:1–21 がそれぞれ Ben Skeggs (2007)、nv04_xv_blit.c:1–21 と nouveau_xv.c:1–21 がそれぞれ Arthur Huillet (2007)、nv40_xv_tex.c:1–23 が Maarten Maathuis (2007–08)・Stephane Marchesin (2008)。各ファイルに MIT 許諾本文があり手本可。区分の台帳は refs/geforce6200/LICENSES.md:13。

|機能|0221 との結び付き・採否|
|---|---|
|422→RGB、最近傍・双線形|NVIDIA open-gpu-doc 9fdf5c4 classes/twod/cl0077.h:87–93,124–125 は422の2配列と ZOH/FOH の仕様例。NV44A は X/src/nv_accel_common.c:449–486 の NV_ARCH_40 → NV40_SIFM、通知/DMA/surface context→DITHER→SRCCOPY と sys/dev/video/geforce/accel.h（GF3_CLASS_SIFM） の class 0x3089 で照合。X/src/nv04_xv_blit.c:84–92,115–119,148–154 は422を FOH で発行。sys/dev/video/geforce/accel_scale.c（gf3_scale_emit） の同 class は filter=0 で最近傍、等倍は各軸の比1、FOH は filter bit を立てる。sys/dev/video/geforce/accel_surface.c（gf3_surface_check） の pitch は64B整列かつ65535以下、base 整列、422の面幅・src.x・src.w は偶数。この条件で物理能力を採用し、厳密 VIDEO_BLIT の実行は SW。|
|NV12→RGB、双線形・bicubic|X/src/nouveau_xv.c:2228–2230 の NV_ARCH_40 と X/src/nv40_xv_tex.c:211–242 の描画先→Y/UV テクスチャ→プログラム選択。同:193–202,220–242 は対応 RGB 宛先で各軸4096以下、UV は半幅・半高。bicubic は両軸とも出力が入力の2倍以上の時だけ選ぶ。これを満たす組の存在を hw に採用。OS32 はこの動画 shader を結線しておらず、係数と丸めの一致も未証明。実行は SW。|
|I420/YV12 の入力・UV 並べ替え|X/src/nouveau_xv.c:702–712,993–999,1301,1367 は CPU で NV12 に組み替える。独立した3 plane の直接 HW 入力の証拠は得られない。公開処理は両形式とも SW 直接読取り。|
|色補正|AGP 列は色補正✓。X/src/nouveau_xv.c:416–419 の属性初期値は NV44A の色補正回路の証明にならない。公開の補正は §2 の整数 RGB 行列を SW 提供。hw=0。|
|空間時間 deinterlace|AGP 列は SD✓、HD MPEG-2 空欄。NV12 の1フレーム参照はフィールド履歴を扱わない。0221 のフィールド順・履歴・方法の証拠まで SD/HD とも保留。普通の垂直拡縮をこの能力に数えない。|
|inverse telecine|AGP 列は SD/HD とも空欄。0221 の cadence 検出・時刻の出力契約を確認できず保留。|
|noise reduction、edge enhancement|AGP 列は SD の両項目とも✓。前者は履歴・強度、後者は輪郭係数の0221資料がない。各々保留。bicubic の負の係数を輪郭補正として報告しない。|
|TV 出力・保持型 overlay、圧縮復号|AGP 列は TV 出力✓、SD/HD の MPEG-2 復号・高品質拡縮✓。実ボードの物理出力は head/connector の検出（詳細2・5）。N/src/nv_video.c:295–306 は同ドライバで022xを専用 overlay に選ばない。頭書きなしのため読むだけ（refs/geforce6200/LICENSES.md:17）。MPEG-2 の係数・予測は詳細6。製品表の codec 名から本票の動画 blit に復号能力を加えない。|

## 2　割当、実面照会、公開 payload

割当の単位は「一つの plane = 本人の通常 sid 一つ」。全機種で初版は S（SYSMEM）を既定とする。専有 DRAW は動画 blit の宛先だけに使う。C=ceil(W画素/2)、R=ceil(H行/2)。ゼロ寸法は INVAL。次表の行バイト数は padding を含まない。

|形式 F（動画名前空間、新設）|有効 plane のメモリ順|各 sid の形式・セル寸法・行バイト|
|---|---|---|
|1 YUY2、2 UYVY|0のみ。4B が Y0,U,Y1,V または U,Y0,V,Y1。奇数幅の最終 Y1 は格納するが採色から除く。|XRGB8888 C×H、4C。上位バイトを含む生の4Bを保存。|
|3 I420|0=Y、1=U、2=V|INDEX8 W×H,W。INDEX8 C×R,C が2枚。|
|4 YV12|0=Y、1=V、2=U|同寸法。並びを公開形式で選ぶ。|
|5 NV12|0=Y、1=U,V の繰返し|INDEX8 W×H,W。RGB565 C×R,2C。UV はこの順の2バイト。|

公開 create/free は USER 専用。create(a,ag,F,w,h,out) は元の W で F と 1≤w,h≤65535 を検査し、切上げと各行寸法を64 bit で算出してから u16/u8 に狭める。slot 357 の装置世代=ag と gfx2_adapter_info の ACTIVE を入口で1回確認後、S/STAGING で各 plane を create。成功した sid は desc より先にローカルへ記録し、desc で gen を取って Ref を作る。全 plane が揃ってから out を公開する。途中の create・desc の失敗では、今回取得した全 sid を逆順に次の free_ref に渡す。新規未発行 S は scan/fence を持たない。
既存 gfx2_surface_free(sid) は sys/hal/gfx/v2/surface.c（gfx2_surf_get・gfx2_surface_free） で sid 内の世代と本人を照合し ACTIVE を要求しないが、引数に期待する a/alloc_ag がなく、同じ本人の別装置の生存 Ref への差替えを拒めない（§5 の4a実割当）。
slot 363 gfx2_surface_free_ref(W a,W alloc_ag,W sid,W sg,W *gone) は K0a の版98で name/target とも gfx2_surface_free_ref、gone は out 4 B として生成し、4a まで NOSYS・出力不変。4a で固定 caller を取る実 target を C4 の free_ref に接続し、create 時の装置世代を面に記録する。rollback 用 sg は sid の世代部から取る。active や現在 ag を要求しない。
C4 は出力を先に検証。FREE／sid 消滅なら STALE,gone=1。生存 sid は sg・adapter・割当時 ag 不一致で STALE,gone=0、他 owner で BUSY、alias は INVAL、lock 中は BUSY。検証した面を通常 free と共通の C4 回収本体へ渡す（sys/hal/gfx/v2/surface.c（gfx2_surface_free・gfx2_surface_desc））。受理は0,gone=1、その他の拒否は gone=0。SDK は各呼出し前に gone=0 とし、生成時の a/ag で逆順に全 Ref を試み、gone のみ消し最初の負 rc を返す。公開 Allocation は本人性や所属の証明に使わない。

実面の各 plane は sid/gen と既存 desc から base・pitch・bytes を取得する。offset=0、pitch=desc.pitch、bytes=desc.bytes、セル寸法・形式は上表と完全一致、有効行末 (rows−1)×pitch+rowBytes ≤ bytes。pool=S と同期 CPU 転送可能な通常 V/G に限る。V/G は当該 plane の読出し／書込みが生バイト全幅で可能かを個別に判定。未結線は NOSUPPORT。scan alias、plane 同士または宛先との backing 重複は INVAL。全書込先（UPLOAD の各 plane、BLIT.dst）は全 head の scan_sid/pend_sid を backing の領域で照合し、重複は BUSY。通常 sid の flip も含む（sys/hal/gfx/v2/display.c（gfx2_flip）、sys/hal/gfx/v2/surface.c（gfx2_scan_ref_get・gfx2_scan_ref_swap））。DRAW は現 session/head/mode の有効 grant と bind を確認し、物理 front から独立した DRAW にだけ書く。各 sid の adapter・owner・gen・lock・状態を検査する。

以下は新設の GNU89/C と Rust repr(C) 共通レイアウト。命令の数値欄は native endian。SDK の create/free は Frame と生成時の a/ag をまとめた Allocation を使う。UPLOAD は全フレーム、BLIT は指定矩形に作用する。ユーザーの連続バッファは共有 base と異なる offset、独立バッファは異なる base と offset=0 を指定する。

```c
typedef struct { W sid, gen; } Ref;                    /* 8 B */
typedef struct { W fmt,w,h; Ref p[3]; } Frame;         /* 36 B */
typedef struct { W base,offset,pitch,bytes; } Input;   /* 16 B, base は VA */
typedef struct { GFX2_ExtHeader h; W check; Frame f; Input in[3]; } Upload;
typedef struct { GFX2_ExtHeader h; W check; Frame f; Ref dst;
                 GXRect src, target; W op, filter, correct;
                 I matrix[12]; } Blit;
```

共通 prefix の check@8,fmt@12,w@16,h@20,p@24。UPLOAD の in@48。BLIT の dst@48,src@56,target@72,op@88,filter@92,correct@96,matrix@100。命令長と予約段の受付は [境目の表 v4](GFX_LIB2_SHARED.md) の S-L-0、S-L-3、S-L-7。check=0 は同期実行、check=1 は実面照会。未知値・使わない plane の非ゼロ欄・correct=0 の非ゼロ行列は INVAL。

SDK の動画入口（新設、Ref/Frame/Input/Upload/Blit は公開ヘッダで GFX2_Video を接頭辞にする）。SDK 専用 BlitArgs は check,Frame f,src,target,op,filter,correct,matrix[12] を Blit と同じ型で持つ。
```c
typedef struct { W a,ag; Frame frame; } Allocation; /* SDK 所有情報、raw ABI 外 */
int gfx2_video_create(W a,W ag,W fmt,W w,W h,Allocation *out);
int gfx2_video_free(W a,W ag,Allocation *inout);
int gfx2_video_upload(GX *g,const Upload *cmd);
int gfx2_video_blit(GX *g,GXSurface *dst,const BlitArgs *args);
```
4e は検証済み GX・dst から a/ag と Blit.dst を組み立てる。WM の plane 割当・desc・逆順回収には段0 B の欄9〜11を使う。呼び手の照合は [境目の表 v4](GFX_LIB2_SHARED.md) の S-C-1、GX の同期は S-Q-1、S-Q-2、先行 fence は S-F-1〜S-F-4。payload と有効入力行は呼出しから復帰まで保持する。

操作 op（新設）は 1=UPLOAD、2=CONVERT（src と target 同寸、filter=0）、3=BLIT（filter=1 nearest,2 bilinear,3 bicubic）。UPLOAD は命令番号が op を決め filter=0。CONVERT の標本は物理源の (src.x+i,src.y+j)。BLIT の出力寸が等しい場合も指定した filter に従う。src は非空・全域内、target は非空で宛先との交差を取る。各幅高さ ≤65535、端点と積は拡張整数で計算。空交差は同期成功、dirty=0。

宛先は INDEX8、RGB565、XRGB8888、ARGB8888 または有効な専有 DRAW。K0 の現 session/head の論理表を取得し、詳細3の共有整数関数に RGB と有効 N 色を渡す。RGB 二乗距離の最小、同点は最小番号。専有は16色、INDEX8 表示は256色、TrueColor 時の通常 INDEX8 は既定論理256色。その他の正当な宛先形式は NOSUPPORT。correct=1 はRGB各成分に対する3×4行列。各行の先頭3項は Q8.8 [-1024,1024]、末項は同じ Q8 のバイアス [-65280,65280]。補間後のRGBに各行を適用し floor((和+128)/256) を0..255へ飽和して一度量子化。A=255。単位行列の対角は256。行列外れは INVAL。

### 能力照会と装置側の根拠

基本・細分の登録と集計は [境目の表 v4](GFX_LIB2_SHARED.md) の S-R-1、S-R-2。隣接する overlay・MPEG の登録は S-R-3、S-R-4。§1 の装置資料から物理能力を採る組を次表に示す。
|初版の完了時点|hw, now_hw, now_sw, exact（順に各0/1）|
|---|---|
|全5形式、UPLOAD|0,0,1,1。全 plane の USER 入力→実面の同期転送。単独 DMA の能力を含めない。|
|0221、無補正422 CONVERT、422 BLIT nearest/bilinear|1,0,1,1。無拡縮の422→RGBは同じ SIFM。bicubic は0,0,1,1。|
|0221、無補正NV12 CONVERT、NV12 BLIT bilinear/bicubic|1,0,1,1。CONVERT は等倍の色変換。独立した nearest の証拠を採らず0,0,1,1。|
|他の有効組、補正あり、他装置の本票操作|0,0,1,1。Trident の持続表示は詳細5。保留項目は有効組を割り当てない。|

GF/gf_v2_ops.c に gf_video_hw_ops を定義し、GF 部品が既存の GfxBackend（sys/include/gfx_hal.h）の末尾の video_hw・video_pci_id の欄で渡す。動画表 gfx2_video_hw_ops は query の関数ポインタだけを持ち、版・size の欄を置かない。loader と HAL は表の版・size・全域・callback の text 番地を確かめない。部品の読み込み時の module ABI の世代の照合（sys/kern/module/module_image.c の module_image_header、module_abi_gen と ops_version）で足りる。装置 ID の出所は GF/geforce_platform.c の resources->identity.device（0221 は 0x022110de）。欄と照会元、世代の入力（contracts）は [境目の表 v4](GFX_LIB2_SHARED.md) の S-R-5。部品の解除では adapter の登録が消え、照会は S-R-1 の未登録の拒否になる。動画照会だけを閉じる状態は持たない。

### 発行順と整数処理

1. K0 から [境目の表 v4](GFX_LIB2_SHARED.md) の S-I-5 の形で命令を受け、video_request の caller、a/ag、code、対応する union のメンバーを planner と実行で使う。入口の状態判定は S-R-1、caller は S-C-1。
2. planner は全 Ref・矩形・補正・Input を先に検査する。各行の rowBytes≤pitch、offset+(rows−1)×pitch+rowBytes≤bytes、base+offset と最終バイト≤UINT32_MAX を64 bitで計算。有効行だけを caller_range の read 方向で1回 probe する。check=1 の画素コピー・確保・wait・dirty は0。
3. 経路なし（how=NOSUPPORT）の実行は待たずに NOSYS を返す。画素取得・CPU begin・転送は0。SW UPLOAD は入力の snapshot を取らない。入力の範囲が、宛先の plane と同じ backing を持つ面（alias を含む）の lock の map と重なる時は、転送の前に INVAL（入力を直に読むので、書きながら読む事になるため）。呼出しの間アプリは走らないので、probe 済みの有効行を待ちの後に USER から直に読む。一時ページを確保しないので NOSPC の出口は無い。
4. CPU アクセスは既存の gfx2_cpu_begin（sys/hal/gfx/v2/fence.c）を plane 順に呼ぶ。書込みは面の last_write と last_read、読取りは last_write を待つ（[境目の表 v4](GFX_LIB2_SHARED.md) の S-I-2）。begin の負 rc はそのまま返し、書込みは0（S-I-3）。UPLOAD は全 plane の begin が成功してから plane 順に有効行だけを書き、plane ごとに gfx2_cpu_end で書込みの完了を通知する。CPU の同期コピーは probe の後は途中で失敗しない。部分書込みの出口と、面を LOST にする経路は持たない。
5. BLIT は source の読取りと宛先の書込みの begin、作業帯を先に揃える。HAL の video_blit が clip 内の各帯を標本化・量子化し同期書込みする。成功した DRAW 帯だけその場で詳細1/2の dirty に加える。rows の負 rc は IO として返し、後続の帯を書かない。装置の故障なら adapter は既存の gfx2_adapter_lost（sys/hal/gfx/v2/fence.c）で LOST になり、以後の present・再送は adapter の状態で IO か STALE になる。動画の側に DRAW ごとの隔離の状態を持たない。通常面への CPU 書込みは途中で失敗しない。成功後の物理表示は明示の present で行う。

各 tap は src 内の最近の端へ clamp してから絶対座標 (x,y) で採る。422 は floor(x/2)、420 は floor(x/2),floor(y/2) に属するクロマを使用。奇数原点の crop でも元フレームの位相を保つ。各 tap で §1 の gfx2_yuv_argb と同じ C=Y−16,D=U−128,E=V−128、R/G/B の分子 298C+409E,298C−100D−208E,298C+516D を用い、floor((分子+128)/256) を飽和。RGB にしてから各成分を補間する。

各軸 i は clip **前**の target 原点から数える。n は src 長、m は target 長。nearest は floor((2i+1)n/(2m))。双線形は q=clamp(floor((2i+1)n×32768/m)−32768,0,(n−1)×65536)、k=floor(q/65536)、t=floor((q mod 65536)/256)。横→縦の順に floor((a(256−t)+bt+128)/256)。積は64bit。
bicubic は同じ k,t、端反復の Catmull–Rom 4 tap (k−1,k,k+1,k+2)。Q=256 とし重みの共通分母 L=2Q³、分子は以下。各軸の加重和を floor((sum+L/2)/L) として横→縦に丸め、横の負値と255超を保持し縦の後で飽和。符号付き64 bit、負値の floor を C のゼロ方向除算で代用しない。

```
w[-1] = -t*Q² + 2*t²*Q - t³
w[ 0] = 2*Q³ - 5*t²*Q + 3*t³
w[ 1] =  t*Q² + 4*t²*Q - 3*t³
w[ 2] = -t²*Q + t³
```

部品境界（新設。cmd は固定コピーの code に従い対応する union メンバーだけを使う）。
```c
union video_cmd { Upload upload; Blit blit; };
enum video_path { VIDEO_NONE, VIDEO_KVA, VIDEO_AS_MAP, VIDEO_DRAW_ROWS };
struct video_request { struct caller_access caller; W a,ag,code; union video_cmd cmd; };
struct video_view { struct gfx2_surf *s; W row_bytes,rows,pitch; enum video_path path; };
struct video_plan { struct video_view plane[3],dst; W n,how; GXRect clip; struct native_screen *screen; };
int video_plan(const struct video_request *req,struct video_plan *out);
int video_plan_input(W a,W ag,const struct caller_access *caller,const Frame *f,struct video_plan *out);
int video_bytes(const struct caller_access *caller,const struct video_view *v,W write,W row,W off,u8 *buf,W len);
int video_upload(const struct video_request *req,struct video_plan *p);
int video_blit(const struct video_request *req,struct video_plan *p);
struct video_read_view { W fmt,w,h,n; struct video_view live[3]; const u8 *snapshot[3]; W pitch[3]; W alloc_owner,pfn,npages; };
int video_snapshot(W a,W ag,const struct caller_access *caller,const Frame *f,W layer_owner,struct video_read_view *out);
int video_drop_snapshot(struct video_read_view *v);
int video_sample_row(const struct caller_access *caller,const struct video_read_view *src,
                     const Blit *b,I x,I y,W count,W *argb);
```
4b の最初の fixture で V/video.h の内部型を固定する。video_hold・video_own_holds と、面ごとの R/W の保持の表は置かない。口は同期で、戻った時に終わっている。呼出しをまたいで残るのは面の fence（last_write・last_read）と scan 参照だけ。Frame の解決は video_plan_input の1口で、全 plane の形・世代・本人・lock を入口で1回検査する（S-I-1）。
planner は形・caller・既知故障の拒否を負 rc で返し、有効な形なら rc=0 と out.how=NOSUPPORT/SW/HW。UPLOAD は宛先 plane 配列のみ、BLIT は全 source、dst、target と面の交差を返す。各通常 plane は linear とセル全幅の同期可視性を検査する。S は kva、V は有効な CPU 可視 kva を VIDEO_KVA とする。kva の無い本人 G は、既存の gfx2_cpu_visible（sys/hal/gfx/v2/lock.c）が真（本人の map があり、現 CR3 がその AS）の時だけ VIDEO_AS_MAP とする。GFX2_SF_KEEP の面は除く。未結線・不可視は VIDEO_NONE。照会で map を作らない。video_bytes は VIDEO_KVA なら kva、VIDEO_AS_MAP なら面の map_va に行の offset を足した番地と同期コピーする。map は kernel 自身が gfx2_map で作った物なので、PTE・PA・cache 属性の突き合わせと、そのための paging の照会口は足さない。offset+len≤面 bytes は planner の行末の検査で済んでいる。caller の判定は [境目の表 v4](GFX_LIB2_SHARED.md) の S-C-1。
DRAW は bind 済み head/mode と transfer_fmt、native_ops.rows が揃う時だけ VIDEO_DRAW_ROWS。native_screen.ctx と帯の矩形・転送形式の行バイトを rows に渡す。専有は1画素1番号。通常面には rows を呼ばない。422の4Bと NV12 の2Bは packed 色関数を通さず保存する。 DRAW の begin は先行依存の待ちだけで、grant は planner が入口で確かめた物を使う。DRAW に end の処理は無い。sys/hal/gfx/v2/fence.c（gfx2_cpu_end） の gfx2_cpu_end は通常面だけに使う。DRAW の dirty は rows 成功直後の交差通知1回、DIRECT flush・SHADOW の追加 dirty は0。
### 4b の保持・snapshot と利用側の結線

V/video.h の Frame の解決は [境目の表 v4](GFX_LIB2_SHARED.md) の S-I-1、待ちは S-I-2、待ちの故障は S-I-3、snapshot/drop は S-I-4、owner の終了は S-I-7。詳細5の実呼出しはこのヘッダを include する。詳細6のソフト復元は SDK の中で本人の lock を使うので、このヘッダを使わない。同期 BLIT は live[] を video_bytes で読み、layer の video_sample_row は詰めた snapshot 行から同じ位置を採る。

V/video_snapshot.c の video_snapshot は video_plan_input で Frame を解決し、各 plane に gfx2_cpu_begin の読取りで先行の書込みを待つ。次に pgalloc_alloc_n_owner で layer_owner の連続ページを取る。ページ不足は NOSPC で、out は不変。有効行を詰めて写し、view に alloc_owner・pfn・npages を記してから返す。video_drop_snapshot は pgalloc_free_n_owner で同じ範囲を1回返し、view を空にする。返却の負 rc は IO として返すだけで、pin・返却待ち・再試行・隔離の記録は持たない。snapshot の後は元の面に何も保持しない。元の面の UPLOAD と free はそのまま通り、表示は取得済みの画素のまま。同じ sid の再 SET は新たに取得した画素を使う。基点は sys/kern/mm/pgalloc_owner.inc の pgalloc_alloc_n_owner と pgalloc_free_n_owner。

|担当|接続と確認先|
|---|---|
|4b|V/video_snapshot.c は snapshot の確保と返却だけを持つ。UPLOAD・BLIT は呼出しの中で終わるので、owner の終了で4bが回収する物は無い。|
|5c|VIDEO_LAYER の照会の登録は [境目の表 v4](GFX_LIB2_SHARED.md) の S-R-3。layer が確保する snapshot の layer_owner は常駐の LEDGER_OWNER_GFX（sys/kern/mm/pgalloc.h）。SET・OFF・owner の終了で、表示を止めてから旧 snapshot を video_drop_snapshot で1回返す。owner の終了は gfx2_owner_release（sys/hal/gfx/v2/owner_release.c）が layer の停止口を直に呼ぶ（S-I-7）。走査対象と停止順は S-O-1。|
|6e|MPEG のソフト復元は SDK の中で動き、kernel に登録・保持・停止口を持たない（[境目の表 v4](GFX_LIB2_SHARED.md) の S-R-4）。装置経路を出す段で、照会の装置側実体に MPEG code を加える。|
## 3　部品の大きさ

共通 HAL はコード約4–6 KiB、SDK 約1 KiB、GF の照会定数は0.2 KiB以内を見込む。面の常設量は Σ(desc.pitch×rows)。UPLOAD は一時領域を取らない。layer の snapshot は Σ(rowBytes×rows)（640×400 NV12 は384,000 B、4 KiB ページ94枚。192 KiB kernel heap の外）。BLIT は例として64画素帯のARGB 256 B と出力最大256 B、行列・plane view は呼出しローカル。全画面 RGB 複製・永続診断表は不要。PC-98 の vmkernel.lz4 508 KiB、起動 FD 空き64 KiB、kdebug.bin の image/mem 各256 KiBはビルドの既存上限で確認。共通コードを含む MINIMAL と PowerMac のリンクも確認する。数値は設計見積もり。

## 4　ファイルごとの変更と段

各新設 .c を作る段で build/sources/ownership.mk の所有・両像の compile set を確認し登録。共通 V は build/sources/common.mk（C_COMMON_EXEC） の wildcard に入る。SDK は PC-98 の build/libs.mk・build/programs.mk に静的/shlib、PowerMac の userland ビルド一覧に静的入口、Rust はモジュール一覧を同じ段で登録する。段0の拡張 dispatcher に薄い分岐を足す。 K0 が slot 357/359/360/361/362/363 と両 ABI の生成口を担当。4a が PPC 用 gfx2 SDK archive の構築・消費側リンク依存を build/ppc-user.mk（PPC_USER_LIBS・PPC_USER_APPS） に加え、4e が共通 gfxdiag のソース・像登録と archive のリンク順（利用側 object の後）を担当する。詳細8は GX/借用の文脈（共有 queue は詳細3が L0 で新設）と診断の主入口を供給する。

実装の最初の段は次節の「順序 + host の fixture の試験」とその変異だけ。製品の変更は4aから始める。最初の段は fixture 内の入力・観測・変異を用意し、各担当の実体が揃った段で同じ観測を実入口につなぐ。
|段（各半日〜1日）|変更（新設、概算行数。指定以外は基点を利用）|依存と並行|
|---|---|---|
|4a|sdk/include/os32/os32_gfx2_video.h 80、sdk/rust/os32api/src/gfx2_video.rs 70、V/video_layout.c 70（plane 計算）、userland/lib/gfx/v2/video_frame.c 70（割当と解放）、C4 の割当世代・free_ref  を K0a 生成済みの slot 363 に接続（版98を維持）、of_fb と共通通常 S の割当判定、両機種5形式の割当・ABI fixture|段0後。ABI/割当の受入を先に行う。|
|4b|V/video_plan.c、video_caps.c、video.h、video_snapshot.c。GF の照会実体は GF/gf_v2_ops.c、渡す欄は sys/include/gfx_hal.h の GfxBackend の末尾の video_hw・video_pci_id（[境目の表 v4](GFX_LIB2_SHARED.md) の S-R-5）、照会登録は S-R-2。動画表の型を宣言する V/video.h を tools/prototypes/geforce_imports.def の contracts と build/geforce-module.mk の GEFORCE_DEF_SOURCES に足す。|4a と詳細1/2の DRAW・scan 保護後。|
|4c|V/video_upload.c 約110（全 plane の同期転送）、段0 dispatcher の code 3 分岐約12行、caller の read-probe の fixture|4b後、4dの整数核と並行。|
|4d|V/video_sample.c 約145（整数採色・フィルタ）、V/video_blit.c 約95（書込み・dirty）、dispatcher の code 7 分岐約12行、帯通知と整数画素 fixture|4bと詳細3の宛先色・転送後。4cと結合して画素受入。|
|4e|userland/lib/gfx/v2/video_draw.c 約60（flush・同期口）、詳細8と共有する userland/diag/gfxdiag.c に同一入力の動画項目約45行、tests/support/fixtures/gfx2/gfx2_video_*.c と tests/registry.toml に全25組と共有 GX の結合試験・変異|4c/d、専有/packed DRAW 接続後。詳細5/6への引渡し。|

4a の割当・寸法変異、4b の planner・能力番号変異、4c の最終行 probe 変異、4d の採色・補間・dirty 変異、4e の全組・共有 queue 変異は各担当段で受入する。4a–4e は各段で tests/support/fixtures/gfx2/ の担当 fixture と tests/registry.toml の検査・変異を同時登録する。4b は4aと詳細1/2の DRAW・scan 保護を使用。4c は4b後、4d は詳細3の論理色表・量子化に依存。4e の SDK は詳細3の L0 queue と詳細8の handle 解決が両像でリンクできてから受入する。
## 5　順序 + host の fixture の試験

最初の段で下表の各変異が対応する観測を壊すことを確かめる。後続段では stub を担当の実体に替える。

|順序・期待の出所|host fixture の対照|変異|
|---|---|---|
|4の実呼出し（[境目の表 v4](GFX_LIB2_SHARED.md) の S-I-1、S-I-2）|V/video.h を使い、未完の先行書込みを持つ plane を読む。待ち完了時に元を17から93に変え、読んだ値は93。世代違いの Ref は STALE、別の持ち主と lock 中は BUSY、いずれも転送0。|begin を省いて読む、plane 0 の世代だけを見る。|
|待ちの故障（[境目の表 v4](GFX_LIB2_SHARED.md) の S-I-3）|UPLOAD と BLIT の先行 fence の待ちを故障させる。当回は IO、標本化・格納は0、宛先の画素は不変。|待ちの失敗の後も転送を続ける。|
|5c の実呼出し（[境目の表 v4](GFX_LIB2_SHARED.md) の S-I-4、S-I-7、S-O-1）|共通ヘッダで SET→owner の終了を通す。layer の停止口が1回呼ばれ、snapshot の pfn/n が1回返る。休止組を含む走査は詳細5の fixture で採点する。|owner の終了で停止口を呼ばない。|
|SET/OFF の確定→旧 snapshot の返却（[境目の表 v4](GFX_LIB2_SHARED.md) の S-I-4）|SET→再 SET と SET→OFF で、旧 snapshot の pfn/n の返却を各1回観測する。表示は新しい画素または OFF。|旧 snapshot を返さない、旧 snapshot を表示に残す。|
|359 の入力（[境目の表 v4](GFX_LIB2_SHARED.md) の S-I-5）|USER/WM で誤長は INVAL、末尾不足は INVAL で待ち・発行0、正常な非整列入力は成功。|末尾不足のまま発行する。|

### 各実装段の画素・資源・結合試験
|項目・順序|fixture の観測|変異|
|---|---|---|
|4a ABI 配置|i386/PPC の C/Rust で prefix・全 offset と [境目の表 v4](GFX_LIB2_SHARED.md) の S-L-3、S-L-7 の長さを照合。生成 slot の実 wrapper→target→C4 を呼び、gone の前後番兵と4B値を成功・拒否で照合。4B の最終1Bが書けない場合は target の回収0。|target を旧 free に替える、out を1Bに縮める、plane の offset をずらす。|
|4a 割当→desc|幅5×高3、全5形式で上表の sid 数・寸法・行末。第三面割当失敗で既割当を解放、out 不変。|420 の切上げを切捨て。|
|4a 両機種の実割当|各提供者の実 caps と surface_create を用い、全5形式が S で成功、of_fb の RGB scanout は拒否。幅65537、古い ag は create 0回。最終 desc 失敗は最後の sid まで逆順回収。切替後の free は本人の旧割当だけ解放。同じ本人の別 adapter の生存 Ref に差替え STALE、他 owner の生存 Ref に差替え BUSY。いずれも両面と拒否 Ref は存続。|先に u16 にキャスト、desc 成功後に sid を記録、adapter 照合と owner 照合を個別に外す。|
|owner→各 plane→実面 planner|最後の UV が別 owner/別世代/lock中/転送不能の順に BUSY/STALE/BUSY/NOSUPPORT。発行口との比較は4c/d。照会で alloc・wait・発行・dirty がゼロ。|plane 0 の判定を全 plane に流用。|
|4b scan|内部 fixture で通常 VRAM backing を pend_sid に注入し、次に現 scan_sid に着地させる。両状態で UPLOAD/BLIT の書込み planner は BUSY、front 不変。表示停止・復元は詳細5の結合試験。|alias bit だけで判定。|
|4b snapshot|未完の先行書込みを持つ面から snapshot を取る。待ち完了時に元を17から93に変え、snapshot は全行93。ページ不足は NOSPC、out の番兵不変。drop で同じ pfn/n を1回返す。snapshot の後に元の面へ UPLOAD し、次に free しても snapshot の画素は不変で、free は成功。|先行書込みを待たずに写す、drop で返さない。|
|4b 能力|25組と補正付き20組を [境目の表 v4](GFX_LIB2_SHARED.md) の S-R-2 に照合。実 GF 0221 の登録後、照会が gf_video_hw_ops の query を呼び §2 の hw 欄を返す。video_hw が NULL の部品は hw=0。|video_hw が NULL でも hw=1 を返す。|
|全範囲検査→待ち→転送|非連続 VA、異なる pitch/offset、最終行末がページ端。最後1B不足・VA wrap・短 pitch で全 sid と padding 不変。|最後の plane の範囲検査を省く。|
|4c 入力と経路|check=0/1 双方で短 pitch・最後1B不足・末尾ページ読取不可は INVAL、非整列の完全 payload は成功。S・可視 V と USER の実 gfx2_map で作った G（通常 lease 未登録）で実面照会 SW→UPLOAD→実 map 読戻し。4d は同じ G を source/dst として読書きする。map の無い G は実面照会 NOSUPPORT、実行 NOSYS、転送0。各経路で422上位バイトと UV の番兵を往復。|末尾行の probe を省く、4Bセルの上位を消す、map の無い G に書く。|
|422/420採色→等倍変換|Y=81,U=90,V=240 → RGB(255,0,0)。U/V交換、Y0/Y1差、奇数 crop・最終行・最終奇数列で個別 plane の番兵を比較。|YV12 を I420 と同じ順に読む。|
|CONVERT→各 BLIT→clip|中性クロマと Y=[16,235] を2→4。nearest=[0,0,255,255]、linear=[0,64,191,255]、cubic=[0,52,203,255]。縦1→多、2軸の非対称入力、左端を切った部分が全体の同位置と一致。|bicubic を linear に交換、または clip 後に座標を起算。|
|補間→色補正→量子化|R/B交換行列で既知の赤が青、負バイアス飽和、RGB565 の LE バイトと INDEX8 の同距離時最小番号、専有の番号≤15。|補正を量子化の後に移す。|
|先行 fence→書込み→失敗|最初の fence 失敗は IO、宛先保存、再送回数0。宛先 rows の負 rc は IO、再送回数0。|IO の後に全命令を SW 再送。|
|4d 帯ごとの確定|DRAW 第1帯成功後、第2帯の rows が負 rc なら dirty 通知は第1帯だけ、当回は IO、第3帯以降の rows は0。|rows 前に dirty、失敗の後も次の帯を書く。|
|両機種の同じ SDK→upload→blit→部分 present|host の物理 front を比較し、交差だけ更新、外の未確定画素を次回まで保持。ゲストは両像の gfxdiag で同じ frame・引数・論理出力と復帰を確認。|blit の末尾で全面 present。|
|4e 全25組と補正付き20組|各機種・各 F でまず UPLOAD の4欄→実面照会 SW→既知 YUV の実 UPLOAD→全 plane の生バイト確認。同じ面で CONVERT と BLIT 3種を各々無補正／補正の順に4欄→実面照会 SW→実行→独立計算の画素照合。0221 の hw=1 は無補正422の等倍・nearest・bilinear と NV12 の等倍・bilinear・bicubic のみ。of_fb は全 hw=0。両者の初版完成時 now_hw/now_sw/exact=0/1/1。不可視 pool は照会 NOSUPPORT、実行は待たずに NOSYS、転送0。旧世代 STALE。|now_sw を常時1、GF 以外にも hw を返す。|
|4e SDK 結合（[境目の表 v4](GFX_LIB2_SHARED.md) の S-C-1、S-Q-1、S-Q-2、S-F-1〜S-F-4）|USER/WM の実リンクで満杯 flush→空 queue→借用 GX の動画実行を通し、先行描画の後に動画の画素が載る事を照合する。check=1 は flush/wait 0。先行の同期が失敗した時は extended 0。WM は欄9〜11で S/V を準備・回収し、他 owner の生存 USER G を指定した照会・実行は BUSY。|借用ごとに queue を作る、失敗後に359を呼ぶ、他 owner 判定を経路判定の後へ移す。|

## 6　触る既存の検査と固定

|段|基点の登録と扱い|
|---|---|
|4a/b|gfx2_abi、gfx2_caps_size、gfx2_format_id、gfx2_alloc_rollback、gfx2_alias_owner、gfx2_surface_state。GFX2_Op=80、SurfaceDesc=32、fmt0拒否、単一面の rollback を保つ。新 payload の offset/size は別 fixture に置く。|
|4b|gfx2_owner_release（tests/registry.toml（gfx2_owner_release））、gfx2_register_twice、gfx2_module_abi、gfx2_module_text は既存の期待を保つ。新しい動画の表に版・size・text の検証を足さない。gfx2_gf_channel、gfx2_gf_range、gfx2_gf_readback、gfx2_how、gfx2_unsupported。既存 STRETCH の exact 除外を維持。GF の物理能力定数を理由に既存 command の期待を緩めない。|
|4b fence・回収|gfx2_fence_wrap、gfx2_fence_failure、gfx2_fence_order、gfx2_cpu_end の CPU begin で backend TIMEOUT の期待を IO に更新。gfx2_owner_release は、5c が layer の停止口を結ぶ段で単体リンクに stub を足す。gfx2_pin、gfx2_pin_limit、gfx2_pin_skip は触らない（snapshot は pin を使わない）。|
|4b GF の GfxBackend の初期化子|gfx2_gf_scan と kdebug_display（tests/registry.toml（gfx2_gf_scan・kdebug_display））。GF の共有宣言で gf_video_hw_ops の型を合わせ、module 本番と登録 fixture は GF/gf_v2_ops.c の実定義にリンク。単体 scan は tests/gfx/gfx2_gf_scan.py のリンクに同じ型の fixture 定義を tests/support/fixtures/gfx2/gfx2_gf_scan.c から供給する。kdebug_display は tests/gfx/kdebug_display.py（verify_probe_build） で GF 部品の backend の初期化子を製品・診断それぞれで確認し、共有宣言を両構成で読めるようにする。|
|4c/d|gfx2_batch_snapshot、gfx2_submit_scan、gfx2_backing_submit、gfx2_sync_lock、gfx2_sw_stretch、gfx2_format。tests/registry.toml（gfx2_format_id・gfx2_sw_stretch・gfx2_surface_state） の形式範囲、中心座標、状態遷移の変異点は既存のまま、新しい動画経路の変異は §5 に登録。|
|各段・4e|src_owner、build_sources、include_layers、link_layers、ppc_common_compile、touch した入力を組む登録検査、追加／変更した検査は --mutate。最終ソースで両機種の make all と像上限、PC-98 の静的/shlib と PowerMac の静的で同じ SDK 入口を確認。|
## 既存の直し (台帳の候補)

- 0件。sys/hal/gfx/v2/fence.c の gfx2_fence_wait_k は失敗区間の判定を先に行い、[境目の表 v4](GFX_LIB2_SHARED.md) の S-F-1・S-F-2 の順になっている（詳細3）。

## 段 0 への問い

0件。

## SHARED への問い

0件。

## 確定時の PM の反映 (sol の CHECK.r6 より)
- P2・§5（S-I-1）・fixture の行の追加・snapshot 完了→同じ sid の UPLOAD 成功→再 SET まで現表示は旧画素を維持、再 SET で新画素を確認する。snapshot の後の元の面の free は成功し、表示は取得済みの画素のまま。

**ユーザーの選択の反映 (2026-12-05)**　初期は動画のソフト本体を NOSYS スタブとする。以下の4a〜4eの実装・受入は先行する4面・packed・2Dの後。装置別の実体は module に置く。

## シングルタスクの棚卸し (2026-12-06)
ユーザー指示 (2026-12-06)「設計書のシングルタスクで過剰な部分を訂正」による。本文は書き換え済み。

| 節 | 削った物 | 代わりに足りる物 |
|---|---|---|
| §2 割当 | create の最後の ag の再照合、desc の寸法・形式の照合 | 入口の1回の確認。面は kernel が要求どおりに作る |
| §2 割当 | free_ref の「動画 hold 中は BUSY」 | lock 中の BUSY と scan 参照 |
| §2 能力照会 | 動画表 gfx2_video_hw_ops の版・size・全域・text 番地の検証、detach で動画照会だけを閉じる状態、旧 callback の呼出しを数える試験 | 部品の読み込み時の module ABI の世代の照合（V/video.h を GF の contracts に足す）。部品の解除で adapter の登録が消える |
| §2 発行順 3 | 経路なしの実行の前の待ち専用口（video_wait_ref、gfx2_fence_record） | 待たずに NOSYS。既知の故障は入口の adapter の状態で IO |
| §2 発行順 3 | UPLOAD の入力の snapshot（owner のページの確保・NOSPC・返却・返却失敗の台帳） | 呼出しの間アプリは走らないので、probe 済みの行を USER から直に読む |
| §2 発行順 4 | video_hold の R/W の access、hold 同士の BUSY、own_holds の除外、writer 待ち→再照合→reader 待ち→再照合、resolve の callback | 既存の gfx2_cpu_begin が面の last_write・last_read を待つ。口は同期で、戻った時に終わっている |
| §2 発行順 4・5 | 部分書込みで全構成面を LOST にする経路（video_frame_lost）、DRAW の隔離（video_isolate_draw）と present の拒否の状態、rows 前の準備失敗の枝 | CPU の同期コピーは途中で失敗しない。装置の故障は既存の gfx2_adapter_lost で adapter が LOST |
| §2 部品境界 | paging_gfx2_page、gfx2_map_bytes、本人 AS・CR3・PTE・PA・cache 属性の突き合わせ | 既存の gfx2_cpu_visible。map は kernel 自身が作った物 |
| §2 部品境界 | DRAW の begin の grant の再解決 | planner の入口の1回 |
| 4b の保持・snapshot | 寿命だけの hold（保持中の free は BUSY）、LOST の時に backing の重なる組を止める通知（stop_lost） | snapshot の後は元の面に依存しない。LOST の adapter の口は IO か STALE |
| 4b の保持・snapshot | snapshot の予約の記録・pin・pin 付き返却（pgalloc_release_snapshot）・返却待ち・再試行・隔離 | pgalloc_alloc_n_owner と pgalloc_free_n_owner を各1回 |
| 4b の保持・snapshot | consumer の登録の表（video_consumer_register・unregister、has_holds、同じ ops の再登録、別 ops は BUSY）、video_release_owner | owner の終了は gfx2_owner_release が layer の停止口を直に呼ぶ。MPEG は kernel に状態を持たない |
| §5 | hold の own・競合の行、writer 待ち中の LOST の解除順の行、休止組と登録解除の行、drop の失敗と再試行の行、先頭の再読0の行、保持組と台帳の行、loader の早期拒否の行、待ちの間に入力を書き換える行、PDE・PTE・cache 属性の行、Ref の失効の再解決の行 | 画素・返り値・返却の回数の行に置き換えた |
| §5 | 公開 wait の入口（S-F-1・S-F-4）と新故障の検出（S-F-2）の 2 行、4e の元登録の差替えの照合と wait・extended の回数の数え | 持ち主の詳細3 の gfx2_fault_refresh の 1 回。先行描画の後に画素が載る事 |
| §6 | 新しい表への module 版・text の検証の追従、pin 付き返却の照合 | 既存の検査の期待をそのまま保つ |

### 埋めた欠け
- §2 発行順 4: 待ちの口の持ち主が詳細6の宣言（S-I-2）にあり、詳細4の本文に手順が無かった → 既存の gfx2_cpu_begin と gfx2_cpu_end を plane 順に呼ぶと決めた。
- §2 発行順 5: rows の負 rc の後に DRAW を誰がどう戻すかが未決だった → 何も戻さない。当回は IO を返し、装置の故障は adapter の LOST に任せる。
- 4b の保持・snapshot: video_snapshot と video_drop_snapshot の宣言が境目の表にしか無く、確保と返却の手順の持ち主が無かった → 宣言を §2 の部品境界に置き、V/video_snapshot.c の手順を書いた。
- 4b の保持・snapshot: owner の終了を 4b と 5c のどちらが受けるかが登録の仕組み越しで曖昧だった → 5c が gfx2_owner_release に layer の停止口の呼出しを結ぶ。4b は受けない。
- §2 部品境界: kva の無い G の面を kernel がどう読書きするかが新設の口の検証に依っていた → 既存の gfx2_cpu_visible が真の時だけ map_va を使い、偽なら NOSUPPORT と決めた。

### 後で削る候補（実装済みのコードと試験）
コードと試験はこの棚卸しでは直していない。
- tests/registry.toml の gfx2_video_order と tests/support/fixtures/gfx2/gfx2_video_order.c: hold の R/W・own_holds・resolve・休止組・隔離・返却待ちの模擬と、その変異 22 件（gfx2_video_alias_by_sid・gfx2_video_free_always_busy など）。残せるのは gfx2_video_restore_old と snapshot の画素の観測。外す前に、今も有効な重なりの制約（scan alias・plane 同士・宛先との backing の重複の INVAL、lock 中の BUSY、入力と宛先の map の重なりの INVAL）の観測を、新しい判定（video_plan_input）の試験へ移す。
- tests/registry.toml の gfx2_upload_copy: 変異 gfx2_upload_header_reread・gfx2_upload_peer_recopies_header・gfx2_upload_tail_recopies_header と「先頭 1 回・残部取得 0」の期待。短い長さの 2 件は残す。
- tests/registry.toml の gfx2_mpeg_wait: resolver・stop_lost・逆順解除の結線を待つ期待 RED だけ。待ちが読取りだけである事を見る gfx2_mpeg_wait_read_only は残す。
