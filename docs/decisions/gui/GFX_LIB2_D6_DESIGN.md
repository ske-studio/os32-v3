# 詳細6 r6　MPEG-2 のブロック復元

> 出所: gfx-lib2 の d6/DESIGN.final.md（2026-12-05、fable reviewer 全体承認、P1 0件）。
> 状態: **現行 (2026-12-05)** — 確定 (fixture 先行) (2026-12-05、境目の表 SHARED v4 に合わせた r6、sol の確かめ CHECK.r6、PM が末尾の行を反映)。実装の最初の段は host の fixture と変異だけ。

基点 main `3e9748338`。

## r5→r6 の変更

- P1-1・2　先行描画は [境目の表 v4](GFX_LIB2_SHARED.md) の S-Q-1・S-Q-2。満杯 flush と部分 INVAL の後の空 queue を §4 の fixture で区別する。
- P1-3・4　4b の宣言と writer 故障通知は [境目の表 v4](GFX_LIB2_SHARED.md) の S-I-1〜S-I-3・S-I-7。実 wait の復帰後に reader を読む位置を採点する。
- P1-5・6　製品包装は [境目の表 v4](GFX_LIB2_SHARED.md) の S-P-1・S-P-2。既存の包装ツールの欠けを台帳候補にまとめた。
- P2　K0a は独立探針、6f は製品の子の先行描画から復元・読戻しまでを採点する。
- payload の取得、登録段、部品の寿命は [境目の表 v4](GFX_LIB2_SHARED.md) の該当行を引く。参照には表末尾「確定」の補いを含む。

完了条件は、詳細4で作った 4:2:0 面に対し、両機種の SDK 入口から既知の係数・参照画素を与え、§5 の全ベクトルの復元バイト、能力と失敗時の面状態が一致すること。命令単位は一成分の 8×8。マクロブロックの構文解析、逆走査、参照ピクチャの管理、DC 予測と動きベクトルの復号は呼び手が担当する。表示は詳細4・5に渡す。

## 1　実物の確認

|所在・版|確認した境目|
|---|---|
|sdk/include/os32/os32_gfx2.h（GFX2_Op・GFX2_SurfaceDesc・gfx2_check_op・gfx2_submit・gfx2_present）、sys/hal/gfx/v2/surface.c（gfx2_surf_get・gfx2_surface_create・gfx2_surface_desc）|既存の GFX2_Op は80B、GFX2_SurfaceDesc は単一面。詳細4 §10・§2 の Frame（36B）・Ref（8B）と面割当、段0 A 節 の slot 359/360 と番号6を用いる。以下の型・入口・能力細分は新設。|
|sys/hal/gfx/v2/surface.c（gfx2_surf_get）、sys/hal/gfx/v2/submit.c（surface）、sys/hal/gfx/v2/fence.c（gfx2_cpu_begin・gfx2_cpu_end）|既存 lookup の他 owner は INVAL。詳細4の本人照合で BUSY を返す。cpu_begin は面の fence を待ち、cpu_end は書込完了を通知する。|
|sys/dev/pci/pci_decode.h（PCI_DEVICE_NV44A）、sys/dev/video/geforce/gf_v2_ops.c（check）（check）,190–251,282–291（emit）|NV44A の device は 0221。現 emit は2D転送・描画、kick/fence があっても MPEG の command/data を作る入口は無い。|
|sys/platform/pc98/gfx_selector.c（g_backend_list）、sys/dev/video/of_fb/backend_of_fb.c（saved・of_fb_bind）|PC-98 の選択装置と PowerMac の scanout は異なる。動画の通常面にはユーザーランドの共通整数実装を載せる。両 CPU の SDK 名・入力・誤り・格納バイトは共通。|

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
int gfx2_mpeg_block(GX *g, const GFX2_MpegBlock *cmd);   /* 359、同期 */
```

Rust 側は同名の #[repr(C)] struct。Tap の ref（r#ref）,parity は u32、dx,dy は i32。Block の h は GFX2_ExtHeader、dst は GFX2_VideoFrame、src は [GFX2_VideoFrame;2]、単独 W 欄は u32、tap は [[GFX2_MpegTap;2];2]、coeff は [i16;64]、matrix は [u8;64]。FFI は extern "C" { pub fn gfx2_mpeg_block(g:*mut GX,cmd:*const GFX2_MpegBlock)->i32; }。以下の内部宣言だけ Block を GFX2_MpegBlock の typedef とする。
C マクロ・Rust u32 定数は同名同値。共通接頭辞 GFX2_MPEG_ の後は COMPONENT_{Y,CB,CR}=0..2、PICTURE_{FRAME,TOP,BOTTOM}=0..2、DCT_{FRAME,FIELD}=0..1、PRED_{INTRA,FRAME,FIELD,SPLIT16X8,DUAL_PRIME}=0..4、STAGE_{LEVEL,DEQUANT,ZERO}=0..2（いずれも記載順）。ref は未使用=0、src 添字+1、block は下記の位置番号。
check@8、dst@12、src@48、mbx@120、scale@152、tap@156、coeff@220、matrix@348。64項は v×8+u の自然順。check は0/1。番号・正長は [境目の表 v4](GFX_LIB2_SHARED.md) の S-L-0・S-L-6。SDK は GX の生存・session と所属を照合し、不正ポインタ・header・check は INVAL。cmd のローカルコピーを使い、先行描画との同期は [境目の表 v4](GFX_LIB2_SHARED.md) の S-Q-1・S-Q-2、公開 fence の判定は S-F-1〜S-F-4 を引く。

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

pred と picture の合法な組、区画 k、参照の基準行 b を下表に固定する。ベクトルは参照成分の格子の半標本単位で各 tap が独立。呼び手が動き予測器・f_code・dual-prime の導出、色差の格子への変換（420 では対応する luma ベクトルを各軸2でゼロ方向に除算）を済ませる。field 垂直成分は field 行の半標本単位。派生済みベクトルを HAL が再導出しない。

|pred|picture、区画と参照|
|---|---|
|0 INTRA|全 picture。全 tap/src が0。|
|1 FRAME|frame のみ。k=0、b=y、frame 参照で parity=0。|
|2 FIELD|frame なら k=y%2、field なら k=0。b=floor(y/2)。各区画で独立に参照 field を選ぶ。|
|3 SPLIT16x8|field のみ。k は floor(y/2)−Y0 が n/2 未満なら0、以上なら1。b=floor(y/2)。色差は4行ずつ、Y は8行ずつ。|
|4 DUAL_PRIME|frame なら k=y%2、field なら k=0。b=floor(y/2)。各区画の tap 0 は同 parity、tap 1 は反対 parity の予測。両方必須、個別の ref・dx・dy を使う。|

pred 1..3 は区画ごとに tap 0 だけ（前または後）、または tap 0 と1（前後平均）。当該成分ブロックのクリップ後の有効 (x,y) が選ぶ k の集合だけを必須区画とする。他の区画・未使用 tap・どの有効 tap にも指されない src の全欄は0。空ブロックでは inter も全 tap/src が0。通常の二方向は tap 0=前、1=後。方向ごとに ref が指す Frame を使い、ref が同じでも parity とベクトルは共有しない。使用 field の parity=0/1、参照 field の有効行が0なら INVAL。dx,dy は符号付き16bit範囲を I で渡す。

座標 (2x+dx,2b+dy) の各軸を床除算で整数位置と余り0/1に分ける。各タップ位置を有効な成分幅・参照格子高さに端複製してから、field の行 t を物理行 2t+parity に写す。水平または垂直半画素は (a+b+1)/2、両軸半画素は (a+b+c+d+2)/4。二つの予測は各々の補間後に (p+q+1)/2。最後に同じ物理位置に対応する IDCT 残差を一度足す。

### 能力、実行順、失敗

C の GFX2_MPEG_CAPS_FORMAT(F)、GFX2_MPEG_CAPS_STAGE(F,S) と Rust の同名 const fn は [境目の表 v4](GFX_LIB2_SHARED.md) の S-R-2・S-R-4 の番号を使う。以下の raw 能力表・HAL 手順は旧 HAL 実体案の参照値。予約中の raw 口は NOSYS、out 不変。SDK のソフト実装によって raw の now_sw を立てない。

|照会対象|10de:0221 の hw,now_hw,now_sw,exact|その他の PC-98 提供者・PowerMac|
|---|---|---|
|F=5、DEQUANT / ZERO|1,0,1,1（IDCT/MC または MC）。exact は整数 SW が担う。|0,0,1,1|
|F=5 LEVEL、または F=3,4 の全 stage|0,0,1,1。LEVEL の処理全体に IQ が要る。|0,0,1,1|
|F=1,2、全 stage|0,0,0,0。422 は本命令の復元対象外。|0,0,0,0|

|F と入力（有効世代、本人、故障なし）|360 の4欄|359 check=1|359 check=0|
|---|---|---|---|
|1,2 の正常な422 Frame（詳細4の packed セル・未使用 Ref=0）、正常な Block 構文|0,0,0,0|HOW_NOSUPPORT=0|NOSYS|
|既知 F で不正な寸法・pitch・Ref 配置・未使用欄|上表（面を取らない）|INVAL|INVAL|
|3..5 の正常な通常 S の組|上表|HOW_SW=1|成功0|
|正常な3..5で必要な plane の直アクセスが未結線|上表|HOW_NOSUPPORT=0|NOSYS|

422 でも同じ component/block/picture/pred/stage の構文検査を行う。区画の計算だけ色差 MB 幅8・高さ16とし、色差 block=0 は上側8行と定義する。能力0の入力では画素を読まない。失効・排他・故障は下記の公開 rc が優先する。

359/360 の caller は [境目の表 v4](GFX_LIB2_SHARED.md) の S-C-1、snapshot と結果コピーは S-I-5。MPEG の planner と整数核は取得済みの Block を読む。

1. [境目の表 v4](GFX_LIB2_SHARED.md) の S-I-1 に従い全 operand を解決し、§2 の alias・参照 parity を検査する。宛先 backing がいずれかの head の scan_sid または pend_sid と重なれば BUSY。形式・pool の可否はその後に判定する。
2. planner は使用 Frame の全 Ref の形・状態を検査する。ブロックの使用 plane について通常 S、linear、本人の領域、安定な kva、有効行末、read/write 権を確認する。NV12 は byte 単位で読取り・書込みし隣の byte を保存できること。V は生バイト書戻しの機種別条件、G は map_as/map_va（kva=NULL）と完了同期が本段では未結線なので、必要な plane が V/G なら HOW=0。必要 fence の記録を次項で確認してから check=1 の how を返す。作業領域確保・wait・書込み通知は0。
3. [境目の表 v4](GFX_LIB2_SHARED.md) の S-I-2 で必要な f の記録を調べ、既知失敗は IO。check=1 は未完了でも how を返す。実行で未完了があれば異なる Frame を dst、src 添字順に各1回取得する。未完了0なら取得・解除・wait は0。SW は CPU access 開始、HOW=0 は待ち専用を選ぶ。再解決では元 Frame 一式について alias・parity を含めて検査し、対象 Ref の fresh view を返す。経路なしは必要な待ちが成功してから NOSYS。停止通知は [境目の表 v4](GFX_LIB2_SHARED.md) の S-I-3・S-I-7、終了と資源の寿命は S-O-1〜S-O-3。
4. 全待ち成功後に初めて参照を標本化し64画素帯で復元、各有効行の選択 byte だけを格納する。CPU end の rect はセル座標とし、実際に書いた行区間ごとに gfx2_cpu_end(dst,GFX2_CPU_W,&row_rect) で完了通知。読取専用 end は不要。begin は所有を取らず、格納前の失敗では CPU end は0、Frame の保持だけを返す。IO 時は再送0。表示・present・新規 fence は発行しない。
5. 空ブロックにも同じ header・係数・ゼロ欄・宛先全 Ref・世代・本人・scan 排他・形式/pool の検査を適用する。正常な420通常 S なら HOW_SW／実行0。有効な読書きは0件なので fence 待ち・標本化・格納・end はいずれも0。422・未結線 pool は空でも HOW=0／NOSYS。

装置能力の取得と解除は [境目の表 v4](GFX_LIB2_SHARED.md) の S-R-5。GF の query は PCI ID が 0x022110de で上表の hw=1 の組に該当する場合だけ1を返す。

## 3　部品の大きさ（見積もり）

後段の復元核の text/rodata 約5–8 KiB（IDCT 定数128 Bを含む）は両 CPU のユーザーランドライブラリに計上する。SDK wrapper と型検査は約0.3 KiB。各像の map で核の配置を確認し、kernel の入口・面転送分は BUDGET に従い段ごとに実測する。

## 4　変更ファイルと段

U=userland/lib/gfx/v2。復元核は両 CPU の SDK archive に登録する。PC-98 の shlib でも同じ実装を使う。
詳細6が4bの最初の fixture で詳細4と S-I-1 の video_hold（取得した plane と寿命）・video_own_holds（借用 items と件数）の欄を固定し、以後 MPEG は同じ V/video.h を使う。

### 実装の最初の段　順序 + host の fixture の試験

この段で作るのは次の host fixture と変異だけ。実装前に入力・観測点・期待値を固定し、各担当段で記載の実体をリンクして同じ fixture を通す。

|順序と host の投入点|観測する結果|落とす変異|
|---|---|---|
|L0 の実 queue.c を 4e と 6a にリンクし、所有 GX で満杯 flush → 空 queue → 借用 GX で同期|USER/WM とも空 queue の submit 0、保存 f の wait 1、その後に各 extended 1。根拠は [境目の表 v4](GFX_LIB2_SHARED.md) の S-Q-1。|件数0で保存 f を消す。|
|実 submit の HW prefix → 副作用前 INVAL → 空 queue → MPEG 同期|当回は INVAL・再送/extended 0。同じ登録の prefix f を保持した経路で次の同期が wait してから復元する。根拠は [境目の表 v4](GFX_LIB2_SHARED.md) の S-Q-2。|INVAL で未完了 f を捨てる。|
|4b で UPLOAD W・BLIT/レイヤー R・MPEG R\|W・待ち専用の各呼出元を同じヘッダで組む → 同一 Frame の反対 field を予測|宣言と呼出元は [境目の表 v4](GFX_LIB2_SHARED.md) の S-I-1・S-I-2。MPEG は共有 plane の両依存を各1回待ち、反対 field の元標本を保つ。|共有を R のみにする。|
|同期 MPEG が dst/src を取得 → 実 writer wait で故障 → HAL の LOST 処理 → 待ち復帰|元 a/ag・失敗 backing に対する通知1、src → dst の各1返却、IO。復帰後の reader 読み・待ち、追加解除、標本化・格納・end は各0。根拠は [境目の表 v4](GFX_LIB2_SHARED.md) の S-I-3。|部分 IO だけを通知する、reader を停止判定前に読む、通常出口でもう一度解除する変異を個別に落とす。|
|6a の PC-98 の製品包装 → R1 の再包装 → ELF の該当 text と export 欄を比較|[境目の表 v4](GFX_LIB2_SHARED.md) の S-P-1・S-P-2 に照らして各像を検算する。|wire 版との一致を要求する、欄125を落とす、欄125を別 symbol に向ける。|
|6f の shlib 子の所有 GX に先行描画 → 製品欄125 → 復元|host の待ち完了時だけ参照画素を17から93に変える。ZERO の出力93、子の queue の submit・wait 各1。両ゲストの実製品で §5 の読戻しを行う。根拠は [境目の表 v4](GFX_LIB2_SHARED.md) の S-P-2。|原本の wrapper が別の空 queue を使う。|

|段（各0.5–1日）|ファイルと境目|
|---|---|
|6a、4の Frame・4e の共通同期受入・K0a・L0・M2 製品表 後|新設 sdk/include/os32/os32_gfx2_mpeg.h 約55行、新設 sdk/rust/os32api/src/gfx2_mpeg.rs 約50行。新設 userland/lib/gfx/v2/mpeg_block.c 約20行。内部宣言 U/mpeg_int.h 約35行をこの段で置く。PC-98 の static/shlib と PowerMac の static に同じ入口を登録。|
|6b、6a後|新設 U/mpeg_iq.c 約45行。新設 mpeg_iq(const Block *, short out[64]) は LEVEL の DC・飽和・mismatch を確定。|
|6c、6bと並行|新設 U/mpeg_idct.c 約55行。新設 mpeg_idct(const short in[64], short out[64]) は固定表と2パスの純整数関数。|
|6d、6b/cと並行|新設 U/mpeg_predict.c 約120行。新設 mpeg_predict(plan,x,y) は解決済み plane と §2 の tap から1標本を返す。plan は新設内部型で Frame の解決済み base/pitch・寸法・pred を持つ。|
|6e、詳細4の4a/4b と6a–d後|U/mpeg_block.c に検査・予測・残差加算・格納を結ぶ。SDK が先行描画の完了を待ち、本人の面の lock が返す va/pitch を使い、処理後に unlock する。ソフト復元のための raw 359/360 実体は追加しない。|
|6f、6e・4e・詳細8の gfxdiag 後|§5 の能力・復元ベクトルを登録し、先行 fixture を製品と結ぶ。両像の gfxdiag で読戻す。|

以下の旧6eの HAL 内部宣言と raw 359/360 の順序・変異は装置経路を検討する際の参照。ユーザーランドの復元核には caller_access、kva、kernel の面構造体を渡さない。

装置経路の参考宣言。ソフト核の view は本人の lock で得た領域・pitch と §2 の成分配置から構成する。
```c
struct mpeg_view { struct gfx2_surf *surf; u8 *base; u32 pitch,w,h,step,byte; };
struct mpeg_tap { struct mpeg_view src; u32 parity; int dx,dy; };
struct mpeg_part { u32 count; struct mpeg_tap tap[2]; };
struct mpeg_plan {
    const Block *cmd; struct mpeg_view dst; struct mpeg_part part[2];
    struct gfx2_rect write[8]; u32 rows,how;
};
int mpeg_plan_block(u32 a,u32 gen,const struct caller_access *caller,
                    const Block *snapshot,struct mpeg_plan *out);
int mpeg_run(u32 a,u32 gen,const struct caller_access *caller,struct mpeg_plan *plan);
u8 mpeg_predict(const struct mpeg_plan *plan,u32 x,u32 y);
int mpeg_caps(u32 a,u32 gen,const struct caller_access *caller,u32 code,GFX2_ExtCaps *out);
```
planner の戻り値は成功0または公開負 rc。359 の check は成功時 plan.how、実行は mpeg_run の0または負 rc。360 は mpeg_caps の0または負 rc。mpeg_run は snapshot と書込行から (i,j)・区画を得る。待ち後の再照合では最新 view を使う。S では step=1、NV12 色差は2で byte=Cb:0/Cr:1。

6f の make gfxdiag-mpeg はPC-98 の C/Rust × static/shlib の4子と PowerMac の C/Rust × static の2子を作る。static 子は各言語の診断 object・CRT・製品 SDK archive、shlib 子は診断 object・CRT・GUI import stub と L0 の context/surface/queue/transfer、4a の video_frame、USER raw KAPI とその SDK 依存をリンクする。shlib 子の MPEG wrapper は登録原本から呼ぶ。C は CRT の kapi、Rust は os32_init 後の api_ptr() を bind と準備用 wrapper に渡す。子が所有 GX と面を作り、同じ GX で先行描画と復元を行い、本人の lock で va/pitch に従って有効 byte と番兵を読み、unlock・free・close する。PC-98 は build/libs.mk・build/programs.mk、PowerMac は K0a が提供する build/ppc-user.mk の媒体生成を使う。

## 5　受入項目 → 順序・host fixture・変異

各行は独立した期待値で判定する。係数・画素の期待列を製品関数で生成しない。 raw 359/360、kernel hold・CPU end を直接採点する行は装置経路向けの参照条件。後段のソフト復元は SDK の入口で係数・画素・番兵と同期を採点する。

|受入と投入順|判定|落とす変異|
|---|---|---|
|LEVEL→飽和→mismatch→IDCT|intra DC=1024、他0 で係数末尾が1、64画素すべて128。inter q=±3,W=16,scale=4 は ±14。intra DC=1、末尾 q=2047,W=16,scale=4、他0 は末尾8188→2047→2046（飽和前の和8189は奇数で反転が起きず、誤順では2047）。極値で −2048/2047、正負の末尾反転も係数段で検査。|飽和前に mismatch、または intra に128を加算。|
|純粋 IDCT と公開 DEQUANT を別々に投入|純粋核の全ゼロ、DC=±8 は全点0,±1。AC[u=1,v=0]=64 の各行は 11,9,6,2,−2,−6,−9,−11。転置入力はその列。公開 inter は DC=±9 のみ（奇数和）、参照100で64 byte が101/99。DC=8 は INVAL、dst 不変。ZERO は参照だけ届く。|行列転置、偶数和を通す、ZERO の残差を1に固定。|
|fence 完了→負ベクトル・半画素・二方向→残差|参照の四隅 0,0,0,1 で斜め半画素0、もう一方が2なら平均1（二段丸めなら1と2）。別例 p=1,q=2 の平均は2。端の −1/2 は端値。DC 残差を加え上下限で飽和。|2段の半画素丸め、負位置をゼロ方向除算、平均後の +1 を削除。|
|frame picture の frame/field DCT × FRAME/FIELD 予測|交互行の予測面・上/下で異なる DC を使い、Y の16行を物理座標で照合。色差の8行は連続。dct だけ、pred だけを変えた各列も検査。|予測の parity を DCT から導出。|
|field picture top/bottom → SPLIT16x8|上半/下半で反対 parity と異なる dx/dy、前後両方向の4 tap を変える。Y の8+8、色差の4+4が独立、反対 field と padding は旧値。|区画1で区画0のベクトルを再利用。|
|DUAL_PRIME の frame 両区画・top/bottom field|一方の寄与だけ変えて同 parity/反対 parity の各予測を照合。FIELD と DUAL_PRIME の第2 field は、先に書いた同一 Frame の第1 field を反対 parity で読む（DUAL_PRIME の同 parity tap は別 Frame）。第1 field と NV12 相方は旧値。同一 plane の同 parity は INVAL。|反対 parity を同 parity に固定。|
|I420→YV12→NV12、奇数寸法の最終 MB|同じ Cb ブロックで3形式の有効 Cb のみ一致。Cr、最終行末、隣 MB を番兵と照合。|Cb/Cr を逆にするか UV を語で上書き。|
|全 USER snapshot→最後の operand 検査→待ち→初回格納|待ちで USER の係数・tap を変更しても旧値。最後の src が別 owner、失効、短い pitch、待ち失敗の各例で dst・padding・新規 fence が不変、格納/end/再送0。|待ち後に係数を再読、最後の待ち前に格納。|
|360→359(check=1)→359(check=0)→詳細4 BLIT|各 F/stage と device 0221/その他で §2 の4欄、実面 SW または NOSUPPORT、非対応実行 NOSYS。照会で flush・待ち・dirty が0。実行結果を同じ Frame で blit。|IQ の hw を1、または slot360 の hw を実面 HOW_HW として採用。|
|両ゲスト SDK→同じ復元・readback|PC-98/PowerMac の C/Rust で size/offset、符号付き AC、NV12 の UV 生バイト、同一誤りコードを照合。|係数を一律 little endian として読む。|
|K0a 独立探針、両言語、PC-98 は両リンク・PowerMac は静的|探針自身のリンク map と実呼出しを照合する。shlib は本人 API で探針の欄0 init が成功してから探針を呼ぶ。|本人 API を渡さず init する。|
|6f PC-98 製品4子、登録あり → 原本なしの新規起動|map で準備・読戻し用 SDK と static 実 wrapper／shlib import・原本の実 wrapper を識別。登録ありでは shlib 子の欄0 init 各1 → 通常 GUI 呼出し → §4 の先行描画 → 欄125 → static と同じ復元バイト。原本なしは static だけ成功し shlib 子の入口回数0。短表と旧版も個別に拒否。|子へ実 wrapper をリンク、欄124を呼ぶ、短表を受理、子の依存 protocol を落とす。|

|追加 fixture の順序|期待値|落とす変異|
|---|---|---|
|有効→故障→次の呼出し|359/360 の旧 gen は STALE、有効 gen の既知 LOST は IO。359 の必要 fence の記録済み失敗は両 check で IO。実行中の wait が世代を進めた当回は IO、次回旧 gen は STALE。別例では未完了の check=1 が HOW_SW、wait/hold=0。当回の待ちで故障記録なしに世代だけを失効させると STALE。各失敗は dst・360 out 不変、格納/end/再送0。|内部 STALE を素通し。|
|先行 write fence→初回 read|待ち完了時に参照面を17から93に変更し ZERO の格納は93。未完了0なら取得・解除・wait 各0。待ちありの dst と異なる src は各1取得、成功・待ち失敗・再照合失敗で逆順各1解除。2個目取得失敗では最初だけ1解除。共有 plane は R/W 一組で各必要 f を1回待つ。|標本化を先行、必要 hold を省略、無待ちで余計に hold、2個目取得失敗で最初を返さない変異を独立に落とす。|
|W の writer 待ち中に Ref を失効、同 sid の新面に別 reader f|故障記録なしは STALE、planner の既知失敗検査は別計数。writer 待ちから復帰して出口まで旧/新 reader の読取り・待ち各0、両面の fence 欄更新・store/end は0。有効対照は fresh reader を1回待つ。HOW=0 の有効対照は必要な両 f の待ち後 NOSYS、begin/end・記録更新0。|旧 s のまま reader を読む、再解決前に記録を消す、有効 W で fresh last_read の待ちを飛ばす、経路なしで begin する（各変異を独立に投入）。|
|本人→別 owner→resident|USER 本人と WM 表 extended の本人 resident は同じ格納。各 GX の check=1/0 を通し USER wrapper と WM 表の submit/wait/query/extended を別々に計数、選択外は常に0。互いの面は BUSY。resident は USER copy 回数0、USER は resident コピー0。|caller を現在 USER に固定。|
|host で通常 V の pend_sid のみ設定→解除→scan_sid のみ設定|各状態で同一 backing の別 sid 宛の照会・実行は BUSY、別 backing の通常 V 宛は HOW=0／NOSYS。格納・present は0。|pend_sid または scan_sid の比較を個別に外す。|
|形式能力 → 実面、GF の登録寿命|422 の正常/不正は §2 の表で照合する。[境目の表 v4](GFX_LIB2_SHARED.md) の S-R-5（末尾「確定」を含む）の最初の拒否時に旧 callback 0。検証済みの新登録で他 ID → 0221 を試し、新 callback と §2 の hw 欄を照合する。|旧 callback を呼ぶ、kind のみで hw=1、面検査前に422を拒否。|
|符号化幅32・表示幅17|列16=19、列17=83。x=16,dx=2 の FRAME/ZERO は83。表示 src は幅17で BLIT。|表示端16へ複製。|
|片区画→空ブロック|field DCT の Y、SPLIT の Y は選択 k だけ有効。w=h=1 の frame/Y/block=3 は tap/src が全0で成功、wait/read/store/end=0。非ゼロの未使用 tap または壊れた dst は INVAL。|全 MB の tap 必須、または空なら無検査。|
|USER/WM、所有/借用で先行 submit の IO・途中 NOSYS → 同期|[境目の表 v4](GFX_LIB2_SHARED.md) の S-Q-2・S-F-1〜S-F-4 を適用し、元登録の query と prefix 内外の wait 回数、未受理分の再送回数、MPEG の発行回数を別計数する。完了確認済みの prefix と失敗 f を別に投入する。|別登録で照会、完了確認済み f を再 wait、別の未完了 f を飛ばす、failed_upto の上限だけで失敗扱いする。|
|6e host のリンクで --wrap=gfx2_cpu_end|wrapper は転送前に (sid,access,rect) とその時点の全 dst 行を採取し、実 end に転送する。番兵と異なる復元値で frame/field・端クリップ・NV12 を試し、各行の通知時に対象 byte が既に期待値、相方と padding は旧値、通知列は実書込順の各有効行 (x,y,width,1) に各1回。空・失敗時は0。|対象行の格納前へ end を移す、rect.y を1ずらす、width を1増やす変異を独立に落とす。|
各段で tests/registry.toml に host32 の sources と変異を登録する。6a は ABI・照会番号・GX/flush の fixture、6b は飽和→mismatch、6c は純粋 IDCT の行/列・負残差、6d は予測/区画/丸め。6a の ABI 変異は tap の区画/寄与を転置するものと coeff の開始位置をずらすものを別々に落とす（区画と寄与で値を変える）。6e は実際の SDK の面取得・完了待ちと6b/c/dを組み、書込み・解放を照合する。6f は両ゲストで製品 SDK から読戻し、同じ画素と番兵を確認する。各段の登録検査と --mutate の完走で判定する。

## 6　既存検査と固定

|段|既存の入力・固定と追従|
|---|---|
|6a|tests/registry.toml（gfx2_abi） の gfx2_abi は既存ヘッダ・HeadInfo の配列幅を固定。新しい Block の size/offset は専用 fixture に加える。既存 80B op と段0の header=8B、ExtCaps=16B を維持。|
|6b–e|gfx2_batch_snapshot（tests/registry.toml（gfx2_batch_snapshot））、tests/registry.toml（gfx2_sync_lock）、tests/registry.toml（gfx2_backing_submit）の入力は旧 submit/lock。旧変異の照合点を保ち、拡張口・plane 解決・新整数核を新 fixture の sources に直接登録する。|
|6e/f|tests/registry.toml（gfx2_caps_size）の短い出力と tests/registry.toml（gfx2_quarantine_owner）の故障処理を保つ。新しい能力表と失敗時の格納・通知・再送0は §5 で変異。両 CPU の make all、src_owner/build_sources/include_layers/link_layers、ppc_common_compile と新検査の --mutate を実装段で実施。|

## 既存の直し (台帳の候補)

- 製品包装の `tools/mkshlib.py（parse_asm_table・check_table・main）` は GUI wire と export の版一致を要求し、`os32gui_*` だけを数える。詳細8 の6aで包装規則とともに [境目の表 v4](GFX_LIB2_SHARED.md) の S-P-2 に合わせる。

## 段 0 への問い

0件。

## SHARED への問い

0件。

## 確定時の PM の反映 (sol の CHECK.r6 より)
- P2・§4 137／§5 204・部分 INVAL 後の同期試験が復元成功までを期待する一方、6a の 359 は予約枝（S-L-6）・fixture の行の追加として、6a は保存 f の wait→正長 359 の NOSYS、6e は同じ順で実復元成功を採点する。

**ユーザーの選択の反映 (2026-12-05)**　初期は MPEG を予約し NOSYS。後段で MPEG-2 の復元核をユーザーランドの描画ライブラリに置く。装置固有部は module に置く。
