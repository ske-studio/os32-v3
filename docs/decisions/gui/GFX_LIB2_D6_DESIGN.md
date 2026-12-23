# 詳細6　MPEG-2 のブロック復元

> 状態: 確定 (2026-12-16、U71・U72 の直し)
> PC-98・PowerMac とも C と Rust から libos32gfx2.a を静的にリンクする。

完了条件は、詳細4で作った 4:2:0 面に対し、両機種の SDK 入口から既知の係数・参照画素を与え、§4・§5 の対象ベクトルの復元バイト、能力と失敗時の面状態が一致すること。命令単位は一成分の 8×8。マクロブロックの構文解析、逆走査、参照ピクチャの管理、DC 予測と動きベクトルの復号は呼び手が担当する。表示は詳細4・5に渡す。

### 前提で扱わない場合

前景は 1 本で、切替は協調点に限る。次の場合への備えや試験は加えない。

- desc → lock → 格納の途中で他者が面を変える。
- 同じ GX を同時に使う。
- bind に再入する。
- sid が一周する。
- 面の提供者が実際と異なる bytes を返す。
- 装置の故障で待ちが負になる、応答が途絶える、相手が停止する。

確保の失敗、アプリの誤った引数、終了、mode の切替は通常の経路で扱う。

## 1　実物の確認

|所在・版|確認した境目|
|---|---|
|sdk/include/os32/os32_gfx2_mpeg.h、sdk/rust/os32api/src/gfx2_mpeg.rs|§2 の公開型と宣言。Frame と Ref は詳細4 の動画面の型を共用する。|
|sys/hal/gfx/v2/extended.c、userland/lib/gfx/v2/mpeg_block.c|raw の予約と SDK の入口は別。基点では SDK は形の検査まで実装済み。|
|sys/hal/gfx/v2/surface.c、lock.c、fence.c|面の所属と世代は desc、参照と格納の同期は本人の lock と unlock を使う。|
|sys/dev/pci/pci_decode.h（PCI_DEVICE_NV44A）、sys/dev/video/geforce/gf_v2_ops.c（check）,190–251,282–291（emit）|NV44A の device は 0221。現 emit は2D転送・描画、kick/fence があっても MPEG の command/data を作る入口は無い。|
|sys/platform/pc98/gfx_selector.c（g_backend_list）、sys/dev/video/of_fb/backend_of_fb.c（saved・of_fb_bind）|PC-98 の選択装置と PowerMac の scanout は異なる。動画の通常面にはユーザーランドの共通整数実装を載せる。両 CPU の SDK 名・入力・誤り・格納バイトは共通。|

### 0221 への帰属と能力

メーカーの GeForce 6200 AGP 欄には MPEG-2 の加速がある。製品名の照合に加え、envytools f102b82 docs/hw/pciid.rst:561、docs/hw/gpu.rst:93,221 の PCI ID・チップと、Mesa 633e786 の MIT 実装 src/gallium/drivers/nouveau/nouveau_video.c（以下 M）:510–520,610–614,771–779 の対象世代、IDCT/MC の入口、NV12 の配置条件を照合する。[NVIDIA PureVideo 製品表 p.1](https://www.nvidia.com/docs/CP/11036/PureVideo_Product_Comparison.pdf) MIT の Nouveau c03c1a1 nvkm/engine/device/base.c:677–699,3288 の NV44A 装置表から nvkm/engine/mpeg/nv44.c:192–201 の MPEG engine に至る。Mesa の M:542–554 は MPEG object を作成して成功を検査し、:779–815 は64整列の linear NV12 面、:411–453 はマクロブロックを単位に発行する。今回の復元は共通 SW で行う。

|操作|手本の順と採否|
|---|---|
|IDCT・MC|M:104–129,148–171,294–322,450 以下でブロック係数、DCT 配置、予測モードから列を組み、M:81–95 で command/data の offset・長さを設定して検証後に EXEC。NV12 の IDCT/MC に物理能力あり。別形式の直接入力や厳密な丸めの HW 一致はこの手本から認定しない。|
|逆量子化（IQ）|envytools 同版 rnndb/vdec/vpe/mpeg_cmd.xml:42–55 の IDCT_ENABLE に対し IQ_ENABLE の適用範囲は NV17:NV31。0221 では量子化済み入力の IQ を常に SW 前処理とし、独立した証拠を得るまで HW 能力に数えない。|
|field と分割|同 XML:112–132,176–195 は DCT の行配置と予測の field・split を別々に指定する。M:294–322 に frame/field picture ごとの分岐がある。公開入力でも係数の配置と予測の選択を独立させる。|

装置経路を再開する場合の能力は S-R-5 に従う。hw は 10de:0221 の NV12 の DEQUANT・ZERO のみ 1、now_hw は 0、now_sw と exact は 420 のみ 1。6e・6f の採点対象は SDK と raw の予約値まで。

## 2　公開入力・実行境界

段0の W/I は4B、native endian。Frame は詳細4の GFX2_VideoFrame。行列と係数を値として埋め込むので、USER ポインタは命令先頭の一つだけ。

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
check@8、dst@12、src@48、mbx@120、scale@152、tap@156、coeff@220、matrix@348。64項は v×8+u の自然順。番号・正長は [境目の表 v4](GFX_LIB2_SHARED.md) の S-L-0・S-L-6。

C は sdk/include/os32/os32_gfx2_mpeg.h（GNU89）、Rust は sdk/rust/os32api/src/gfx2_mpeg.rs。raw の独立入力 tests/support/fixtures/gfx2/mpeg_block_input.h は公開型と size・offset を照合する。

```c
/* sdk/include/os32/os32_gfx2_mpeg.h（GNU89）。番号は S-R-2・S-R-4 の B(5,F,0) と stage の加算 */
#define GFX2_MPEG_CAPS_FORMAT(F)   (0x10500ul + ((unsigned long)(F) << 4))
#define GFX2_MPEG_CAPS_STAGE(F, S) (GFX2_MPEG_CAPS_FORMAT(F) + (((unsigned long)(S) + 1ul) << 16))
```

Rust の const fn も同じ式。

g は gfx2_draw_enter・gfx2_draw_attach・gfx2_draw_borrow_display のハンドル。呼び手は呼出し中、cmd の 412 B を読める状態に保つ。SDK は同じアドレス空間で直接読む。

### 係数と復元値

|stage|入力・順序|
|---|---|
|0 LEVEL|逆走査済み signed level（−2047..2047）。intra DC のみ予測復元と精度乗算済みの係数（0..2047）。matrix は全項 1..255、scale は H.262 表7-6で code 1..31 に対応する線形/非線形の展開済み値。DC を除き q が intra なら 2q、inter なら 2q+sign(q)（sign(0)=0）を matrix×scale 倍し、32でゼロ方向に除算。DC を含め各項を −2048..2047 に飽和。総和が偶数なら最後の項の最下位 bit を反転。次に IDCT。|
|1 DEQUANT|逆量子化・飽和・mismatch 済みの signed 係数 −2048..2047。係数和が偶数なら照会・実行とも INVAL。scale と matrix は0。IQ と mismatch を再適用せず IDCT へ渡す。|
|2 ZERO|符号化されない inter ブロック。coeff、scale、matrix は0、残差は全0。予測だけ行う。intra 指定は INVAL。|

復元式の出所は H.262 の逆量子化・IDCT・予測。整数 IDCT の公開丸めは以下で固定する。[ITU-T H.262 §7.4–7.6、Annex A](https://www.itu.int/rec/T-REC-H.262)

T[x,u] は 16384×c(u)×cos((2x+1)uπ/16) の最近整数、c(0)=1/√2、他は1。実装では 8×8 の定数表を収録。行0は 11585,16069,15137,13623,11585,9102,6270,3196。行パス A[v,x]=Σu coeff[v,u]T[x,u] は signed32、列パス S=Σv A[v,x]T[y,v] は乗算前から signed64。中間丸めなし。出力は floor((S+2^29)/2^30) を −256..255 に飽和。符号付き負数の右シフトに依存しない。intra はこれを 0..255 に飽和（DC の +128 は加えない）。inter は予測値を加えてから 0..255 に飽和する。

### 係数の配置と予測区画

原点は位置の検査後に計算する。MPEG-2 の Frame.w/h は復元・参照する符号化標本の全範囲。表示矩形は別に保持し VIDEO_BLIT の src で切り出す。部分面を渡した時の端複製はこの API の規則（H.262 §6.1.2、§7.6.3.8–7.6.4）。

picture=0 frame、1 top、2 bottom。dct=0 frame 配置、1 field 配置。field picture は1を指定。mbx,mby は当該 picture 内のマクロブロック番号。原点 X0・Y0 は下の「成分の MB と必須区画」に従う。block は Y の左上・右上・左下・右下=0..3、色差は0。各 IDCT 出力 (i,j) について bx=(block%2)×8、by=floor(block/2)×8。x=X0+bx+i、物理 plane 行 y は次表。右端・下端の部分 MB は有効な成分標本だけ格納。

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
|3 SPLIT16x8|field のみ。k は floor(y/2)−Y0 が nh/2 未満なら0、以上なら1。b=floor(y/2)。420 色差は4行ずつ、Y は8行ずつ。|
|4 DUAL_PRIME|frame なら k=y%2、field なら k=0。b=floor(y/2)。各区画の tap 0 は同 parity、tap 1 は反対 parity の予測。両方必須、個別の ref・dx・dy を使う。|

通常の二方向は tap 0=前、1=後。方向ごとに ref が指す Frame を使い、ref が同じでも parity とベクトルは共有しない。

座標 (2x+dx,2b+dy) の各軸を床除算で整数位置と余り0/1に分ける。各タップ位置を有効な成分幅・参照格子高さに端複製してから、field の行 t を物理行 2t+parity に写す。水平または垂直半画素は (a+b+1)/2、両軸半画素は (a+b+c+d+2)/4。二つの予測は各々の補間後に (p+q+1)/2。最後に同じ物理位置に対応する IDCT 残差を一度足す。

### 形の検査と使う plane

手順 1（下の「能力、実行順、失敗」）の中身。純粋な関数 mpeg_shape（U/mpeg_shape.c、6a-2）が次の順に見て、最初の違反で INVAL を返す。面と kernel には触れない。F=1..5 の全部が同じ検査を通る。

|順|見る物|規則（外れは INVAL）|
|---|---|---|
|1|header・check|h.code＝6、h.bytes＝412、check は 0 か 1。|
|2|dst の Frame|fmt は 1..5、w・h は 1..65535。Ref の配置は F=1,2 が p[0] だけ、F=3,4 が p[0]・p[1]・p[2]、F=5 が p[0]・p[1]。使う Ref は sid が非 0、使わない Ref は sid・gen とも 0。1 つの Frame の中で同じ sid を 2 つの plane に入れない。|
|3|番号の欄|component 0..2、block は Y が 0..3 で色差が 0、picture 0..2、dct 0..1（field picture は 1）、pred 0..4、stage 0..2。pred と picture の組は「係数の配置と予測区画」の表（FRAME は frame だけ、SPLIT16x8 は field だけ）。ZERO と INTRA の組は不可。|
|4|位置|mbx＜ceil(w/16)、mby＜ceil(P/16)。P は frame picture が h、top field が ceil(h/2)、bottom field が floor(h/2)。|
|5|係数|「係数と復元値」の各 stage の条件。LEVEL の scale は 2..62 の偶数と 1・3・5・7・64・72・80・88・96・104・112。|
|6|区画と tap|下の「成分の MB と必須区画」。必須区画は tap 0 が必須（ref は 1 か 2）で、tap 1 は任意（DUAL_PRIME は必須）。有効な tap（ref が非 0）は parity が 0 か 1、dx・dy が −32768..32767 で、指す src は dst と同じ fmt・w・h、Ref の配置も 2 と同じ規則。pred＝FRAME の tap は parity＝0。field 参照（pred 2〜4）の tap は、参照の格子の行数 (ch＋1−parity)/2（切捨て。ch は下の表の成分の格子の高さ）が 1 以上である事。0 なら INVAL（h＝1 の Y の parity＝1 と、h＝2 の 420 の色差（ch＝1）の parity＝1 は不可）。DUAL_PRIME は、field picture なら tap 0 の parity が宛先（picture−1）と同じで tap 1 が反対、frame picture なら区画 k の tap 0 の parity が k で tap 1 が 1−k。必須でない区画・使わない tap・どの有効 tap にも指されない src は全欄 0。INTRA と空ブロックは全 tap・全 src が 0。|
|7|重なり|下の「重なりの規則」。|

**成分の MB と必須区画。** 幅 nw と高さ nh を成分の標本で表す。

|F と成分|MB の幅 nw × 高さ nh（成分の標本）|成分の格子 cw × ch（ch は frame の行数）|
|---|---|---|
|全 F の Y|16 × 16|w × h|
|F=3,4,5 の Cb・Cr|8 × 8|ceil(w/2) × ceil(h/2)|
|F=1,2 の Cb・Cr|8 × 16|ceil(w/2) × h|

X0＝nw×mbx、Y0＝nh×mby。各 (i,j) の x と物理行 y は「係数の配置と予測区画」の表の式（色差の行は F=1,2 でも Y0+by+j、field picture は 2(Y0+by+j)+(picture−1)）。x＜cw かつ y＜ch の (i,j) が有効な標本で、0 件なら空ブロック（空の判定は有効な標本の数で行う。INTRA は必須区画が無いが、有効な標本があれば空ではない）。inter の必須区画は有効な標本が選ぶ k の集合。k は上の pred の表に従う。422 の色差の block 0 は上側の 8 行なので SPLIT16x8 では常に k=0。

**重なりの規則。** 通常 S は sid と backing が 1 対 1 なので sid の一致で判定する。
- src[0] と src[1] は、同一でも sid を共有してもよい（読むだけ）。
- 「同一 Frame」は、Frame の 36 B（fmt・w・h と 3 つの Ref の sid・gen）が全部同じ事。
- dst のどれかの plane の sid が、使う src のどれかの plane の sid と同じなら INVAL（成分に依らず、plane の位置が違っても同じ）。ただし次を全部満たす時だけ許す: field picture で、その src が dst と同一 Frame で、その src を指す全部の有効 tap の parity が宛先の parity（picture−1）と反対。DUAL_PRIME の同 parity の tap（tap 0）は、この条件から別の Frame を指す事になる。

**使う plane。** 照会（desc）する plane と、lock して読書きする plane は次のとおり。

|F|成分 → 読書きする plane と byte|1 つの Frame で desc する plane|
|---|---|---|
|3 I420|Y は p[0]、Cb は p[1]、Cr は p[2]。1 標本 1 B。|p[0]・p[1]・p[2]|
|4 YV12|Y は p[0]、Cb は p[2]、Cr は p[1]。1 標本 1 B。|p[0]・p[1]・p[2]|
|5 NV12|Y は p[0]。Cb は p[1] のセルの byte 0、Cr は byte 1（1 セル 2 B）。|p[0]・p[1]|

- desc の対象は、dst の Frame の全 plane と、有効な tap が指す各 src の Frame の全 plane（Frame が詳細4 §2 の通常面の形である事を成分に依らず確かめる。空ブロックは src を使わないので dst の全 plane だけ）。並びは dst、src[0]、src[1] の順で、各 Frame の中は p[0] から。先に出た sid と同じ sid は desc し直さず、その Ref の gen を先の desc の世代と比べる。
- lock は dst、src[0]、src[1] の順に、使う成分の plane だけを取る。同じ sid は共用し、dst は読書き（flags 0）、読むだけの面は GFX2_LOCK_READONLY とする。

### 能力、実行順、失敗

raw gfx2_extended の code 6 は正長 412 B で NOSYS、誤長は INVAL。読むのは header のみ。raw gfx2_ext_caps は基本 6 の全欄が 0、細分は INVAL（[境目の表](GFX_LIB2_SHARED.md) S-R-1）。SDK は raw の拡張口を通らない。

HOW_NOSUPPORT は 0、HOW_SW は 1。以下で対にした戻りは check=1／check=0 の順。次の順で最初に該当する戻りを採る。6a-2 では手順 0 の世代照合を行わず、形の検査を通れば全形式で HOW_NOSUPPORT／NOSYS。以下は 6e 以降の手順。

6e の次の4口は同じ GX の GX_CALL を通す。USER は KernelAPI の gfx2_*、常駐は WmGfx を使う。引数は `GX_CALL(g, adapter_gen, g->a, &now)`、`GX_CALL(g, surface_desc, sid, &desc)`、`GX_CALL(g, lock, sid, flags, &va, &pitch)`、`GX_CALL(g, unlock, sid)`。6a-2 の gx_live は USER で caller_identity を使うが gfx2 の口は呼ばない。

0. gx_live(g) で生存と所属を確認する。NULL は INVAL、閉じた系統と USER の所属違いは STALE。次に cmd が NULL なら INVAL。GX_CALL の adapter_gen で g->ag と違えば STALE。既存の口の負の rc はそのまま返す。
1. mpeg_shape を通す。正常な F=1,2（422）は面を照会せず check=1 で HOW_NOSUPPORT、check=0 で NOSYS。
2. 「使う plane」の順で gfx2_surface_desc の rc、Ref の世代、詳細4 §2 の形を照合する。負の rc はそのまま、世代違いは STALE、形の違いは INVAL。Y は w×h、色差は ceil(w/2)×ceil(h/2)。NV12 の p[1] は RGB565、ほかは INDEX8。pitch は行バイト以上で有効行末が bytes に収まること。全 plane の照合後、通常 S（pool が GFX2_POOL_SYSMEM、usage に GFX2_USE_SCANOUT がない）以外を含めば HOW_NOSUPPORT／NOSYS。面の adapter と lock 状態は照合しない。通常 S の check=1 は HOW_SW を返す。
3. check=0 の非空ブロックは gx_sync(g) で先行描画を待つ（詳細3 §2.3、S-Q-1・S-Q-2）。途中の NOSYS の解決は gx_sync に任せる。成功後に gfx2_lock で各 plane を取り、面の先行 fence は lock が待つ（S-I-2）。同期または lock が失敗したら取得済みの lock を逆順に返し、格納せずその rc を返す。
4. 全 lock の取得後に標本化し、§4 の分担で復元する。有効な標本の選択 byte だけを書き、逆順に unlock して書込み完了を通知し、0 を返す。表示や present は呼び手が行う。
5. 空ブロックも手順 0〜2 を通す。通常 S の実行は同期・lock・格納をせず 0 を返す。

通常 S に置いた DRAW は desc では通常 S と同じに見える。形が合えば照会は HOW_SW、実行で lock すると NOSYS が返る。SDK に専用の判定は置かない。常駐は欄9 の surface_create（GFX2_POOL_SYSMEM、GFX2_USE_STAGING）で面を取り、欄10 の surface_desc で世代を取得し、欄11 の surface_free で逆順に返す。

## 3　部品の大きさと予算

復元核と作業域はユーザーランドに置く。入口と核は malloc を使わず、残差と plane の表はスタックに置く。kernel の面構造体・kva・caller_access は核に渡さない。

6e で予算が足りない時は、8×8 ごとの KAPI 呼出し（概算 7〜18 回、B-7）を最初に棚卸しする。

## 4　変更ファイルと段

U=userland/lib/gfx/v2。6a-1・6a-2・6b・6c・6d は基点に取り込み済み。6e は詳細3（E を除く）・詳細8 の M2-統合・詳細4 の 4a〜4e が main に入った SHA から始める。PM が依頼に SHA を書く。

### 登録の規則
- U の新しい .c は、build/libs.mk の GFX2_SRC と build/ppc-user.mk の PPC_GFX2_SRC の wildcard で両 CPU の libos32gfx2.a に入る。build/sources/ownership.mk に `OWN_COMPILE += userland/lib/gfx/v2/<名前>.c|pc98|powermac` を足す（今の queue.c の行と同じ形）。
- host の fixture は tests/support/fixtures/gfx2 に .c、tests/gfx に runner、tests/registry.toml に検査（spec はこの文書の「5　受入項目 → 順序・host fixture・変異」で、期待の出所は §2。subsystem は gfx、level は L2、environment は linux-x86-cross、arch は x86 の pc98、gates は push と main。sources は runner が組む製品のソースと fixture と取り込むヘッダの全部。欄は今の gfx2_draw_l0 の登録と同じ並びで、宣言の lint を通す。スキル os32-test-basis）。
- 両 CPU の新しいプログラムは、詳細8 §4 の「登録の規則」の形（x86 は build/programs.mk の DEFINE_TEST か DEFINE_RUST_PROGRAM と build/app.conf、PowerMac は build/ppc-user.mk）。細目は 6f の枝番の行。

|枝番（依存）|触るファイルと見積もり|境目|
|---|---|---|
|6a-1　公開の型と raw の正長（基点）|新設 sdk/include/os32/os32_gfx2_mpeg.h 約 60 行、新設 sdk/rust/os32api/src/gfx2_mpeg.rs 約 75 行、sdk/rust/os32api/src/lib.rs 1 行。sys/hal/gfx/v2/extended.c 2 行。tests/support/fixtures/gfx2/mpeg_block_input.h に公開ヘッダとの照合 約 12 行。|§2 の型と raw の予約を反映する。|
|6a-2　SDK の入口と形の検査（6a-1）|新設 U/mpeg_int.h 約 50 行、新設 U/mpeg_shape.c 約 150 行、新設 U/mpeg_block.c 約 25 行。ownership.mk 2 行。新設検査 gfx2_mpeg_shape（fixture 約 220 行と runner）。gx_mpeg.inc に 6a の stub の 1 つの場合 約 15 行。|mpeg_shape は §2「形の検査と使う plane」の表の 1〜7。入口の戻りは §2。|
|6b　逆量子化（6a-2。6c・6d と並行可）|新設 U/mpeg_iq.c 約 45 行、ownership.mk 1 行。新設検査 gfx2_mpeg_iq。|void mpeg_iq(const Block *cmd, short out[64])。LEVEL の DC・飽和・mismatch（§2「係数と復元値」）。LEVEL の時だけ呼ばれる。|
|6c　整数 IDCT（6a-2。6b・6d と並行可）|新設 U/mpeg_idct.c 約 55 行、ownership.mk 1 行。新設検査 gfx2_mpeg_idct。|void mpeg_idct(const short in[64], short out[64])。固定表と 2 パスの純整数関数。in と out は v×8+u、j×8+i の自然順。out は −256..255。|
|6d　予測（6a-2。6b・6c と並行可）|新設 U/mpeg_predict.c 約 120 行、ownership.mk 1 行。新設検査 gfx2_mpeg_predict。|mpeg_predict(plan,x,y) は解決済みの view と §2 の tap から 1 標本を返す。単位と分担は下の「U/mpeg_int.h の内部宣言」。|
|6e-1　復元の結線（6a-2・6b・6c・6d）|U/mpeg_block.c に約 150 行。新設検査 gfx2_mpeg_sdk（service 表の模型 約 150 行、場合 約 200 行、runner）。gfx2_draw_abi の探針に核の走行 約 40 行。§6 の prefix・shape 両 runner と登録 sources を更新。gx_mpeg.inc の借用 GX の場合の期待の入替え 約 10 行。|§2 の手順 0 の adapter_gen と手順 2〜5。この枝番から F=3..5 の通常 S の組が HOW_SW／成功 0 になる。kernel は変えない。|
|6e-2　同期と所有（6e-1）|gfx2_mpeg_sdk、gx_mpeg.inc|§5 の同期、共有 plane、後始末。製品の変更はない。|
|6f-1　診断（6e-2、詳細8 の M2c-1）|userland/system/gfxdiag_mpeg.h 約 170 行、gfxdiag.c に項目 mpeg 約 15 行|両機種の /bin で gfxdiag mpeg を提供する (PowerMac は HDD に導入した後)。|
|6f-2　PC-98（6f-1）|userland/diag/mpegc.c 約 30 行、userland/rust/mpegrs 約 150 行、下記の登録|make gfxdiag-mpeg と gfx2_mpeg_children。|
|6f-3　PowerMac（6f-2）|build/ppc-user.mk 約 30 行|make gfxdiag-mpeg。両ゲストの受入は取り込み後に PM が行う。|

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
6e-1 の U/mpeg_block.c は shape から view と plan を組む。LEVEL は mpeg_iq → mpeg_idct、DEQUANT は cmd->coeff を mpeg_idct に渡し、ZERO は残差 0。§2 の式で各 (i,j) の有効な (x,y) を求め、INTRA なら予測 0、ほかは mpeg_predict(plan,x,y) に残差の j×8+i の項を足す。結果を 0..255 に飽和して dst に書く。mpeg_predict は参照の標本化と補間を担当する。

### 6f の診断と受入用プログラム

利用者の入口は /bin の `gfxdiag mpeg` (置き場は詳細8 の gfxdiag の行)。詳細4 の動画の項目の後に置く。受入用プログラムは通常像に入れず、gfxdiag から起動しない。

- 共有の本体は userland/system/gfxdiag_mpeg.h の static 関数 `int mpegdiag_run(GX *g, GXSurface *screen)`（0 は全部 PASS、1 は FAIL あり）。gfxdiag.c と mpegc.c が取り込む。Rust は userland/rust/mpegrs/src/body.rs に同じ場合の表を持つ。
- 本体の順。(1) a は gfx2_adapter_count と gfx2_adapter_info で flags に GFX2_AF_ACTIVE がある番号、ag は gfx2_adapter_gen。(2) 先行描画として screen に gfx2_draw_fill（(0,0) の 8×8、番号 1）を 1 件積む（flush しない）。(3) 以下を C・Rust とも表の順に行う。
  - gfx2_video_create で dst、必要な src[0]、src[1] の順に確保する。途中で失敗したら、その呼出しの部分確保は create が返す。呼び手は成功済みの Frame だけを逆順に gfx2_video_free し、MPEG を呼ばず確保の rc、at=0 でその場合を FAIL として次へ進む。集計の分母に含め、分子には加えない。
  - 各 plane を gfx2_lock → 初期値の書込み → gfx2_unlock の順で初期化する。初期化の lock が mapping 確保で NOSPC を返したら、その va は使わず、失敗した lock は unlock しない。確保済みの全 Frame を逆順に返し、create 失敗と同じく MPEG を呼ばず実 rc・at=0 でその場合を FAIL に数えて次へ進む。下記の組を実行し、戻りが合えば dst を plane ごとに READONLY で lock → 比較 → unlock する。不一致でも必ず unlock する。
  - wide32 の比較が通った時だけ、全 unlock 後に dst を gfx2_video_blit（CONVERT、filter と correct は 0、src は (0,0) の 17×16、target は screen の (8,8) の 17×16）で写し、成功後に gfx2_draw_present する。BLIT または present が負なら FAIL。
  - 各場合の Frame を確保の逆順に gfx2_video_free する。13 件の成否・rc・at を表順に保持し、最後に集計する。close まで結果も集計も表示しない。
- 出力の文言は両機種・全部の子で同じ。場合ごとに `mpeg <名前>: PASS` か `mpeg <名前>: FAIL rc=<戻り> at=<最初に違った byte の番号>`、最後に `mpegdiag: PASS <n>/<m>` か `mpegdiag: FAIL <n>/<m>`。終了コードは 0 か 1（userland/lib/rt/testresult.h の規約）。
- 場合は次の表の順に回す（名前は出力の <名前>。wide32 が最後）。C の本体と Rust の body.rs は同じ表を持ち、期待の byte は表の値をそのまま持つ（製品の関数で作らない）。表に無い欄は 0（mbx・mby・tap・src・coeff・scale・matrix）。LEVEL は scale＝2 で matrix が全項 16。tap は {ref, parity, dx, dy}。x は成分の列、r は物理行。
  - 初期値。dst の Frame の全 plane は、lock が返した pitch×plane の行数の全 byte（pitch の余りを含む）を 0xA5 で埋める。参照の Frame（表で「別の Frame」と書いた物。gfx2_video_create で dst と同じ F・w・h に取る）は、成分の plane の有効な標本を表の式で、余りとほかの plane を 0xA5 で埋める。
  - 比較。確保・初期化成功後の 1 回の呼出しの組は check=1、check=0 の順で、どちらも必ず呼び、2 つの戻りを表の「戻り」と比べる。照会（check=1）だけが違っても FAIL。戻りが違えばその回で FAIL を決め、後の回は呼ばない（dequant-inter の 2 回目）。全部の回の戻りが合った後に、dst の全 plane の同じ範囲の全 byte を比べる。表の「期待」に書いた byte のほかは初期値のまま。FAIL の行の rc= は、FAIL を決めた回の check=0 の戻り（画素の不一致は最後の回の check=0 の戻り）。at= は、p[0] から plane の順・行の順・行の中の byte の順に数えた通し番号で、戻りの不一致は 0、wide32 の BLIT の失敗は −1、present の失敗は −2（この 2 つの rc= も wide32 の check=0 の戻り）。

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

像の中の名前は ISO 9660 level 1 に合わせる。

|子|機種|ソースとリンク|
|---|---|---|
|mpegcs（C・static）|PC-98・PowerMac|userland/diag/mpegc.c。PC-98 は DEFINE_TEST と同じ形の規則を書く（.o の元が mpegc.c で名前が違うので型紙は使わない）。CRT・mpegcs.o・GFX2_OBJ。PowerMac は build/ppc-user.mk に userland/diag/snd2_test.c と同じ形の compile の規則、PPC_USER_APPS、.elf のリンクに PPC_GFX2、.bin の包装に --gfx を付ける専用の規則（詳細8 の M2c-1 の gfxdiag と同じ形）。|
|mpegrs（Rust・static）|PC-98・PowerMac|userland/rust/mpegrs（staticlib。os32api に依存）。PC-98 は DEFINE_RUST_PROGRAM の第 3 引数に GFX2_OBJ。PowerMac は詳細8 の M2b-6 が build/ppc-user.mk に置く libos32gui の cargo の規則と同じ形（-p mpegrs、powerpc-os32-none、別の target-dir）で archive を作り、PPC_USER_CRT・archive・PPC_GFX2 を PPC_USER_LINK で結び、.bin は --gfx。復元は os32api::gfx2_mpeg::gfx2_mpeg_block。|

- gfxdiag mpeg、mpegcs、mpegrs はいずれも gfx2_draw_enter で所有 GX を取り、同じ GX で先行描画と復元を行う。GX または queue の確保に失敗して enter が NOSPC を返したら、3 入口とも `mpegdiag: FAIL gfx2_draw_enter rc=<実 rc の数値>` の 1 行だけを出し、待機も close もせず終了コード 1 で戻る。集計が PASS なら画面を保って kbd_getkey で待つ。PM はこの間に撮影し、キーを送る。FAIL なら待たない。いずれも取得した GX を gfx2_draw_close してから結果 13 行と集計を出し、終了する。gfxdiag の mpeg 分岐はここで戻り、共通の OK／FAIL 行を追加しない。
- PC-98 は build/programs.mk に上の子の規則と .elf のリンクの `-Map=$(@:.elf=.map)` を置き、mpegc.c を C_TESTS から除く。build/app.conf に gfx2draw と同じ版・gfx、userland/deploy.yaml に /usr/bin/ の試験用として登録する。 PowerMac は build/ppc-user.mk で両子の .elf に guiprob と同じ `private PPC_USER_LINK += -Map=$(@:.elf=.map)` を指定する。
- build/sources/ownership.mk に `OWN_COMPILE += userland/diag/mpegc.c|pc98|powermac` と mpegrs の OWN_DIRECTORY・OWN_PLACEMENT、userland/rust/Cargo.toml の members に mpegrs、tests/registry.toml の c_dialect と ring3_instructions に mpegc.c を加える。
- 両機種で .PHONY の gfxdiag-mpeg が mpegcs.bin と mpegrs.bin を作る。PowerMac の受入像では KB_ROOT_BINS に両方を指定する。
- リンクで未定義の記号が出た時は、実装者は埋めずに最後まで流し、全部を 1 枚の一覧で返す（詳細1 §5 の冒頭と同じ止まり方）。設計者が 1 回で埋める。

## 5　受入項目 → 順序・host fixture・変異

期待値は製品の関数から生成しない。§4 の診断の表はゲストと診断本体で共用する。host では復元値、番兵、照会と実行の戻り、同期と資源の解放を観測する。

### 取り込み済みの入口と核

|段・検査|判定|変異の対象|
|---|---|---|
|6a-1　gfx2_draw_abi・gfx2_reserved_status・gfx2_mpeg_prefix・gfx2_mpeg_wait|両 CPU の C/Rust で §2 の型・offset・定数・能力番号を照合。raw の正長と誤長、予約の能力、出力番兵と面の不変を確認する。|係数と行列の順、正長、能力番号の shift|
|6a-2　gfx2_mpeg_shape|§2 の形の検査。INTRA と空の区別、field の実在行、必須区画、参照元、重なりを含む。|tap の区画と寄与の転置、422 色差の高さ|
|LEVEL→飽和→mismatch→IDCT|intra DC=1024、他0 で係数末尾が1、64画素すべて128。inter q=±3,W=16,scale=4 は ±14。intra DC=1、末尾 q=2047,W=16,scale=4、他0 は末尾8188→2047→2046（飽和前の和8189は奇数で反転が起きず、誤順では2047）。極値で −2048/2047、正負の末尾反転も係数段で検査。|飽和前に mismatch、inter の sign を省く。|
|純粋 IDCT と公開 DEQUANT を別々に投入|純粋核の全ゼロ、DC=±8 は全点0,±1。AC[u=1,v=0]=64 の各行は 11,9,6,2,−2,−6,−9,−11。転置入力はその列。公開 inter は DC=±9 のみ（奇数和）、参照100で64 byte が101/99。DC=8 は INVAL、dst 不変。ZERO は参照だけ届く。|行列転置、ZERO の残差を1に固定。|
|負ベクトル・半画素・二方向→残差|参照の四隅 0,0,0,1 で斜め半画素0、もう一方が2なら平均1（二段丸めなら1と2）。別例 p=1,q=2 の平均は2。端の −1/2 は端値。DC 残差を加え上下限で飽和。|2段の半画素丸め、負位置をゼロ方向除算、平均後の +1 を削除。|
|frame picture の frame/field DCT × FRAME/FIELD 予測|交互行の予測面・上/下で異なる DC を使い、Y の16行を物理座標で照合。色差の8行は連続。dct だけ、pred だけを変えた各列も検査。|予測の parity を DCT から導出。|
|field picture top/bottom → SPLIT16x8|上半/下半で反対 parity と異なる dx/dy、前後両方向の4 tap を変える。Y の8+8、色差の4+4が独立、反対 field と padding は旧値。|区画1で区画0のベクトルを再利用。|
|DUAL_PRIME の frame 両区画・top/bottom field|一方の寄与だけ変えて同 parity/反対 parity の各予測を照合。FIELD と DUAL_PRIME の第2 field は、先に書いた同一 Frame の第1 field を反対 parity で読む（DUAL_PRIME の同 parity tap は別 Frame）。第1 field と NV12 相方は旧値。同一 plane の同 parity は INVAL。|反対 parity を同 parity に固定。|

係数段は gfx2_mpeg_iq（6b）、純粋 IDCT は gfx2_mpeg_idct（6c）、予測は gfx2_mpeg_predict（6d）で扱う。公開入口からの格納は次の表で見る。

### 6e の SDK と同期

gfx2_mpeg_sdk は実際の U/mpeg_block.c と U/queue.c を USER の KernelAPI の模型に結ぶ。面は sid・世代・記述・画素・lock 状態を持つ配列とする。先行書込みの完了を参照値の変更で表し、lock の対象、種別と解放順を観測する。gx_op_fallback は gfx2_gx_queue と同じく fixture が提供する。常駐は gx_enter_wm に WmGfx の模型を渡し、**dequant-inter だけ**を通す。その他の行は USER で行う。

|段・入力|判定|落とす変異|
|---|---|---|
|6e-1　LEVEL・DEQUANT・ZERO|§4 の level-dc、dequant-inter、dequant-even と ZERO の参照値。DC=±81 の残差 ±10 を参照 250・5 に加え 255・0 に飽和する。|intra に 128 を加える、ZERO の残差を 1 にする|
|6e-1　配置と予測|上表の frame/field と SPLIT16x8 を物理行で照合する。|予測を dct に従わせる|
|6e-1　I420→YV12→NV12、奇数寸法の最終 MB|同じ Cb ブロックで3形式の有効 Cb のみ一致。Cr、最終行末、隣 MB を番兵と照合。|Cb/Cr を逆にするか UV を語で上書き。|
|6e-1　照会と対象外の面|未送信の描画を残したまま照会でき、lock しない。422 は面に触れず、VRAM・SCANOUT は格納しない。戻りは §2。|422 を HOW_SW にする、照会で lock する|
|6e-1　空と世代|empty は dst の形を検査し、未送信描画と画素を保つ。mode 切替後の旧 GX は STALE。|空なら desc を省く、GX の世代を見ない|
|6e-1　USER の I420 の Y 復元|dst の Cr だけ正しい形式・寸法で Ref.gen が旧い。照会・実行とも STALE、全 plane と padding は不変。|選択成分以外の世代照合を省く|
|6e-1　gfx2_mpeg_sdk の公開入口|adapter_gen の模型は g->ag を書いて 0 を返す。続く形の検査で係数違反は INVAL、正常な 422 は HOW_NOSUPPORT／NOSYS。ともに desc・同期・lock なし。|422 で同期する|
|6e-1　gfx2_mpeg_prefix の借用 GX|所有側の満杯 flush 後、空 queue から保存 f の完了を待って復元する。|空 queue で保存 f を捨てる|
|6e-1　gfx2_draw_abi の両 CPU の探針|核を GNU11 で結び、IDCT の coeff[1]=−65、IQ の intra [0]=1・[1]=−4（W=16、scale=16）で [1]=−64、NV12 の Cb・Cr を生バイトで確認する。|係数を一律 little endian で読む|
|6e-2　未送信の先行描画|submit 後の待ち完了で参照を 17 から 93 に変える。ZERO の出力は 93。|gx_sync を省く|
|6e-2　USER の先行バッチの成功部分に続く副作用前 NOSYS|SDK 入口から保存 f の待ち → gfx2_check_actual → 単発 submit または gx_op_fallback の成功 → 残りの送信と同期 → 復元の順を確認する。fallback が NOSYS なら残りを捨てて NOSYS、lock・格納なし。|途中の NOSYS で一律に打ち切る、未解決でも復元する|
|6e-2　先行描画の途中の INVAL|有効な先頭部分の後に誤った描画を置く。当回は格納せず INVAL。次の同期は保存 f を待ってから復元する。|同期の失敗後も復元する|
|6e-2　反対 field と共有 plane|DUAL_PRIME の第 1 field を保ち、共有する dst は読書き、別の参照は READONLY。取得と逆順に返す。|共有面を READONLY にする|
|6e-2　参照面を先に lock して実行|BUSY で dst と padding は不変。取得済みの dst を再び lock できる。|取得済みの lock を返さない|
|6e-2　最後の参照の形式違い|通常の作成口で取った形式違いの面を渡す。INVAL で dst と padding は不変。|全 plane の照合前に格納する|
|6e-2　gfx2_mpeg_prefix の実 HAL|GX 外の raw submit で参照面に未完の書込みを作る。保存 f がない場合も lock が先行書込みを待ち、完了時の値 93 が ZERO で届く。|lock 前に標本化する|

6e-1 で gfx2_mpeg_predict を触る時は、FRAME の奇数の物理行で dct だけを変え、予測が変わらないことを見る。wide32 の幅の変異は左右の tap とも幅を制限し、x=16・dx=1 の期待値 51 を dx=2 より先に照合する。

### 6f の診断とゲスト

|段・検査|合格条件と変異|
|---|---|
|6f-1　gfx2_mpeg_sdk|mpegdiag_run に実際の video_frame.c・video_draw.c を結ぶ。§4 の各結果と集計が PASS、BLIT 模型で未解放 lock がなく src 幅が 17、present 後に面が返っている。別走行で half-pel の src[1] の create が NOSPC なら src[0] → dst の解放、rc=NOSPC（数値）・at=0、次の場合の続行と集計 FAIL（表のうち当該場合だけ失敗） を確認する。同じ Frame の初期化の初回 lock が NOSPC の場合は src[1] → src[0] → dst の解放と同じ結果・続行を確認する。両失敗とも当該場合の MPEG 呼出しはない。入口では GX・queue の各確保失敗で §4 の 1 行だけ、待機・close なし、終了コード 1 を確認する。期待画素の変更と読戻しの省略を検出する。|
|6f-2　gfx2_mpeg_children|PC-98 の各子の map に mpeg_block.o と mpeg_idct.o があり、.bin に GFX の印があり OS32X の `shlib_protocol=0` を満たす。|
|6f-3　PowerMac|各子の map と GFX の印、OS32X の `shlib_protocol=0`を同様に確認して報告する。|
|6f-3　PM のゲスト受入|PC-98（pc98emu の NP21/W）と PowerMac（qemu）で gfxdiag mpeg、mpegcs、mpegrs を実行する。各入口で 結果行を待たず、キー待ち中に (8,8) の 17×16 の像を撮影してからキーを送り、close 後に §4 の結果 13 行と全件 PASS の集計だけが出ることと終了コード 0 を確認する。|

## 6　既存検査と固定

既存の Op 80 B、header 8 B、ExtCaps 16 B は維持する。各枝番の差分から入力になる検査を引き直す。実装時は両機種の make all、src_owner・build_sources・include_layers・link_layers・ppc_common_compile と対象の通常検査を実施し、新設・変更した検査は --mutate も行う。

|枝番|追従する検査と入力|
|---|---|
|6e-1|両 runner と登録 sources を揃える。gfx2_mpeg_prefix は製品 queue に IQ・IDCT・予測の 3 核を加える。gfx2_mpeg_shape は fixture から公開入口の呼出しと GX 模型を外し、製品側は mpeg_shape.c だけを結ぶ。公開入口の採点（422・係数など形の違反・420）は gx_sync と 3 核を結ぶ gfx2_mpeg_sdk に移す。gfx2_mpeg_prefix の借用 GX の期待を更新し、gfx2_draw_abi の sources に核を追加する。|
|6e-2|gfx2_mpeg_sdk と gfx2_mpeg_prefix（gx_mpeg.inc）に §5 の同期と面の扱いを追加する。gfx2_mpeg_wait はwriter → reader の待ち順と raw の予約を残し、writer IO の走行と gfx2_mpeg_wait_continue_after_fault を外す。|
|6f-1|gfx2_mpeg_sdk に診断本体を結び、gfx2_gfxdiag_image、c_dialect、ring3_instructions を確認する。|
|6f-2|§4 の登録に伴う検査と gfx2_mpeg_children。deploy.yaml の入力先には mucom88_player、opna_rhythm_pack、ppc_install_media がある。|
|6f-3|build/ppc-user.mk を入力に持つ PowerMac の層と共通部の検査。|
