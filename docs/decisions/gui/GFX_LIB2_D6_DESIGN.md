# 詳細6　MPEG-2 のブロック復元

> 状態: 確定 (2026-12-16、U71・U72 の直し)
> PC-98・PowerMac とも C と Rust から libos32gfx2.a を静的にリンクする。

両機種の SDK 入口から量子化値と参照画素を渡し、§2 の式どおりの 4:2:0 の画素を得る。命令の単位はマクロブロック。構文解析、逆走査、参照ピクチャの管理、DC 予測と動きベクトルの復号は呼び手、表示は詳細4・5 が受け持つ。

| 知りたい事 | 読む所 |
|---|---|
| 公開の型・入口、束と面、13 場面の期待 | [GFX3D_RECORDS §6](GFX3D_RECORDS.md#6-mpeg-6) |
| 装置の実行 | GeForce は [GFX3D_GEFORCE §4.11](GFX3D_GEFORCE.md)、hal-emu は [hal_emu](../../design/drivers/video/pc98/hal_emu.md)、シェーダーは [DVD_SHADER_DESIGN](DVD_SHADER_DESIGN.md) |
| 復元の式、CPU の復元の条件 | §2 |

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

### 0221 への帰属と能力

メーカーの GeForce 6200 AGP 欄には MPEG-2 の加速がある。製品名の照合に加え、envytools f102b82 docs/hw/pciid.rst:561、docs/hw/gpu.rst:93,221 の PCI ID・チップと、Mesa 633e786 の MIT 実装 src/gallium/drivers/nouveau/nouveau_video.c（以下 M）:510–520,610–614,771–779 の対象世代、IDCT/MC の入口、NV12 の配置条件を照合する。[NVIDIA PureVideo 製品表 p.1](https://www.nvidia.com/docs/CP/11036/PureVideo_Product_Comparison.pdf) MIT の Nouveau c03c1a1 nvkm/engine/device/base.c:677–699,3288 の NV44A 装置表から nvkm/engine/mpeg/nv44.c:192–201 の MPEG engine に至る。Mesa の M:542–554 は MPEG object を作成して成功を検査し、:779–815 は64整列の linear NV12 面、:411–453 はマクロブロックを単位に発行する。装置の条件に合わない場合は共通 SW で復元する。

|操作|手本の順と採否|
|---|---|
|IDCT・MC|M:104–129,148–171,294–322,450 以下でブロック係数、DCT 配置、予測モードから列を組み、M:81–95 で command/data の offset・長さを設定して検証後に EXEC。NV12 の IDCT/MC に物理能力あり。別形式の直接入力や厳密な丸めの HW 一致はこの手本から認定しない。|
|逆量子化（IQ）|envytools 同版 rnndb/vdec/vpe/mpeg_cmd.xml:42–55 の IDCT_ENABLE に対し IQ_ENABLE の適用範囲は NV17:NV31。0221 では量子化済み入力の IQ を常に SW 前処理とし、独立した証拠を得るまで HW 能力に数えない。|
|field と分割|同 XML:112–132,176–195 は DCT の行配置と予測の field・split を別々に指定する。M:294–322 に frame/field picture ごとの分岐がある。公開入力でも係数の配置と予測の選択を独立させる。|

## 2　公開入力・実行境界

C マクロ・Rust u32 定数は同名同値。共通接頭辞 GFX2_MPEG_ の後は PICTURE_{FRAME,TOP,BOTTOM}=0..2、DCT_{FRAME,FIELD}=0..1、PRED_{INTRA,FRAME,FIELD,SPLIT16X8,DUAL_PRIME}=0..4（いずれも記載順）。ref は未使用=0、src 添字+1。

### 係数と復元値

INTRA の直流は予測を戻した値に 8 >> dc_precision を掛ける。ほかは q を INTRA で 2q、inter で 2q + sign(q) にし、行列の値 (1〜255) と展開済み scale を掛け、32 で 0 に向けて割る。−2048〜2047 に飽和後、直流を含む和が偶数なら位置 63 の最下位 bit を反転する。符号化しない block は語が無く残差 0。

復元式の出所は H.262 の逆量子化・IDCT・予測。整数 IDCT の公開丸めは以下で固定する。[ITU-T H.262 §7.4–7.6、Annex A](https://www.itu.int/rec/T-REC-H.262)

T[x,u] は 16384×c(u)×cos((2x+1)uπ/16) の最近整数、c(0)=1/√2、他は1。実装では 8×8 の定数表を収録。行0は 11585,16069,15137,13623,11585,9102,6270,3196。行パス A[v,x]=Σu coeff[v,u]T[x,u] は signed32、列パス S=Σv A[v,x]T[y,v] は乗算前から signed64。中間丸めなし。出力は floor((S+2^29)/2^30) を −256..255 に飽和。符号付き負数の右シフトに依存しない。intra はこれを 0..255 に飽和（DC の +128 は加えない）。inter は予測値を加えてから 0..255 に飽和する。

### 係数の配置と予測区画

原点は位置の検査後に計算する。MPEG-2 の Frame.w/h は復元・参照する符号化標本の全範囲。MPEG に渡す幅・高さは 16 の倍数、場の絵は高さが 32 の倍数。表示矩形は別に保持し VIDEO_BLIT の src で切り出す。参照の端の外は端の画素を使う。

picture=0 frame、1 top、2 bottom。dct=0 frame 配置、1 field 配置。field picture は1を指定。mbx,mby は当該 picture 内のマクロブロック番号。原点 X0・Y0 は mbx・mby に成分ごとの幅・高さ（Y は 16、色差は 8）を掛ける。block は成分内の番号で、Y の左上・右上・左下・右下=0..3、色差は0。各 IDCT 出力 (i,j) について bx=(block%2)×8、by=floor(block/2)×8。x=X0+bx+i、物理 plane 行 y は次表。

|picture と成分|y|
|---|---|
|frame、dct=0 または色差|Y0+by+j。420 色差の単一ブロックは frame の dct bit で分割しない。|
|frame、Y、dct=1|Y0+2j+floor(block/2)。左上/右上は偶数行、左下/右下は奇数行。|
|field、全成分|2(Y0+by+j)+(picture−1)。同じ物理 parity の行だけ変更。|

呼び手が動き予測器・f_code・dual-prime の導出を済ませ、各 tap の動きを輝度の半画素単位で渡す。field 垂直成分は field 行の半標本単位。色差への変換は復元の側が各軸を 2 でゼロ方向に割って 1 回だけ行う。

|pred|picture、区画と参照|
|---|---|
|0 INTRA|全 picture。tap は見ない。|
|1 FRAME|frame のみ。k=0、b=y、frame 参照で parity=0。|
|2 FIELD|frame なら k=y%2、field なら k=0。b=floor(y/2)。各区画で独立に参照 field を選ぶ。|
|3 SPLIT16x8|field のみ。k は floor(y/2)−Y0 が nh/2 未満なら0、以上なら1。b=floor(y/2)。420 色差は4行ずつ、Y は8行ずつ。|
|4 DUAL_PRIME|frame なら k=y%2、field なら k=0。b=floor(y/2)。各区画の tap 0 は同 parity、tap 1 は反対 parity の予測。両方必須、個別の ref・dx・dy を使う。|

通常の二方向は tap 0=前、1=後。方向ごとに ref が指す Frame を使い、ref が同じでも parity とベクトルは共有しない。

座標 (2x+dx,2b+dy) の各軸を床除算で整数位置と余り0/1に分ける。各タップ位置を有効な成分幅・参照格子高さに端複製してから、field の行 t を物理行 2t+parity に写す。水平または垂直半画素は (a+b+1)/2、両軸半画素は (a+b+c+d+2)/4。二つの予測は各々の補間後に (p+q+1)/2。最後に同じ物理位置に対応する IDCT 残差を一度足す。

### 形の検査と使う plane

[GFX3D_RECORDS §6](GFX3D_RECORDS.md#6-mpeg-6) の形の検査に従う。

- src[0] と src[1] は、同一でも sid を共有してもよい（読むだけ）。
- 「同一 Frame」は、Frame の 36 B（fmt・w・h と 3 つの Ref の sid・gen）が全部同じ事。

|F|成分 → 読書きする plane と byte|1 つの Frame で desc する plane|
|---|---|---|
|3 I420|Y は p[0]、Cb は p[1]、Cr は p[2]。1 標本 1 B。|p[0]・p[1]・p[2]|
|4 YV12|Y は p[0]、Cb は p[2]、Cr は p[1]。1 標本 1 B。|p[0]・p[1]・p[2]|
|5 NV12|Y は p[0]。Cb は p[1] のセルの byte 0、Cr は byte 1（1 セル 2 B）。|p[0]・p[1]|

### 能力、実行順、失敗

道の順は [GFX3D_RECORDS §6](GFX3D_RECORDS.md#6-mpeg-6)。CPU の復元 (`mpeg_block.c`) の条件は次のとおり。

- 先に積んだ描画を同期し、失敗したらその番号を返して何も書かない。代わりの処理でも片付かない NOSYS の時も同じ。
- 全部の plane の世代・形式・寸法を見てから lock する。世代違いは STALE、形式と寸法の違いは INVAL、走査面は NOSYS。
- 描き先は読み書き、参照だけの面は READONLY で lock する。描き先と参照が同じ面なら 1 回だけ、読み書きで lock する。待ちは lock が受け持つ。
- lock に失敗したら、取った分を逆順に返し、画素は書かない。

## 3　部品の大きさと予算

復元の核と作業域はユーザーランドに置く。装置へ渡す面の大きさと中身は [GFX3D_RECORDS §6](GFX3D_RECORDS.md#6-mpeg-6)。実機での速さは [DVD_SHADER_DESIGN](DVD_SHADER_DESIGN.md) §8。

## 4　変更ファイルと段

段はすべて入った。U = userland/lib/gfx/v2。

|ファイル|役目|
|---|---|
|sdk/include/os32/os32_gfx2_mpeg.h、sdk/rust/os32api/src/gfx2_mpeg.rs|公開の型と宣言。Frame と Ref は詳細4 の動画面の型を共用する。|
|U/mpeg_shape.c|絵と項目の形の検査。絵の外を指す動きもここで見る。|
|U/mpeg_words.c|逆量子化。装置へ渡す係数の語もここで作る。|
|U/mpeg_idct.c、U/x86・U/ppc の mpeg_idct_fast.c|整数 IDCT。|
|U/mpeg_cpu.c、U/x86・U/ppc の mpeg_mc_fast.c|行ごとの予測と block の残差加算・格納。|
|U/mpeg_run.c|専用回路へ絵 1 枚を 1 件で渡す。|
|U/mpeg_planes.c|シェーダーの道。|
|U/mpeg_block.c|公開の入口、道の選び方、CPU の復元。|
|userland/system/gfxdiag_mpeg.h|`gfxdiag mpeg` の本体。|

U の新しい .c は wildcard で両 CPU の libos32gfx2.a に入る。

### 6f の診断

利用者の入口は両機種の /bin の `gfxdiag mpeg` だけ。13 場面の入力と期待は [GFX3D_RECORDS §6](GFX3D_RECORDS.md#6-mpeg-6)、道の指定・NV12 全画面の 11 場面・時間の測定・許す差は [DVD_SHADER_DESIGN](DVD_SHADER_DESIGN.md) §7。ここには 13 場面の動きを置く。

- 始めに画面へ塗りを 1 件積み、送らずに残す。復元が先行の描画を同期する事を見るため。
- 描き先は、行の余りを含む全 byte を 0xA5 で埋める。参照は有効な標本を場面の式で、余りとほかの plane を 0xA5 で埋める。比較は余白まで全部の byte で行う。
- 面の作成か初期化の lock に失敗したら、MPEG を呼ばず、取れた面を逆順に返し、その場面を FAIL (実際の rc、at=0) にして次へ進む。
- wide32 は比較が通った時だけ、(0,0) の 17×16 を画面の (8,8) へ写して出す。写しか表示の失敗は FAIL (at は −1 か −2)。
- 出力は `mpeg <名前>: PASS mpeg=<hw|shader|sw>` か `mpeg <名前>: FAIL rc=<戻り> at=<最初に違った byte の番号>`。INVAL・NOSYS を期待する場面の PASS には道の名が付かない。最後に `mpegdiag: pixels <PASS|FAIL> <合格>/24 skip=<数>`。
- PASS と SKIP の合計が 24 なら、画面を保ってキーを待つ。FAIL があれば待たない。結果は画面を閉じてから出す。
- 画面を開けない時は `mpegdiag: FAIL gfx2_draw_enter rc=<番号>` の 1 行だけで終了コード 1。

## 5　受入項目 → 順序・host fixture・変異

期待値は製品の関数から作らない。番号 (6a-1 など) は検査の登録が指す名前。変異は tests/registry.toml が持つ。

### 取り込み済みの入口と核

|段・検査|判定|
|---|---|
|6a-1　gfx2_draw_abi・gfx2_reserved_status・gfx2_mpeg_prefix・gfx2_mpeg_wait|C/Rust の型・位置・定数、単独 6 の拒否、基本 6 の能力、番兵と面の不変。|
|6a-2　gfx2_mpeg_shape|絵と項目の検査、区画数、参照元、重なり。|
|6b　gfx2_mpeg_iq: 量子化値→飽和→端数合わせ|intra DC=128、倍率8、他0 で係数末尾が1。inter q=±3,W=16,scale=4 は ±14。intra DC=1、倍率1、末尾 q=2047,W=16,scale=4、他0 は末尾8188→2047→2046（飽和前の和8189は奇数で反転が起きず、誤順では2047）。極値で −2048/2047、正負の末尾反転。|
|6c　gfx2_mpeg_idct|全ゼロ、DC=±8 は全点0,±1。AC[u=1,v=0]=64 の各行は 11,9,6,2,−2,−6,−9,−11。転置入力はその列。|
|6d　gfx2_mpeg_predict: 復元後の標本で負ベクトル・半画素・二方向|参照の四隅 0,0,0,1 で斜め半画素0、もう一方が2なら平均1（二段丸めなら1と2）。別例 p=1,q=2 の平均は2。端の −1/2 は端値。|
|6d　frame picture の frame/field DCT × FRAME/FIELD 予測|予測の場は DCT の型から決めない。色差の8行は連続。|
|6d　field picture top/bottom → SPLIT16x8|上半/下半で反対 parity と異なる dx/dy、前後両方向の4 tap。Y の8+8、色差の4+4が独立。|
|6d　DUAL_PRIME の frame 両区画・top/bottom field|同 parity/反対 parity の各予測の寄与。第2 field は、先に書いた同一 Frame の第1 field を反対 parity で読む。同一 plane の同 parity は INVAL。|

### 6e の SDK と同期

gfx2_mpeg_sdk は実際の U/mpeg_block.c と U/queue.c を USER の KernelAPI の模型に結ぶ。常駐の口は **dequant-inter だけ**を通し、ほかは USER で行う。

|段・入力|判定|
|---|---|
|6e-1　量子化値と予測|level-dc、dequant-inter、dequant-even と cbp=0 の参照値。DC=±81 の残差 ±10 を参照 250・5 に加え 255・0 に飽和する。|
|6e-1　配置と予測|上表の frame/field と SPLIT16x8 を物理行で照合する。|
|6e-1　I420・YV12・NV12|32×32 の右下の MB で Cb の残差、ほかの成分の予測、余白と隣の MB。|
|6e-1　対象外の面|SCANOUT は格納しない。422 は desc・同期・lock なしで NOSYS。|
|6e-1　世代|mode 切替後の旧 GX は STALE。Cr だけ Ref.gen が旧い時も STALE で、全 plane と padding は不変。|
|6e-1　gfx2_mpeg_prefix の借用 GX|所有側の満杯 flush 後、空 queue から保存 f の完了を待って復元する。|
|6e-1　gfx2_draw_abi の両 CPU の探針|IDCT の coeff[1]=−65、IQ の intra [0]=1・[1]=−4（W=16、scale=16）で [1]=−64、NV12 の Cb・Cr の生バイト。|
|6e-2　未送信の先行描画|submit 後の待ち完了で参照を 17 から 93 に変える。cbp=0 の出力は 93。|
|6e-2　先行バッチの成功部分に続く NOSYS|保存 f の待ち → gfx2_check_actual → 単発 submit または gx_op_fallback → 残りの送信と同期 → 復元の順。fallback が NOSYS なら残りを捨てて NOSYS、lock・格納なし。|
|6e-2　先行描画の途中の INVAL|当回は格納せず INVAL。次の同期は保存 f を待ってから復元する。|
|6e-2　反対 field と共有 plane|DUAL_PRIME の第 1 field を保ち、共有する dst は読書き、別の参照は READONLY。取得と逆順に返す。|
|6e-2　参照面を先に lock して実行|BUSY で dst と padding は不変。取得済みの dst を再び lock できる。|
|6e-2　最後の参照の形式違い|INVAL で dst と padding は不変。|
|6e-2　gfx2_mpeg_prefix の実 HAL|GX 外の raw submit が残した書込みを lock が待ち、完了時の値 93 が cbp=0 で届く。|

### 6f の診断とゲスト

- gfx2_mpeg_sdk が診断の本体を結ぶ。24 場面の出力・読戻し・表示の順、half-pel の src[1] の作成と初期化の lock がそれぞれ NOSPC になる場合の解放と続行、画面を開けない時の 1 行を見る。
- ゲストの受入は、PC-98 (NP21/W) と PowerMac (QEMU) で `gfxdiag mpeg` を実行し、キー待ちの間に (8,8) の 17×16 の像が見え、画面を閉じた後に全件 PASS の集計と終了コード 0 が出る事。

## 6　既存検査と固定

既存の Op 80 B、header 8 B、ExtCaps 16 B は維持する。
