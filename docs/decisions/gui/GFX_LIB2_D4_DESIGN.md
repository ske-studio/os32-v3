# gfx-lib2 詳細4　動画面・拡縮　第6稿

> 出所: gfx-lib2 の d4/DESIGN.final.md（2026-12-05、fable reviewer 全体承認、P1 0件）。
> 状態: **現行 (2026-12-05)** — 確定 (fixture 先行) (2026-12-05、境目の表 SHARED v4 に合わせた r6、sol の確かめ CHECK.r6、PM が末尾の行を反映)。実装の最初の段は host の fixture と変異だけ。

基点 main 3e9748338。段0は [公開 ABI・内部の表・不変条件](GFX_LIB2_DESIGN.md)、境目は [境目の表 v4](GFX_LIB2_SHARED.md)（末尾「確定」の補いを含む）。

## r5→r6 の変更

- 4b の動画ヘッダ、consumer の担当、コピー、部品 ABI、照会番号、GX 同期を [境目の表 v4](GFX_LIB2_SHARED.md) の行参照にした。
- 4a の前に host fixture と変異だけの段を置き、旧失敗 fence と新故障が重なる呼出し、休止組、確定後の旧組返却を対照にした。
- 5c の snapshot 割当先と返却待ちの再試行口、4b に追従する既存検査を明記した。
- 現行 fence.c の公開 wait と refresh の欠けを台帳候補に分けた。

対象は PLAN_DETAILS の14・16。詳細3の転送・量子化と詳細1・2の DRAW/rows を使い、詳細5に標本化、詳細6に plane の読書き口を渡す。

> 完了の基準案　5入力の有効25組を能力照会→実面照会→実行で照合し、両機種で同じ既知フレームから同じ論理画素を得る。無効な最終 plane、入力の書換え、部分発行失敗、部分 present を独立した fixture で判別する。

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

公開 create/free は USER 専用。create(a,ag,F,w,h,out) は元の W で F と 1≤w,h≤65535 を検査し、切上げと各行寸法を64 bit で算出してから u16/u8 に狭める。slot 357 の装置世代=ag と gfx2_adapter_info の ACTIVE を確認後、S/STAGING で各 plane を create。成功した sid は desc より先にローカルへ記録し、desc の sid/gen・寸法・形式を照合する。最後に ag を照合してから out を公開する。途中の desc 失敗・世代切替でも、今回取得した全 sid を逆順に次の free_ref に渡す。新規未発行 S は scan/fence/保持を持たない。
既存 gfx2_surface_free(sid) は sys/hal/gfx/v2/surface.c（gfx2_surf_get・gfx2_surface_free） で sid 内の世代と本人を照合し ACTIVE を要求しないが、引数に期待する a/alloc_ag がなく、同じ本人の別装置の生存 Ref への差替えを拒めない（§5 の4a実割当）。
slot 363 gfx2_surface_free_ref(W a,W alloc_ag,W sid,W sg,W *gone) は K0a の版98で name/target とも gfx2_surface_free_ref、gone は out 4 B として生成し、4a まで NOSYS・出力不変。4a で固定 caller を取る実 target を C4 の free_ref に接続し、create 時の装置世代を面に記録する。rollback 用 sg は sid の世代部から取る。active や現在 ag を要求しない。
C4 は出力を先に検証。FREE／sid 消滅なら STALE,gone=1。生存 sid は sg・adapter・割当時 ag 不一致で STALE,gone=0、他 owner で BUSY、alias は INVAL、lock／動画 hold 中は BUSY。検証した面を通常 free と共通の C4 回収本体へ渡す（sys/hal/gfx/v2/surface.c（gfx2_surface_free・gfx2_surface_desc））。受理は0,gone=1、その他の拒否は gone=0。SDK は各呼出し前に gone=0 とし、生成時の a/ag で逆順に全 Ref を試み、gone のみ消し最初の負 rc を返す。公開 Allocation は本人性や所属の証明に使わない。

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
4e は検証済み GX・dst から a/ag と Blit.dst を組み立てる。WM の plane 割当・desc・逆順回収には段0 B の欄9〜11を使う。呼び手の照合は [境目の表 v4](GFX_LIB2_SHARED.md) の S-C-1、GX の同期・元登録の照合は S-Q-1、S-Q-2、先行 fence は S-F-1〜S-F-4。payload と有効入力行は呼出しから復帰まで保持する。

操作 op（新設）は 1=UPLOAD、2=CONVERT（src と target 同寸、filter=0）、3=BLIT（filter=1 nearest,2 bilinear,3 bicubic）。UPLOAD は命令番号が op を決め filter=0。CONVERT の標本は物理源の (src.x+i,src.y+j)。BLIT の出力寸が等しい場合も指定した filter に従う。src は非空・全域内、target は非空で宛先との交差を取る。各幅高さ ≤65535、端点と積は拡張整数で計算。空交差は同期成功、dirty=0。

宛先は INDEX8、RGB565、XRGB8888、ARGB8888 または有効な専有 DRAW。K0 の現 session/head の論理表を取得し、詳細3の共有整数関数に RGB と有効 N 色を渡す。RGB 二乗距離の最小、同点は最小番号。専有は16色、INDEX8 表示は256色、TrueColor 時の通常 INDEX8 は既定論理256色。その他の正当な宛先形式は NOSUPPORT。correct=1 はRGB各成分に対する3×4行列。各行の先頭3項は Q8.8 [-1024,1024]、末項は同じ Q8 のバイアス [-65280,65280]。補間後のRGBに各行を適用し floor((和+128)/256) を0..255へ飽和して一度量子化。A=255。単位行列の対角は256。行列外れは INVAL。

### 能力照会と装置側の根拠

基本・細分の登録と集計は [境目の表 v4](GFX_LIB2_SHARED.md) の S-R-1、S-R-2。隣接する overlay・MPEG の登録は S-R-3、S-R-4。§1 の装置資料から物理能力を採る組を次表に示す。
|初版の完了時点|hw, now_hw, now_sw, exact（順に各0/1）|
|---|---|
|全5形式、UPLOAD|0,0,1,1。全 plane の同期 USER snapshot→実面転送の一貫した操作。単独 DMA の能力を含めない。|
|0221、無補正422 CONVERT、422 BLIT nearest/bilinear|1,0,1,1。無拡縮の422→RGBは同じ SIFM。bicubic は0,0,1,1。|
|0221、無補正NV12 CONVERT、NV12 BLIT bilinear/bicubic|1,0,1,1。CONVERT は等倍の色変換。独立した nearest の証拠を採らず0,0,1,1。|
|他の有効組、補正あり、他装置の本票操作|0,0,1,1。Trident の持続表示は詳細5。保留項目は有効組を割り当てない。|

GF/gf_v2_ops.c に gf_video_hw_ops を定義し、GF 部品が候補を loader に渡す。装置 ID の出所は GF/geforce_platform.c の resources->identity.device（0221 は 0x022110de）。候補、照会元、検証・公開・detach の寿命は [境目の表 v4](GFX_LIB2_SHARED.md) の S-R-5。§5 では実 loader の早期拒否を通して旧 callback の呼出数を測る。

### 発行順と整数処理

1. K0 から [境目の表 v4](GFX_LIB2_SHARED.md) の S-I-5 で固定した命令を受け、video_request の caller、a/ag、code、対応する union のメンバーを planner と実行で使う。入口の状態判定は S-R-1、caller は S-C-1。
2. planner は全 Ref・矩形・補正・Input を先に検査する。各行の rowBytes≤pitch、offset+(rows−1)×pitch+rowBytes≤bytes、base+offset と最終バイト≤UINT32_MAX を64 bitで計算。有効行だけを caller_range の read 方向で probe する。check=1 の画素コピー・確保・wait・dirty は0。
3. 経路なしの実行には [境目の表 v4](GFX_LIB2_SHARED.md) の S-I-2 の待ち専用口を使う。先行成功時は NOSYS、画素取得・CPU begin・転送は0。SW UPLOAD は Σ(rowBytes×rows) を64 bitで求め、ページ数が int、アリーナ、連続 KVA に収まらなければ NOSPC。pgalloc_alloc_n_owner で caller.owner の連続ページを取り、最初の待ち・書込みより前に copy_caller_bytes で全有効行を確定する。
4. CPU アクセスと停止理由の判定は [境目の表 v4](GFX_LIB2_SHARED.md) の S-I-1〜S-I-3。UPLOAD は一時 hold のもとで plane 順に有効行だけを書き、途中の転送 IO は全構成面を LOST にする。全出口で取得済みアクセスと一時 hold を閉じ、確保した owner/pfn/n を一度返す。返却失敗は IO とし ledger の owner 回収に渡す。
5. BLIT は source の読取り・宛先の書込み準備と作業帯を先に揃える。HAL の video_blit が clip 内の各帯を標本化・量子化し同期書込みする。成功した DRAW 帯だけその場で詳細1/2の dirty に加える。rows を呼んだ帯の負 rc はすべて IO とし、DRAW 全体を確定不可として隔離し、成功帯を含め present/再送を拒否する。当該帯の rows 呼出し前に準備・標本化が失敗した場合は成功帯の dirty だけを残す。通常面は部分書込み後 IO なら宛先だけ LOST、全 source は保存。成功後の物理表示は明示の present で行う。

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
int paging_gfx2_page(const struct addrspace *as,u32 page_va,u32 *page_pa,u32 *effective,u32 *cache);
int video_bytes(const struct caller_access *caller,const struct video_view *v,W write,W row,W off,u8 *buf,W len);
int video_upload(const struct video_request *req,struct video_plan *p);
int video_blit(const struct video_request *req,struct video_plan *p);
void video_isolate_draw(const struct video_plan *p);
struct video_read_view { W fmt,w,h,n; struct video_view live[3]; const u8 *snapshot[3]; W pitch[3]; struct video_allocation *allocation; };
int video_sample_row(const struct caller_access *caller,const struct video_read_view *src,
                     const Blit *b,I x,I y,W count,W *argb);
void video_frame_lost(const struct video_hold *out); /* 全構成面を LOST、保持側に通知 */
void video_release_frame(struct video_hold *h);
```
4b の最初の fixture で V/video.h の内部型を固定する。video_hold は caller の owner・AS と世代、a/ag、取得数 n、最大3 plane の元 Ref・保持 backing・実 access（R/W、寿命保持だけなら0）を持つ。video_own_holds は取得済み hold を借りる const struct video_hold * の配列 items と有効件数 n を持つ。 署名・排他は S-I-1。
planner は形・caller・既知故障の拒否を負 rc で返し、有効な形なら rc=0 と out.how=NOSUPPORT/SW/HW。UPLOAD は宛先 plane 配列のみ、BLIT は全 source、dst、target と面の交差を返す。各通常 plane は linear とセル全幅の同期可視性を検査する。S は kva、V は有効な CPU 可視 kva、通常 V/G の既存 map は map_as=本人 AS・現 CR3・全行の方向別アクセス権を要求（sys/hal/gfx/v2/lock.c（gfx2_cpu_visible））。本人 G の kva は NULL。未結線・不可視は VIDEO_NONE。照会で map を作らない。video_bytes は KVA を直接同期コピー。VIDEO_AS_MAP は C7 新設 gfx2_map_bytes(caller,s,write,offset,buf,len) に限る。planner と転送で同じ map 検証を使う。本人の生存 AS/generation・現 CR3、s の owner・map_as、map_va と map_npages の専用窓内範囲、offset+len≤面 bytes を確認。各行末が実際の map_npages 内にあり、rollback で KEEP の面を除く。各対象ページは gfx2_surf_page の PA と現 PTE の PA が一致し PRESENT/USER（書込みは RW）、V の cache 属性も一致すること。検証済み map_va+offset から／へ同じ AS のまま無待機でコピーする。汎用 lease walk は Input にだけ使用。caller の判定は [境目の表 v4](GFX_LIB2_SHARED.md) の S-C-1。 paging_gfx2_page（4b、paging.h と sys/kern/mm/paging_addrspace.inc（as_va_to_pa_read） の walk を共用）はページ境界 VA を本人 as->pd_phys から辿り、私有 PT の leaf PA、(PDE & PTE) の PRESENT/USER/RW、leaf の PCD/PWT を返す。表不在・非 present・大ページなら失敗。gfx2_surf_page の pa/attr と照合し、不適合なら転送0。master の page_tables は本人 VA の照会に使わない（sys/kern/mm/paging_map.inc（paging_pte_flags・paging_pte_raw）、sys/kern/mm/paging_gfx2.inc（paging_gfx2_map））。
DRAW は bind 済み head/mode と transfer_fmt、native_ops.rows が揃う時だけ VIDEO_DRAW_ROWS。native_screen.ctx と帯の矩形・転送形式の行バイトを rows に渡す。専有は1画素1番号。通常面には rows を呼ばない。422の4Bと NV12 の2Bは packed 色関数を通さず保存する。 DRAW の begin は先行依存の待ちと grant の再解決、end は一時 view の解除のみ。sys/hal/gfx/v2/fence.c（gfx2_cpu_end） の gfx2_cpu_end は通常面だけに使う。DRAW の dirty は rows 成功直後の交差通知1回、DIRECT flush・SHADOW の追加 dirty は0。
### 4b の保持・snapshot と利用側の結線

V/video.h の resolver・hold と fence 判定・待ちの宣言は [境目の表 v4](GFX_LIB2_SHARED.md) の S-I-1、S-I-2。待ち中の停止と部分 IO は S-I-3、snapshot/drop は S-I-4、consumer は S-I-7。詳細5・6の実呼出しはこのヘッダを include する。同期 BLIT は live[] を video_bytes で読み、layer の video_sample_row は詰めた snapshot 行から同じ位置を採る。

V/video_hold.c は割当前に video_allocation（alloc_owner,pfn,npages,pinned,状態）を予約する。記録またはページ不足は NOSPC。ページ取得直後に範囲を記録し pgalloc_pin、成功後に有効行をコピーする。pin 失敗は IO。未公開の失敗でも同じ記録で返却する。pgalloc_release_snapshot は owner・全域・surface 排他・各ページの自己 pin 数を先に検査し、成功時だけ同じ IRQ 区間で unpin と返却を行う。失敗時は ledger と pin 数を保つ。基点は sys/kern/mm/pgalloc_owner.inc の pin と free。返却待ちへの移動に追加確保は要らない。

|担当|接続と確認先|
|---|---|
|4b|V/video_hold.c から [境目の表 v4](GFX_LIB2_SHARED.md) の S-I-7 の登録先へ通知。gfx2_owner_release の停止と AS 回収の境目は S-O-1〜S-O-3。割当 owner に該当する返却待ちを同じ pfn/n で再試行する。|
|5c|VIDEO_LAYER の登録・解除は [境目の表 v4](GFX_LIB2_SHARED.md) の S-R-3。layer が確保する snapshot の layer_owner は常駐の LEDGER_OWNER_GFX（sys/kern/mm/pgalloc.h）。SET が同 owner の次の snapshot を確保する前に、その owner の返却待ちだけを再試行する。走査対象と停止順は S-O-1、確定後の drop は S-I-4。|
|6e|VIDEO_MPEG の登録・解除は [境目の表 v4](GFX_LIB2_SHARED.md) の S-R-4。resolver と待ちは S-I-1〜S-I-3。照会の装置側実体に MPEG code を加える。|
## 3　部品の大きさ

共通 HAL はコード約4–6 KiB、SDK 約1 KiB、GF の照会定数は0.2 KiB以内を見込む。面の常設量は Σ(desc.pitch×rows)、UPLOAD 一時量は Σ(rowBytes×rows)（640×400 NV12 は384,000 B、4 KiB ページ94枚。192 KiB kernel heap の外）。BLIT は例として64画素帯のARGB 256 B と出力最大256 B、行列・plane view は呼出しローカル。全画面 RGB 複製・永続診断表は不要。PC-98 の vmkernel.lz4 508 KiB、起動 FD 空き64 KiB、kdebug.bin の image/mem 各256 KiBはビルドの既存上限で確認。共通コードを含む MINIMAL と PowerMac のリンクも確認する。数値は設計見積もり。

## 4　ファイルごとの変更と段

各新設 .c を作る段で build/sources/ownership.mk の所有・両像の compile set を確認し登録。共通 V は build/sources/common.mk（C_COMMON_EXEC） の wildcard に入る。SDK は PC-98 の build/libs.mk・build/programs.mk に静的/shlib、PowerMac の userland ビルド一覧に静的入口、Rust はモジュール一覧を同じ段で登録する。段0の拡張 dispatcher に薄い分岐を足す。 K0 が slot 357/359/360/361/362/363 と両 ABI の生成口を担当。4a が PPC 用 gfx2 SDK archive の構築・消費側リンク依存を build/ppc-user.mk（PPC_USER_LIBS・PPC_USER_APPS） に加え、4e が共通 gfxdiag のソース・像登録と archive のリンク順（利用側 object の後）を担当する。詳細8は GX/借用の文脈（共有 queue は詳細3が L0 で新設）と診断の主入口を供給する。

実装の最初の段は次節の「順序 + host の fixture の試験」とその変異だけ。製品の変更は4aから始める。最初の段は fixture 内の入力・観測・変異を用意し、各担当の実体が揃った段で同じ観測を実入口につなぐ。
|段（各半日〜1日）|変更（新設、概算行数。指定以外は基点を利用）|依存と並行|
|---|---|---|
|4a|sdk/include/os32/os32_gfx2_video.h 80、sdk/rust/os32api/src/gfx2_video.rs 70、V/video_layout.c 70（plane 計算）、userland/lib/gfx/v2/video_frame.c 70（割当と解放）、C4 の割当世代・free_ref  を K0a 生成済みの slot 363 に接続（版98を維持）、of_fb と共通通常 S の割当判定、両機種5形式の割当・ABI fixture|段0後。ABI/割当の受入を先に行う。|
|4b|V/video_plan.c、video_caps.c、video.h、video_hold.c、V/fence.c、owner_release.c、C7 の map 転送、本人 root の paging 照会、pgalloc の pin 付き返却。GF の照会実体と loader 接続は [境目の表 v4](GFX_LIB2_SHARED.md) の S-R-5、照会登録は S-R-2。|4a と詳細1/2の DRAW・scan 保護後。|
|4c|V/video_upload.c 約110（全 plane の snapshot と同期転送）、段0 dispatcher の code 3 分岐約12行、caller の read-probe、snapshot/部分故障 fixture|4b後、4dの整数核と並行。|
|4d|V/video_sample.c 約145（整数採色・フィルタ）、V/video_blit.c 約95（書込み・dirty）、dispatcher の code 7 分岐約12行、DRAW 隔離・帯通知と整数画素 fixture|4bと詳細3の宛先色・転送後。4cと結合して画素受入。|
|4e|userland/lib/gfx/v2/video_draw.c 約60（flush・同期口）、詳細8と共有する userland/diag/gfxdiag.c に同一入力の動画項目約45行、tests/support/fixtures/gfx2/gfx2_video_*.c と tests/registry.toml に全25組と共有 GX の結合試験・変異|4c/d、専有/packed DRAW 接続後。詳細5/6への引渡し。|

4a の割当・寸法変異、4b の planner・能力番号変異、4c の最終行 probe・snapshot 変異、4d の採色・補間・dirty 変異、4e の全組・共有 queue 変異は各担当段で受入する。4a–4e は各段で tests/support/fixtures/gfx2/ の担当 fixture と tests/registry.toml の検査・変異を同時登録する。4b は4aと詳細1/2の DRAW・scan 保護を使用。4c は4b後、4d は詳細3の論理色表・量子化に依存。4e の SDK は詳細3の L0 queue と詳細8の handle 解決が両像でリンクできてから受入する。
## 5　順序 + host の fixture の試験

最初の段で下表の各変異が対応する観測を壊すことを確かめる。後続段では stub を担当の実体に替える。

|順序・期待の出所|host fixture の対照|変異|
|---|---|---|
|公開 wait の入口（[境目の表 v4](GFX_LIB2_SHARED.md) の S-F-1、S-F-4）|回復済み adapter の旧失敗 f に、次の refresh で別故障を返す backend を重ねる。wait は STALE、refresh は0回。失敗区間外の新しい未完 f では同じ backend に到達し IO。|入口の記録判定と refresh の順を逆にする。|
|新故障の検出（[境目の表 v4](GFX_LIB2_SHARED.md) の S-F-2）|wait の初回 refresh、末尾 refresh、query の refresh に別々に rc=0 と新しい failed_upto を注入。待つ f が通知上限より後でも検出した回は IO。後日の query は保持値、区間内 f の公開 wait は STALE。非零 rc の故障も対照にする。|新しい failed 通知を rc=0 として返す。|
|4・6の実呼出し（[境目の表 v4](GFX_LIB2_SHARED.md) の S-I-1、S-I-2）|同じ V/video.h を使い、MPEG の未完 writer 付き plane で自身の hold だけなら W 成功、他の競合 hold が残れば BUSY。access=0 の plane も世代違いを検出。経路なし実行で writer/reader を待ち、面の fence 欄の前後値が一致。|own を無視、他の hold まで除外、待ち専用を CPU begin に替える。|
|writer 待ち中の LOST（[境目の表 v4](GFX_LIB2_SHARED.md) の S-I-3）|取得済み MPEG 組で writer wait を故障させる。停止理由を返し、reader fence 読出し・標本化・格納が各0、取得順の逆に hold を各1回解除。|reader 判定を停止理由より先にする。|
|5c の実呼出しと休止組（[境目の表 v4](GFX_LIB2_SHARED.md) の S-I-4、S-I-7、S-O-1、S-R-3）|共通ヘッダで登録→SET→親休止→復帰失敗→owner drain を通す。該当する休止組を停止開始時に復帰対象から外し、停止・drop・解除各1回、次の復帰からの参照0。現行・候補・隔離済みも同じ走査に置き、各組の処理と解除要求の戻りを記録する。|休止組を走査から外す、復帰対象を残す、残組ありで登録を解除する。|
|SET/OFF の確定→旧組返却（[境目の表 v4](GFX_LIB2_SHARED.md) の S-I-4）|SET と OFF の各々で同期確定後の旧 drop を失敗させる。IO でも新表示または OFF を維持し、旧 hold の解除1回、旧 snapshot の再参照0。次の同 owner の確保前に旧 pfn/n の返却を1回観測。|旧表示へ戻す、旧 hold を残す、確保前の再試行を省く。|
|359 の取得（[境目の表 v4](GFX_LIB2_SHARED.md) の S-I-5）|USER/WM で先頭と残部の取得回数を別計測。誤長で残部取得0、末尾不足で発行0、正常な非整列入力で先頭再読0。|残部取得を全長再コピーに替える。|

### 各実装段の画素・資源・結合試験
|項目・順序|fixture の観測|変異|
|---|---|---|
|4a ABI 配置|i386/PPC の C/Rust で prefix・全 offset と [境目の表 v4](GFX_LIB2_SHARED.md) の S-L-3、S-L-7 の長さを照合。生成 slot の実 wrapper→target→C4 を呼び、gone の前後番兵と4B値を成功・拒否で照合。4B の最終1Bが書けない場合は target の回収0。|target を旧 free に替える、out を1Bに縮める、plane の offset をずらす。|
|4a 割当→desc|幅5×高3、全5形式で上表の sid 数・寸法・行末。第三面割当失敗で既割当を解放、out 不変。|420 の切上げを切捨て。|
|4a 両機種の実割当|各提供者の実 caps と surface_create を用い、全5形式が S で成功、of_fb の RGB scanout は拒否。幅65537、古い ag は create 0回。最終 desc 失敗は最後の sid まで逆順回収。切替後の free は本人の旧割当だけ解放。同じ本人の別 adapter の生存 Ref に差替え STALE、他 owner の生存 Ref に差替え BUSY。いずれも両面と拒否 Ref は存続。|先に u16 にキャスト、desc 成功後に sid を記録、adapter 照合と owner 照合を個別に外す。|
|owner→各 plane→実面 planner|最後の UV が別 owner/別世代/lock中/転送不能の順に BUSY/STALE/BUSY/NOSUPPORT。発行口との比較は4c/d。照会で alloc・wait・発行・dirty がゼロ。|plane 0 の判定を全 plane に流用。|
|4b scan と保持|内部 fixture で通常 VRAM backing を pend_sid に注入し、次に現 scan_sid に着地させる。両状態で UPLOAD/BLIT の書込み planner は BUSY、front 不変。全3面 hold → free は BUSY・sid 存続 → 解除 → free・scan/fence 完了後に再利用。部分 IO は4c/d、表示停止・復元は詳細5の結合試験。|alias bit だけで判定、hold 数を回収条件から外す。|
|4b snapshot と停止|別 owner B の snapshot に最終 writer の全行を取得する。第2 plane のコピー失敗＋返却失敗なら IO、out の番兵不変、候補 hold は元の数。B/pfn/n の記録と pin が返却待ちに1件残り、A の回収では不変、B の回収では同じ範囲を1回だけ返す。通常 OFF は返却1回。|ローカル記録を捨てる、面 owner A に引き渡す、返却失敗時も pin を外す。|
|4b 保持組と台帳|同じ面 owner A の2 head（失敗側を先に走査）に別 backing と B 所有の別 snapshot を用意し、一方だけ復元/drain 失敗。A の終了で両組を訪問し、成功組だけ解除・返却、失敗組は隔離、IO。続いて B 終了も IO。通常 drain と直接 ledger_reclaim_owner(B)・retire 後も失敗組の PFN は割当済み・pin 保持、再割当0、両 AS の PD/PT 再利用0。LOST は backing が重なる組だけを停止する。|最初の失敗で走査中断、全組を隔離、失敗組の pin 解除、B の終了で隔離記録を見落とす。|
|4b 能力・loader|25組と補正付き20組を [境目の表 v4](GFX_LIB2_SHARED.md) の S-R-2 に照合。実 GF 0221 登録後 module_abort(h) から lifecycle.detach に入り、別々の初期状態で debug_probe_unregister 拒否と probe 成功後の registered 拒否を注入する。拒否直後・同じ公開元の再登録後ともに旧 callback 呼出0、新規検証済み登録からだけ新 callback を1回呼ぶ。候補・表・text の範囲違反を拒否。期待は [境目の表 v4](GFX_LIB2_SHARED.md) の S-R-5 の確定補い。|照会を閉じる位置を最初の拒否より後へ移す、adapter が旧表を使う。|
|全範囲検査→snapshot→待ち→転送|非連続 VA、異なる pitch/offset、最終行末がページ端。待ちで元 VA を書き換えても全 plane が旧バイト。最後1B不足・VA wrap・短 pitch で全 sid と padding 不変。|待ちの後に UV の VA を再読。|
|4c 入力と資源|check=0/1 双方で短 pitch・最後1B不足・末尾ページ読取不可は INVAL、非整列の完全 payload は成功。640×400 NV12 は94ページで成功、確保 NOSPC は待ち・転送0。全出口で取得ページ数と返却数を照合。S・可視 V と USER の実 gfx2_map で作った G（通常 lease 未登録）で実面照会 SW→UPLOAD→実 map 読戻し。4d は同じ G を source/dst として読書きし、別 AS・権限不足は転送0。本人 leaf が RW でも PDE の RW を落とした書込みは転送0。leaf の PA または V の PCD/PWT だけを変えた場合も転送0。各経路で422上位バイトと UV の番兵を往復。|末尾行の probe を省く、4Bセルの上位を消す、本人 root を master に置換、PDE の RW を無視。|
|422/420採色→等倍変換|Y=81,U=90,V=240 → RGB(255,0,0)。U/V交換、Y0/Y1差、奇数 crop・最終行・最終奇数列で個別 plane の番兵を比較。|YV12 を I420 と同じ順に読む。|
|CONVERT→各 BLIT→clip|中性クロマと Y=[16,235] を2→4。nearest=[0,0,255,255]、linear=[0,64,191,255]、cubic=[0,52,203,255]。縦1→多、2軸の非対称入力、左端を切った部分が全体の同位置と一致。|bicubic を linear に交換、または clip 後に座標を起算。|
|補間→色補正→量子化|R/B交換行列で既知の赤が青、負バイアス飽和、RGB565 の LE バイトと INDEX8 の同距離時最小番号、専有の番号≤15。|補正を量子化の後に移す。|
|先行 fence→書込み→失敗|最初の fence 失敗は宛先保存。第2 plane 転送後の IO は全構成面利用不可、再送回数0。宛先 rows の完了不明は DRAW を隔離、present 拒否。|IO の後に全命令を SW 再送。|
|4c/d 待ちと部分確定|W の第1待ち中に旧 Ref が失効したら第2待ち・新面の fence 更新・転送0。DRAW 第1帯成功後、第2帯の rows 前失敗なら第1帯だけ dirty・確定可。同じ帯で rows が負 rc なら dirty 通知は第1帯だけ、present は IO、front 全体不変。通常 dst なら LOST、source 保存。|再解決を省く、rows 前に dirty。|
|両機種の同じ SDK→upload→blit→部分 present|host の物理 front を比較し、交差だけ更新、外の未確定画素を次回まで保持。ゲストは両像の gfxdiag で同じ frame・引数・論理出力と復帰を確認。|blit の末尾で全面 present。|
|4e 全25組と補正付き20組|各機種・各 F でまず UPLOAD の4欄→実面照会 SW→既知 YUV の実 UPLOAD→全 plane の生バイト確認。同じ面で CONVERT と BLIT 3種を各々無補正／補正の順に4欄→実面照会 SW→実行→独立計算の画素照合。0221 の hw=1 は無補正422の等倍・nearest・bilinear と NV12 の等倍・bilinear・bicubic のみ。of_fb は全 hw=0。両者の初版完成時 now_hw/now_sw/exact=0/1/1。不可視 pool と snapshot 不足を重ね、照会 NOSUPPORT、実行は先行成功で NOSYS、先行故障で IO、いずれも確保・転送0。旧世代 STALE。|now_sw を常時1、GF 以外にも hw を返す、経路判定前に snapshot を確保。|
|4e SDK 結合（[境目の表 v4](GFX_LIB2_SHARED.md) の S-C-1、S-Q-1、S-Q-2、S-F-1〜S-F-4）|USER/WM の実リンクで満杯 flush→空 queue→借用 GX の動画実行を通し、元表への wait と extended の回数を測る。check=1 は flush/wait 0。元登録の故障と別登録への差替えで extended 0。WM は欄9〜11で S/V を準備・回収し、他 owner の生存 USER G を指定した照会・実行は BUSY。|借用ごとに queue を作る、失敗後に359を呼ぶ、差替え前後で同じ ag を公開、他 owner 判定を経路判定の後へ移す。|

## 6　触る既存の検査と固定

|段|基点の登録と扱い|
|---|---|
|4a/b|gfx2_abi、gfx2_caps_size、gfx2_format_id、gfx2_alloc_rollback、gfx2_alias_owner、gfx2_surface_state。GFX2_Op=80、SurfaceDesc=32、fmt0拒否、単一面の rollback を保つ。新 payload の offset/size は別 fixture に置く。|
|4b|gfx2_owner_release（tests/registry.toml（gfx2_owner_release）、停止失敗と既存隔離を接続）、gfx2_register_twice、gfx2_module_abi、gfx2_module_text（登録冪等・module 版と text 検証を新しい表にも照合）。gfx2_gf_channel、gfx2_gf_range、gfx2_gf_readback、gfx2_how、gfx2_unsupported。既存 STRETCH の exact 除外を維持。GF の物理能力定数を理由に既存 command の期待を緩めない。|
|4b fence・回収|gfx2_fence_wrap、gfx2_fence_failure、gfx2_fence_order、gfx2_cpu_end の CPU begin で backend TIMEOUT の期待を IO に更新。gfx2_owner_release 単体リンクに停止口 stub、結合では video_hold.c の実定義を使う。gfx2_pin、gfx2_pin_limit で pin 付き返却を照合し、free の検査を共用する gfx2_pin_skip の変異点を追従させる。|
|4b GF 候補の初期化子|gfx2_gf_scan と kdebug_display（tests/registry.toml（gfx2_gf_scan・kdebug_display））。GF の共有宣言で gf_video_hw_ops の型を合わせ、module 本番と登録 fixture は GF/gf_v2_ops.c の実定義にリンク。単体 scan は tests/gfx/gfx2_gf_scan.py のリンクに同じ型の fixture 定義を tests/support/fixtures/gfx2/gfx2_gf_scan.c から供給する。kdebug_display は tests/gfx/kdebug_display.py（verify_probe_build） で GF 部品の候補と既存 backend の初期化子を製品・診断それぞれで確認し、共有宣言を両構成で読めるようにする。|
|4c/d|gfx2_batch_snapshot、gfx2_submit_scan、gfx2_backing_submit、gfx2_sync_lock、gfx2_sw_stretch、gfx2_format。tests/registry.toml（gfx2_format_id・gfx2_sw_stretch・gfx2_surface_state） の形式範囲、中心座標、状態遷移の変異点は既存のまま、新しい動画経路の変異は §5 に登録。|
|各段・4e|src_owner、build_sources、include_layers、link_layers、ppc_common_compile、touch した入力を組む登録検査、追加／変更した検査は --mutate。最終ソースで両機種の make all と像上限、PC-98 の静的/shlib と PowerMac の静的で同じ SDK 入口を確認。|
## 既存の直し (台帳の候補)

- V/fence.c の gfx2_fence_wait_k は回復後の旧失敗 f でも先に refresh する。[境目の表 v4](GFX_LIB2_SHARED.md) の S-F-1 の入口順に直す。
- V/fence.c の refresh は新 failed_upto の通知で LOST にして成功を返し、backend の負 rc も素通しする。[境目の表 v4](GFX_LIB2_SHARED.md) の S-F-2 に揃え、wait の初回・末尾と query で照合する。

## 段 0 への問い

0件。

## SHARED への問い

0件。

## 確定時の PM の反映 (sol の CHECK.r6 より)
- P2・§5（S-I-1）・fixture の行の追加・snapshot 完了→同じ sid の UPLOAD(W) 成功→再 SET まで現表示は旧画素を維持、再 SET で新画素を確認し、寿命保持中の free は BUSY。R を残す変異で UPLOAD が BUSY になることを確認する。

**ユーザーの選択の反映 (2026-12-05)**　初期は動画のソフト本体を NOSYS スタブとする。以下の4a〜4eの実装・受入は先行する4面・packed・2Dの後。装置別の実体は module に置く。
