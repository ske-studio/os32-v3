# 詳細6 r6　MPEG-2 のブロック復元

> 出所: gfx-lib2 の d6/DESIGN.final.md（2026-12-05、fable reviewer 全体承認、P1 0件）。
> 状態: **現行 (2026-12-11)** — 2026-12-05 の版が確定 (fixture 先行) (境目の表 SHARED v4 に合わせた r6、sol の確かめ CHECK.r6、PM が末尾の行を反映)。 2026-12-06 にユーザー指示でシングルタスクの棚卸しをして本文を書き換えた（末尾の節）。2026-12-11 に、K1c・K1a・K1b・L0・詳細3 の段 A と B-1 が入った後の main（5868cf5cd）に合わせて埋め直した（§2 の「形の検査」「使う plane」、§4 の枝番、末尾の「今の main への埋め直し」）。承認と確定は 2026-12-05 の版に対する物。2026-12-06 の版は sol のレビュー r1〜r4（要修正）の直しと同じ日のユーザー決定 3 件を反映した物。2026-12-11 の埋め直しは確定 (2026-12-11、sol 照合 3 回)。

基点は main 5868cf5cd（2026-12-11 に埋め直した。初めの版の基点は 3e9748338）。

## r5→r6 の変更

- P1-1・2　先行描画は [境目の表 v4](GFX_LIB2_SHARED.md) の S-Q-1・S-Q-2。満杯 flush と部分 INVAL の後の空 queue を §4 の fixture で区別する。
- P1-3・4　待ちと待ちの故障は [境目の表 v4](GFX_LIB2_SHARED.md) の S-I-2・S-I-3。ソフト復元は本人の lock の待ちを使う。
- P1-5・6　製品包装は [境目の表 v4](GFX_LIB2_SHARED.md) の S-P-1・S-P-2。既存の包装ツールの欠けを台帳候補にまとめた。
- P2　K0a は独立探針、6f は製品の子の先行描画から復元・読戻しまでを採点する。
- payload の取得、登録段、部品の寿命は [境目の表 v4](GFX_LIB2_SHARED.md) の該当行を引く。

完了条件は、詳細4で作った 4:2:0 面に対し、両機種の SDK 入口から既知の係数・参照画素を与え、§5 の全ベクトルの復元バイト、能力と失敗時の面状態が一致すること。命令単位は一成分の 8×8。マクロブロックの構文解析、逆走査、参照ピクチャの管理、DC 予測と動きベクトルの復号は呼び手が担当する。表示は詳細4・5に渡す。

## 1　実物の確認

|所在・版|確認した境目|
|---|---|
|sdk/include/os32/os32_gfx2.h（GFX2_Op・GFX2_SurfaceDesc・gfx2_check_op・gfx2_submit・gfx2_present）、sys/hal/gfx/v2/surface.c（gfx2_surf_get・gfx2_surface_create・gfx2_surface_desc）|既存の GFX2_Op は80B、GFX2_SurfaceDesc は単一面。詳細4 §10・§2 の Frame（36B）・Ref（8B）と面割当、段0 A 節 の slot 359/360 と番号6を用いる。以下の型・入口・能力細分は新設。|
|sys/hal/gfx/v2/surface.c（gfx2_surf_get）、sys/hal/gfx/v2/submit.c（surface）、sys/hal/gfx/v2/fence.c（gfx2_cpu_begin・gfx2_cpu_end）|既存 lookup の他 owner は INVAL。ソフト復元は desc と lock の rc をそのまま返す。cpu_begin は面の fence を待ち、cpu_end は書込完了を通知する。|
|sys/dev/pci/pci_decode.h（PCI_DEVICE_NV44A）、sys/dev/video/geforce/gf_v2_ops.c（check）（check）,190–251,282–291（emit）|NV44A の device は 0221。現 emit は2D転送・描画、kick/fence があっても MPEG の command/data を作る入口は無い。|
|sys/platform/pc98/gfx_selector.c（g_backend_list）、sys/dev/video/of_fb/backend_of_fb.c（saved・of_fb_bind）|PC-98 の選択装置と PowerMac の scanout は異なる。動画の通常面にはユーザーランドの共通整数実装を載せる。両 CPU の SDK 名・入力・誤り・格納バイトは共通。|

2026-12-11 の main（5868cf5cd）で確かめた物。下の節はこの形に結ぶ。

|所在|今の形と、詳細6 での使い方|
|---|---|
|sys/hal/gfx/v2/extended.c（command_bytes・reserved_command・gfx2_extended_for・gfx2_ext_caps_for）|359 は header の 8 B だけを読み、番号ごとの正長を command_bytes で照合する（詳細3 の段 A）。code 6 は共通の既定の 8 B。6a-1 が code 6 の行を 412 B に差し替える。360 は基本 1〜7 が全欄 0、細分は INVAL。|
|userland/lib/gfx/v2/context.c（gx_live）、userland/lib/gfx/v2/queue.c（gx_flush_prior・gx_wait_prior・gx_sync）、userland/lib/gfx/v2/gx_internal.h（GX_CALL）|gx_live は USER で caller_identity の KAPI を 1 回呼ぶ。今の queue.c は flush・待ちの度に adapter_gen を呼ぶ（L0 の形）。詳細3 の段 F-2 が gx_live の 1 回だけに直す。詳細6 の SDK は F-2 の後の形を使う。|
|sys/hal/gfx/v2/surface.c（gfx2_surf_get・gfx2_surface_desc）|無い sid は STALE、別の持ち主は INVAL。desc は面の世代・寸法・形式・pool・usage・pitch・bytes と lock の状態を返す。backing の識別子は返さない。|
|sys/hal/gfx/v2/lock.c（gfx2_lock・gfx2_unlock）|lock 中は BUSY、IDLE でない面（失われた面）は STALE、DRAW は NOSYS、WM が kva の無い面を取ると NOSYS。先行 fence の待ち（gfx2_cpu_begin）の負 rc はそのまま返る。unlock は書込みの完了を通知してから rc を返す。|
|sys/hal/gfx/v2/fence.c（gfx2_adapter_lost・gfx2_fence_wait_k）、sys/hal/gfx/v2/backend_reg.c（gfx2_adapter_gen）|故障を検出した回に adapter は LOST になり、世代が進む。adapter_gen は状態を返さず世代だけを返す。|
|sys/hal/gfx/v2/draw_bind.c（gfx2_bind_prepare）|DRAW の alias は usage から SCANOUT を外して公開する。S に置いた DRAW は desc では pool が SYSMEM・SCANOUT 無しに見える。|
|tools/mkshlib.py（check_table）、sdk/rust/os32api/src/gui/stub.rs（bind）、userland/rust/libos32gui/src/shlib.rs（表の先頭）|製品の表の版は GUI wire の版と同じ値で照合している。6a-3 が export の版を分ける。|
|sdk/sndl/stub.c、build/libs.mk（DEFINE_LIB の libos32sndl）|共有ライブラリの C の import の手本（表の番地・版・件数・protocol を見て欄の関数を呼ぶ archive）。6a-3 の GUI の C import は同じ形。|

### 0221 への帰属と能力

メーカーの GeForce 6200 AGP 欄には MPEG-2 の加速がある。製品名の照合に加え、envytools f102b82 docs/hw/pciid.rst:561、docs/hw/gpu.rst:93,221 の PCI ID・チップと、Mesa 633e786 の MIT 実装 src/gallium/drivers/nouveau/nouveau_video.c（以下 M）:510–520,610–614,771–779 の対象世代、IDCT/MC の入口、NV12 の配置条件を照合する。[NVIDIA PureVideo 製品表 p.1](https://www.nvidia.com/docs/CP/11036/PureVideo_Product_Comparison.pdf) MIT の Nouveau c03c1a1 nvkm/engine/device/base.c:677–699,3288 の NV44A 装置表から nvkm/engine/mpeg/nv44.c:192–201 の MPEG engine に至る。Mesa の M:542–554 は MPEG object を作成して成功を検査し、:779–815 は64整列の linear NV12 面、:411–453 はマクロブロックを単位に発行する。下表の hw はこの物理機能の存在を表す。任意 pitch の単一8×8を直接実行する経路の now_hw は0。

|操作|手本の順と採否|
|---|---|
|IDCT・MC|M:104–129,148–171,294–322,450 以下でブロック係数、DCT 配置、予測モードから列を組み、M:81–95 で command/data の offset・長さを設定して検証後に EXEC。NV12 の IDCT/MC に物理能力あり。今回 OS32 の発行は共通 SW。別形式の直接入力や厳密な丸めの HW 一致はこの手本から認定しない。|
|逆量子化（IQ）|envytools 同版 rnndb/vdec/vpe/mpeg_cmd.xml:42–55 の IDCT_ENABLE に対し IQ_ENABLE の適用範囲は NV17:NV31。0221 では量子化済み入力の IQ を常に SW 前処理とし、独立した証拠を得るまで HW 能力に数えない。|
|field と分割|同 XML:112–132,176–195 は DCT の行配置と予測の field・split を別々に指定する。M:294–322 に frame/field picture ごとの分岐がある。公開入力でも係数の配置と予測の選択を独立させる。|

## 2　公開入力・実行境界

段0の W/I は4B、native endian。Frame は詳細4の GFX2_VideoFrame。以下は新設。行列と係数を値として埋め込むので、USER ポインタは命令先頭の一つだけ。

```c
typedef struct { W ref, parity; I dx, dy; } GFX2_MpegTap;  /* 16B, ref=0 無、1/2 は src[0/1] */
typedef struct {
    GFX2_ExtHeader h; W check; GFX2_VideoFrame dst, src[2];
    W mbx,mby,component,block,picture,dct,pred,stage,scale;
    GFX2_MpegTap tap[2][2];                /* [区画][寄与] */
    signed short coeff[64]; unsigned char matrix[64];
} GFX2_MpegBlock;
int gfx2_mpeg_block(GX *g, const GFX2_MpegBlock *cmd);   /* SDK の中で同期に実行。kernel の拡張口は呼ばない */
```

Rust 側は同名の #[repr(C)] struct。Tap の ref（r#ref）,parity は u32、dx,dy は i32。Block の h は GFX2_ExtHeader、dst は GFX2_VideoFrame、src は [GFX2_VideoFrame;2]、単独 W 欄は u32、tap は [[GFX2_MpegTap;2];2]、coeff は [i16;64]、matrix は [u8;64]。FFI は extern "C" { pub fn gfx2_mpeg_block(g:*mut GX,cmd:*const GFX2_MpegBlock)->i32; }。以下の内部宣言だけ Block を GFX2_MpegBlock の typedef とする。
C マクロ・Rust u32 定数は同名同値。共通接頭辞 GFX2_MPEG_ の後は COMPONENT_{Y,CB,CR}=0..2、PICTURE_{FRAME,TOP,BOTTOM}=0..2、DCT_{FRAME,FIELD}=0..1、PRED_{INTRA,FRAME,FIELD,SPLIT16X8,DUAL_PRIME}=0..4、STAGE_{LEVEL,DEQUANT,ZERO}=0..2（いずれも記載順）。ref は未使用=0、src 添字+1、block は下記の位置番号。
check@8、dst@12、src@48、mbx@120、scale@152、tap@156、coeff@220、matrix@348。64項は v×8+u の自然順。check は0/1。番号・正長は [境目の表 v4](GFX_LIB2_SHARED.md) の S-L-0・S-L-6。SDK は GX の生存・session と所属を照合し、不正ポインタ・header・check は INVAL。cmd は呼び手のメモリを直に読む。先行描画との同期は [境目の表 v4](GFX_LIB2_SHARED.md) の S-Q-1・S-Q-2、公開 fence の判定は S-F-1〜S-F-4 を引く。

**公開の置き場と依存（6a-1）。** W・I は文書の記法で、ヘッダでは unsigned long・int（今の sdk/include/os32/os32_gfx2.h と同じ）。新設 sdk/include/os32/os32_gfx2_mpeg.h は、os32_gfx2.h（GFX2_ExtHeader・GFX2_EXT_MPEG_BLOCK・GFX2_HOW_NOSUPPORT・GFX2_HOW_SW）、os32_gfx2_draw.h（GX）、詳細4 の 4a が置く os32_gfx2_video.h（GFX2_VideoRef＝sid・gen の 8 B、GFX2_VideoFrame＝fmt・w・h・p[3] の 36 B）を取り込み、GFX2_MpegTap・GFX2_MpegBlock・上の定数・能力番号のマクロ・gfx2_mpeg_block の宣言を置く。Frame と Ref は定義し直さない。Rust は新設 sdk/rust/os32api/src/gfx2_mpeg.rs に同じ並びの #[repr(C)] と定数・const fn・extern を置き、crate::gfx2 の GFX2_ExtHeader・GX と、4a の crate::gfx2_video の GFX2_VideoFrame を use する。sdk/rust/os32api/src/lib.rs に pub mod gfx2_mpeg; の 1 行を足す。4a の公開名やファイル名がここと違う形で確定した時は 4a の名前に合わせる（中身は 8 B と 36 B のまま。型の持ち主は詳細4）。tests/support/fixtures/gfx2/mpeg_block_input.h（独立に組んだ 412 B の入力）は、raw 359 に渡す入力としてだけ残し、6a-1 が公開ヘッダとの size と全 offset の一致を _Static_assert で結ぶ（ABI の正は公開ヘッダ）。

```c
/* sdk/include/os32/os32_gfx2_mpeg.h（GNU89）。番号は S-R-2・S-R-4 の B(5,F,0) と stage の加算 */
#define GFX2_MPEG_CAPS_FORMAT(F)   (0x10500ul + ((unsigned long)(F) << 4))
#define GFX2_MPEG_CAPS_STAGE(F, S) (GFX2_MPEG_CAPS_FORMAT(F) + (((unsigned long)(S) + 1ul) << 16))
```

値は F=1..5 の順に、FORMAT が 0x10510・0x10520・0x10530・0x10540・0x10550、STAGE(F,0) が 0x20510〜0x20550、STAGE(F,1) が 0x30510〜0x30550、STAGE(F,2) が 0x40510〜0x40550（16 刻み）。Rust の const fn も同じ式。

**入口の照合とポインタ。** g は gfx2_draw_enter・gfx2_draw_attach・gfx2_draw_borrow_display が返したハンドル。入口は userland/lib/gfx/v2/context.c の gx_live(g) を 1 回呼ぶ（NULL は INVAL、閉じた系統は STALE、USER は caller_identity の KAPI 1 回で所属が違えば STALE、WM は手元の照合だけ。S-Q-2 の呼び手の照合と同じ物）。cmd は NULL だけ INVAL にする。SDK は呼び手と同じ AS で動くライブラリなので cmd の範囲を確かめる口は持たず、呼出しの間 412 B が読める事は呼び手の約束（壊れたポインタは呼び手自身の例外になる）。6a と S-L-6 の「kernel を呼ばない」は、gfx2 の口（submit・fence_wait・surface_desc・lock・unlock・adapter_gen・extended・ext_caps）を呼ばない意味で、gx_live の caller_identity は数えない。

dst と使用する src は同じ F,w,h。F=3 I420、4 YV12、5 NV12 の各 plane の sid/gen・寸法・pitch・有効行末は詳細4 §2。component=0 Y,1 Cb,2 Cr は論理番号。F=4 の物理順は Y,Cr,Cb、F=5 は UV セルの byte 0/1。選択したバイトだけ更新する。dst と使用する src を詳細4の通常面形式で検査する。同一 Frame の src 同士は共有可。dst/src の backing 重複は INVAL。ただし field picture で同一 Frame の対応する同一 plane を共有し、その Frame を読む全有効 tap の参照 parity が宛先と反対の場合だけ許す。別 plane の部分重複や異なる pitch の別 view は INVAL。

### 係数と復元値

|stage|入力・順序|
|---|---|
|0 LEVEL|逆走査済み signed level（−2047..2047）。intra DC のみ予測復元と精度乗算済みの係数（0..2047）。matrix は全項 1..255、scale は H.262 表7-6で code 1..31 に対応する線形/非線形の展開済み値。DC を除き q が intra なら 2q、inter なら 2q+sign(q)（sign(0)=0）を matrix×scale 倍し、32でゼロ方向に除算。DC を含め各項を −2048..2047 に飽和。総和が偶数なら最後の項の最下位 bit を反転。次に IDCT。|
|1 DEQUANT|逆量子化・飽和・mismatch 済みの signed 係数 −2048..2047。係数和が偶数なら両入口で INVAL。scale と matrix は0。IQ と mismatch を再適用せず IDCT へ渡す。|
|2 ZERO|符号化されない inter ブロック。coeff、scale、matrix は0、残差は全0。予測だけ行う。intra 指定は INVAL。|

復元式の出所は H.262 の逆量子化・IDCT・予測。整数 IDCT の公開丸めは以下で固定する。[ITU-T H.262 §7.4–7.6、Annex A](https://www.itu.int/rec/T-REC-H.262)

T[x,u] は 16384×c(u)×cos((2x+1)uπ/16) の最近整数、c(0)=1/√2、他は1。実装では 8×8 の定数表を収録。行0は 11585,16069,15137,13623,11585,9102,6270,3196。行パス A[v,x]=Σu coeff[v,u]T[x,u] は signed32、列パス S=Σv A[v,x]T[y,v] は乗算前から signed64。中間丸めなし。出力は floor((S+2^29)/2^30) を −256..255 に飽和。符号付き負数の右シフトに依存しない。intra はこれを 0..255 に飽和（DC の +128 は加えない）。inter は予測値を加えてから 0..255 に飽和する。

### 係数の配置と予測区画

w,h は詳細4と同じ 1..65535。mbx,mby は幅と picture 高（field は選択 parity の実在行数）を16で切り上げた個数未満。検査後に原点を計算する。最終 MB の個別ブロックが全面外なら有効標本0件として扱う（出口は下記の形式・経路判定に従う）。 MPEG-2 の Frame.w/h は復元・参照する符号化標本の全範囲。表示矩形は別に保持し VIDEO_BLIT の src で切り出す。部分面を渡した時の端複製はこの API の規則（H.262 §6.1.2、§7.6.3.8–7.6.4）。

picture=0 frame、1 top、2 bottom。dct=0 frame 配置、1 field 配置。field picture は1を指定。mbx,mby は当該 picture 内のマクロブロック番号。成分のマクロブロック幅・高さ n は Y=16、Cb/Cr=8。X0=n×mbx、Y0=n×mby。block は Y の左上・右上・左下・右下=0..3、色差は0。各 IDCT 出力 (i,j) について bx=(block%2)×8、by=floor(block/2)×8。x=X0+bx+i、物理 plane 行 y は次表。右端・下端の部分 MB は有効な成分標本だけ格納。MB の左上自体が picture 外なら INVAL。

|picture と成分|y|
|---|---|
|frame、dct=0 または色差|Y0+by+j。420 色差の単一ブロックは frame の dct bit で分割しない。|
|frame、Y、dct=1|Y0+2j+floor(block/2)。左上/右上は偶数行、左下/右下は奇数行。|
|field、全成分|2(Y0+by+j)+(picture−1)。同じ物理 parity の行だけ変更。|

pred と picture の合法な組、区画 k、参照の基準行 b を下表に固定する。ベクトルは参照成分の格子の半標本単位で各 tap が独立。呼び手が動き予測器・f_code・dual-prime の導出、色差の格子への変換（420 では対応する luma ベクトルを各軸2でゼロ方向に除算）を済ませる。field 垂直成分は field 行の半標本単位。派生済みベクトルを復元核が再導出しない。

|pred|picture、区画と参照|
|---|---|
|0 INTRA|全 picture。全 tap/src が0。|
|1 FRAME|frame のみ。k=0、b=y、frame 参照で parity=0。|
|2 FIELD|frame なら k=y%2、field なら k=0。b=floor(y/2)。各区画で独立に参照 field を選ぶ。|
|3 SPLIT16x8|field のみ。k は floor(y/2)−Y0 が n/2 未満なら0、以上なら1。b=floor(y/2)。色差は4行ずつ、Y は8行ずつ。|
|4 DUAL_PRIME|frame なら k=y%2、field なら k=0。b=floor(y/2)。各区画の tap 0 は同 parity、tap 1 は反対 parity の予測。両方必須、個別の ref・dx・dy を使う。|

pred 1..3 は区画ごとに tap 0 だけ（前または後）、または tap 0 と1（前後平均）。当該成分ブロックのクリップ後の有効 (x,y) が選ぶ k の集合だけを必須区画とする。他の区画・未使用 tap・どの有効 tap にも指されない src の全欄は0。空ブロックでは inter も全 tap/src が0。通常の二方向は tap 0=前、1=後。方向ごとに ref が指す Frame を使い、ref が同じでも parity とベクトルは共有しない。使用 field の parity=0/1、参照 field の有効行が0なら INVAL。dx,dy は符号付き16bit範囲を I で渡す。

座標 (2x+dx,2b+dy) の各軸を床除算で整数位置と余り0/1に分ける。各タップ位置を有効な成分幅・参照格子高さに端複製してから、field の行 t を物理行 2t+parity に写す。水平または垂直半画素は (a+b+1)/2、両軸半画素は (a+b+c+d+2)/4。二つの予測は各々の補間後に (p+q+1)/2。最後に同じ物理位置に対応する IDCT 残差を一度足す。

### 形の検査と使う plane

手順 1（下の「能力、実行順、失敗」）の中身。純粋な関数 mpeg_shape（U/mpeg_shape.c、6a-2）が次の順に見て、最初の違反で INVAL を返す。面と kernel には触れない。F=1..5 の全部が同じ検査を通る。

|順|見る物|規則（外れは INVAL）|
|---|---|---|
|1|header・check|h.code＝6、h.bytes＝412、check は 0 か 1。|
|2|dst の Frame|fmt は 1..5、w・h は 1..65535。Ref の配置は F=1,2 が p[0] だけ、F=3,4 が p[0]・p[1]・p[2]、F=5 が p[0]・p[1]。使う Ref は sid が非 0、使わない Ref は sid・gen とも 0。1 つの Frame の中で同じ sid を 2 つの plane に入れない。|
|3|番号の欄|component 0..2、block は Y が 0..3 で色差が 0、picture 0..2、dct 0..1（field picture は 1）、pred 0..4、stage 0..2。pred と picture の組は「係数の配置と予測区画」の表（FRAME は frame だけ、SPLIT16x8 は field だけ）。ZERO と INTRA の組は不可。|
|4|位置|mbx＜ceil(w/16)、mby＜ceil(P/16)。P は frame picture が h、top field が ceil(h/2)、bottom field が floor(h/2)。|
|5|係数|LEVEL は coeff が −2047..2047（intra の [0] は 0..2047）、matrix の全項が 1..255、scale が次の集合（H.262 表 7-6 の code 1..31 の 2 列の和）: 2..62 の偶数と 1・3・5・7・64・72・80・88・96・104・112。DEQUANT は coeff が −2048..2047 で総和が奇数、scale＝0、matrix が全 0。ZERO は coeff・scale・matrix が全 0。|
|6|区画と tap|下の「成分の MB と必須区画」。必須区画は tap 0 が必須（ref は 1 か 2）で、tap 1 は任意（DUAL_PRIME は必須）。有効な tap（ref が非 0）は parity が 0 か 1、dx・dy が −32768..32767 で、指す src は dst と同じ fmt・w・h、Ref の配置も 2 と同じ規則。pred＝FRAME の tap は parity＝0。field 参照（pred 2〜4）の tap は、参照の格子の行数 (ch＋1−parity)/2（切捨て。ch は下の表の成分の格子の高さ）が 1 以上である事。0 なら INVAL（h＝1 の Y の parity＝1 と、h＝2 の 420 の色差（ch＝1）の parity＝1 は不可）。DUAL_PRIME は、field picture なら tap 0 の parity が宛先（picture−1）と同じで tap 1 が反対、frame picture なら区画 k の tap 0 の parity が k で tap 1 が 1−k。必須でない区画・使わない tap・どの有効 tap にも指されない src は全欄 0。INTRA と空ブロックは全 tap・全 src が 0。|
|7|重なり|下の「重なりの規則」。|

**成分の MB と必須区画。** 「係数の配置と予測区画」の n は 420 の値で、422 の色差だけ幅と高さが違う。mpeg_shape は幅 nw と高さ nh を分けて持つ。

|F と成分|MB の幅 nw × 高さ nh（成分の標本）|成分の格子 cw × ch（ch は frame の行数）|
|---|---|---|
|全 F の Y|16 × 16|w × h|
|F=3,4,5 の Cb・Cr|8 × 8|ceil(w/2) × ceil(h/2)|
|F=1,2 の Cb・Cr|8 × 16|ceil(w/2) × h|

X0＝nw×mbx、Y0＝nh×mby。各 (i,j) の x と物理行 y は「係数の配置と予測区画」の表の式（色差の行は F=1,2 でも Y0+by+j、field picture は 2(Y0+by+j)+(picture−1)）。x＜cw かつ y＜ch の (i,j) が有効な標本で、0 件なら空ブロック（空の判定は有効な標本の数で行う。INTRA は必須区画が無いが、有効な標本があれば空ではない）。必須区画は有効な標本が選ぶ k の集合で、k は pred ごとに次のとおり。FRAME は 0。FIELD と DUAL_PRIME は、frame picture が y%2、field picture が 0。SPLIT16x8 は by+j＜nh/2 なら 0、それ以外は 1（Y は 8 行ずつ、420 の色差は 4 行ずつ。422 の色差の block 0 は上側の 8 行なので常に 0）。

**重なりの規則。** 重なりは Ref の sid の一致で判定する。SDK から見える GFX2_SurfaceDesc に backing の識別子は無いが、復元の対象は通常 S だけで（手順 2）、kernel は通常 S を 1 つの sid に 1 つの backing で作り、同じ backing を別の sid や別の pitch で見せる口を持たない。sid が違えば重ならず、「別 plane の部分重複」「異なる pitch の別 view」は、同じ sid を別の plane に入れた形としてだけ現れる。
- 1 つの Frame の中で同じ sid を 2 つの plane に入れたら INVAL（表の 2）。
- src[0] と src[1] は、同一でも sid を共有してもよい（読むだけ）。
- 「同一 Frame」は、Frame の 36 B（fmt・w・h と 3 つの Ref の sid・gen）が全部同じ事。
- dst のどれかの plane の sid が、使う src のどれかの plane の sid と同じなら INVAL（成分に依らず、plane の位置が違っても同じ）。ただし次を全部満たす時だけ許す: field picture で、その src が dst と同一 Frame で、その src を指す全部の有効 tap の parity が宛先の parity（picture−1）と反対。DUAL_PRIME の同 parity の tap（tap 0）は、この条件から別の Frame を指す事になる。

**使う plane。** 照会（desc）する plane と、lock して読書きする plane は次のとおり。

|F|成分 → 読書きする plane と byte|1 つの Frame で desc する plane|
|---|---|---|
|3 I420|Y は p[0]、Cb は p[1]、Cr は p[2]。1 標本 1 B。|p[0]・p[1]・p[2]|
|4 YV12|Y は p[0]、Cb は p[2]、Cr は p[1]。1 標本 1 B。|p[0]・p[1]・p[2]|
|5 NV12|Y は p[0]。Cb は p[1] のセルの byte 0、Cr は byte 1（1 セル 2 B）。|p[0]・p[1]|

- desc の対象は、dst の Frame の全 plane と、有効な tap が指す各 src の Frame の全 plane（Frame が詳細4 §2 の通常面の形である事を成分に依らず確かめる。空ブロックは src を使わないので dst の全 plane だけ）。並びは dst、src[0]、src[1] の順で、各 Frame の中は p[0] から。先に出た sid と同じ sid は desc し直さず、その Ref の gen を先の desc の世代と比べる。1 回の呼出しで最大 9 回。
- lock の対象は、dst の成分の plane（読書き）と、有効な tap が指す各 src の同じ成分の plane（GFX2_LOCK_READONLY）。src の plane が dst の plane と同じ sid なら、dst の読書きの lock 1 回を共用する。src[0] と src[1] が同じ sid なら 1 回。1 回の呼出しで最大 3 回。成分に当たらない plane は lock しない（その plane の lock 中・失われた状態は戻りに出ない）。

### 能力、実行順、失敗

C の GFX2_MPEG_CAPS_FORMAT(F)、GFX2_MPEG_CAPS_STAGE(F,S) と Rust の同名 const fn は [境目の表 v4](GFX_LIB2_SHARED.md) の S-R-2・S-R-4 の番号を使う。ソフト復元は SDK の gfx2_mpeg_block の中で動き、下の手順はその SDK の順。raw 359 の code 6 は、6a が正長を 412B に差し替えた予約の NOSYS のまま（誤長は INVAL）。ソフト復元は raw を通らない。raw 360 は S-R-1 の予約の値（基本6は全欄0、細分は INVAL）のまま。SDK のソフト実装によって raw の now_sw を立てない。次の能力表の4欄は、装置経路を出す段で raw 360 が返す値。

|照会対象|10de:0221 の hw,now_hw,now_sw,exact|その他の PC-98 提供者・PowerMac|
|---|---|---|
|F=5、DEQUANT / ZERO|1,0,1,1（IDCT/MC または MC）。exact は整数 SW が担う。|0,0,1,1|
|F=5 LEVEL、または F=3,4 の全 stage|0,0,1,1。LEVEL の処理全体に IQ が要る。|0,0,1,1|
|F=1,2、全 stage|0,0,0,0。422 は本命令の復元対象外。|0,0,0,0|

次の表の check=1・check=0 の列は SDK の gfx2_mpeg_block の返り値。360 の列は装置経路を出す段の値。

|F と入力（下の行ほど後の手順。先に当たった行の戻りになる）|360 の4欄|gfx2_mpeg_block の check=1|gfx2_mpeg_block の check=0|
|---|---|---|---|
|g が NULL|—|INVAL|INVAL|
|GX の系統が閉じている、USER の所属が違う（gx_live）|—|STALE（caller_identity の負 rc はそのまま）|同じ|
|cmd が NULL|—|INVAL|INVAL|
|6e から: GX の世代が古い（gfx2_adapter_gen が GX の ag と違う）。GX の adapter（g->a）が故障で LOST になった後の GX もここに当たる（LOST で世代が進む）|—|STALE（adapter_gen の負 rc はそのまま）|同じ|
|形の検査（上の「形の検査と使う plane」）の違反。全 F|上表（面を取らない）|INVAL|INVAL|
|1,2 の正常な 422（形の検査を通る物。面は照会しない）|0,0,0,0|HOW_NOSUPPORT=0|NOSYS|
|3..5 で、desc する plane のどれかが、無い sid／別の持ち主|上表|desc の rc（STALE／INVAL）|同じ|
|3..5 で、desc する plane のどれかの Ref の gen が desc の世代と違う|上表|STALE|STALE|
|3..5 で、desc する plane のどれかの形式・セル寸法・pitch・有効行末が詳細4 §2 と合わない（短い pitch を含む）|上表|INVAL|INVAL|
|3..5 で、desc する plane のどれかが通常 S でない（desc の pool が GFX2_POOL_SYSMEM でない、または usage に GFX2_USE_SCANOUT がある）|上表|HOW_NOSUPPORT=0|NOSYS|
|3..5 の正常な通常 S の組|上表|HOW_SW=1|成功0|
|正常な3..5で、先行描画の同期（flush・保存 f の待ち）が失敗|上表|HOW_SW=1（照会は同期しない）|その rc|
|正常な3..5で必要な plane の lock が失敗（lock 中は BUSY、失われた面は STALE、DRAW は NOSYS、待ちの故障はその rc）|上表|HOW_SW=1（照会は lock しない）|lock の負 rc|
|正常な3..5で、格納の後の unlock が失敗|上表|—|最初の負 rc（画素は格納済み）|

desc の 3 行（rc・世代・形）は plane ごとにこの順で見て、plane の並び（dst、src[0]、src[1] の順で各 Frame の p[0] から）の先の物が返る。通常 S の行は、全部の plane がこの 3 つを通った後に見る。

422 でも同じ形の検査を行う（区画の計算は色差の MB が幅 8・高さ 16、色差の block 0 は上側 8 行）。422 は面を照会しないので、Ref の失効・別の持ち主・短い pitch は戻りに出ない（6a と 6e で同じ戻り。違いは 6e から GX の世代を先に見る事だけ）。能力0の入力では画素を読まない。失効（GX の世代と、F=3..5 の Ref の世代）は NOSUPPORT／NOSYS より先に返る。排他（lock 中）と待ちの故障は lock でだけ分かるので、check=1 と能力 0 の入力の戻りには出ない。

ソフト復元は SDK の中で動くので、kernel の caller の照合と命令のコピーを通らない。整数核は呼び手の Block を直に読む。

0. 入口。gx_live(g) → cmd の NULL → 6e からは gfx2_adapter_gen（GX_CALL の adapter_gen。常駐は欄2）を 1 回呼び、負ならその rc、値が g->ag と違えば STALE。6a はこの adapter_gen を呼ばない。
1. 形の検査（mpeg_shape。header・check・各欄・未使用欄・重なり・参照 parity）。違反は INVAL。重なりは Ref の sid の一致で判定する。F=1,2 の正常な入力は check=1 で HOW_NOSUPPORT、check=0 で NOSYS を返し、面に触れない。
2. desc の対象の plane（上の「使う plane」。dst の全 plane と、有効 tap が指す src の全 plane）を gfx2_surface_desc で照会し、寸法・形式・pitch・有効行末を詳細4 §2 と照合する。plane ごとに、desc の負 rc はそのまま返し、Ref の gen が desc の世代と違えば STALE（面の世代）、形の不一致は INVAL。照合の中身は、形式（I420・YV12 の全 plane と NV12 の p[0] は INDEX8、NV12 の p[1] は RGB565）、セル寸法（Y は w×h、色差は ceil(w/2)×ceil(h/2)）、pitch≧行バイト（NV12 の p[1] は 2×ceil(w/2)、ほかはセルの幅）、(行数−1)×pitch＋行バイト≦bytes。GX の世代は手順 0 で見てある（desc は sid と面の世代しか見ず、空の flush と wait(0) は世代を見ない（S-Q-2）ので、手順 0 が無いと旧 GX が通る）。plane の adapter は照合しない。ソフト復元は本人の lock の map を CPU で読み書きするだけで装置を使わないので、lock が通る通常 S ならどの adapter の面でも結果は同じ。全部の plane の照合が通った後、plane のどれかが通常 S でなければ、check=1 は HOW_NOSUPPORT、check=0 は NOSYS。全部が通常 S なら check=1 はここで HOW_SW を返す。flush・wait・lock は0。desc が返す lock の状態は見ない。
3. check=0 は、空ブロック（手順 5）でなければ、[境目の表 v4](GFX_LIB2_SHARED.md) の S-Q-1 の gx_flush_prior と gx_wait_prior（U/queue.c の gx_sync(g) の 1 回）で先行描画を待つ。失敗はその rc を返し、lock・格納は0。次に、lock の対象の plane（上の「使う plane」。dst の成分の plane、src[0]、src[1] の同じ成分の plane の順）を、同じ sid は1回だけ gfx2_lock する。書く plane は読書き（flags は 0。DISCARD は使わない）、読むだけの plane は GFX2_LOCK_READONLY。field picture で dst と src が同じ plane を共有する時は、1回の読書きの lock を両方に使う。面の先行 fence は lock が待つ（既存の gfx2_cpu_begin、S-I-2）。lock の負 rc はそのまま返し、取得済みの lock を逆順に各1回 unlock する（この unlock の戻りは見ない）。格納は0（S-I-3）。
4. 全 lock の成功後に初めて参照を標本化し、64画素を復元して、各有効行の選択 byte だけを lock の va/pitch へ格納する。終わったら逆順に各1回 unlock する。書込みの完了は unlock が通知する。unlock が負 rc を返しても残りの unlock は続け、最初の負 rc を返す（格納は済んでいて、画素は復元後の値）。失敗時の再送は0。表示・present・新規 fence は発行しない。
5. 空ブロック（有効な標本が 0 件）にも同じ header・係数・ゼロ欄・宛先全 Ref の形と desc の検査を適用する（手順 0〜2）。正常な420なら HOW_SW／実行0。有効な読書きは0件なので、先行描画の待ち・lock・標本化・格納はいずれも0。422は空でも HOW=0／NOSYS。

**先行描画の同期の戻り（手順 3）。** 規則は詳細3 §2.3 手順 8 と末尾の単発の表（段 F-2 の後の U/queue.c）で、詳細6 は gx_sync の戻りをそのまま使う。3 通りに分かれる。
- 途中の副作用前 NOSYS が単発の手順で解けた時（保存 f の待ち 1 回 → 361 → 単発の submit か T が成功 → 残りの束が成功）。gx_sync は 0 を返し、復元へ進む。復元の画素は先行描画の後に載る。
- 単発の手順が NOSYS で終わった時（361 が how=0 で T が NOSYS、または単発の submit の後の T が NOSYS）。gx_sync は NOSYS を返し、gfx2_mpeg_block もその NOSYS を返す。lock・格納は 0 で、queue の残りは捨てられている。
- HW prefix の後の INVAL・IO・STALE。その rc を返し、lock・格納は 0。INVAL の時は保存 f が残り、次の呼出しの gx_sync が空の queue の flush の後にその f を 1 回待ってから復元する。IO の後は GX の adapter が LOST で世代が進むので、次の呼出しは手順 0 の STALE（先行描画の submit の相手は GX の adapter）。

**故障と LOST。** SDK が adapter の状態を読む口は無い（gfx2_adapter_gen は世代だけ）。故障が戻りに出るのは次の 2 つで、どちらも既存の口の戻りのまま。新しい故障を検出した回は、先行描画の同期か lock の待ちの負 rc（fixture の backend は IO を返す）。その後の呼出しが手順 0 の STALE になるのは、故障したのが GX の adapter（g->a）の時だけ（その adapter の世代が進む）。plane の adapter は照合しないので、別の adapter の面を plane に入れた復元で、その面の lock の待ちが故障した時は、GX の adapter の世代は進まない。次の呼出しは手順 0 を通り、戻りは面ごとの lock の rc で決まる。状態が LOST の面は STALE。状態が IDLE のままでも、失敗の区間に入った fence を待つ lock は STALE（読書きの lock は面の last_write と last_read、READONLY の lock は last_write を待つ。S-F-1）。lock が通る面（待つ fence が無いか、完了している面）は復元できる（装置を使わない）。読取りの fence だけが失敗した面は、dst の成分の plane に置くと読書きの lock が STALE、src の plane に置くと READONLY の lock が通る。故障の後に取り直した GX（世代が今の値）も同じ。待ちの故障の rc を IO に揃える所（S-I-3）は sys/hal/gfx/v2/fence.c の gfx2_cpu_begin の側で、持ち主は詳細4（詳細4 §6 の 4b の行）。6e は rc を写し替えない。backend が TIMEOUT を返す装置の戻りは 6e では採点しない。既に失敗の区間に入っている f に当たった待ちは STALE（S-F-1）。

**変更点（ユーザー決定 2026-12-11「STALE に変える (推奨)」）。** 2026-12-06 の版の §5 は「LOST の adapter は IO」だった。この版は、有効な世代の GX では adapter の LOST を戻りに出さない（故障を検出した当回は IO、その後は GX の adapter なら世代違いの STALE、それ以外は面ごとの lock の rc）。公開の戻りの変更で、ユーザーがこの形に決めた（決定の記録は gfx-lib2 の票の §0）。

**通常 S でない面。** 通常 S の定義は上の表のとおり desc の pool と usage の 2 つだけ。V・G の面と、表示の alias（usage に SCANOUT）は HOW_NOSUPPORT／NOSYS。S に置いた DRAW（今の main の標準4面と packed の DRAW）は desc では通常 S と同じに見えるので、形が plane の形と合えば check=1 は HOW_SW、check=0 は lock の NOSYS になる（表の lock の失敗の行。SDK は DRAW を見分ける検査を足さない）。形が合わなければ INVAL。常駐（WM の GX）は、欄9 surface_create（pool は GFX2_POOL_SYSMEM、usage は GFX2_USE_STAGING、形は詳細4 §2 の表）で plane を作り、欄10 surface_desc で世代を取って Frame を組み、欄11 surface_free で逆順に返す（gfx2_video_create は USER 専用。詳細4 §2）。

装置経路を出す段では、能力は [境目の表 v4](GFX_LIB2_SHARED.md) の S-R-5 の video_hw の query から取る。GF の query は PCI ID が 0x022110de で上表の hw=1 の組に該当する場合だけ1を返す。装置経路の kernel 側の宣言と順序は、再開の時に見直してから書く。

## 3　部品の大きさ（見積もり）

後段の復元核は両 CPU のユーザーランドライブラリに置く。各像の map で核の配置を確認し、kernel の入口・面転送分は段ごとに実測する。

形の検査（U/mpeg_shape.c）は 6a-2 から両 CPU の libos32gfx2.a と PC-98 の libos32gui.shlib に入る。欄125 が実体を引くので、6a-3 から入口と形の検査が、6e-1 から核（6b〜6d）が libos32gui.shlib の共有 text にも入る。kernel の増分は 6a-1 の command_bytes の 1 行だけ。C の import（libos32guil.a）はshlib を使う C のプログラムにだけ入る。

## 4　変更ファイルと段

U=userland/lib/gfx/v2。復元核は両 CPU の SDK archive に登録する。PC-98 の shlib でも同じ実装を使う。
ソフト復元は kernel の V/video.h を使わない。詳細4からは、公開ヘッダの GFX2_VideoFrame・Ref の型と、SDK の動画面の割当・解放だけを使う（6f の診断の表示だけは、4e の gfx2_video_blit も使う）。

### 実装の最初の段　順序 + host の fixture の試験

この段で作るのは次の host fixture と変異だけ。実装前に入力・観測点・期待値を固定し、各担当段で記載の実体をリンクして同じ fixture を通す。

|順序と host の投入点|観測する結果|落とす変異|
|---|---|---|
|L0 の実 queue.c を 4e と 6e にリンクし、所有 GX で満杯 flush → 空 queue → 借用 GX で同期|USER/WM とも空 queue の submit 0、保存 f の wait 1。4e はその後に extended 1、6e は lock→復元→unlock（extended 0）。6a は flush・wait・extended とも0で NOSYS。根拠は [境目の表 v4](GFX_LIB2_SHARED.md) の S-Q-1。|件数0で保存 f を消す、6a の stub が kernel を呼ぶ。|
|実 submit の HW prefix → 副作用前 INVAL → 空 queue → MPEG 同期|当回は INVAL・再送/extended 0。保存した prefix の f を次の同期が 1 回待ってから復元する。根拠は [境目の表 v4](GFX_LIB2_SHARED.md) の S-Q-2。|INVAL で未完了 f を捨てる。|
|同一 Frame の反対 field を予測（dst と src が同じ plane）、plane に未完の先行書込みと読取り|SDK は共有 plane を1回の読書きの lock で使う。lock が writer、reader の順に各1回待ち（[境目の表 v4](GFX_LIB2_SHARED.md) の S-I-2）、反対 field の元標本を保つ。|共有 plane を READONLY で lock する。|
|dst の lock の待ちで writer の fence が故障|IO。reader の待ちは0、取得済みの lock を逆順に各1回 unlock、標本化・格納は0、dst 不変。根拠は [境目の表 v4](GFX_LIB2_SHARED.md) の S-I-3。|writer の失敗の後に reader を待つ、失敗の後に格納する、取得済みの lock を返さない変異を個別に落とす。|
|6a の PC-98 の製品包装 → R1 の再包装 → ELF の該当 text と export 欄を比較|[境目の表 v4](GFX_LIB2_SHARED.md) の S-P-1・S-P-2 に照らして各像を検算する。|wire 版との一致を要求する、欄125を落とす、欄125を別 symbol に向ける。|
|6f の shlib 子の所有 GX に先行描画 → 製品欄125 → 復元|host の待ち完了時だけ参照画素を17から93に変える。ZERO の出力93、子の queue の submit・wait 各1。両ゲストの実製品で §5 の読戻しを行う。根拠は [境目の表 v4](GFX_LIB2_SHARED.md) の S-P-2。|原本の wrapper が別の空 queue を使う。|

**先行 fixture の引き取り（今の main）。** 2026-12-13 の注: gfx2_mpeg_wait の期待 RED「4b: USER and WM reject shared backing…」は詳細4 の 4b-1 も外すので、4b-1 と 6a-1 のうち先に入った方が外し、後の方は「無ければ何もしない」。 上の表の行は main の 3 つの検査（gfx2_mpeg_prefix・gfx2_mpeg_wait・gfx2_mpeg_export）に入っている。期待を進める枝番は次のとおり。

|上の表の行|今の fixture|引き取る枝番と直す事|
|---|---|---|
|1 行目（満杯 flush → 空 queue → 借用 GX）|gfx2_mpeg_prefix。tests/support/fixtures/gfx2/gx_mpeg.inc の sdk_prefix（実 HAL と実 queue.c、USER の所有と借用）と、tests/support/fixtures/gfx2/gfx2_mpeg_prefix.c の sequence（raw の USER と WM）。|詳細3 の F-2: 変異 gfx2_mpeg_prefix_lose_io_fence を外す。gfx2_mpeg_prefix_forget_empty・gfx2_mpeg_prefix_retain_suffix・gfx2_mpeg_prefix_early_band_flush は残す。6a-1: sequence の raw の期待を 412 B→NOSYS、8・411・413 B→INVAL に替え（読むのは header の 8 B だけで呼出しごとに 1 回、待ち・発行・画素は不変）、期待 RED「6a: USER and WM reject 412-byte MPEG」を外す。6a-2: sdk_prefix の空 queue の後に、借用 GX で gfx2_mpeg_block（正常な 420 の ZERO、check=0）を呼び、NOSYS で、submit・fence_wait の回数が増えず、保存 f が残る事を見る。6e-1: 製品の戻りが変わるので、同じ所を「submit 0・保存 f の待ち 1 回 → 復元の成功」に進める。6e-2: 実 HAL の lock の待ちの場合を足す。常駐の GX を通す同じ順は、service 表の模型の gfx2_mpeg_sdk（6e-1・6e-2）が USER と常駐の両方で見る。実 HAL の fixture に常駐の GX は組まない。|
|2 行目（HW prefix → INVAL → 空 queue → 同期）|gfx2_mpeg_prefix（gx_mpeg.inc の sdk_errors、sequence の partial）。|基礎の場合（当回 INVAL、保存 f が残る、次の flush が 0）は今のまま残す。6e-2: gfx2_mpeg_sdk に「INVAL の当回は復元 0、次の呼出しが保存 f を 1 回待ってから復元」を足す。|
|3・4 行目（共有 plane の待ち、writer の故障）|gfx2_mpeg_wait。実 fence.c の gfx2_cpu_begin を直に呼び、待ちの順と故障を kernel の側で見る。|6a-1: raw の 412 B の期待を NOSYS に替え（header の読み 1 回、待ち・state・stop は 0、画素不変）、期待 RED「4b: USER and WM reject shared backing request…」と limits の文を外す（旧案の resolver・stop_lost は持たない）。変異 gfx2_mpeg_wait_read_only・gfx2_mpeg_wait_continue_after_fault は残す（fence.c の待ちの順）。6e-2: SDK の側（lock の種別、共有 plane の 1 回の読書きの lock、逆順の unlock、2 枚目の失敗）は gfx2_mpeg_sdk、実 HAL の lock が先行の書込みを待つ事は gfx2_mpeg_prefix の 1 つの場合。|
|5 行目（製品包装 → R1 の再包装）|gfx2_mpeg_export（tests/gfx/gfx2_mpeg_export.py と tests/support/fixtures/gfx2/gfx2_mpeg_child.c）。|詳細8 の M2a-2・M2b-5: 製品の表の期待を版 3・125 欄に。6a-3: 製品の表を版 4・126 欄だけに絞り、子の製品の bind を成功の期待に替えて、期待 RED「6f: product slot 0 initialized but MPEG bind rejected…」を外す。独立探針（--gui-probe の定義と XOR の欄125）は、包装の道具の対照（誤 symbol の拒否と、R1 の世代での探針の再包装）として残す。R1 の世代で製品の ELF を再包装する期待（今は「旧い刻印を拒む」）を成功に替えるのは詳細8 の R1-2（詳細8 §6）。|
|6 行目（shlib 子の先行描画 → 製品欄125 → 復元）|gfx2_mpeg_child.c。|6a-3: 製品の欄125 を手組みの GX で呼び、6a の戻りを見る。6f-2: 子の queue の先行描画 → 製品の欄125 → 17→93 の復元。|

### 6a〜6f の枝番（今の main に合わせた割り付け）

**着手の基点。** **2026-12-13 の改め (ユーザー決定「OK」):** 6a-1・6a-2・6b・6c・6d の基点は「詳細3 の全段 (E を除く)・詳細8 の M2-準・詳細4 の 4a-1 が main に入った SHA」に緩め、M2 の統合の枝と並行する。6a-1 は 4a-1 の上で作り直す (保管の patch は参考)。6a-3 以降は元の基点 (M2-統合と詳細4 の 4a〜4e の後) のまま。以下の元の文は、6a-3 以降の条件として生きている。 6a-1 から先は、詳細3 の段 B-2・C-1〜C-4・D-a〜D-d・F-1a・F-1b・F-2・F-3a〜F-3d（E は持越し）、詳細8 の M2-準〜M2-統合（製品の表が版 3・125 欄で、欄124 が os32gui_shlib_borrow）、詳細4 の 4a〜4e が main に入った SHA を基点にする。その SHA は依頼文に PM が書く。6f はさらに詳細8 の M2c-1（userland/system/gfxdiag.c）の後。今の main の U/queue.c は L0 の形（flush と待ちの度に adapter_gen を呼ぶ）で、§2 の「空の flush と wait(0) は世代を見ない」は F-2 の後の形。main にある先行 fixture は、F-2・M2-準・M2a-2・M2b-5 が直した後の形を受け取り、上の「先行 fixture の引き取り」のとおりに期待を進める。

**登録の規則（今の main）。**
- U の新しい .c は、build/libs.mk の GFX2_SRC と build/ppc-user.mk の PPC_GFX2_SRC の wildcard で両 CPU の libos32gfx2.a に入る。build/sources/ownership.mk に `OWN_COMPILE += userland/lib/gfx/v2/<名前>.c|pc98|powermac` を足す（今の queue.c の行と同じ形）。libos32gui.shlib は同じ archive を結ぶ（build/programs.mk の userland/libos32gui.elf）。
- sdk/include/os32 の新しいヘッダと sdk/rust/os32api/src の新しい .rs は、置き場の規則と build/sdk.mk の複製の規則に入る。行を足さない（.rs は lib.rs に pub mod の 1 行）。
- 新しい置き場 sdk/guil は、build/libs.mk に `$(eval $(call DEFINE_LIB,libos32guil,sdk/guil,-ffunction-sections,))` と ALL_LIB_ARCHIVES への追加、build/sources/ownership.mk に `OWN_PLACEMENT += sdk/guil|公開インターフェース` と `OWN_COMPILE += sdk/guil/stub.c|pc98`（sdk/sndl の行と同じ形）。
- sys/hal/gfx/v2/extended.c の変更は両機種で組まれるので ppc_common_compile も回す。H に新しい .c は足さない。
- host の fixture は tests/support/fixtures/gfx2 に .c、tests/gfx に runner、tests/registry.toml に検査（spec はこの文書の「5　受入項目 → 順序・host fixture・変異」で、期待の出所は §2。subsystem は gfx、level は L2、environment は linux-x86-cross、arch は x86 の pc98、gates は push と main。sources は runner が組む製品のソースと fixture と取り込むヘッダの全部。欄は今の gfx2_draw_l0 の登録と同じ並びで、宣言の lint を通す。スキル os32-test-basis）。SDK を組む fixture の下位の口は、今の gfx2_draw_l0 と同じ service 表の模型（USER は KernelAPI の模型、常駐は WmGfx の模型を gx_enter_wm に渡す。欄ごとに呼出しを記録し、指定の rc を返す）。
- 両 CPU の新しいプログラムは、詳細8 §4 の「登録の規則」の形（x86 は build/programs.mk の DEFINE_TEST か DEFINE_RUST_PROGRAM と build/app.conf、PowerMac は build/ppc-user.mk）。細目は 6f の枝番の行。
- 触る検査は .claude/skills/os32-touched-checks/touched_checks.py を枝番の差分に回して引く（§6 は 2026-12-11 の main で引いた一覧）。新設・変更した検査は --mutate も完走する。枝番ごとの完了は、触った機種の make all と触った検査。

|枝番（依存）|触るファイルと見積もり|境目|
|---|---|---|
|6a-1　公開の型と raw の正長（基点）|新設 sdk/include/os32/os32_gfx2_mpeg.h 約 60 行、新設 sdk/rust/os32api/src/gfx2_mpeg.rs 約 75 行、sdk/rust/os32api/src/lib.rs 1 行。sys/hal/gfx/v2/extended.c 2 行。tests/support/fixtures/gfx2/mpeg_block_input.h に公開ヘッダとの照合 約 12 行。|型・定数・能力番号・宣言は §2。extended.c は os32_gfx2_mpeg.h を取り込み、command_bytes に `if (code == GFX2_EXT_MPEG_BLOCK) return sizeof(GFX2_MpegBlock);` の 1 行を足す。差し替えるのは長さの枝だけで、code 6 は reserved_command の範囲のまま、読むのは header の 8 B だけ、正長の戻りは NOSYS（担当は結ばない。S-I-5 の担当の型は使わない）。gfx2_ext_caps_for は変えない（基本 6 は全欄 0、細分は INVAL）。|
|6a-2　SDK の入口と形の検査（6a-1）|新設 U/mpeg_int.h 約 50 行、新設 U/mpeg_shape.c 約 150 行、新設 U/mpeg_block.c 約 25 行。ownership.mk 2 行。新設検査 gfx2_mpeg_shape（fixture 約 220 行と runner）。gx_mpeg.inc に 6a の stub の 1 つの場合 約 15 行。|mpeg_shape は §2「形の検査と使う plane」の表の 1〜7。gfx2_mpeg_block は下の断片の「6a-2 はここで返す」まで。正常な入力は全 F で check=1 が HOW_NOSUPPORT、check=0 が NOSYS。gfx2 の口の呼出しは 0（gx_live の caller_identity だけ）。PC-98 の static と shlib（同じ archive）、PowerMac の static に同じ入口が入る。|
|6a-3　PC-98 の製品の包装（6a-2）|userland/rust/libos32gui/src/shlib.rs 約 15 行、sdk/rust/os32api/src/gui/stub.rs 約 15 行、tools/mkshlib.py 約 25 行、新設 sdk/include/os32/os32_gui_table.h 約 15 行、新設 sdk/guil/stub.c 約 45 行、build/libs.mk 2 行、build/programs.mk 1 行、ownership.mk 2 行、sdk/include/os32/os32_kapi_shared.h と sys/kern/mm/shlib.h の注釈 各 1 行。|下の「製品の export の定義」。export の版 4・126 欄、欄125 は os32gui_gfx2_mpeg_block。GUI wire の版（M2 の 3）・INIT の arg・ABI 世代 3・protocol 2 は変えない。|
|6b　逆量子化（6a-2。6c・6d と並行可）|新設 U/mpeg_iq.c 約 45 行、ownership.mk 1 行。新設検査 gfx2_mpeg_iq。|void mpeg_iq(const Block *cmd, short out[64])。LEVEL の DC・飽和・mismatch（§2「係数と復元値」）。LEVEL の時だけ呼ばれる。|
|6c　整数 IDCT（6a-2。6b・6d と並行可）|新設 U/mpeg_idct.c 約 55 行、ownership.mk 1 行。新設検査 gfx2_mpeg_idct。|void mpeg_idct(const short in[64], short out[64])。固定表と 2 パスの純整数関数。in と out は v×8+u、j×8+i の自然順。out は −256..255。|
|6d　予測（6a-2。6b・6c と並行可）|新設 U/mpeg_predict.c 約 120 行、ownership.mk 1 行。新設検査 gfx2_mpeg_predict。|mpeg_predict(plan,x,y) は解決済みの view と §2 の tap から 1 標本を返す。単位と分担は下の「U/mpeg_int.h の内部宣言」。|
|6e-1　復元の結線（6a-3・6b・6c・6d）|U/mpeg_block.c に約 150 行。新設検査 gfx2_mpeg_sdk（service 表の模型 約 150 行、場合 約 200 行、runner）。gfx2_draw_abi の探針に核の走行 約 40 行。gx_mpeg.inc の借用 GX の場合の期待の入替え 約 10 行。|§2 の手順 0 の adapter_gen と手順 2〜5。この枝番から F=3..5 の通常 S の組が HOW_SW／成功 0 になる。kernel は変えない。raw 359 の code 6 は 6a-1 の NOSYS のまま、raw 360 も予約の値のまま。|
|6e-2　同期・故障・所有の受入（6e-1）|製品の変更は無い。gfx2_mpeg_sdk に場合 約 250 行。gx_mpeg.inc に実 HAL の場合 約 40 行。|§5 の「追加 fixture」の行と、先行 fixture の 1〜4 行目の SDK の側。|
|6f-1　gfxdiag の項目と共有の本体（6e-2、詳細4 の 4e、詳細8 の M2c-1）|新設 userland/system/gfxdiag_mpeg.h 約 170 行、userland/system/gfxdiag.c に項目 mpeg 約 15 行。|下の「6f の診断と 6 子」。両機種の通常像の gfxdiag mpeg が同じ入力・同じ表示・同じ出力の文言。|
|6f-2　PC-98 の 4 子と製品欄125（6f-1・6a-3）|新設 userland/diag/mpegc.c 約 30 行、新設 userland/rust/mpegrs（約 150 行）と userland/rust/mpegrl（約 30 行）、userland/rust/Cargo.toml 2 行、build/programs.mk 約 20 行、build/app.conf 4 行、userland/deploy.yaml 4 件、ownership.mk 5 行、tests/registry.toml の c_dialect と ring3_instructions の一覧。gfx2_mpeg_child.c 約 80 行。新設検査 gfx2_mpeg_children。|make gfxdiag-mpeg が PC-98 の 4 子を作る。製品の欄125 を通る復元の host の観測。|
|6f-3　PowerMac の 2 子と両ゲストの受入（6f-2）|build/ppc-user.mk 約 30 行。|make gfxdiag-mpeg が PowerMac の 2 子を作る。両ゲストの走行は取り込みの後に PM（NP21/W は pc98emu、PowerMac は qemu）。|

ユーザーランドの復元核には caller_access、kva、kernel の面構造体を渡さない。核と入口は malloc を使わない（作業域はスタックで、残差 64 項 2 本と plane の表 9 件）。shlib の中の実体も、GX の中の api・wm の欄だけを使い、shlib の側の状態を使わない。

U/mpeg_int.h の内部宣言。view は本人の lock で得た領域・pitch と §2 の成分配置から構成する。
```c
#include "gx_internal.h"
#include "os32_gfx2_mpeg.h"
typedef GFX2_MpegBlock Block;

struct mpeg_shape {
    u32 nw, nh;      /* 成分の MB の幅と高さ（標本）。§2「成分の MB と必須区画」 */
    u32 cw, ch;      /* 成分の格子の幅と高さ（標本。ch は frame の行数） */
    u32 count;       /* 有効な標本の数（0..64）。0 が空ブロック */
    u32 need;        /* 必須区画。bit0 が区画 0、bit1 が区画 1。INTRA と空ブロックは 0 */
    u32 use_src;     /* 有効 tap が指す src。bit0 が src[0]、bit1 が src[1] */
};
int mpeg_shape(const Block *cmd, struct mpeg_shape *out);     /* 6a-2。0 か INVAL */
void mpeg_iq(const Block *cmd, short out[64]);                 /* 6b */
void mpeg_idct(const short in[64], short out[64]);             /* 6c */

struct mpeg_view {
    u8 *base;        /* lock が返した va（plane の先頭） */
    u32 pitch;       /* lock が返した pitch（物理 plane の 1 行のバイト数） */
    u32 w, h;        /* 成分の格子の幅と高さ（標本の数。h は frame の行数）。shape の cw・ch */
    u32 step;        /* 横に隣の標本までのバイト数。NV12 の色差は 2、ほかは 1 */
    u32 byte;        /* セルの中の byte。NV12 の Cb は 0、Cr は 1、ほかは 0 */
};                   /* 標本 (x, 物理行 r) の番地は base + r*pitch + x*step + byte */
struct mpeg_tap { struct mpeg_view src; u32 parity; int dx, dy; };  /* dx・dy は半標本。field 参照の dy は field 行の半標本 */
struct mpeg_part { u32 count; struct mpeg_tap tap[2]; };             /* count は有効 tap の数（1 か 2）。使わない区画は 0 */
struct mpeg_plan {
    const Block *cmd; struct mpeg_view dst; struct mpeg_part part[2];
    u32 rows;        /* 成分の MB の高さ nh（標本の行）。Y0 は rows×cmd->mby、SPLIT16x8 の半分は rows/2 */
};
u8 mpeg_predict(const struct mpeg_plan *plan, u32 x, u32 y);   /* 6d。x は成分の列、y は dst と同じ物理行 */
```
座標の分担。U/mpeg_block.c（6e-1）は、cmd から各 (i,j) の x と物理行 y を §2 の表の式で求め、x＜dst.w かつ y＜dst.h の標本だけを扱う。pred が INTRA なら予測は 0、ほかは mpeg_predict(plan,x,y) を呼び、残差の j×8+i の項を足して 0..255 に飽和し、dst の view の番地へ 1 B 書く。mpeg_predict（6d）は、切り詰めた後の (x,y) だけを受け、y と cmd の picture・pred・plan の rows から区画 k と基準行 b を §2 の pred の表で求め、part[k] の tap ごとに次を行う。横は 2x+dx、縦は 2b+dy を床除算で整数位置と余りに分ける。各 tap の位置を、横は 0..src.w−1、縦は 0..参照の格子の行数−1 に端複製する（参照の格子の行数は、pred が FRAME なら src.h、field 参照なら (src.h＋1−parity)/2 の切捨て）。格子の行 t を、FRAME は物理行 t、field 参照は物理行 2t+parity に写して view の番地から読む。半標本の丸めと 2 つの tap の平均は §2 の式。plan の dst は mpeg_predict では読まない（書込みは mpeg_block.c）。S では step=1、NV12 色差は2で byte=Cb:0/Cr:1。

U/mpeg_block.c の入口の形（6e-1 の後。6a-2 は印の行まで）。
```c
int gfx2_mpeg_block(GX *g, const GFX2_MpegBlock *cmd)
{
    struct mpeg_shape sh;
    int rc = gx_live(g);
    if (rc) return rc;
    if (!cmd) return OS32_ERR_INVAL;
    /* 6e-1 が足す: u32 now; rc = GX_CALL(g, adapter_gen, g->a, &now); 負ならその rc、now != g->ag なら STALE */
    rc = mpeg_shape(cmd, &sh);
    if (rc) return rc;
    if (cmd->dst.fmt < 3) return cmd->check ? GFX2_HOW_NOSUPPORT : OS32_ERR_NOSYS;   /* 422 */
    /* 6a-2 はここで返す: return cmd->check ? GFX2_HOW_NOSUPPORT : OS32_ERR_NOSYS; */
    /* 6e-1: 手順 2（plane の表を dst・src[0]・src[1] の順に組み、desc と照合。通常 S でなければ
     *        NOSUPPORT／NOSYS。check=1 は GFX2_HOW_SW）→ 手順 5（sh.count が 0 なら 0）→
     *        手順 3（gx_sync(g)、lock）→ 手順 4（残差は LEVEL が mpeg_iq → mpeg_idct、DEQUANT が
     *        cmd->coeff を mpeg_idct、ZERO が 0。格納、逆順に unlock） */
}
```

**製品の export の定義（6a-3、S-P-1・S-P-2）。** 版・件数・番号の正は sdk/rust/os32api/src/gui/stub.rs の定数の 1 か所（Rust の import がそのまま使う）。原本の表と C の定数は、包装の時に tools/mkshlib.py がこの定数と照合する。
```rust
/* sdk/rust/os32api/src/gui/stub.rs */
pub const SHLIB_EXPORT_VERSION: u32 = 4;   /* 製品の表の版。GUI wire の版（GUI_PROTO_VERSION）とは別の値 */
pub const E_GFX2_MPEG_BLOCK: usize = 125;
pub const SHLIB_NFUNC: usize = 126;
/* bind() は export_table::resolve(MEM_SHLIB_BASE, SHLIB_EXPORT_VERSION, SHLIB_NFUNC, __os32_shlib_dependency()) */
pub unsafe fn gfx2_mpeg_block(g: *mut GX, cmd: *const GFX2_MpegBlock) -> i32 {
    fp::<extern "C" fn(*mut GX, *const GFX2_MpegBlock) -> i32>(E_GFX2_MPEG_BLOCK)(g, cmd)
}

/* userland/rust/libos32gui/src/shlib.rs。表の先頭は .long 4（version）と .long 126（nfunc）、
 * 末尾（欄124 の次）に .long os32gui_gfx2_mpeg_block を足す */
#[no_mangle]
pub extern "C" fn os32gui_gfx2_mpeg_block(g: *mut GX, cmd: *const GFX2_MpegBlock) -> i32 {
    unsafe { os32api::gfx2_mpeg::gfx2_mpeg_block(g, cmd) }   /* libos32gfx2.a の実体。gate は置かない */
}
```
```c
/* sdk/include/os32/os32_gui_table.h（GNU89）。値は stub.rs の写しで、mkshlib が照合する */
#define OS32GUI_BASE              0x80000000UL
#define OS32GUI_EXPORT_VERSION    4
#define OS32GUI_NFUNC             126
#define OS32GUI_E_SHLIB_INIT      0
#define OS32GUI_E_IS_INITED       4
#define OS32GUI_E_GFX2_MPEG_BLOCK 125
int os32gui_bind(void);                 /* 0。表が合わなければ OS32_ERR_VERSION、欄0 の負 rc はそのまま */
unsigned long os32gui_is_inited(void);  /* 欄4。bind が負なら 0 */

/* sdk/guil/stub.c（libos32guil.a）。sdk/sndl/stub.c と同じ形 */
__asm__(".globl __os32_shlib_dependency\n.set __os32_shlib_dependency, 1");
int gfx2_mpeg_block(GX *g, const GFX2_MpegBlock *cmd);   /* os32gui_bind が負ならその rc、0 なら欄125 を呼ぶ */
```
- 公開の名前は static も shlib も gfx2_mpeg_block で、署名は §2 の 1 つ。C は、static の子が libos32gfx2.a の実体を、shlib の子が libos32guil.a の import を結ぶ（リンクの並びで libos32guil.a を libos32gfx2.a より前に置く。import が先に名前を解くので、archive の mpeg_block.o は引かれない）。Rust は、static が os32api::gfx2_mpeg::gfx2_mpeg_block（extern）、shlib が os32api::gui::stub::gfx2_mpeg_block。
- 欄0 の bind は今の入口を共用する。Rust は stub.rs の bind（fp が最初の呼出しで呼ぶ）。6a-3 は bind の中の順を、resolve → 欄0 の init(api) → 負なら refuse → 成功の後に TABLE へ表を入れる、に直す（今は init の前に TABLE を入れている。S-P-2 の「欄0 init(api) の成功で表を公開する」に合わせる。版の切替えと同じ変更）。C は os32gui_bind（表の番地の magic、版＝OS32GUI_EXPORT_VERSION、protocol＝OS32_SHLIB_PROTOCOL、件数≧OS32GUI_NFUNC を見てから、欄0 に CRT の kapi を渡して 1 回呼ぶ。成功を覚え、2 回目からは何もしない）。
- tools/mkshlib.py の check_table は、表の版を proto.rs の GUI_PROTO_VERSION ではなく stub.rs の SHLIB_EXPORT_VERSION と照合する（parse_proto_version と PROTO_RS の読みを外す）。os32_gui_table.h の OS32GUI_EXPORT_VERSION・OS32GUI_NFUNC・OS32GUI_BASE が stub.rs の SHLIB_EXPORT_VERSION・SHLIB_NFUNC・MEM_SHLIB_BASE と同じ事と、OS32GUI_E_<名前> の各値が stub.rs の同じ名前の E_<名前> と同じ事を足す。名前と番号の照合（os32gui_<名前> ↔ E_<名前>）は今のまま。
- build/programs.mk の userland/libos32gui.shlib の依存に sdk/rust/os32api/src/gui/stub.rs と sdk/include/os32/os32_gui_table.h を足す（定数だけを変えた時も包装の検算が走る）。
- sdk/include/os32/os32_kapi_shared.h の OS32ShlibHeader の version の注釈と、sys/kern/mm/shlib.h と shlib.rs の先頭の「版を上げるとき」の注釈を、export の版の名前に直す。kernel の登録（sys/kern/mm/shlib.c）は GUI の表の版を見ていないので変えない。

**6f の診断と 6 子。** 利用者の入口は両機種とも通常像の `gfxdiag mpeg`（詳細8 の M2c-1 の userland/system/gfxdiag.c に項目を 1 つ足す。詳細4 の 4e が足す動画の項目の後ろ）。6 子は、言語とリンクの組ごとに同じ本体を通す受入用のプログラムで、通常像には入れない。gfxdiag は 6 子を起動しない。

- 共有の本体は userland/system/gfxdiag_mpeg.h の static 関数 `int mpegdiag_run(GX *g, GXSurface *screen)`（0 は全部 PASS、1 は FAIL あり）。復元は名前 gfx2_mpeg_block で呼ぶ（どの実体かはリンクで決まる）。gfxdiag.c の項目 mpeg と、C の 2 子（userland/diag/mpegc.c）がこのヘッダを取り込む。Rust の 2 子は同じ場合の表を userland/rust/mpegrs/src/body.rs に持ち、mpegrl は #[path] で同じ body.rs を読む（今の libos32gui_stub の textcore と同じ形）。
- 本体の順。(1) a は gfx2_adapter_count と gfx2_adapter_info で flags に GFX2_AF_ACTIVE がある番号、ag は gfx2_adapter_gen。(2) 先行描画として screen に gfx2_draw_fill（(0,0) の 8×8、番号 1）を 1 件積む（flush しない）。(3) 下の表の場合ごとに、詳細4 の gfx2_video_create で dst と参照の Frame を取り、初期値を gfx2_lock・gfx2_unlock で書き、check=1 → check=0 → gfx2_lock（READONLY）で読戻して期待と比べ、1 行出し、gfx2_video_free で返す。(4) 最後の場合の wide32 だけは、比較の後、行を出す前に、dst を詳細4 の gfx2_video_blit（op は CONVERT、filter と correct は 0、src は (0,0) の 17×16、target は screen の (8,8) の 17×16）で写し、gfx2_draw_present で出す。どちらかが負なら wide32 は FAIL（BLIT が負なら present は呼ばない）。成否に依らず wide32 の dst と参照を gfx2_video_free で返してから wide32 の行を出し、最後の集計の行を出す。出力は必ず 14 行で終わる。
- 出力の文言は両機種・全部の子で同じ。場合ごとに `mpeg <名前>: PASS` か `mpeg <名前>: FAIL rc=<戻り> at=<最初に違った byte の番号>`、最後に `mpegdiag: PASS <n>/<m>` か `mpegdiag: FAIL <n>/<m>`。終了コードは 0 か 1（userland/lib/rt/testresult.h の規約）。
- 場合は次の 13 件で、この順に回す（名前は出力の <名前>。wide32 が最後）。C の本体と Rust の body.rs は同じ表を持ち、期待の byte は表の値をそのまま持つ（製品の関数で作らない）。表に無い欄は 0（mbx・mby・tap・src・coeff・scale・matrix）。LEVEL は scale＝2 で matrix が全項 16。tap は {ref, parity, dx, dy}。x は成分の列、r は物理行。
  - 初期値。dst の Frame の全 plane は、lock が返した pitch×plane の行数の全 byte（pitch の余りを含む）を 0xA5 で埋める。参照の Frame（表で「別の Frame」と書いた物。gfx2_video_create で dst と同じ F・w・h に取る）は、成分の plane の有効な標本を表の式で、余りとほかの plane を 0xA5 で埋める。
  - 比較。1 回の呼出しの組は check=1、check=0 の順で、どちらも必ず呼び、2 つの戻りを表の「戻り」と比べる。照会（check=1）だけが違っても FAIL。戻りが違えばその回で FAIL を決め、後の回は呼ばない（dequant-inter の 2 回目）。全部の回の戻りが合った後に、dst の全 plane の同じ範囲の全 byte を比べる。表の「期待」に書いた byte のほかは初期値のまま。FAIL の行の rc= は、FAIL を決めた回の check=0 の戻り（画素の不一致は最後の回の check=0 の戻り）。at= は、p[0] から plane の順・行の順・行の中の byte の順に数えた通し番号で、戻りの不一致は 0、wide32 の BLIT の失敗は −1、present の失敗は −2（この 2 つの rc= も wide32 の check=0 の戻り）。

|名前|Frame・成分・位置|picture・dct・pred・stage と係数|tap と参照の初期値|戻り（check=1／check=0）と期待|
|---|---|---|---|---|
|level-dc|F=3、16×16、Y、block 0|frame・dct 0・INTRA・LEVEL、coeff[0]＝1024|無し|1／0。Y の行 0..7 の x 0..7 が 128|
|dequant-inter|F=3、16×16、Y。同じ dst に 2 回呼ぶ（1 回目 block 0、2 回目 block 1。check=1 と check=0 を各回）|frame・dct 0・FRAME・DEQUANT、coeff[0] は 1 回目が 9、2 回目が −9|tap[0][0]＝{1,0,0,0}。src[0] は別の Frame で Y が全部 100|各回 1／0。Y の行 0..7 の x 0..7 が 101、x 8..15 が 99|
|dequant-even|F=3、16×16、Y、block 0|frame・dct 0・FRAME・DEQUANT、coeff[0]＝8|dequant-inter と同じ|INVAL／INVAL。初期値のまま|
|signed-ac|F=3、16×16、Y、block 0|frame・dct 0・FRAME・DEQUANT、coeff[1]＝−65|dequant-inter と同じ|1／0。Y の行 0..7 の x 0..7 が、各行 89,90,94,98,102,106,110,111|
|half-pel|F=3、16×16、Y、block 0|frame・dct 0・FRAME・ZERO|tap[0][0]＝{1,0,1,1}、tap[0][1]＝{2,0,0,0}。src[0] と src[1] は別々の別の Frame。src[0] の Y は (x=1, r=1) だけ 1 でほかは 0、src[1] の Y は全部 2|1／0。Y の行 0..7 の x 0..7 が 1|
|field-split|F=3、16×32、Cb、block 0|top field（picture 1）・dct 1・SPLIT16x8・ZERO|tap[0][0]＝{1,1,0,0}、tap[1][0]＝{1,0,2,0}。src[0] は別の Frame で Cb が r×8+x|1／0。Cb（p[1]）の行 2j（j＝0..7）の x 0..7 が、j＜4 は (2j+1)×8+x、j≧4 は 2j×8+min(x+1,7)。奇数行は初期値のまま|
|dual-prime|F=3、16×16、Y、block 0。dst の Y の初期値は、偶数行の x 0..15 が 60+r、奇数行が 0xA5|bottom field（picture 2）・dct 1・DUAL_PRIME・ZERO|tap[0][0]＝{1,1,0,0}、tap[0][1]＝{2,0,0,0}。src[0] は別の Frame で Y が全部 40。src[1] は dst と同じ Frame（36 B を写す）|1／0。Y の行 2j+1（j＝0..7）の x 0..7 が 50+j。偶数行と奇数行の x 8..15 は初期値のまま|
|cb-i420|F=3、17×17、Cb、block 0、mbx＝1、mby＝1|frame・dct 0・INTRA・LEVEL、coeff[0]＝1024|無し|1／0。p[1] の行 8 の x＝8 が 128|
|cb-yv12|F=4、ほかは cb-i420 と同じ|同じ|無し|1／0。p[2] の行 8 の x＝8 が 128|
|cb-nv12|F=5、ほかは cb-i420 と同じ|同じ|無し|1／0。p[1] の行 8 の byte 16 が 128（byte 17 は初期値のまま）|
|yuv422|F=1、16×16、Y、block 0|frame・dct 0・INTRA・LEVEL、coeff[0]＝1024|無し|0／NOSYS。初期値のまま|
|empty|F=3、1×1、Y、block 3|frame・dct 0・FRAME・ZERO|無し|1／0。初期値のまま|
|wide32|F=3、32×16、Y、block 0、mbx＝1|frame・dct 0・FRAME・ZERO|tap[0][0]＝{1,0,2,0}。src[0] は別の Frame で、Y は x＝16 が 19、x＝17 が 83、ほかは 7|1／0。Y の行 0..7 の x＝16 が 83、x 17..23 が 7|

- 6 子の名前と作り。像の中の名前は 8 文字以内（PowerMac の ISO 9660 level 1）。

|子|機種|ソースとリンク|
|---|---|---|
|mpegcs（C・static）|PC-98・PowerMac|userland/diag/mpegc.c。PC-98 は DEFINE_TEST と同じ形の規則を書く（.o の元が mpegc.c で名前が違うので型紙は使わない）。CRT・mpegcs.o・GFX2_OBJ。PowerMac は build/ppc-user.mk に userland/diag/snd2_test.c と同じ形の compile の規則、PPC_USER_APPS、.elf のリンクに PPC_GFX2、.bin の包装に --gfx を付ける専用の規則（詳細8 の M2c-1 の gfxdiag と同じ形）。|
|mpegcl（C・shlib）|PC-98|同じ mpegc.c を -DMPEG_SHLIB で mpegcl.o に組み、CRT・mpegcl.o・libos32guil.a・GFX2_OBJ の順に結ぶ（準備と読戻しの L0 と 4a の実体は GFX2_OBJ から、復元は import）。main は os32gui_bind が 0 → os32gui_is_inited が 0（欄0 の後の通常の GUI の呼出し。欄1・欄124 は呼ばない）を確かめてから本体へ進む。|
|mpegrs（Rust・static）|PC-98・PowerMac|userland/rust/mpegrs（staticlib。os32api に依存）。PC-98 は DEFINE_RUST_PROGRAM の第 3 引数に GFX2_OBJ。PowerMac は詳細8 の M2b-6 が build/ppc-user.mk に置く libos32gui の cargo の規則と同じ形（-p mpegrs、powerpc-os32-none、別の target-dir）で archive を作り、PPC_USER_CRT・archive・PPC_GFX2 を PPC_USER_LINK で結び、.bin は --gfx。復元は os32api::gfx2_mpeg::gfx2_mpeg_block。|
|mpegrl（Rust・shlib）|PC-98|userland/rust/mpegrl。DEFINE_RUST_PROGRAM の第 3 引数に GFX2_OBJ（準備と読戻し用）。復元は os32api::gui::stub::gfx2_mpeg_block で、最初の呼出しの前に stub の bind と欄4（E_IS_INITED）の呼出しを明示して行う。|

- どの子も、所有 GX は子が gfx2_draw_enter で取り、同じ GX で先行描画と復元を行い、gfx2_draw_close で返す。shlib の子は、子の GX をそのまま欄125 に渡す（原本の側は GX の中の api の欄で子の queue を flush・wait する）。欄124（借用の init）は使わない。
- 登録。PC-98: build/programs.mk に 4 子の規則と、.elf のリンクに `-Map=$(@:.elf=.map)`、まとめの `.PHONY` の gfxdiag-mpeg（PC-98 は 4 つの .bin、PowerMac は 2 つの .bin）。C_TESTS の除外の並びに userland/diag/mpegc.c。build/app.conf に 4 行（userland/diag/mpegcs ほか。userland/diag/gfx2draw の行と同じ形で、API 版はその時点の版、gfx）。userland/deploy.yaml に 4 件（/usr/bin/、試験の札）。build/sources/ownership.mk に `OWN_COMPILE += userland/diag/mpegc.c|pc98|powermac` と、2 つの crate の OWN_DIRECTORY・OWN_PLACEMENT（userland/rust/alloc_demo の行と同じ形）。userland/rust/Cargo.toml の members に 2 行。tests/registry.toml の c_dialect と ring3_instructions のプログラムの一覧に mpegc.c。PowerMac: build/ppc-user.mk の上の規則。受入の像は KB_ROOT_BINS に mpegcs.bin と mpegrs.bin を渡して組む（tools/sound/snd2/README.md の snd2test と同じ make の形。依頼文にその 1 行を書く）。
- リンクで未定義の記号が出た時は、実装者は埋めずに最後まで流し、全部を 1 枚の一覧で返す（詳細1 §5 の冒頭と同じ止まり方）。設計者が 1 回で埋める。

## 5　受入項目 → 順序・host fixture・変異

各行は独立した期待値で判定する。係数・画素の期待列を製品関数で生成しない。 ソフト復元は SDK の入口で係数・画素・番兵と返り値を採点する。raw 360 の4欄は装置経路を出す段で照合する。6e・6f が採点するのは、SDK の HOW と rc、raw の予約の値（359 の code 6 の NOSYS、360 の基本 6 の全欄 0 と細分の INVAL）まで。0221・ほかの ID・細分ごとの実能力（§2 の 4 欄の表と、詳細4 の 4b が足す video_hw の query）は、装置経路の再開の時に照合する。各行をどの検査が持つかは下の「§5 の行の割り付け」、枝番ごとの合格条件は「枝番ごとの受入」。

|受入と投入順|判定|落とす変異|
|---|---|---|
|LEVEL→飽和→mismatch→IDCT|intra DC=1024、他0 で係数末尾が1、64画素すべて128。inter q=±3,W=16,scale=4 は ±14。intra DC=1、末尾 q=2047,W=16,scale=4、他0 は末尾8188→2047→2046（飽和前の和8189は奇数で反転が起きず、誤順では2047）。極値で −2048/2047、正負の末尾反転も係数段で検査。|飽和前に mismatch、または intra に128を加算。|
|純粋 IDCT と公開 DEQUANT を別々に投入|純粋核の全ゼロ、DC=±8 は全点0,±1。AC[u=1,v=0]=64 の各行は 11,9,6,2,−2,−6,−9,−11。転置入力はその列。公開 inter は DC=±9 のみ（奇数和）、参照100で64 byte が101/99。DC=8 は INVAL、dst 不変。ZERO は参照だけ届く。|行列転置、偶数和を通す、ZERO の残差を1に固定。|
|fence 完了→負ベクトル・半画素・二方向→残差|参照の四隅 0,0,0,1 で斜め半画素0、もう一方が2なら平均1（二段丸めなら1と2）。別例 p=1,q=2 の平均は2。端の −1/2 は端値。DC 残差を加え上下限で飽和。|2段の半画素丸め、負位置をゼロ方向除算、平均後の +1 を削除。|
|frame picture の frame/field DCT × FRAME/FIELD 予測|交互行の予測面・上/下で異なる DC を使い、Y の16行を物理座標で照合。色差の8行は連続。dct だけ、pred だけを変えた各列も検査。|予測の parity を DCT から導出。|
|field picture top/bottom → SPLIT16x8|上半/下半で反対 parity と異なる dx/dy、前後両方向の4 tap を変える。Y の8+8、色差の4+4が独立、反対 field と padding は旧値。|区画1で区画0のベクトルを再利用。|
|DUAL_PRIME の frame 両区画・top/bottom field|一方の寄与だけ変えて同 parity/反対 parity の各予測を照合。FIELD と DUAL_PRIME の第2 field は、先に書いた同一 Frame の第1 field を反対 parity で読む（DUAL_PRIME の同 parity tap は別 Frame）。第1 field と NV12 相方は旧値。同一 plane の同 parity は INVAL。|反対 parity を同 parity に固定。|
|I420→YV12→NV12、奇数寸法の最終 MB|同じ Cb ブロックで3形式の有効 Cb のみ一致。Cr、最終行末、隣 MB を番兵と照合。|Cb/Cr を逆にするか UV を語で上書き。|
|最後の operand 検査→待ち→初回格納|最後の src が別の持ち主、失効、短い pitch、待ち失敗の各例で dst・padding が不変、格納0。|最後の検査の前に格納、最後の待ちの前に格納。|
|check=1→check=0→詳細4 BLIT|各 F/stage で §2 の表の HOW_SW または NOSUPPORT、非対応の実行は NOSYS。照会で flush・待ち・lock が0。実行結果を同じ Frame で blit。|422を HOW_SW にする、照会で lock する。|
|両ゲスト SDK→同じ復元・readback|PC-98/PowerMac の C/Rust で size/offset、符号付き AC、NV12 の UV 生バイト、同一誤りコードを照合。|係数を一律 little endian として読む。|
|K0a 独立探針、両言語、PC-98 は両リンク・PowerMac は静的|探針自身のリンク map と実呼出しを照合する。shlib は本人 API で探針の欄0 init が成功してから探針を呼ぶ。main の gfx2_draw_abi（tests/support/fixtures/gfx2_draw_abi の探針と子）が持つ K0a の証跡で、6f は採点し直さない。6f の子と XOR の独立探針（gfx2_mpeg_export）とは別の物。|本人 API を渡さず init する。|
|6f PC-98 製品4子、登録あり → 原本なしの新規起動|map で準備・読戻し用 SDK と static 実 wrapper／shlib import・原本の実 wrapper を識別。登録ありでは shlib 子の欄0 init 各1 → 通常 GUI 呼出し → §4 の先行描画 → 欄125 → static と同じ復元バイト。原本なしは static だけ成功し shlib 子の入口回数0。短表と旧版も個別に拒否。|子へ実 wrapper をリンク、欄124を呼ぶ、短表を受理、子の依存 protocol を落とす。|

|追加 fixture の順序|期待値|落とす変異|
|---|---|---|
|有効→故障→次の呼出し|旧 gen の GX は STALE。実行中の待ちが故障した当回は IO。次回は、故障したのが GX の adapter なら旧 gen の STALE（LOST で世代が進む）、別の adapter の面なら面ごとの lock の rc（失われた面と、失敗の区間の fence を待つ lock は STALE）。故障の後に取り直した GX も同じで、lock が STALE を返す面は STALE、lock が通る面は復元できる。読取りの fence だけが失敗した IDLE の面は、dst に置くと読書きの lock が STALE、src に置くと READONLY の lock が通って成功（§2「故障と LOST」。旧本文の「LOST の adapter は IO」からの変更はユーザー決定 2026-12-11）。未完了の先行描画がある check=1 は HOW_SW で、wait・lock は0。各失敗は dst 不変、格納0。|待ちの失敗を成功として続ける。|
|先行 write fence→初回 read|待ち完了時に参照面を17から93に変更し ZERO の格納は93。使う plane は dst、src の順に各1回 lock し、逆順に各1回 unlock。2個目の lock の失敗では最初だけ1回 unlock。共有 plane は1回の読書きの lock。|標本化を lock より先にする、2個目の失敗で最初を返さない変異を独立に落とす。|
|格納→unlock の失敗|2 つの plane を lock した復元で、先に返す plane の unlock が負。残りの unlock も 1 回呼ばれ、戻りは最初の負 rc、dst は復元後の値（格納 0 は desc・同期・lock の失敗に限る）。|unlock の失敗で残りを返さない。|
|本人→別の持ち主→resident|USER 本人と常駐 WM の GX で同じ格納。互いの面は desc の INVAL（無い sid は STALE）で、dst 不変、格納0。|別の持ち主の面に格納する。|
|形式能力 → 実面|422 の正常/不正は §2 の表で照合する（422 は形の検査までで、面を照会しない。desc の呼出しは 0）。装置経路を出す段で、他 ID → 0221 の query と §2 の hw 欄を照合する。|422 で面を照会する。装置経路の段の変異は、kind のみで hw=1。|
|符号化幅32・表示幅17|列16=19、列17=83。x=16,dx=2 の FRAME/ZERO は83。表示 src は幅17で BLIT。|表示端16へ複製。|
|片区画→空ブロック|field DCT の Y、SPLIT の Y は選択 k だけ有効。w=h=1 の frame/Y/block=3 は tap/src が全0で成功、wait/lock/store=0。非ゼロの未使用 tap または壊れた dst は INVAL。|全 MB の tap 必須、または空なら無検査。|
|USER/WM、所有/借用で先行 submit の IO・途中 NOSYS → 同期|[境目の表 v4](GFX_LIB2_SHARED.md) の S-Q-2・S-F-1〜S-F-4 を適用する。先行 submit の IO はその rc を返して復元0。途中の副作用前 NOSYS は保存 f を 1 回待ってから復元し、画素が先行描画の後に載る。|待たずに復元する、失敗の後に復元する。|
各段で tests/registry.toml に host32 の sources と変異を登録する。6a は ABI・照会番号・GX/flush の fixture、6b は飽和→mismatch、6c は純粋 IDCT の行/列・負残差、6d は予測/区画/丸め。6a の ABI 変異は tap の区画/寄与を転置するものと coeff の開始位置をずらすものを別々に落とす（区画と寄与で値を変える）。6e は実際の SDK の面取得・完了待ちと6b/c/dを組み、書込み・解放を照合する。6f は両ゲストで製品 SDK から読戻し、同じ画素と番兵を確認する。各段の登録検査と --mutate の完走で判定する。

### §5 の行の割り付け

上の 2 つの表の行を、核（製品の純粋な関数を直に呼ぶ host の検査）、実 SDK（実際の U/mpeg_block.c と U/queue.c を service 表の模型に結ぶ gfx2_mpeg_sdk）、ゲスト（6f の gfxdiag mpeg と子）に割り付ける。期待の値は上の表の値で、検査ごとに fixture が独立に持つ。

|行|核|実 SDK|ゲスト|
|---|---|---|---|
|LEVEL→飽和→mismatch→IDCT|gfx2_mpeg_iq（6b。係数段の全部）|gfx2_mpeg_sdk（6e-1。intra DC=1024 → 128、intra に 128 を足す変異）|level-dc|
|純粋 IDCT と公開 DEQUANT|gfx2_mpeg_idct（6c。全ゼロ、DC=±8、AC の行と列、転置）。偶数和の INVAL は gfx2_mpeg_shape（6a-2）|gfx2_mpeg_sdk（6e-1。DC=±9 と参照 100、DC=8 で dst 不変、ZERO）|dequant-inter・dequant-even・signed-ac|
|fence 完了→負ベクトル・半画素・二方向→残差|gfx2_mpeg_predict（6d。四隅、平均、端の −1/2）|gfx2_mpeg_sdk（6e-1 が残差の加算と上下限の飽和、6e-2 が待ちの完了の後の標本化）|half-pel|
|frame picture の frame/field DCT × FRAME/FIELD 予測|gfx2_mpeg_predict（6d。区画と parity）|gfx2_mpeg_sdk（6e-1。Y の 16 行の物理行、色差の 8 行、dct だけ・pred だけを変えた列）|—|
|field picture top/bottom → SPLIT16x8|gfx2_mpeg_predict（6d。4 tap と区画）|gfx2_mpeg_sdk（6e-1。反対 field と padding が旧値）|field-split|
|DUAL_PRIME|gfx2_mpeg_predict（6d。寄与ごと）。同一 plane の同 parity の INVAL は gfx2_mpeg_shape（6a-2）|gfx2_mpeg_sdk（6e-2。同一 Frame の第 1 field を読む共有 plane）|dual-prime|
|I420→YV12→NV12、奇数寸法の最終 MB|—|gfx2_mpeg_sdk（6e-1。plane と byte の選び、番兵）|cb-i420・cb-yv12・cb-nv12|
|最後の operand 検査→待ち→初回格納|—|gfx2_mpeg_sdk（6e-2）|—|
|check=1→check=0→詳細4 BLIT|—|gfx2_mpeg_sdk（6e-1。HOW と rc、照会の呼出し 0）|yuv422 と、最後の BLIT と表示|
|両ゲスト SDK→同じ復元・readback|gfx2_draw_abi（6a-1 が両 CPU の C と Rust の size・offset、6e-1 が両 CPU の核の走行で符号付き AC と NV12 の UV の byte）|—|全部の場合（両機種で同じ行）|
|K0a 独立探針|—（main の gfx2_draw_abi）|—|—|
|6f PC-98 製品4子|—|gfx2_mpeg_export（6a-3・6f-2 の host の子）、gfx2_mpeg_children（6f-2 の map と包装）|PC-98 の 4 子と、原本を外した媒体|
|有効→故障→次の呼出し|—|gfx2_mpeg_sdk（6e-1 が旧 gen と check=1、6e-2 が故障）|—|
|先行 write fence→初回 read|—|gfx2_mpeg_sdk（6e-2）。実 HAL の lock の待ちは gfx2_mpeg_prefix（6e-2）、待ちの順は gfx2_mpeg_wait（今のまま）|—|
|格納→unlock の失敗|—|gfx2_mpeg_sdk（6e-2）|—|
|本人→別の持ち主→resident|—|gfx2_mpeg_sdk（6e-1 が USER と常駐の同じ格納、6e-2 が別の持ち主）|—|
|形式能力 → 実面|gfx2_mpeg_shape（6a-2。422 の形）|gfx2_mpeg_sdk（6e-1。422 と通常 S でない面）|yuv422|
|符号化幅32・表示幅17|gfx2_mpeg_predict（6d。列 16・17、x=16・dx=2）|gfx2_mpeg_sdk（6e-1。ZERO の格納）|wide32 と、幅 17 の BLIT|
|片区画→空ブロック|gfx2_mpeg_shape（6a-2。必須区画と空）|gfx2_mpeg_sdk（6e-1。空の wait・lock・store が 0、壊れた dst）|empty|
|USER/WM、所有/借用で先行 submit の IO・途中 NOSYS → 同期|—|gfx2_mpeg_sdk（6e-2）。実 queue.c と実 HAL の満杯→空→借用は gfx2_mpeg_prefix|—|

### 枝番ごとの受入

gfx2_mpeg_sdk の模型（6e-1 が作る）。面は fixture の配列（sid・世代・desc の欄・画素の領域）。surface_desc は呼出しを記録して desc を返し、sid ごとに rc を注入できる。lock は (sid, flags) を記録して領域の番地と pitch を返し、何回目かの呼出しに rc を注入でき、指定の sid の lock の時に画素を書き換える hook を持つ（先行の書込みの完了の模型）。unlock は sid を記録し、rc を注入できる。submit・fence_wait・check_actual・adapter_gen は回数と引数を記録して指定の値を返し、fence_wait にも画素を書き換える hook を持つ。gx_op_fallback は fixture が定義する（U/fallback.c は組まない。詳細3 の gfx2_gx_queue と同じ）。同じ場合を USER（KernelAPI の模型）と常駐（WmGfx の模型）の両方で回す。

|枝番・検査|合格条件 → 落とす変異|
|---|---|
|6a-1（gfx2_draw_abi・gfx2_mpeg_prefix・gfx2_mpeg_wait・gfx2_reserved_status）|両 CPU の C と Rust で、GFX2_MpegTap が 16 B、GFX2_MpegBlock が 412 B、offset が check@8・dst@12・src@48・mbx@120・scale@152・tap@156・coeff@220・matrix@348、定数と能力番号の 20 値が §2 の値（gfx2_draw_abi の receiver.c と probe.rs）。tests/support/fixtures/gfx2/mpeg_block_input.h の size と offset が公開ヘッダと同じ。raw 359 の code 6 は 412 B だけ NOSYS、0・7・8・9・411・413 B と U32_MAX は INVAL（USER の KAPI と WM の欄23。gfx2_draw_abi の slots.c の長さの表に 411・412・413 を足す）。読むのは header の 8 B の 1 回で、残部の読み・待ち・発行は 0、資源・queue・fence は不変（gfx2_reserved_status と gfx2_mpeg_prefix・gfx2_mpeg_wait）。raw 360 は code 6 が 0 を返して 4 欄が 0、能力番号の 20 値は INVAL で出力の番兵が不変。両機種の make all。 → os32_gfx2_mpeg.h の coeff と matrix の並びを入れ替える／gfx2_mpeg.rs の同じ入替え（両 CPU）／extended.c の code 6 の正長を 8 B に戻す／GFX2_MPEG_CAPS_FORMAT の shift を変える。|
|6a-2（新設 gfx2_mpeg_shape、gfx2_mpeg_prefix）|mpeg_shape を直に呼ぶ表。§2「形の検査」の 1〜7 の規則ごとに、通る入力 1 つと、その規則だけを破った入力が INVAL。必須区画は、frame picture の Y で dct=0・pred=FIELD が need=3、dct=1 は block 0・1 が need=1、block 2・3 が need=2。field picture の SPLIT16x8 は Y の block 0・1 が 1、block 2・3 が 2、420 の色差が 3、422 の色差が 1。w=h=1 の frame・Y・block 3 は count=0（空）で、全 tap と src が 0 なら通り、非ゼロの未使用 tap は INVAL。INTRA の 16×16 の Y・block 0 は need=0 で count=64（空ではない）。h=2 の 420 の色差で field 参照の parity=1 の tap は INVAL、parity=0 は通る。片方の区画だけが必須の入力で、もう片方の tap が非 0 なら INVAL。tap[0][1] だけに 2 つ目の寄与を置いた入力（tap[1][0] は 0）が通り、use_src がその ref の bit。重なりは、field picture・同一 Frame・反対 parity が通り、同 parity と frame picture は INVAL、別の Frame が sid を 1 つ共有すると INVAL、1 つの Frame の 2 plane に同じ sid は INVAL、src[0] と src[1] が同一は通る。DEQUANT の総和が偶数（DC=8）は INVAL。LEVEL の scale は 9 が INVAL、10 が通る。 入口は service 表の模型（USER と常駐）で、g が NULL は INVAL、閉じた GX は STALE、cmd が NULL は INVAL、形の違反は INVAL、正常な入力は F=1..5 の全部で check=1 が 0、check=0 が NOSYS。模型の gfx2 の口の呼出しは 0 回、USER の caller_identity は呼出しごとに 1 回。gfx2_mpeg_prefix の空 queue の後の借用 GX の呼出しも NOSYS で、submit・fence_wait は増えず保存 f が残る。両機種の make all で両 CPU の libos32gfx2.a に gfx2_mpeg_block が入る（archive の記号の一覧を報告に載せる）。 → tap の区画と寄与の添字を入れ替えて読む／DEQUANT の偶数の総和を通す／422 の色差の MB の高さを 8 にする／必須でない区画の非ゼロを通す／同一 Frame の同 parity を通す／入口が gx_sync を呼ぶ（「6a の stub が kernel を呼ぶ」）。|
|6a-3（gfx2_mpeg_export）|製品の表が版 4・126 欄で、欄125 が os32gui_gfx2_mpeg_block、欄124 が os32gui_shlib_borrow。stub.rs の定数、shlib.rs の表、os32_gui_table.h の定数が mkshlib の検算で一致し、GUI wire の版（3）と違っていても包装が通る。libos32gui.elf に os32gui_gfx2_mpeg_block と gfx2_mpeg_block の実体が 1 本ずつある。host の子（gfx2_mpeg_child.c）は、製品の像を版 4・126 で bind でき（欄0 が 1 回）、手組みの GX（USER。模型の caller_identity だけを持つ KernelAPI）で製品の欄125 を呼ぶと、正常な 420 の ZERO が check=0 で NOSYS・check=1 で 0、bytes が 411 の入力が INVAL、caller_identity は呼出しごとに 1 回で、ほかの KAPI の欄は呼ばれない。C の import（sdk/guil/stub.c を子に結ぶ）は、os32gui_bind が 0、os32gui_is_inited が 0、import の gfx2_mpeg_block が同じ戻り。表の版を 3 に書き換えた像と、件数を 125 に書き換えた像は、どちらの道でも欄0 が呼ばれない。欄0 の呼出しは、子が像の表の欄0 を数える関数に差し替えて数える（表は子が書込みできる所に載せた像の中）。Rust の道は、製品の stub.rs の bind を子から呼ぶ。fixture の crate（tests/support/fixtures/gfx2/Cargo.toml と gfx2_mpeg_bind.rs）に os32api を path の依存で足し（build-std に alloc を足す）、os32_init(模型の KernelAPI) → os32api::gui::stub::bind() を呼ぶ入口を 1 つ置く。runner は子を、版 3 の像と件数 125 の像のそれぞれで別々に走らせる（子の compile の定義で選ぶ）。合格は、模型の kprintf が 2 回・sys_exit(−1) が 1 回呼ばれ、その時点で欄0 の数えが 0 である事（模型の sys_exit がそれを確かめて子を合格の終了コードで終える）。bind が戻って来たら不合格。成功の像では bind が戻り、欄0 の数えが 1。C の道は同じ 2 つの像で os32gui_bind と import の gfx2_mpeg_block が負の rc を返し、欄0 の数えが 0。os32api を fixture の crate に組めない時は、実装者は埋めずに、出た誤りの全部を 1 枚で返す。独立探針の XOR の欄125 と、R1 の世代での探針の再包装は今のまま通る。INIT と wire の定数は M2 の値のまま。両機種の make all。 → 今の 3 件（gfx2_mpeg_export_wire_version・gfx2_mpeg_export_omit_last・gfx2_mpeg_export_wrong_symbol）は残す。足すのは、mkshlib が表の版を wire の版と照合する形に戻す／表から欄125 の行を落とす／欄125 を os32gui_shlib_borrow に向ける／export_table.rs の件数の照合を外す／C の import が版を見ない。bind の中の順（欄0 の成功の後に TABLE）は §4 の手順のとおりに直し、変異の追加は任意（欄0 の呼出しの中から stub.rs の is_bound で TABLE の公開を観測できる。下の「実装の依頼に添える送り項目」）。|
|6b（新設 gfx2_mpeg_iq）|上の表の 1 行目の係数段（末尾が 1、±14、8188→2047→2046、極値の −2048・2047、正負の末尾の反転）を mpeg_iq の出力の 64 項で照合。 → 飽和の前に mismatch をかける／inter の sign(q) を落とす。|
|6c（新設 gfx2_mpeg_idct）|上の表の 2 行目の純粋核（全ゼロ、DC=±8 が全点 ±1、AC[u=1,v=0]=64 の各行が 11,9,6,2,−2,−6,−9,−11、転置の入力がその列、[1]＝−65 の各行が −11,−10,−6,−2,2,6,10,11）。 → 行列を転置する／丸めの 2^29 を落とす。|
|6d（新設 gfx2_mpeg_predict）|fixture が配列の上に view と plan を手で組んで mpeg_predict を呼ぶ。上の表の半標本と平均と端（四隅 0,0,0,1 が 0、もう一方が 2 なら平均 1、p=1・q=2 の平均が 2、端の −1/2 が端値）、区画と parity（frame picture の FIELD、field picture の SPLIT16x8 の 4 tap、DUAL_PRIME の寄与ごと）、NV12 の色差の view（step 2・byte 0 と 1）、符号化幅 32 の列 16＝19・列 17＝83 と x=16・dx=2 が 83。 → 2 段の半画素丸め／負の位置をゼロ方向に除算する／平均の後の +1 を落とす／区画 1 で区画 0 のベクトルを使う／反対 parity を同 parity に固定する／予測の parity を dct から導く／端複製の幅を 16 にする。|
|6e-1（新設 gfx2_mpeg_sdk、gfx2_draw_abi）|成功と格納: I420 の 16×16、Y・block 0、intra の LEVEL DC=1024 で dst の 8×8 が 128、同じ plane の残り・pitch の余り・ほかの plane が番兵のまま。記録は adapter_gen 1、desc 3、submit 0、fence_wait 0、lock 1（p[0]、flags 0）、unlock 1。inter の DEQUANT DC=±9 と参照 100 が 101・99 で、desc 6、lock は dst（flags 0）→ src（READONLY）、unlock はその逆順。ZERO は参照だけが届く。残差の加算は上下限で飽和（DEQUANT の DC=81 と −81 で残差が ±10。参照 250 が 255、参照 5 が 0）。frame picture の Y の 16 行と色差の 8 行の物理行（dct だけ・pred だけを変えた列）、SPLIT16x8 の反対 field と padding が旧値。Cb は I420 が p[1]、YV12 が p[2]、NV12 が p[1] の byte 0 だけで、Cr と最終行末と隣の MB が番兵のまま（奇数寸法の最終 MB）。照会: check=1 は HOW_SW で、queue に未送信があっても submit・fence_wait・lock が 0。422 は check=1 が 0、check=0 が NOSYS で desc が 0。pool が VRAM の plane と usage に SCANOUT がある plane は 0／NOSYS で lock が 0。desc の形式違い・短い pitch・行末の不足は INVAL、Ref の世代違いは STALE（成分に当たらない plane でも）。空ブロックは desc 3 で 0 を返し、未送信があっても submit・fence_wait・lock・格納が 0、desc が合わない dst は INVAL。adapter_gen が GX の値と違えば STALE で desc が 0。USER と常駐で同じ格納。INTRA（必須区画が無い）の LEVEL は lock と格納が行われる（上の成功の場合。空扱いにしない）。gfx2_mpeg_prefix の借用 GX の場合（6a-2 で足した物）は、満杯 flush → 空 queue の後、submit 0・保存 f の fence_wait 1 回 → 復元の成功に替える。 gfx2_draw_abi の探針（両 CPU）に核の走行を足す: mpeg_idct の [1]＝−65 の行、mpeg_iq の intra の [0]＝1・[1]＝−4（W=16、scale=16）が [1]＝−64、NV12 の色差の view の Cb と Cr の byte。核の 3 ソース（U の mpeg_iq.c・mpeg_idct.c・mpeg_predict.c）は runner が GNU11 で別に組んで探針に結ぶ（取り込みの道は build/ppc-user.mk の PPC_GFX2_OBJ の規則と同じ -I. -Isys/include -Isdk/include -Isdk/include/os32）。 → ZERO の残差を 1 に固定する／intra に 128 を足す／Cb と Cr の plane を逆にする／NV12 の色差を 2 B の語で書く／422 を HOW_SW にする／422 で面を照会する／照会で lock する／空ブロックで desc を省く／adapter_gen の照合を外す／成分に当たらない plane の desc を省く／係数を一律 little endian で読む（powermac）。|
|6e-2（gfx2_mpeg_sdk、gfx2_mpeg_prefix）|同期（USER と常駐、所有と借用）: 満杯 flush → 空 queue → 借用 GX は submit 0・fence_wait 1 の後に lock → 復元 → unlock で、extended は 0。未送信がある時は submit 1 → fence_wait 1（その時に参照を 17 から 93 に書き換える）→ ZERO の格納が 93。途中の NOSYS が解ける場合（HW の成功 → 副作用前 NOSYS → 残り）は、束の submit → 保存 f の待ち 1 回 → 361 → 単発の submit（how が SW）か gx_op_fallback（how が 0。0 を返す）→ 残りの submit の順の後に復元が成功する。gx_op_fallback が NOSYS なら戻りは NOSYS で lock・格納 0。HW の成功の後の INVAL は当回 INVAL・lock 0・保存 f が残り、次の呼出しが submit 0・fence_wait 1 の後に復元する。submit の IO はその rc で復元 0、次の呼出し（adapter_gen が進んだ値を返す）は STALE。保存 f の待ちが STALE ならその rc で lock 0。 lock: 同一 Frame の反対 field は lock が p[0] の 1 回（flags 0）・unlock 1 回で、反対 field の標本が旧値。別の Frame の src 2 つは dst・src[0]・src[1] の順（flags は 0・READONLY・READONLY）で unlock は逆順、src[0] と src[1] が同じ sid なら lock は 2 回。src の lock の hook で参照を 17 から 93 に変えると ZERO は 93。2 個目の lock が BUSY なら unlock は 1 個目だけ 1 回・格納 0・dst 不変・戻りは BUSY、3 個目なら unlock 2 回。dst の lock が IO なら src の lock 0・unlock 0・dst 不変。次の呼出しは、模型の adapter_gen が進んだ値を返す時（GX の adapter の故障）は STALE、同じ値を返す時（別の adapter の面の故障）は lock まで進んで、失われた面の lock の STALE。格納の後の unlock の失敗は上の表の行。 所有と面: 最後の src の plane が別の持ち主（desc が INVAL）・無い sid（STALE）・短い pitch（INVAL）なら、その rc で lock 0・dst と padding が不変。故障の後に取り直した GX で、lock が STALE を返す面は STALE、lock が通る面は成功。desc が通常 S に見える DRAW（lock が NOSYS）は check=1 が HOW_SW、check=0 が NOSYS で unlock 0。 実 HAL（gfx2_mpeg_prefix）: GX の外の raw の submit で src の plane に未完の書込みを作り、SDK の ZERO を呼ぶ。gfx2_lock の中の待ちが backend の fence_wait を 1 回呼び、その完了で fixture が参照を 17 から 93 に変え、dst が 93。GX の保存 f は 0 のままで fence_wait の KAPI は 0 回（借用 GX の保存 f の場合は 6e-1 で成功に替えてある。6e-2 が実 HAL に足すのは lock の待ちの場合だけ）。同じ fixture で、故障を記録した後に取り直した GX を使い、読取りの fence だけが失敗した通常 S の面（状態は IDLE、last_write は 0、last_read が失敗の区間）を見る: dst の成分の plane に置くと gfx2_lock が STALE で格納 0・面は不変、同じ面を src の plane に置く（dst は待つ fence の無い別の面）と READONLY の lock が通って復元が成功する。 → gx_sync を外す（待たずに復元する）／同期の失敗の後に復元する／2 個目の失敗で最初を返さない／共有 plane を READONLY で lock する／標本化を lock より先にする／unlock の失敗で残りを返さない／最後の desc の前に lock と格納を始める／desc の負を無視して別の持ち主の面に格納する／lock の負を無視して続ける。|
|6f-1（gfx2_mpeg_sdk に 1 つの場合。ゲストは PM）|userland/system/gfxdiag_mpeg.h の mpegdiag_run を、模型の上で実際の U と詳細4 の video_frame.c・video_draw.c に結んで通す（VIDEO_BLIT の extended は模型が 0 を返して引数を記録する）。13 の場合が全部 PASS、出力が 14 行で最後が `mpegdiag: PASS 13/13`、BLIT の src の幅が 17、面は全部返っている。VIDEO_BLIT の extended の模型が負を返すと、wide32 の行が FAIL で at=−1、present は 0 回、面は全部返り、出力は 14 行で最後が `mpegdiag: FAIL 12/13`、戻りは 1。照会（check=1）の戻りだけを変えた模型でも、その場合が FAIL で at=0。両機種の make all で gfxdiag に項目が入り、gfx2_gfxdiag_image が今のまま通る。 → 本体の期待の表の 1 B を変える（FAIL の行が出る）／読戻しの比較を省く／BLIT の負を無視する／照会の戻りを比べない。 ゲスト: 両機種のシェルで `gfxdiag mpeg` が同じ 14 行と、画面の (8,8) に同じ 17 列の像。|
|6f-2（gfx2_mpeg_export、新設 gfx2_mpeg_children。ゲストは PM）|host の子: 子に結んだ U の context・queue・surface と模型の KernelAPI で所有 GX を作り、先行描画を 1 件積む → 製品の像の欄125 に子の GX を渡す → 模型の記録が submit 1・fence_wait 1（その時に参照を 17 から 93）で、ZERO の出力が 93。Rust の bind と C の import の両方の道で同じ。gfx2_mpeg_export.py の XFAIL の文は、R1 の世代での製品の再包装（詳細8 の R1-2 が閉じる）だけにする。 gfx2_mpeg_children（PC-98。make gfxdiag-mpeg の後の 4 子の .map と .bin）: static の 2 子は map に mpeg_block.o と mpeg_idct.o があり、OS32X の shlib protocol が 0。shlib の 2 子は map に mpeg_block.o・mpeg_shape.o・mpeg_iq.o・mpeg_idct.o・mpeg_predict.o が無く、context.o・queue.o・surface.o と詳細4 の video_frame.o があり、__os32_shlib_dependency の記号があり、protocol が OS32_SHLIB_PROTOCOL。4 子とも GFX の印。libos32gui.elf に os32gui_gfx2_mpeg_block・gfx2_mpeg_block・mpeg_idct がある。 → shlib の子のリンクから libos32guil.a を外す（子へ実 wrapper をリンク）／sdk/guil/stub.c の依存の記号を落とす／C の番号を 124 にする（欄124 を呼ぶ。包装の時の mkshlib の照合で落ち、gfx2_mpeg_export が拾う）／原本の入口が渡された GX の代わりに別の GX の queue を同期する。 ゲスト（PC-98）: `gfxdiag mpeg` と mpegcs・mpegrs・mpegcl・mpegrl が同じ 14 行と同じ像。原本 /sys/lib/libos32gui.shlib を外した媒体では mpegcs・mpegrs が PASS、mpegcl・mpegrl は exec が起動を断り、子の出力は 0 行。|
|6f-3（ゲストは PM）|PowerMac の make all と make gfxdiag-mpeg で mpegcs.bin・mpegrs.bin ができ、map に mpeg_block.o があり、.bin に GFX の印がある（報告に載せる）。 ゲスト（PowerMac）: `gfxdiag mpeg` と mpegcs・mpegrs が PC-98 と同じ 14 行と同じ像（機種の間で文言と表示を揃える）。|

### 実装の依頼に添える送り項目

sol の照合 r3（2026-12-11）が枝番の依頼に添える物とした 3 件。本文の方針は変えず、依頼文にこの行を書く。

|枝番|添える事|
|---|---|
|6a-3|今の runner（tests/gfx/gfx2_mpeg_export.py の run_child）は、fixture の crate の .rlib だけを GCC に渡している。fixture の crate に os32api を path の依存で足したら、依存を含む staticlib を作って C の子に渡す形に替え、tests/support/fixtures/gfx2/Cargo.lock と、検査 gfx2_mpeg_export の入力（tests/registry.toml の sources に os32api の該当のソース）も更新する。|
|6a-3|bind の中の順（欄0 の成功の後に TABLE）は、欄0 の呼出しの中から観測できる。子が欄0 に差し替えた数える関数の中で sdk/rust/os32api/src/gui/stub.rs の is_bound を呼び、偽である事を見る。この確かめを子に足し、変異「init の前に TABLE を入れる形に戻す」を足すかどうかは任意。|
|6f-1|mpegdiag_run を模型の上で通す場合に、present_draw の模型にも負を注入する。wide32 の行が FAIL で at=−2、面は全部返り、出力は 14 行で最後が `mpegdiag: FAIL 12/13`、戻りは 1。|
|6e-1|(2026-12-13、sol の 6d のレビューの P3 2 件) gfx2_mpeg_predict の FRAME の予測は dct=0 だけを通すので、dct=1 で参照の格子が変わる退行を拾えない。奇数の物理行で dct だけを切り替え、同じ期待値と照合する。幅の変異は左の tap だけを制限していて、列 16 の比較で先に落ちる。両方の tap に同じ幅の制限をかけ、x=16・dx=1 の期待値 51 を先に照合する。6e-1 で gfx2_mpeg_predict を触る時に直す。|

## 6　既存検査と固定

|段|既存の入力・固定と追従|
|---|---|
|6a|tests/registry.toml（gfx2_abi） の gfx2_abi は既存ヘッダ・HeadInfo の配列幅を固定。新しい Block の size/offset は専用 fixture に加える。既存 80B op と段0の header=8B、ExtCaps=16B を維持。|
|6b–e|gfx2_batch_snapshot（tests/registry.toml（gfx2_batch_snapshot））、tests/registry.toml（gfx2_sync_lock）、tests/registry.toml（gfx2_backing_submit）の入力は旧 submit/lock。旧変異の照合点を保ち、新整数核を新 fixture の sources に直接登録する。|
|6e/f|tests/registry.toml（gfx2_caps_size）の短い出力と tests/registry.toml（gfx2_quarantine_owner）の故障処理を保つ。新しい能力表と失敗時の格納0・再送0は §5 で変異。両 CPU の make all、src_owner/build_sources/include_layers/link_layers、ppc_common_compile と新検査の --mutate を実装段で実施。|

上の 6e/f の行の「新しい能力表」は、SDK の HOW と rc の表（§2）を指す。装置の側の 360 の 4 欄は装置経路の再開の時の物で、6e・6f の検査には入れない。

### 枝番ごとの既存の検査

2026-12-11 の main で、.claude/skills/os32-touched-checks/touched_checks.py が引いた直接の一覧。基点の SHA では詳細3・M2・詳細4 が足した検査が増えているので、枝番の差分で引き直す。どの枝番も、新設・変更した検査の --mutate を完走する。sdk/rust/os32api/src と build/*.mk と tools/mkshlib.py は影響の選択が全件になる変更なので、全体は取り込みの CI（PM）が回す。

|枝番|触る既存の検査と固定の直し|
|---|---|
|6a-1|sys/hal/gfx/v2/extended.c を持つ 20 件（c_dialect・gfx2_cirrus_draw・gfx2_draw_abi・gfx2_gf_display・gfx2_gf_route・gfx2_mpeg_prefix・gfx2_mpeg_wait・gfx2_packed_core・gfx2_pc98_bind・gfx2_pc98_pixels・gfx2_pc98_window・gfx2_pegc_draw・gfx2_planar_budget・gfx2_planar_landing・gfx2_reserved_status・gfx2_trident_draw・gfx2_upload_copy・gfx_provider_boundary・include_layers・link_layers）と ppc_common_compile、sdk/rust/os32api/src/lib.rs を持つ kapi_sync・ring3_instructions。期待を直すのは 4 件。gfx2_draw_abi: receiver.c と probe.rs に型・定数・番号の照合、slots.c の長さの表（411・412・413 を足し、code 6 の正長を 412 に）と 360 の細分 20 値、expect の文、sources に新ヘッダと新 .rs、変異 4 件。変異 gfx2_reserved_first・gfx2_reserved_last・gfx2_reserved_length は文を残せば動かない。gfx2_reserved_status: code 6 の 8 B が INVAL、412 B が NOSYS で副作用 0 の場合を、今の code 1・2 の loop と同じ形で足す。gfx2_mpeg_prefix・gfx2_mpeg_wait: §4「先行 fixture の引き取り」の 6a-1 の直しと、expect・limits の文。extended.c を入力に持つほかの検査は code 6 を呼ばないので期待は動かない（回すだけ）。固定の gfx2_abi（既存ヘッダ・HeadInfo の配列幅）と 80 B の op、header 8 B、ExtCaps 16 B は変えない。|
|6a-2|新しい U の 3 ファイルを直に持つ検査は無い。gfx2_mpeg_prefix の runner（tests/gfx/gfx2_mpeg_prefix.py の U の並び）と sources に mpeg_block.c・mpeg_shape.c・mpeg_int.h を足す。U の並びを wildcard でなく名前で持つほかの runner（gfx2_draw_l0 ほか）は、gfx2_mpeg_block を呼ばないので足さない。build/sources/ownership.mk を持つ build_sources・collection_contract_regress・include_layers・link_layers・src_owner。両 CPU の archive に入るので ppc_common_compile と、U を入力に持つ c_dialect・ring3_instructions。|
|6a-3|tools/mkshlib.py を持つ gfx2_draw_abi・gfx2_mpeg_export・ring3_instructions、stub.rs・shlib.rs を持つ gfx2_mpeg_export・kapi_sync・ring3_instructions、build/libs.mk・build/programs.mk を持つ c_dialect・gfx_provider_boundary・include_layers・link_layers・kdebug_display・usb_stat、sdk/include/os32/os32_kapi_shared.h を持つ 85 件と sys/kern/mm/shlib.h を持つ 12 件（注釈だけの変更。回すだけ）。期待を直すのは gfx2_mpeg_export の 1 件: verify が受ける製品の表を (4,126) だけにし、r1_tools が写す入力から PROTO_RS を外して os32_gui_table.h を足し、子の期待（§5 の 6a-3）、expect・limits の文、sources に os32_gui_table.h と sdk/guil/stub.c、変異 5 件。gfx2_draw_abi は独立探針の定義（--gui-probe）の道を使うので、check_table の変更で期待は動かない。|
|6b・6c・6d|新設の検査だけ（gfx2_mpeg_iq・gfx2_mpeg_idct・gfx2_mpeg_predict）。ownership.mk の検査は 6a-2 と同じ。旧 submit と lock を入力に持つ gfx2_batch_snapshot・gfx2_sync_lock・gfx2_backing_submit は触らない（上の 6b–e の行）。|
|6e-1|U/mpeg_block.c を持つ gfx2_mpeg_shape・gfx2_mpeg_prefix（6a の戻りの期待を、正常な 420 の通常 S では HOW_SW・成功に直す。gfx2_mpeg_prefix の借用 GX の場合は、保存 f の待ち 1 回と復元の成功までをこの枝番で替える。gfx2_mpeg_shape の入口の場合は 422 と形の違反だけを残し、420 の戻りは gfx2_mpeg_sdk へ移す）、gfx2_mpeg_export（製品の欄125 の 420 の ZERO の期待。手組みの GX の模型に adapter_gen と surface_desc の欄を足し、desc が STALE を返す模型で STALE を見る）、gfx2_draw_abi（探針に核の走行。sources に U の核の 3 ファイル）。|
|6e-2|gfx2_mpeg_sdk・gfx2_mpeg_prefix（tests/support/fixtures/gfx2/gx_mpeg.inc に実 HAL の lock の待ちの場合を足すだけ。借用 GX の場合は 6e-1 で替えてある）。gfx2_mpeg_wait は触らない。|
|6f-1|詳細8 の gfx2_gfxdiag_image（回すだけ）、gfx2_mpeg_sdk（場合を 1 つ）、userland/system を入力に持つ c_dialect・ring3_instructions。|
|6f-2|gfx2_mpeg_export（host の子と XFAIL の文）、build/programs.mk・build/libs.mk・ownership.mk・userland/rust/Cargo.toml を持つ検査（6a-3 と同じ）、userland/deploy.yaml を持つ mucom88_player・opna_rhythm_pack・ppc_install_media（回すだけ）、c_dialect と ring3_instructions のプログラムの一覧。|
|6f-3|build/ppc-user.mk を持つ include_layers・link_layers（powermac）と ppc_common_compile。|

## 既存の直し (台帳の候補)

- 製品包装の `tools/mkshlib.py（parse_asm_table・check_table・main）` は GUI wire と export の版一致を要求し、`os32gui_*` だけを数える。詳細6 の 6a-3 で包装規則とともに [境目の表 v4](GFX_LIB2_SHARED.md) の S-P-2 に合わせる（詳細8 §2.6 が 6a の持ち物と決めた。直すのは版の照合の相手で、欄の名前が `os32gui_` で始まる規則は変えず、欄125 の名前を os32gui_gfx2_mpeg_block にする。§4「製品の export の定義」）。

## 段 0 への問い

0件。

## SHARED への問い

0件。

## 確定時の PM の反映 (sol の CHECK.r6 より)
- 部分 INVAL の後の同期の試験は、6a では「形の検査だけで NOSYS、flush・wait・kernel の呼出し0」、6e では「保存 f の wait→lock→復元の成功」を採点する。raw 359 の code 6 は 6a から正長 412B の NOSYS（S-L-6）。

**ユーザーの選択の反映 (2026-12-05)**　初期は MPEG を予約し NOSYS。後段で MPEG-2 の復元核をユーザーランドの描画ライブラリに置く。装置固有部は module に置く。

## シングルタスクの棚卸し (2026-12-06)
ユーザー指示 (2026-12-06)「設計書のシングルタスクで過剰な部分を訂正」による。本文は書き換え済み。

| 節 | 削った物 | 代わりに足りる物 |
|---|---|---|
| §2 公開入力 | SDK が cmd のローカルコピーを取ってから使う規定 | 呼出しの間は値が変わらないので、呼び手の Block を直に読む |
| §2 能力、実行順、失敗 | kernel の resolver・video_hold の取得と逆順返却、必要 fence の記録の照会、待ちの後の Frame 一式の再解決、行ごとの CPU end の通知 | SDK が desc で形を1回確かめ、本人の gfx2_lock が既存の gfx2_cpu_begin で面の fence を待つ。完了の通知は unlock |
| §2 能力、実行順、失敗 | scan/pend との重なりの BUSY、V/G の pool の未結線の判定を MPEG の側で持つ事 | lock が通る面なら復元できる。lock の負 rc をそのまま返す |
| §2 能力、実行順、失敗 | 部品の動画表の取得と解除の寿命の規定（版・size・text の検証を前提にした物） | 部品の読み込み時の module ABI の世代の照合。装置経路は再開の時に見直す |
| §4 | 4b の fixture で video_hold・video_own_holds の欄を固定する規定、VIDEO_MPEG の consumer の登録 | ソフト復元は kernel に状態を持たないので、登録も停止口も要らない |
| §4 | 装置経路の参考宣言（caller_access・snapshot・待ち後の再照合を持つ mpeg_plan_block・mpeg_run・mpeg_caps） | U/mpeg_int.h の内部宣言だけ。装置経路の宣言は再開の時に書く |
| §4 最初の段の fixture | UPLOAD・BLIT・レイヤー・MPEG の R/W の hold を同じヘッダで組む行、LOST の通知を取得組へ届けて逆順に返す行 | 共有 plane の1回の読書きの lock、待ちの故障で IO と unlock |
| §5 | 待ちの間に USER の係数を書き換える行と「待ち後に係数を再読」の変異 | 入力は入口の検査の後も変わらない |
| §5 追加 fixture | writer 待ち中に Ref を失効させる行、pend_sid・scan_sid の BUSY の行、GF の登録寿命で旧 callback の呼出しを数える行、--wrap=gfx2_cpu_end で行ごとの通知を採る行、USER/WM のコピー回数を数える行 | 画素・番兵・返り値の行で足りる |

### 埋めた欠け
- §2 能力、実行順、失敗: ソフト復元はユーザーランドと決まっていたが、手順は旧 HAL 案の参照値しか無く、SDK がどの順で何を確かめるかが未決だった → SDK の順（形の検査 → desc → 先行描画の待ち → lock → 復元 → unlock）を本文に書いた。
- §2 能力、実行順、失敗: raw 359/360 と SDK の返り値のどちらを表が指すかが曖昧だった → check=1・check=0 の列は SDK の gfx2_mpeg_block の返り値、360 の4欄は装置経路を出す段の値と決めた。それまで raw 360 は S-R-1 の予約の値のまま。
- §2 能力、実行順、失敗: 「必要な plane の直アクセスが未結線」の判定の持ち主が無かった → lock の成否で決め、lock の負 rc をそのまま返す。
- §2・§4: 6a の公開から 6e の実体までの戻り値と、raw の code 6 の正長を切り替える担当が無かった → 6a は SDK が形の検査だけで HOW_NOSUPPORT／NOSYS、kernel は extended.c の予約の 1 行を正長 412B に差し替える。6e は通常 S の plane だけを復元し、ほかは HOW_NOSUPPORT／NOSYS。旧世代の GX は 6e の入口の gfx2_adapter_gen の照合 1 回で STALE、unlock の失敗は最初の負 rc。
- §4: 6e が詳細4の4b（V/video.h）を待つ依存になっていた → ソフト復元は4a の動画面の割当だけに依存する。
- §5: 別の持ち主の面の返り値を BUSY と書いていたが、SDK から見えるのは desc と lock の rc → 既存の rc のままと決めた。

### 後で削る候補（実装済みのコードと試験）
コードと試験はこの棚卸しでは直していない。
- tests/registry.toml の gfx2_mpeg_wait: resolver・stop_lost・逆順解除の結線を待つ期待 RED だけ（詳細4 と同じ物）。変異 gfx2_mpeg_wait_read_only は残す。
- tests/registry.toml の gfx2_mpeg_prefix の変異 gfx2_mpeg_prefix_lose_io_fence: STALE の後の query での切り分けに依る（持ち主は S-Q-2、詳細3）。

外す枝番（2026-12-11）。gfx2_mpeg_wait の期待 RED は 6a-1 が外す（raw の 412 B が NOSYS になる所で、旧案の結線を待つ文も消える）。gfx2_mpeg_prefix_lose_io_fence は詳細3 の F-2 が外す（詳細3 §6 の F-2 の行）。gfx2_mpeg_prefix の期待 RED「6a: USER and WM reject 412-byte MPEG」は 6a-1、gfx2_mpeg_export の子の期待 RED は 6a-3 が外す。

## 今の main への埋め直し (2026-12-11)

この文書は 2026-12-05 の main 3e9748338 に合わせて書いた（最初の段の host の fixture と変異だけが main にある）。その後 K1c・K1a・K1b（全提供者）・L0・詳細3 の段 A と B-1 が main に入り、HAL の 359 の入口、SDK の GX、製品の表の包装の形が変わった。実装に出す前に、sol が読み取りだけで照合した「実装に出したら止まる所」30 件（~/os32-tmp/run/gfx2-d6-gaps/GAPS.md。リポジトリの外）を、設計者が今の main（5868cf5cd）のコードで確かめて 1 回で埋めた。ユーザー決定 2026-12-06（実装者に設計を埋めさせない）による。確定本文の方針（復元の核はユーザーランド、命令の単位、公開の入力の形と 412 B、raw の予約の値）・ユーザー決定・境目の表の公開の形は変えていない。足したのは、形の検査の中身、照会と lock の対象、戻りの順、内部宣言の単位、枝番の割り付け（6a を 3 つ、6e を 2 つ、6f を 3 つ）、製品の export の定義の置き場、6f の診断と子の作り、検査の割り付け。sol が「今のまま出せる」と判定した 6b・6c は本文を変えず、登録と検査名だけを足した。ユーザーへの問いは 0 件（故障の後の戻りは 2026-12-11 のユーザー決定で STALE の形に確定。§2「故障と LOST」の変更点の行）、境目の表と段0 への問いも 0 件のまま（S-L-6 の「kernel を呼ばない」は gfx2 の口を呼ばない意味、S-P-2 の「C/Rust import」の C は新設の libos32guil.a と読んだ。どちらも表の文は変えない）。

本文に書いてあった形を、今の実物に合わせて直した所は 4 つ。
- 422 は形の検査までで、面を照会しない（手順 1 の文のとおり）。§5 の変異「面検査前に422を拒否」は「422 で面を照会する」に替えた。
- §5 の「LOST の adapter は IO」を外した。SDK が adapter の状態を読む口は無く、GX の adapter が LOST になれば世代が進んで STALE になる。故障を検出した当回の IO は今のまま。これは公開の戻りの変更で、ユーザー決定 2026-12-11「STALE に変える (推奨)」で確定した（§2「故障と LOST」の変更点の行）。
- 6a の「kernel の呼出しは 0」は gfx2 の口の事にした。入口の gx_live は USER で caller_identity を 1 回呼ぶ（S-Q-2 の呼び手の照合と同じ）。
- 製品包装の直しの持ち主を「詳細8 の 6a」から詳細6 の 6a-3 に直した（詳細8 §2.6 の決めに合わせた）。

ほかの詳細から詳細6 に送られた物の受け皿。
- 詳細3 §2.3 手順 8 と §4 の F-2（同期の規則が借用 GX・MPEG の呼び手にも同じ変更で効く）→ §2「先行描画の同期の戻り」、§4「着手の基点」、§5 の 6e-2。変異 gfx2_mpeg_prefix_lose_io_fence を外すのは F-2。
- 詳細8 §2.6「shlib の表」（表の版と wire の版を分ける変更は詳細6 の 6a の持ち物）→ §4「製品の export の定義」と 6a-3。
- 詳細8 §4 の M2c-1（gfxdiag は userland/system）と §6 の M2b-5・M2b-6（gfx2_mpeg_export の版 3・125 欄）→ §4「6f の診断と 6 子」、§4「先行 fixture の引き取り」の 5 行目。
- 詳細8 の R1-2（gfx2_mpeg_export の R1 の再包装の期待）は、詳細6 からは送る側。6f-2 が XFAIL の文を R1 の製品の再包装だけに絞り、R1-2 が閉じる。
- 詳細1・2 から詳細6 への直接の送りは無い（境目の表の行を経る物だけ）。

詳細4・5 に属する物（この文書では決めず、送る）。
- 詳細4 の 4a: 公開の型の名前とファイル（GFX2_VideoRef・GFX2_VideoFrame、os32_gfx2_video.h、gfx2_video.rs）、gfx2_video_create・gfx2_video_free、U の video_frame.c。gfx2_draw_abi の探針に gfx2_video を取り込む 1 行（6a-1 の probe.rs は gfx2_mpeg の前にそれを要る。4a が足していなければ同じ形で 1 行足す）。
- 詳細4 の 4b: 待ちの故障の rc を IO に揃える所（S-I-3。sys/hal/gfx/v2/fence.c の gfx2_cpu_begin の側）。6e は lock の rc をそのまま返す。
- 詳細4 の 4e: gfx2_video_blit と U の video_draw.c、gfxdiag の動画の項目（mpeg の項目はその後ろに並べる）。
- 詳細5 へ送る物は無い（MPEG のソフト復元は kernel に状態を持たない。S-I-7）。

|GAPS|直した箇所|決めた事|
|---|---|---|
|01|§4「先行 fixture の引き取り」の 1 行目、§5・§6 の 6a-1|raw の USER と WM の期待は 6a-1 が替える。412 B が NOSYS、8・411・413 B が INVAL、読むのは header だけ。360 の基本 6 と細分は gfx2_draw_abi の slots.c で照合し、期待 RED を外す。|
|02|§4「先行 fixture の引き取り」の 1・2 行目、§5 の 6a-2・6e-2|実 HAL の fixture は USER の所有と借用のまま使う。常駐の GX は service 表の模型の gfx2_mpeg_sdk で通す。lose_io_fence は F-2 が外し、forget_empty・retain_suffix・early_band_flush と INVAL の基礎の場合は残す。|
|03|同 3・4 行目、§5 の 6a-1・6e-2|gfx2_mpeg_wait は kernel の待ちの順の検査として残し、6a-1 が raw の期待と旧 RED を直す。SDK の lock の種別・逆順・2 枚目の失敗は gfx2_mpeg_sdk の場合と変異。|
|04|同 5・6 行目、§5 の 6a-3・6f-2|独立探針は包装の道具の対照として残す。子の製品の bind は 6a-3 で成功の期待にし、実画素は 6f-2。R1 の世代の製品の再包装は詳細8 の R1-2。|
|05|§4「着手の基点」|基点は詳細3 の B-2〜F-3d、M2-統合、詳細4 の 4a〜4e が入った SHA。§2 の同期の前提は F-2 の後の queue.c で、先行 fixture は直された後の形を受け取る。|
|06|§2「公開の置き場と依存」、§4 の 6a-1|Frame と Ref は 4a の公開の型を受け取り、定義し直さない。新ヘッダの取り込みと Rust の use・pub mod を決めた。fixture の独立の入力は raw の入力だけに使い、公開ヘッダと _Static_assert で結ぶ。|
|07|§2「入口の照合とポインタ」、手順 0|6a は gx_live（USER は caller_identity 1 回）と NULL の照合だけで、gfx2 の口は 0 回。6e から adapter_gen を足す。cmd の範囲は確かめない。|
|08|§1 の表、§4・§5 の 6a-1|差し替えるのは command_bytes の code 6 の 1 行。読むのは header だけで、担当は結ばず、副作用は 0。|
|09|§2 の番号のマクロと値、§5 の 6a-1|20 値を C と Rust の照合で固定する。raw の基本 6 の全欄 0 と細分の INVAL・出力不変は、slots.c の別の入力で固定する。|
|10|§4「登録の規則」と枝番の表|U の .c は wildcard と OWN_COMPILE（pc98・powermac）を枝番ごとに足す。6a の入口は archive の記号で確かめ、map は 6a-3 の libos32gui.elf と 6f の子で見る。|
|11|§4「製品の export の定義」|stub.rs に SHLIB_EXPORT_VERSION＝4 を置き、bind はそれを渡す。GUI wire の版と INIT は M2 の値のまま。|
|12|同|定義の正は stub.rs の定数の 1 か所。原本の表と C の定数は mkshlib が照合する。.shlib の依存に stub.rs と os32_gui_table.h を足す。|
|13|同|export の記号は os32gui_gfx2_mpeg_block、公開名はどのリンクでも gfx2_mpeg_block。Rust の import は stub.rs、C の import は新設の libos32guil.a。欄0 は Rust が今の bind、C が os32gui_bind。|
|14|§4「U/mpeg_int.h の内部宣言」と座標の分担|view の w・h は成分の標本、step と byte はバイト、plan の rows は成分の MB の高さ。行の写しと端複製は mpeg_predict、(i,j) の切り詰めと格納は mpeg_block.c。|
|15|§2「成分の MB と必須区画」|MB の幅と高さを分け、422 の色差は 8×16。block 0 は上側 8 行で、SPLIT16x8 の区画は常に 0。tap の規則は全 F で同じ。|
|16|§2「使う plane」|desc は dst と使う src の Frame の全 plane（最大 9 回）、lock は成分の plane だけ（最大 3 回）。成分に当たらない plane の失効と形の不一致は採点し、lock の状態は採点しない。|
|17|§2「重なりの規則」|通常 S は sid と backing が 1 対 1 なので sid の一致で足りる。同一 Frame は 36 B の一致。1 つの Frame の 2 plane に同じ sid は INVAL。|
|18|§2 の戻りの表と 422 の段落、§5 の「形式能力 → 実面」|422 は形の検査までで面を照会しない。Ref の失効・別の持ち主・短い pitch は 422 の戻りに出ない。|
|19|§2 の戻りの表（先に当たる順）と「故障と LOST」、§5 の「有効→故障→次の呼出し」|順は gx_live → GX の世代 → 形 → desc（rc・世代・形）→ 通常 S → 同期 → lock。GX の adapter の LOST は世代が進むので STALE に出る（別の adapter の面の故障は面ごとの lock の rc）。check=1 は lock の状態を見ない。旧本文の「LOST の adapter は IO」からの変更はユーザー決定 2026-12-11 で確定。|
|20|§2「先行描画の同期の戻り」、§5 の 6e-2|gx_sync の戻りをそのまま使う。NOSYS が解けた時は復元、解けない時は NOSYS、INVAL の次回は保存 f を 1 回待ってから復元。|
|21|§2「故障と LOST」|6e は lock の rc を写し替えない。IO に揃える所は fence.c の側で、持ち主は詳細4。受入は IO を返す backend だけ。|
|22|§2「通常 S でない面」|通常 S の定義は pool と usage の 2 つのまま。S に置いた DRAW は check=1 が HOW_SW、check=0 が lock の NOSYS。常駐は欄9〜11 で plane を作って返す。|
|23|§2 の手順 3・4 と戻りの表、§5 の「格納→unlock の失敗」|格納 0 は desc・同期・lock の失敗に限る。unlock の失敗は残りも返し、最初の負 rc を返し、画素は復元後の値。|
|24|§5「§5 の行の割り付け」「枝番ごとの受入」|各行を核・実 SDK・ゲストに割り付け、検査名・枝番・変異の置き場を決めた。|
|25|§4「6f の診断と 6 子」|入口は通常像の gfxdiag mpeg。6 子は受入用で、gfxdiag は起動しない。BLIT と表示は本体の最後。|
|26|同、§4 の 6f-2・6f-3 の行|6 子の名前・ソース・リンクの並び・包装・登録を列挙した。|
|27|同、§5 の 6f-2|子の GX をそのまま欄125 に渡す。欄0 の後の通常の呼出しは欄4 で、欄124 は使わない。17→93 は host の子、map の記号は gfx2_mpeg_children。|
|28|§4「製品の export の定義」、§5 の 6a-3・6f-2|子の protocol は依存の記号から付く（Rust は stub の関数、C は libos32guil.a）。短表と旧版は host の子が像を書き換えて拒否を見る。原本なしはゲスト。R1 は R1-2。|
|29|§5 の K0a の行と割り付け|K0a の証跡は main の gfx2_draw_abi。6f は採点し直さず、6f の子・XOR の探針とは別の物として扱う。|
|30|§5 の冒頭、§6|6e・6f の採点は SDK の HOW と rc と raw の予約の値まで。0221・ほかの ID・細分の実能力は装置経路の再開へ渡す。|

指摘の文言より踏み込んで決めた所（照合の時に見る所）。
- 形の検査を U/mpeg_shape.c に分け、結果を struct mpeg_shape で受ける形にした（15・16 を満たす検査が 6a の「mpeg_block.c 約 20 行」に入らないため。U の新しいソースは 5 つになる）。
- desc の対象を Frame の全 plane にした（§2 の「dst と使用する src を詳細4の通常面形式で検査する」と、空ブロックの「宛先全 Ref」に揃えた）。
- 6e の入口の adapter_gen を形の検査より前に置いた（旧 GX の STALE が INVAL・422 の戻りより先に返る）。
- LEVEL の scale の受理する集合を値で並べた（H.262 表 7-6 の 2 列の和）。
- plan の rows を「成分の MB の高さ」と決めた（確定本文に単位が無かった）。
- C の import を新しい archive（sdk/guil の libos32guil.a）と公開ヘッダ（os32_gui_table.h）にした。入れる口は bind・欄4・欄125 の 3 つだけ。
- 6f の本体のヘッダ（userland/system/gfxdiag_mpeg.h）、13 の場合、出力の文言、子の名前（mpegcs・mpegrs・mpegcl・mpegrl）を決めた。受入の入力として signed-ac（[1]＝−65）を 1 つ足した。13 件の寸法・tap・初期値・期待は §4「6f の診断と 6 子」の表に固定した（field-split と dual-prime の入力は式で書ける形に選んだ）。
- struct mpeg_shape に有効な標本の数（count）の欄を足した（空の判定に使う）。
- 枝番の順を 6a-1 → 6a-2 → 6a-3 →（6b・6c・6d）→ 6e-1 → 6e-2 → 6f-1 → 6f-2 → 6f-3 にした（6b〜6d は 6a-3 と並行可）。

### 照合 r1→r2 の変更 (2026-12-11)

sol の照合 r1（要修正。P1 6・P2 1）の直し。踏み込んだ決め 8 件のうち 6 件は可で、要修正の 2 件（故障の後の戻り、6f の診断）は下の行で直した。

- P1　INTRA を空扱いにしない: 空の判定を有効な標本の数にした。struct mpeg_shape に count を足し、手順 5 は count が 0 の時だけ（§2「成分の MB と必須区画」、§4 の内部宣言と入口の断片、§5 の 6a-2・6e-1）。
- P1　field 参照の行数: Frame の h ではなく成分の格子の高さ ch で数え、参照の格子の行数が 0 なら INVAL（§2「形の検査」の 6、§5 の 6a-2）。
- P1　別の adapter の面の故障: 次回の STALE は GX の adapter が失効した時に限ると書いた。別の adapter の面の故障の後は面ごとの lock の rc。旧本文の「LOST の adapter は IO」からの変更を公開の戻りの変更として明記し、ユーザー決定待ちの 1 行を置いた（§2「故障と LOST」と戻りの表、§5 の「有効→故障→次の呼出し」と 6e-2）。
- P1　短表・旧版の拒否の採点: Rust は fixture の binder が見る resolve の Err と欄0 の未呼出し（製品の bind は戻りを持たず refuse で終了）、C は負の rc（§5 の 6a-3）。
- P1　借用 GX の gfx2_mpeg_prefix の切替え: 製品の戻りが変わる 6e-1 で「保存 f の待ち 1 回 → 復元の成功」まで替える。6e-2 は実 HAL の lock の待ちの場合を足すだけ（§4「先行 fixture の引き取り」と枝番の表、§5・§6 の 6e-1・6e-2）。
- P1　wide32 の面の寿命: wide32 の dst と参照は場合の終わりに返さず、BLIT と present の後に返す（§4「6f の診断と 6 子」の本体の順）。
- P2　13 件の固定: 寸法・成分・位置・tap・初期値・戻り・期待の byte を表にした。初期値の埋め方、比較の範囲、at= と rc= の数え方も決めた（同）。

反論は 0 件。

故障の後の戻り（上の 3 行目の「ユーザー決定待ち」）は、2026-12-11 のユーザー決定「STALE に変える (推奨)」で STALE の形に確定した。§2「故障と LOST」の変更点の行をその記録に替え、ユーザーへの問いを 0 件に戻した。

### 照合 r2→r3 の変更 (2026-12-11)

sol の照合 r2（要修正。P1 2・P2 3）の直し。r1 の直しのうち空の判定・成分の高さ・枝番・wide32 の寿命・13 件の入力の固定と、count の採用、ユーザー決定の反映は可（13 件の期待は sol が式で一致を確かめた）。

- P1　故障の後に復元できる面の条件: 「失われていない通常 S」を「lock が通る面」に揃えた。IDLE のままでも失敗の区間の fence を待つ lock は STALE。読取りの fence だけが失敗した面（dst なら STALE、src なら成功）を 6e-2 の実 HAL の場合に足した（§2「故障と LOST」、§5 の 6e-2）。
- P1　Rust の拒否の採点: 短表と旧版のそれぞれで、製品の stub.rs の bind を子から呼び、refuse の終了（kprintf 2 回と sys_exit(−1)）と欄0 の数え 0 を見る。欄0 は子が数える関数に差し替える（§5 の 6a-3）。
- P2　bind の中の順: 6a-3 が、欄0 の成功の後に TABLE へ表を入れる順に直す（S-P-2。§4「製品の export の定義」）。
- P2　最後の BLIT と present の失敗: wide32 を最後の場合にし、BLIT か present が負なら wide32 を FAIL にする。面は成否に依らず返し、出力は 14 行で終わる（§4「6f の診断と 6 子」の本体の順、§5 の 6f-1）。
- P2　rc= と照会の不一致: check=1 だけの不一致も FAIL。rc= は FAIL を決めた回の check=0 の戻りに固定し、dequant-inter は違った回で止める（§4 の「比較」）。

反論は 0 件。

### 照合 r3 の後の直し (PM 決定 2026-12-11)

sol の照合 r3 は、r2 の 5 件を全部可とし、P1 を 1 件（§5 の受入の表の 1 行が本文の規則に揃っていない）残した。PM 決定で、その 1 行を直して確定とし、照合はもう回さない。

- P1　§5 の「有効→故障→次の呼出し」の行を、§2「故障と LOST」の規則（lock が通る面は復元できる。読取りの fence だけが失敗した IDLE の面は dst に置くと STALE、src に置くと成功）に揃えた。
- 送り項目 3 件（6a-3 の runner が依存を含む staticlib を子に渡す事と Cargo.lock・検査の入力の更新、6a-3 の is_bound による TABLE の公開の観測、6f-1 の present_draw の負の注入）を、§5 の「実装の依頼に添える送り項目」の表に書いた。
- §5 の 6a-3 の行の「外から TABLE を見る口が無い」を直した（is_bound で観測できる。変異の追加は任意）。
- 状態行を、埋め直しの確定に直した。
