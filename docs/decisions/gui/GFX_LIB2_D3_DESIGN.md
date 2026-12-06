# gfx2 詳細 3　第 6 稿　2D 画素演算・MASKED_ROP・COMPOSITE

> 出所: gfx-lib2 の d3/DESIGN.final.md（2026-12-05、fable reviewer 全体承認、P1 0件）。
> 状態: **現行 (2026-12-06)** — 2026-12-05 の版が確定 (fixture 先行) (境目の表 SHARED v4 に合わせた r6、sol の確かめ CHECK.r6、PM が末尾の行を反映)。 2026-12-06 にユーザー指示でシングルタスクの棚卸しをして本文を書き換えた（末尾の節）。承認と確定は 2026-12-05 の版に対する物。この版は sol のレビュー r1〜r4（要修正）の直しと 2026-12-06 のユーザー決定 3 件を反映した所で、確定は再レビューの後。



## r5→r6 の変更

- P2-1　帯の私有 exec に実転送元とその view を渡す。P2-2　IFC の期待値を実 planner の断片から求める。
- 入口、DIRECT の束の作業域、GX の保存 fence は [境目の表 v4](GFX_LIB2_SHARED.md) の行を参照する。
- 装置の故障の後は、今の sys/hal/gfx/v2/fence.c と sys/hal/gfx/v2/submit.c の振る舞い（adapter が LOST、以後の口は IO か STALE）だけを使う。

基点 main 3e9748338。[段0](GFX_LIB2_DESIGN.md) の A/B/C を前提とする。[境目の表 v4](GFX_LIB2_SHARED.md) の行を参照する。詳細1が4面の番号 rows、詳細2が packed の DRAW と転送を持つ。
完了条件は §5 の各 fixture が実面経路と画素を検証し、対応する変異を検出すること。両 CPU の SDK は同じ入力に同じ結果と rc を返す。

## 1　実物の確認

以下 H は sys/hal/gfx/v2、G は sys/dev/video/geforce、T は sys/dev/video/trident。W、I、GX、GXSurface、GFX2_ExtHeader、native_changes、native_ops は段0 A/B で新設。以下の追加型・関数は新設と明記する。

|基点の実物|設計で引き継ぐ条件／直す差|
|---|---|
|sdk/include/os32/os32_gfx2.h（GFX2_OP_FILL・GFX2_CX_TRANSPARENT・GFX2_FMT_PLANAR4・GFX2_Op・GFX2_SurfaceDesc・gfx2_submit）、sdk/rust/os32api/src/kapi_generated.rs（KernelAPI）|C の Color と Op は sdk/include/os32/os32_gfx2.h（GFX2_Color・GFX2_Op）（Op の末尾 clip は72..79B）、submit の入力は const GFX2_Op *。Rust の基点は slot 276 の ops: *mut u8。段0 A の const 入力規約に合わせ K0 で sdk/kapi.json と生成器から *const 入力を生成し、SDK 側は *const GFX2_Op を公開する。|
|sys/hal/gfx/v2/gfx2_int.h（gfx2_adapter）、sys/hal/gfx/v2/gfx2_sw.h（gfx2_pattern・GFX2_SW_ROW_BYTES）、sys/hal/gfx/v2/submit.c（range・fields・surface・check_one・run_one・gfx2_submit）、sys/hal/gfx/v2/check_op.c（check・gfx2_check_op）|gfx2_exec、gfx2_view、gfx2_rect、gfx2_pattern。fields は未使用欄、旗、ROP、鍵順を検査。check_one が実面解決、run_one は SET_PATTERN の実行の時に USER の柄を直に読む。入口で範囲を確かめ済みで、呼出しの間アプリは走らないので、この読み方のままにする。|
|sys/hal/gfx/v2/sw_table.c（gfx2_sw_table）、sys/hal/gfx/v2/sw_fill.c（gfx2_sw_fill）、sys/hal/gfx/v2/sw_copy.c（gfx2_sw_copy）、sys/hal/gfx/v2/sw_rop.c（gfx2_sw_rop）、sys/hal/gfx/v2/sw_rop4.c（gfx2_sw_rop4）、sys/hal/gfx/v2/sw_mono.c（gfx2_sw_mono）、sys/hal/gfx/v2/sw_hostdata.c（gfx2_sw_hostdata）、sys/hal/gfx/v2/sw_readback.c（gfx2_sw_readback）、sys/hal/gfx/v2/sw_stretch.c（gfx2_sw_stretch）、sys/hal/gfx/v2/sw_ckey.c（gfx2_sw_ckey）、sys/hal/gfx/v2/sw_alpha.c（gfx2_sw_alpha）、sys/hal/gfx/v2/sw_line.c（gfx2_sw_line）（全て H）|既存の整数処理を再利用する。外接 touched、src==dst による重複判定、SW の一行バッファ幅への依存を、区間通知、実 backing の交差、横分割に替える。|
|sys/hal/gfx/v2/format.c（gfx2_fmt_info・gfx2_px_write・expand・gfx2_from_argb・clamp8・gfx2_div255）、userland/lib/gfx/v2/color.c（gfx2_color_pack）|画素列は下位バイトから格納。gfx2_to_argb、gfx2_from_argb、gfx2_div255、RGB 二乗距離を利用。INDEX 宛変換に session の色表を渡す。|
|sys/hal/gfx/v2/fence.c（gfx2_adapter_lost・gfx2_fence_reserve・gfx2_fence_commit_fail・gfx2_fence_commit・gfx2_fence_abandon・gfx2_fence_wait_k・gfx2_cpu_begin・gfx2_cpu_end・gfx2_fence_wait・gfx2_fence_query）、sys/hal/gfx/gfx_hal2.h（GfxBackendV2）|予約、失敗確定、待ち・照会と emit/kick。sys/hal/gfx/v2/submit.c（run_one） は NOSYS/INVAL で予約を放棄し、それ以外の失敗は gfx2_fence_commit_fail が f を失敗にして adapter を LOST にする。束末の kick は gfx2_submit が HW の発行があった束で 1 回呼ぶ。詳細3はこの形を変えない。|
|sys/dev/video/geforce/gf_v2_ops.c（supported_surface・check・surface・emit）、sys/dev/video/geforce/accel_copy.c（gf3_copy_emit）、sys/dev/video/geforce/accel_fill.c（gf3_fill_emit）、sys/dev/video/geforce/accel_rop.c（gf3_rop_set）、sys/dev/video/geforce/accel_scale.c（gf3_scale_emit）|不透明 MONO の画面端拒否は現在 emit 側。素 FILL/COPY は mask=~0u。gf3_rop_set は INDEX8/565 で有効幅を正規化、32bpp の部分 mask を拒否する。|
|sys/dev/video/trident/backend_trident.c（publish_mode・tri_hal_fill・tri_hal_blit・optional_components・diagnostics）、sys/dev/video/trident/accel.c（ROP_COUNT・pattern_rop・ge_replicate・tri_sync・tri_clear_sync・ge_rect・tri_copy_direction・tri_fill・tri_copy・tri_pattern_upload・tri_pattern・tri_line）|旧 hook は GE 有効時の INDEX8 CLIENT。面指定の tri_copy_direction/tri_copy、tri_line_setup/tri_line、tri_pattern_upload/tri_pattern が別にある。複製鍵が全1なら比較を起動しない。|
|段0 B/C、sys/hal/gfx/v2/display.c（gfx2_dpms・gfx2_present）|画素演算は DRAW を対象とし、確定は別呼出し。全透過の成功、同色上書き、穴のある成功を区別する。|

**HW3 の対応。** Ra266 の 10de:0221 は ~/os32-tmp/refs/geforce6200/INDEX.md:1,7,11,13。NVIDIA 著 xf86-video-nv 8234bce src/nv_hw.c:938,983–1053,1243 が 0220 系の初期化、src/nv_xaa.c:580–586 が線への planemask 設定の手本。NVIDIA open-gpu-doc 9fdf5c4 classes/twod/cl004a.h:149–155 は GDI operation の定義。MIT xf86-video-nouveau 4ee596fb3a3f src/nv04_exa.c:31–85,88–142,170–215,214–269 はROP（mask/pattern を含む）→面形式/pitch/offset→矩形・COPY の列。src/nv40_exa.c:110–178,184–209,421–445,469–494,574–597 は NV44 class 選択、定色、成分マスクの制限、Curie 合成の物理根拠（対応 blend 規則と形式に限定。RGB 成分 mask で src_alpha を使い src_card_op が ZERO 以外なら拒否）。OS32 の2Dでは §2.4 の結線だけ発行する。

Trident 9682 は MIT/X11 xf86-video-trident 1.3.8 src/trident_accel.c:118–181,226–277,280–324,327–360,449–475,509–561 の NO_PLANEMASK、比較色→方向→座標→BLT→同期、線の主副軸、画面原点の mono pattern を照合。1.4.0 src/trident_driver.c:3263–3276 の byte pitch と OS32 sys/dev/video/trident/accel.c（ge_rect） の面制限を併用する。DEST 比較の有効ビット名だけから透過条件を推定しない。新規の GE レジスタ列は不要。 メーカー ProVidia 9682 概要 PDF の所在と取得失敗は [docs/decisions/realhw/TRIDENT_V6_DESIGN.md](../realhw/TRIDENT_V6_DESIGN.md)（1. v5 からの変更点と実物の確認）。GE レジスタ仕様書は未入手。
|列|手本 → OS32 の順と適合の確認|
|---|---|
|GF FILL/COPY|nouveau 同版 nv04_exa.c:118–129,153–157,190–200,214–269 → sys/dev/video/geforce/accel_fill.c（gf3_fill_emit）、sys/dev/video/geforce/accel_copy.c（gf3_copy_emit）。純粋な範囲確認後に ROP、面、描画。色柄の後は mono 選択も設定する (§2.4)。|
|GF scale|同版 nv04_xv_blit.c:74–154、NVIDIA 9fdf5c4 cl0077.h:94–100,117–129（CENTER・補間と元位置） → sys/dev/video/geforce/accel_scale.c（gf3_scale_emit）。元先の検査後、先面→SIFM/DMA→形式/SRCCOPY→clip/出力/倍率→元寸法/pitch/先頭/位相。中心と丸めは §5 の実画素で確認する。|
|Trident|1.3.8 trident_accel.c:226–277,280–324,327–379,449–475,509–561 → sys/dev/video/trident/accel.c（ge_replicate・tri_clear_sync・tri_fill・tri_pattern・tri_line）。COPY は比較→方向/FMIX→元/先→寸法→BLT→ClearSync、軸線は FMIX/色→flag→寸法→先→BLT→Sync、柄は同期 upload→色/flag/PATLOC/FMIX→先/寸法→BLT→Sync。新経路はタイムアウトを IO にし、鍵使用後は idle を確認して OPERMODE を復元する。同期完了と次命令の無鍵状態を保証するための差である。|

## 2　命令と画素の契約

### 2.1　80B の既存命令

半開矩形。元矩形は元面内で正の寸法、先は面と任意 CLIP の交差。空交差は検証済みの成功・書込み0。位置計算は符号付きで行い、clip 後の各画素を元の dx,dy から数える。LINE は端点から生成した列を clip する。各 op の未使用欄は0、fields の不正文法は INVAL。拡張を旧 op の余り欄に入れない。

|op|厳密結果（同じ規則を HAL SW と SDK の帯演算 T で使う）|
|---|---|
|1 FILL|各 bit の ROP3 は bit 番号 4P+2S+D の真理値。P=fg または pattern、S=0。S 依存の ROP は INVAL。0xf0 は単色／pattern をそのまま書く。|
|2 COPY|等寸、S=元の生画素（異形式では鍵比較の後に宛先形式へ変換）、D=旧先、P=fg または pattern。鍵付きは0xccのみ。SRCKEY は閉区間内の S を飛ばし、DSTKEY は閉区間内の D だけ許す。両方なら論理積。同一 RGB の別番号も raw 比較する。 sys/hal/gfx/v2/submit.c（run_one） の素 COPY は同じ転送形式・番号幅、0xcc、鍵/柄なし、安全な重複順の場合だけ sw_copy の生コピーへ渡す。他は raw S,D の鍵比較→S を宛先 raw 幅へ変換→ROP→格納。|
|3 STRETCH|ROP=0xcc。最近傍は軸ごとに floor((2i+1)src/(2dst))。双線形は画素中心の16.16位置から半画素を引き端をクランプ、分率の上位8bitで (a(256−t)+bt+128)>>8 を横→縦。積は64bit。鍵が指定されたら最近傍位置の変換前 S と旧 D で書込み可否を先に決め、補間自体は元の4標本を使う。PAT は設定済み mono・色柄を受理。mono の透明0だけ書かず、不透明 mono・色柄は全セルを通す。0xcc の出力色は元標本から取る。422 元の色変換・plane 制約は詳細4。|
|4 MONO|1bpp、行幅 ceil(dw/8)、MSB が左。fg または bg、透明 bg の0 bit は書かない。負 dx でも bit0 の原点を動かさない。|
|5 HOSTDATA／6 READBACK|宛先／元形式の生画素を同期転送。5 の元鍵は raw、4面は0..15。6 は元矩形の有効バイトだけ出力し padding と dirty を保つ。|
|7 ROP4|等寸、S を宛先 raw に一度変換し、P と D も宛先幅に揃え、元/先/柄を ROP3 と同順に評価。MSB-first の1bpp マスクの1は rop 下位8、0は上位8。透明 pattern セルは両方で飛ばす。|
|8 ALPHA|元は最近傍、opacity=fg.x（0..255）。ALPHA_PIXEL 有りは元を premul として使い、無しは元 A=255。M(x,y)=floor((xy+127)/255)。有効 A=M(As,opacity)、各出力=min(255,M(Sc,opacity)+M(Dc,255−有効A))、α成分も同順。一度量子化する。|
|9 LINE|始点を含み終点を除く。長さ0は0画素。major=max(abs(dx),abs(dy))、同値は x 主軸。e=2minor−major、現在点を出し、e>0 の時だけ副軸を進め e−=2major、主軸を進め e+=2minor。P=fg、S=0、宛先 raw に ROP。|
|10 SET_PATTERN|束の先頭で未設定。mono 8B、色は native endian の W×64。各命令を直前の設定に結び、次の設定で過去の内容を書き換えない。位相は宛先面 (x&7,y&7)、色柄は各宛先の raw 幅へ切る。mono の透明0は書かない。PAT の単発で設定なしは INVAL。|

PLANAR4 は専有 DRAW だけ。演算の番号幅4、転送は1番号1B。INDEX8 は8bit。色の展開は sys/hal/gfx/v2/format.c（expand・gfx2_to_argb） の bit 複製、格納はsys/hal/gfx/v2/format.c（gfx2_from_argb） の上位 bit 採用（565、1555、A8、L8、X の強制値を含む）。異形式・合成で番号が要る時は K0 の現在の論理表で RGB 距離最小、同点は小さい番号。番号への量子化候補は session の有効 N 色（4面16、INDEX8 表示256）、TrueColor 時の通常 INDEX8 は K0 の既定論理256色。転送・同形式 COPY は論理 RGB 往復を挟まない。色依存 GX 呼出しはキュー化前に表を取り、色変更前に既存 queue を flush する。
|面／演算|作成・使用できる形式（番号は SDK の fmt）|
|---|---|
|S|共通 CPU 線形面は1..8。sys/hal/gfx/v2/surface.c（gfx2_surf_new） の provider fmt_surface による一律拒否を pool 別にし、公開 fmt_surface は作成可能形式の和を示す。422 の作成・転送は詳細4の対応分。通常 fmt0、未知 fmt、寸法不正は INVAL。|
|V/G|GF は1..4の通常 V/G、G は本人 AS。各提供者の通常面 allocation・転送に実装された組だけを許可する。専有 CLIENT のみの提供者には通常 V/G を追加しない。他の5提供者の通常面は S のみ。既知形式で指定した pool/経路が未提供なら NOSYS、予約不足 NOSPC。scan は別に fmt_scanout、head/mode、scan 用 V 予約で判定する。S/G の作成で scan 可にはならない。|
|D|専有4面は fmt0 の番号 rows。packed は詳細2の binding の transfer_fmt（PEGC/Cirrus/of_fb は INDEX8、Trident/GF は mode の INDEX8/565/XRGB）だけ。D は bind で借用する。|
|op 別|B=通常の1..8または D の転送形式。FILL/MONO/HOSTDATA/LINE は dst∈B、READBACK は src∈B。COPY/ROP4/STRETCH/ALPHA は src,dst∈B、異形式も変換。STRETCH の422元だけは詳細4へ委譲（raw 鍵を定義できない422元＋SRCKEY は INVAL）。SET_PATTERN は面なし。MASKED_ROP は §2.2 の同形式制限、COMPOSITE は src,dst∈B、mask は種別ごとに7/4。詳細4の422 raw PUT/GET は独立の形式規則で扱う。各 op の役に合わない形式は INVAL、有効な組で実転送経路なしは NOSYS。|

### 2.2　拡張の入力（新設、slot 359/360）

公開 C は GNU89、Rust は repr(C)。構造体の整数は ILP32 native endian。有効バイト数は header を含む。面の pixel bytes は sys/hal/gfx/v2/format.c（gfx2_px_read・gfx2_px_write） の順。payload に USER ポインタを追加しない。

```c
/* 全て新設。W = unsigned long, I = int。 */
typedef struct {
    GFX2_ExtHeader h;
    GFX2_Op op;                   /* @8。FILL / COPY / LINE */
    W planemask;                  /* @88 */
} GFX2_MaskedRop;
typedef struct {
    GFX2_ExtHeader h;
    W dst, src, mask;             /* @8,12,16 */
    W rule, src_kind, mask_kind;  /* @20,24,28 */
    W solid;                      /* @32 premultiplied ARGB */
    I dx, dy, sx, sy, mx, my;     /* @36,40,44,48,52,56 */
    W w, hgt;                     /* @60,64 */
} GFX2_Composite;
int gfx2_draw_extended(GX *g, GXSurface *dst, GXSurface *src,
                       GXSurface *aux, const GFX2_ExtHeader *cmd);
```
C マクロと Rust の pub const（u32）は同じ綴り・値。GFX2_EXT_MASKED_ROP=1、GFX2_EXT_COMPOSITE=2。GFX2_RULE_ に CLEAR,SRC,DST,OVER,OVER_REVERSE,IN,IN_REVERSE,OUT,OUT_REVERSE,ATOP,ATOP_REVERSE,XOR,ADD を順に付けて0..12。GFX2_SRC_SURFACE=0、GFX2_SRC_SOLID=1、GFX2_MASK_NONE=0、GFX2_MASK_A8=1、GFX2_MASK_COMPONENT=2。
```rust
// os32api の crate root。gfx2_ext2d の repr(C) 各欄は上の C と同順。
pub use gfx2_ext2d::*; // GFX2_MaskedRop, GFX2_Composite, 定数と extern 宣言
extern "C" { // gfx2_ext2d 内。cmd はどちらの payload も先頭の h を渡す
    pub fn gfx2_draw_extended(g: *mut GX, dst: *mut GXSurface, src: *mut GXSurface,
        aux: *mut GXSurface, cmd: *const GFX2_ExtHeader) -> i32;
}
```

SDK の code 1・2 は cmd 内の sid=0 を検査し、同じ GX 系統の面から必要な sid だけを私有入力へ埋める。不要面は NULL。resident は段0 B の欄23 extended を使う。SDK の同期は [境目の表 v4](GFX_LIB2_SHARED.md) の S-Q-1・S-Q-2。raw と SDK は同じ演算を実行し、359 は内部 HW の完了まで待つ。発行後の IO で拡張全体を再送しない。
入口・照会は [境目の表 v4](GFX_LIB2_SHARED.md) の S-I-5・S-R-1・S-C-1。拡張の公開番号と正長は [境目の表 v4](GFX_LIB2_SHARED.md) の S-L-0〜S-L-8・S-L-32〜S-L-42。D3 の dispatcher 担当は S-I-5 の 3 引数の型で、命令の正長を copy_caller_bytes（sys/include/redir_access.h）で local へ 1 回写し、bytes を照合して run_masked・run_composite に渡す。今の sys/hal/gfx/v2/extended.h の gfx2_ext_command は 4 引数なので、最初に担当を結ぶ段 C がこの型を 3 引数に直し、gfx2_ext_copy を外す。入口が範囲を確かめた後の読み方に、回数の決まりは置かない。実面選択は359の内部 planner が行う。

**MASKED_ROP。** 内包 op は §2.1 の FILL/COPY/LINE の文法。COPY は同形式・等寸（番号幅4と8は別形式）、P は fg.v、PAT は束状態を持たないので INVAL。鍵は既存の COPY の規則。FILL/LINE は P=fg、S=0。マスク m は転送形式の格納幅（4面だけ4）へ切る。各対象画素の raw 結果は (ROP3(P,S,D)&m)|(D&~m)。m=0 は有効な空操作。X の未選択 bit も元値を保つ。線・鍵で対象外の点は dirty 不変、対象で同値を書いた点は dirty に含む。

**COMPOSITE。** dst は DRAW または通常 packed RGB/index/alpha/luma 面。src_kind=0 は同寸の面（src 必須、solid=0）、1 は定色（src=sx=sy=0）。mask_kind=0 は無し（mask=mx=my=0）、1 は A8 面、2 は ARGB8888 面の独立した A,R,G,B coverage。必要面の sid=0、形式違い、不明な種別は INVAL。A8 は通常 S を gfx2_draw_create(fmt=7,usage=CPU)→put で作る。成分面も通常 S に生の4成分を PUT する。段 C で allocation と PUT/GET の形式集合を両 CPU に登録する。mask の成分は premul 色でなく coverage、RGB>A も有効。元・mask の開始は非負、元・mask に w×hgt 全体が収まることを減算で検査。dst は64bitで端を計算し実面と交差する。寸法0は INVAL。クリップで元と mask の原点を同じ量だけ進める。

入力色は premul 表現。ARGB の色成分は A 以下が呼出者の契約、定色で違反は INVAL。面から読む非正規値は各 RGB を A まで飽和して演算する。αなし色は A=255、A8 は RGB=0。c=A,R,G,B ごとに k=255／mask.A／mask.c、S=M(src.c,k)、a=M(src.A,k)、D=dst.c、b=dst.A とする。各項を独立に M で丸め、O=min(255,M(S,Fs)+M(D,Fd))。演算番号と係数は次の通り。

|rule|0 Clear|1 Src|2 Dst|3 Over|4 OverReverse|5 In|6 InReverse|
|---|---|---|---|---|---|---|---|
|(Fs,Fd)|(0,0)|(255,0)|(0,255)|(255,255−a)|(255−b,255)|(b,0)|(0,a)|
|rule|7 Out|8 OutReverse|9 Atop|10 AtopReverse|11 Xor|12 Add||
|(Fs,Fd)|(255−b,0)|(0,255−a)|(b,255−a)|(255−b,a)|(255−b,255−a)|(255,255)||

αのある色面は最終 RGB を出力 A まで飽和して premul を維持。αなしの色面は黒背景上の premul RGB をそのまま §2.1 の形式に一度格納、A8 は A のみ。Dst は書込み0、Over で全成分の寄与・被覆が0なら飛ばす。Clear と Src では mask=0 でも結果を消す場合がある。実際に書く連続区間だけ通知する。

### 2.3　実面 planner、帯、発行順

```c
/* H/gfx2_int.h と H/gfx2_sw.h に、詳細3 の段 B が一度だけ定義する（K1c は足さない。詳細1 §2.2）。以下は新設・拡張。 */
/* gfx2_caller の捕捉・保持は SHARED v4 の S-C-1。 */
struct gfx2_input_view { const u8 *read; u8 *write; u32 pitch, row_bytes, rows; };
enum gfx2_edge { EDGE_NONE, EDGE_CPU, EDGE_ROWS, EDGE_IFC, EDGE_PCI };
struct gfx2_plan { enum gfx2_edge get[3], put; u32 via_v, tile_w, tile_h, save_bytes[3]; bool descending; };
struct gfx2_work { struct gfx2_surf *v[3]; u8 *tile[3], *saved[3]; }; /* 0=src,1=aux,2=dst */
struct gfx2_ext_exec { struct gfx2_exec ex; struct gfx2_surf *aux; const GFX2_ExtHeader *cmd; };
int gfx2_plan_actual(struct gfx2_adapter *a, const GFX2_Op *op, const struct gfx2_caller *caller,
    const struct gfx2_input_view *input, const struct gfx2_pattern *active_pat, struct gfx2_exec *ex, u32 *how);
int gfx2_plan_ext(struct gfx2_adapter *a, const GFX2_ExtHeader *cmd, const struct gfx2_caller *caller, struct gfx2_ext_exec *out);
int gfx2_reserve(const struct gfx2_ext_exec *r, struct gfx2_work *work); /* ex.plan と実面から予約 */
int gfx2_transfer_rows(const struct gfx2_ext_exec *r, unsigned role, unsigned write, const struct gfx2_rect *rect,
                       unsigned char *buf, W pitch, struct gfx2_work *work);
int gfx2_run_sync(const struct gfx2_ext_exec *r, struct gfx2_work *work, const struct native_changes *changed);
```
sys/hal/gfx/v2/gfx2_sw.h（gfx2_exec・int） の gfx2_exec に struct gfx2_plan plan と u32 planemask、const struct gfx2_caller *caller、struct gfx2_input_view input を追加する。planner は検証した view を値で写し、caller は入口が所有する値を同期呼出しの終了まで借りる。READBACK は各行の横断片 (x,y,w) ごとに rect=(元sx+x,元sy+y,w,1)、kernel pitch=w×転送cpp と同容量の帯を gfx2_transfer_rows に渡す。V に退避済みなら rect は V 上の対応座標。既存 GF/SW hook には ex の私有コピーを渡し、ex.op は sx/sy/sw/sh/pitch をこの rect と kernel pitch に置き換え data を消した私有 op を指す（sys/dev/video/geforce/gf_v2_ops.c（readback）、sys/hal/gfx/v2/sw_readback.c（gfx2_sw_readback））。native rows は同じ rect・帯・kernel pitch を受ける。元の caller pitch は出力範囲の検証と copyout の行送りに使う。成功した有効区間だけ ex.input.write + y×caller_pitch + x×転送cpp へ copy_to_caller(&ex.caller->access, 宛先, 帯, 有効byte数) で返す。caller は [境目の表 v4](GFX_LIB2_SHARED.md) の S-C-1 で捕捉した値を使う。view と caller の参照は submit/361 の復帰で終了し、fence・queue に残さない。80B の submit/361 は上の唯一の gfx2_plan_actual を使い、caller で面・世代を解決し、4面なら同じ ex を check_native に渡す。submit は入口で範囲を確かめた input とその時点の柄で全件を計画・予約後に実行、361 は照会用 input と空柄で how を返す。359 の gfx2_plan_ext は code1 の埋込 op・正規化 mask、code2 の src/aux/dst・定色を展開する。両入口は面解決・転送辺判定を共用し、359 は mask を全幅に初期化する80B入口を通さず reserve→run_sync→必要な wait→解放。plan は get/put の終端、via_v の役別 bit、帯と退避量を持つ。通常 op の同期実行では ex を包み aux/cmd=NULL とする。
帯の hook に渡す私有 exec は次の形とする。actual_src と actual_view は同じ転送辺で解決した面と view。G→V の後は予約 V とその view、rect はその V 内の位置を指す。
```c
struct gfx2_exec part = r->ex;
GFX2_Op op = *part.op;
op.sx = rect->x; op.sy = rect->y; op.sw = rect->w; op.sh = rect->h;
op.pitch = pitch; op.data = 0;
part.op = &op;
part.src = actual_src;
part.sv = actual_view;
```
GX の帯は SDK 私有の次の型を受ける。面は公開記述と GX のハンドルで解決し、別 sid の backing の非交差を公開情報で証明できなければ依存元を全退避する。
```c
struct gx_band { GXSurface *src, *aux, *dst; GFX2_SurfaceDesc desc[3]; const GFX2_Op *op;
    const GFX2_ExtHeader *ext; GXRect sr, dr, mr, clip, band; int x2, y2;
    const unsigned char *input; unsigned char *output; W pitch; const W *palette; W colors; };
int gx_run_band(GX *g, const struct gx_band *b); /* SDK 内部。op または ext、線端は元座標 */
```

1. submit は両出力の書込み先を確認する。done と fence の戻りは下の表。入口判定は [境目の表 v4](GFX_LIB2_SHARED.md) の S-R-1・S-C-1。束の op は今の gfx2_submit の 1 回の写しを使う。入力行と柄は入口で範囲を 1 回確かめ、実行の時に USER から直に読む。呼出しの間アプリは走らないので値は変わらない。束内の SET_PATTERN は実行の順に kernel の柄の状態へ写し、後続の命令はその時点の状態を使う。専有4面 HOSTDATA は clip 外も含む各有効入力 byte が0..15かを発行前に直に読んで調べ、16以上なら全束 INVAL。padding は対象外。READBACK は出力範囲を検証する。その出力範囲が同じ束の後続の命令の入力の範囲と重なっても、今のコードのとおり拒まない（重なりの検査は足さない）。入力は実行の時に直に読むので、後続の命令は READBACK が書いた値を読む（既存の fixture tests/support/fixtures/gfx2/gfx2_submit.c の試験 10 が固定している今の動き）。この時だけ、走査1 が確かめた後の専有4面の HOSTDATA の入力に 16 以上の番号が入り得る。走査2 は確かめ直さず、rows は番号の下位 4 bit を書く（詳細1 §2.2 の rows の行と同じ規則。検査は rows の前の 1 回だけ）。SRCKEY の比較は、今の HOSTDATA と同じく転送元の値のままで行い、下位 4 bit にしてから比べない（詳細1 §2.2）。束は成功で、INVAL にも LOST にもならない。全件の文法、権限、面状態、範囲、適合と scratch の確保を発行前に済ませる。後ろの拒否でも先頭を書かない。元画素自体の退避は**その命令の直前**、prefix の書込みを反映した時点で行う。
2. 361 と submit の入口は [境目の表 v4](GFX_LIB2_SHARED.md) の S-R-1。361 は割当、kick、wait、dirty 変更をしない。柄は、次の公開の呼出しに効く形では残さない（K1c の 361 は既存の check_one を共用するので、SET_PATTERN の照会は束の static の柄の kind と色を書く。次の 361 と submit が頭で必ず空にするので、その中身はどこからも読まれない。詳細1 §2.2）。負 rc の時は how を書かない。専有面は詳細1/2 の check_native、通常面は backend check→見える backing の HAL SW。照会の後に世代が変われば、次の submit の入口が STALE を返す。 361 は束先頭相当。4面 HOSTDATA は有効 byte を読んで番号を検査し、写しを持たない。PAT 使用 op は未設定 INVAL、正当な単独 SET_PATTERN は入力8/256Bの読出し範囲を調べ 0/how=SW（保持なし。次の公開の呼出しに効かないという意味）。束内の PAT だけが直前の SET_PATTERN の柄を使う。READBACK は元形式から有効幅を計算し、各出力行末の桁あふれ・pitch・書込み権限を検査、転送は0。
3. 名前の違う sid も同一 DMA 空間、確保世代、各行の base/pitch/byte 範囲で重複を調べる。等形式・同 pitch の平行移動は同じ物理空間の clip 後の byte 開始差 Δ=(dst.base+dy*pitch+dx*cpp)−(src.base+sy*pitch+sx*cpp) を広い整数で求める。全行・各対応画素で一定なら、交差かつ Δ>0 は高番地の行・横帯から、それ以外は低番地から読む。各帯は PUT 前に退避し、局所 y や sid で順を選ばない。拡縮、変換、複数入力の合成、単一移動で表せない交差は全交差の依存元と mask を最初の宛先書込み前に退避。拡縮はフィルタの隣接標本まで含む。必要サイズは広い整数で算出し、確保不能は事前 NOSPC。
4. HAL の同期実行または GX の T は、前の依存 fence を待ち、GET→整数演算→各行の実書込み区間だけ PUT。COMPOSITE の定色 Src・mask 無しは旧 D に依存せず GET は不要。同幅の全行を埋める密な出力は予約帯に収まる連続行を一つの矩形 PUT とし、計画と終端で同じ断片を使う。4面は番号 rows、packed は実 DRAW の rows。raw 拡張359にも同じ転送手段を内部で用意する。本人の未 map の G には先に1行以上の V を確保し、G→V COPY/wait→READBACK、逆は HOSTDATA/wait→V→G COPY/wait。最後の待ちまで保持。所有照合は [境目の表 v4](GFX_LIB2_SHARED.md) の S-C-1。読めない／書けない辺を成功扱いしない。 新設の終端 gfx2_transfer_rows は S/可視面＝同期 CPU access、D＝native rows、未 map G＝同形式 GF 素 COPY と V の HOSTDATA/READBACK の直接発行・wait。SDK は raw submit/wait または lock/unlock、HAL は解決済み面の同じ低層 emit/wait を呼ぶ。HAL 側の V↔CPU は provider の upload/readback を同期完了まで、G↔V は M2MF の同形式 COPY を完了まで行う。辺の preflight で不適合なら NOSYS、再び planner/T を呼ばない。 GX は raw surface_create(VRAM,STAGING)、HAL は gfx2_surf_new で実幅1行以上の同形式 V を取得。未 map の src/aux/dst 各1、最大3面を各経路の発行前にまとめて確保（CPU帯と依存元全退避も同時）。一部不足は予約者が逆順解放して NOSPC。run か待ちが失敗した時は adapter が LOST になり（gfx2_adapter_lost）、予約者は確保した V と帯を通常の解放で返す。LOST の間の解放の扱いは既存の経路（sys/hal/gfx/v2/surface.c の gfx2_surface_free）のままにし、拡張のための隔離の状態を足さない。 各 V は帯の最大幅・高さに対し pitch×(h−1)+w×cpp が予約内であることを確認する。V↔CPU は直接 access できれば CPU、PUT のみ sys/dev/video/geforce/accel_transfer.c（transfer_ifc） と sys/dev/video/geforce/accel_ifc.c（gf3_ifc） の形式・帯長・整列後 word 数・面全体の2D条件に加え、各非空断片が rows ≤ (16384−1)/rowbytes を満たし、これらが全断片で成立すれば IFC。他は PCI M2MF で staging_live 必須、cpp 単位の横分割と行数制限を満たす。疎な PUT は可能な最短区間も検査する。詳細2 の gf_plan(ctx,ex,&how) が各断片の適合と必要な staging_live を判定する。GF check は 0/HW を成功、0/NOSUPPORT を NOSYS に写し、HAL はこの NOSYS だけで可視 SW を調べる。全経路なしは361が 0/how=0、実行が発行前 NOSYS。必要な PCI staging の不足は NOSPC。gf_plan は適合だけを判定し、装置の故障を調べない。既知の故障（LOST）は 361・359 の入口が [境目の表 v4](GFX_LIB2_SHARED.md) の S-R-1 の順で IO を返す。submit の入口は今の sys/hal/gfx/v2/submit.c のまま足さない（S-R-1。旧世代は STALE、現世代の LOST の空束は done=0 と最新の発行済み f で 0、発行に進んだ束は手順6の故障の経路）。新しい故障は既存の発行の経路（各 accel_* の発行列が呼ぶ gf2_fault_check）と fence の待ちが検出し、§2.3 手順6で処理する。361 は判定を返して終わる。raw359 は同じ判定で全辺を予約し、GX は予約した V 上の必要な各辺を361で照会する。負 rc なら両者とも予約を解放し終了。準備時に判明した不足は先行 G→V COPY を含む全発行より前に返す。
5. DRAW の書込み集合を発行前に用意。SW・native は成功時の通知を採用、HW は dense が既知の場合に矩形、疎な DRAW は省略位置が事前に確定できる時だけ HW。先行書込みを待たずに古い鍵値を測って通知しない。未知の途中書込みは IO、DRAW の扱いは段0 C、窓 COPY は [境目の表 v4](GFX_LIB2_SHARED.md) の S-C-2。 Trident の疎な D は既定 SW。候補にする時は先行依存 fence 完了後・最初の設定前に、退避した変換前 S と旧 D の鍵述語、または設定済みの mono の位相から書く連続区間を作れる場合に限る。同色上書きも含め、完了後の差分を使わない。 DSTKEY の DRAW は S=D=k を1画素でも含む、または発行前にその不在を証明できない場合は命令全体を SW とする。先行命令が判定画素を書き得る束では計画時に SW を選ぶ。
6. HW の発行と失敗は今の sys/hal/gfx/v2/submit.c（run_one）のままにする。emit が INVAL か NOSYS を返したら予約を放棄し、副作用前の拒否とする。それ以外の失敗は gfx2_fence_commit_fail が f を失敗にし、adapter は LOST になる。submit は IO を返し、後続を発行しない。束末の kick が故障した時は、rc が NOSYS/INVAL でも IO を返し、最新の発行済み f を失敗として記録して LOST にする。以後の口は IO か STALE を返す。故障の種類や位置で戻りを分けない。対象の開始位置と kick 済みを低層から返す出力は足さず、GfxBackendV2 の emit・fence_emit・kick の署名を変えない。fence の公開の戻りは [境目の表 v4](GFX_LIB2_SHARED.md) の S-F-1〜S-F-5。DIRECT は [境目の表 v4](GFX_LIB2_SHARED.md) の S-I-6（layer_direct_add・begin・finish、結ぶのは詳細5 の 5b）、動画の待ちは S-I-2・S-I-3 を使う。同期辺（CPU・native rows）の前は、既存の gfx2_cpu_begin か gfx2_surf_quiesce で触る面の依存 fence を待つ。旧束の依存も同じ待ちに入る。未 kick の命令は提供者の fence_wait が送り出す（sys/dev/video/geforce/gf_v2_fence.c の gf_v2_fence_wait）。同期辺の途中 IO は後続の発行を止める。
7. READBACK の同期転送が失敗した時は、今の run_one のとおり IO を返して adapter を LOST にする（gfx2_adapter_lost）。公開 f が 0 でも同じ。G/gf_v2_ops.c の readback → G/accel_transfer.c の download → G/accel_m2mf.c の内部 wait の失敗を呼出し元まで戻す。完了した帯だけを copyout する。停止の確認ごとに backing・staging・AS を分けて持つ状態は足さない。
8. GX の queue は64命令・入力8192B。put/mono は戻る前に有効 byte を所有領域へ写す。満杯なら順に flush、幅超過は横分割して mono の開始 bit を詰め直す。GET、CPU access、free、色変更、mode、park、COMMIT、present、close、同期拡張が同期点。同期点は flush の後、保存した最新の f を 1 回 fence_wait する。成功したら保存 f を 0 にし、失敗はその rc を返す。待ちの前後で登録・世代を照合し直さない。失効は kernel の各口が入口で STALE を返す。保存 f と再送可否は [境目の表 v4](GFX_LIB2_SHARED.md) の S-Q-1・S-Q-2・S-F-3。raw 柄束は分割しない。
GXRect の元座標/clip/線端を広い符号付き整数で検証し、raw 化する各座標は −32768..32767、各寸法は0..65535かつ op 別の正寸法条件内。外れる値を cast して送らない。正当な広い幾何はキューの先行命令を flush/wait 後、元の値のまま T、無効な元範囲・入力長は INVAL。帯の終端転送に raw 表現可能な面内矩形が作れず同期 CPU/rows もなければ発行前 NOSYS。
帯の引数は (元 op/広い幾何, 面内 clip, 今回の行・x区間, 元データ/pitch, 色表)。STRETCH/ALPHA の i=x−元dx、j=y−元dy、LINE は元始点の誤差列を走査し区間内だけ出力、MONO は元 bit i で読んで転送帯へ詰め直す。帯幅を倍率の分母に使わない。

submit の戻りは次の表のとおり。fence の出力は、入口の拒否の行を除くどの行でも「その adapter の最新の発行済み f」（今の gfx2_submit の k_fence。HW の発行が一度も無ければ 0）で、done は実行を終えた件数。GX は非零の fence を保存し、次の同期点で 1 回待つ。

|束の結果|rc|done|adapter|返した f の wait・query|
|---|---|---|---|---|
|入口の拒否。done・fence の書込み先の不正（INVAL）、adapter の番号の不正（INVAL）、未 ACTIVE（NOSYS）、旧世代（STALE）、n の過大・ops の範囲の不正（INVAL）、呼び手の取得の失敗（INVAL）。この順は本体の順で、照合する所は HAL の直呼びと WM の表の欄16。USER の呼出しでは、done・fence の書込み先と ops の範囲は既存の生成 wrapper が先に確かめ、外れていれば呼び手を kill する（今の動き。段0 A）。op の中の data の範囲は wrapper の後の走査1 の INVAL。|左のとおり|書かない|不変|出力は無い。GX は呼ぶ前に done と fence を 0 にしている（実装済みの userland/lib/gfx/v2/queue.c（gx_flush_prior））。|
|走査1の拒否（文法・owner・面の世代・範囲・経路なし・確保）。束の前に発行済みの f があっても同じ。|INVAL/BUSY/STALE/NOSYS/NOSPC|0|不変|f は前の束の物。wait は完了を待って 0。|
|先頭 k 件の成功の後、次の emit が副作用前の NOSYS/INVAL。束末の kick は成功。|NOSYS/INVAL|k|不変|wait は 0。|
|同じ束で、束末の kick が故障。|IO（kick の故障を優先する）|k|LOST。最新の発行済み f までを失敗として記録。|完了済みの f は 0、未完の f は STALE。query の failed_upto は最新の発行済み f。|
|途中の emit・fence の発行・同期辺の故障（副作用の後）。|IO|失敗の前までの件数|LOST。失敗した f までを失敗として記録（gfx2_fence_commit_fail）。|同上。|
|全件成功。|0|n|不変|wait は完了を待って 0。|

wait(f) の規則は 1 つ。完了済みの f は adapter が LOST でも 0、失敗区間に入る f と LOST の時の未完の f は STALE（sys/hal/gfx/v2/fence.c（gfx2_fence_wait_k）、実装済み）。束末の kick の故障の行だけが今のコードと違う。今の gfx2_submit は rc が既に負の時に kick の故障を捨て、失敗区間も記録しない。直しは末尾の「既存の直し」の 1 件。

単発へ進める条件は [境目の表 v4](GFX_LIB2_SHARED.md) の S-F-3・S-Q-2。単発の SW・T の前に、保存 f を 1 回待つ。以下は GX が生成した独立命令に適用する。

|単発照会・実行の結果|GX の次動作|
|---|---|
|361 が0/how=0|未発行。T 一度、成功時だけ次へ。|
|361 が0/HOW_SW|HAL SW へ単発 submit。成功時の T は0回。|
|361 が0/HOW_HW|HW へ単発 submit し依存を待つ。|
|上記の単発 submit が副作用前 NOSYS、done=0|保存 f（返った最新の f を含む）を 1 回待ってから T 一度。|
|361 の負 rc、submit の INVAL/BUSY/NOSPC/IO/STALE、非零 f の失敗、prefix wait 失敗、T の失敗|rc を返し停止。queue の残りは捨てる。T の再入・次命令の発行は0。GX は自動で再 bind・再送をしない。STALE・IO の後の取り直しは [詳細8](GFX_LIB2_D8_DESIGN.md) §2.3 の mode・close の手順。|

### 2.4　x86 と PowerPC の適合境界

|実面|発行できる条件と完了の境界|
|---|---|
|PC-98 4面／PEGC／PowerMac of_fb|4面は詳細1の素塗り・同じ binding の COPY・MONO・転送だけ native SW。PEGC/of_fb は論理 DRAW の packed rows。MASKED_ROP と COMPOSITE は全て整数 SW。of_fb の CLUT 写像は確定側だけ。|
|Cirrus|詳細2の INDEX8 CLIENT の密な素塗り/同面 COPY だけ。mask 全幅なら同じ操作へ縮約可。部分 mask、LINE、成分 mask は SW。|
|Trident|旧 hook は INDEX8 CLIENT 同一 base/pitch に限る。新設の面指定経路は GE 初期化、feature、同 cpp・mode byte pitch、両 off の pitch 整除、off/pitch を足した終端座標、領域所有を純粋に検査する。SHADOW S は SW。初回の結線対象は INDEX8 V。565/XRGB は低層の能力として記録し同じ実面 fixture が成立する段まで SW。|
|Trident の鍵・柄・線|単一点の鍵だけ候補。src一致を飛ばす／dst一致だけ通すのうち S≠D で識別できる3組を物理観測し、再現した向きだけ結線。範囲鍵、両鍵、全1に複製される鍵、観測前は SW。mono pattern は割当あり・宛先位相が面内原点と一致する時に upload→塗り→sync。LINE は実線の軸平行から結線、端点を除いた長さと逆向きを照合、斜線は全8象限でタイが一致するまで SW。部分 planemask は全て SW。|
|GF 0221|詳細2の V/G 転送条件。素 FILL/COPY/MONO、柄ROP、STRETCH は実 reservation/gen/base/pitch/fmt/範囲を check/emit 共通 preflight で照合。MONO は不透明・対応形式・**元の dst 矩形全体を描いても clip と一致**する時だけ。STRETCH は下の許可式を使う。重複 COPY の方向を保証できない場合は HAL SW、HOW_NOSUPPORT なら §2.3 末尾の表の条件で T。|
|GF の部分 mask|INDEX8/565 の V、単色 FILL または P 非依存・同形式 V COPY のみを評価。鍵・LINE・柄・32bpp は SW。実画素で登録済みの (fmt,op,ALU) 集合は基点で空。§5 の照合を通った組だけを静的に登録する。|
|GF の COMPOSITE|NV44 class の物理合成は hw=1。3D の予約は NOSYS のまま。2D の整数合成は S、直接読書可能な V/G、または同期帯で完了する。|

**GE の完了と鍵。** sys/dev/video/trident/accel.c（ge_poll・tri_clear_sync） の ge_poll は期限切れで GE_STATUS=0 を書き、期限切れの失敗を返す。E の新経路はこの失敗を IO に写し、全 sync（柄 upload 前を含む）は idle を実読した場合だけ成功とする。期限切れはリセット成功でも IO。鍵 COPY は ClearSync の idle 後に GE_OPERMODE=engine_operation を復元し、復元の書込みの失敗も IO。以降の無鍵 COPY は復元の成功を前提とする。IO を返した時は §2.3 手順6の共通の経路で adapter が LOST になり、以後の口は IO か STALE を返す。DRAW ごとの隔離と、確定画像から新しい DRAW を bind し直す経路は持たない。
鍵を展開した後が全1、範囲鍵、両鍵は SW。単一点鍵 k の (S==k,D==k) を (0,0),(0,1),(1,0),(1,1) と並べると、SRCKEY の書く列は 1100、DSTKEY は 0101。GE の物理観測は最初の3組に S≠D を与えて書込みと省略を識別する。(1,1) は両方向とも GE 許可の根拠から除く。DSTKEY の (1,1) を含む DRAW は §2.3 #5 の SW が同色を書いて dirty を立てる。選択した意味と実画素・解除後の無鍵出力が一致した側だけ許す。
**ALU 対応。** 左から番号0..15。COPY の P 非依存 ROP3 は 00 88 44 cc 22 aa 66 ee 11 99 55 dd 33 bb 77 ff、FILL/LINE の S 非依存 ROP3 は 00 a0 50 f0 0a aa 5a fa 05 a5 55 f5 0f af 5f ff（sys/dev/video/trident/accel.c（ROP_COUNT・pattern_rop））。一致した列番号を tri_* に渡す。GF でも同じ番号を使い、FILL は公開 P=fg を HW の S=color に、COPY は公開 S を HW の S に渡す。
GF では各 bit の候補 ROP が全 m,S,D に対し m?ALU(S,D):D を満たすことを先に検査する。現 rop_table[0][1]=0x00 等はこれを満たさず SW。許可された組は pattern bind→format→SELECT=1 (mono)→mask 色と全1柄→ROP bind/value→operation→面→描画。次の色柄は再 bind→format→SELECT=2→色データ→ROP→operation から設定し直す。変更は sys/dev/video/geforce/accel_rop.c（gf3_rop_set） と sys/dev/video/geforce/accel_rop3.c（gf3_rop3_set） の既存列に合わせる。
```c
/* sys/dev/video/geforce/gf_v2_ops.c（emit） の custom 判定より前。純粋判定で許可済みの V だけ。 */
if (ex->planemask != fullmask) {
    u8 alu = plan_alu; /* §2.4 の列番号。登録表の fmt,op,alu と同じ値 */
    u32 m = ex->planemask & fullmask;
    rc = op->op == GFX2_OP_FILL ? gf3_fill_emit(g->g3, &dst, r, op->fg.v, alu, m, dl)
         : gf3_copy_emit(g->g3, &src, &dst, sr, r.x, r.y, alu, m, dl);
    return rc ? OS32_ERR_IO : 0;
}
```
**GE 軸線。** 固定軸が clip 外なら空。主軸始点 a、終点 b、clip [l,u) に対し a<b は [a,b)、a>b は [b+1,a+1)、同点は空。交差 [L,U) の順方向始点 L、逆は U−1。tri_line_setup(fg,−1,alu,0)、tri_line(...,dmaj=U−L,dmin=0,error=0,len=U−L,octant,dash=0,phase=0)。octant は縦・減少軸の対応 bit。斜線は SW。XAA の12bit宣言は誤差項の幅だけを示す（1.3.8 trident_accel.c:143–147）。追加許可には同版の線設定で GE_SRC/DIM に詰める主副増分・誤差・長さを OS32 の引数と対応させ、境界値を含む全象限のタイ・clip・端点を実画素で照合する。
**GF scale の許可式。** geom && exact_class。geom は SRCCOPY、flags に SRCKEY/DSTKEY/PAT なし、同形式の対応 src V/G→dst V（dst≠INDEX8）。元の sr/dr と交差 clip が非空、sr は元面内、dr と clip は先面内、clip⊆dr。負の元 dr を clip して許可しない。sys/dev/video/geforce/accel_surface.c（gf3_surface_check・gf3_ram_check） の純粋な SIFM_SRC(sr)、2D(dr,clip,先面全体) の検査を使う。元 sx,sy≤4095、元面寸法・先の各欄・pitch は16bit、base/pitch は所定整列。正規化 DMA が同じなら全 backing の半開 byte 区間が非交差。各軸 n=元寸法,d=先寸法で 0<(n<<20)/d≤0xffffffff を64bit整数商で調べる。
初回の検証候補 exact_class は RGB565、最近傍、両軸 n=d、clip=dr、元先 V、倍率ちょうど1。中心の標本は sr 原点+i,j で全て sr 内。物理照合前はこの集合も空。filter は隣接4点の端クランプ、8bit分率の二段丸め、HW の実読が sr と backing 内に収まる証拠がないので全て SW（退避には4点を含める）。他倍率・部分 clip・別形式・G は登録しない。許可表は fixture の構造検査と実機の画素一致が揃った組のみ。
360 の (hw,now_hw,now_sw,exact) は code1 の GF で (1,1,1,1) を上記部分 mask の結線後に返す。結線前は第2欄0。code2 の GF は (1,0,1,1)。他の5提供者は両 code とも (0,0,1,1) を SW 結線後に返す。全幅への縮約だけで任意 mask の HW 能力を立てない。両 CPU の利用者は同じ put→演算→get→present を使う。

## 3　大きさの見積もり

共通 HAL の既存 SW との差分と同期拡張で text 約4–7KiB、GF/Trident の module 各1–2KiB、両 CPU の libos32gfx2.a の帯・queue 接続約2–4KiB（L0 全体の内数）。常駐 GX は段0の13312B＋色表最大1024B。重複時の一時領域は交差元の行幅×行数と mask の同量。入力の写しは持たない。一時領域は実行時に確保し、束の完了か失敗の後に返す。FD 空き64KiB、vmkernel.lz4 508KiB、kdebug.bin image/mem 各256KiB の上限は各段の make all で確認する。段ごとの見積もりは目安で、超えても実装を止めない。止まるのは物理の上限（MAX_IMAGE_SIZE 520,192 B）に触れる時だけ。fixture は host に置く。

## 4　ファイルと段

各行は半日〜1日の実装単位。新設 .c は作成段で build/sources/ownership.mk と対象側の実行集合（H は build/sources/common.mk（C_COMMON_EXEC） の wildcard、装置は該当 module/組込集合）に登録しリンクする。SDK archive は build/libs.mk、programs.mk、ppc-user.mk の詳細 L0 登録に含める。

|段・依存|機能別のファイルと概算行数|
|---|---|
|fixture 先行（最初の段）|§5 冒頭の host fixture と変異だけを作る。main に入っている（tests/registry.toml の gfx2_fault_submit・gfx2_fault_refresh）。照合するのは今の fence.c・submit.c の戻りだけで、対象の開始位置の伝達と READBACK の隔離は対象にしない。製品変更は A 以降で行う。|
|A　fixture 先行・K0後|新設 sdk/include/os32/os32_gfx2_ext2d.h 約45行、sdk/rust/os32api/src/gfx2_ext2d.rs 約45行。payload、定数、GNU89/Rust の size/offset。段0の359/360を両 CPU から利用する。|
|B　A後|新設 H/plan_actual.c 約110行で解決済み面の適合。op は今の gfx2_submit の写しを使い、柄と転送入力を私有化するファイルは作らない。専有4面 HOSTDATA の番号の事前検査は H/submit.c の最初の走査に置く。H/check_op.c、H/submit.c の既存二走査へ各20–40行、詳細1の native_submit と共用。 B が H/gfx2_sw.h の gfx2_exec.planemask（80B op は全幅、code1 は正規化値）、詳細1と共有する caller/input_view/exec、plan/work の型と面解決、予約境界を先に提供する。|
|C　B後|新設 lib/gfx2_pixel.h 約90行にポインタ非依存の整数 ROP・量子化・合成係数を置き、H の sw_*.c は担当 op ごとに約8–30行で実区間を送る。sys/hal/gfx/v2/caps.c（gfx2_caps_from_v1）、sys/hal/gfx/v2/surface.c（gfx2_surf_new） に通常 S の 1..8 の作成と pool 別適合を結線（約15行）。scan や V の対応形式は独立に判定。新設 H/masked_rop.c 約75行、H/composite.c 約125行。H/extended_2d.c 新設約80行で header、面、重複退避、同期完了を結線する。C の HAL 帯終端は新設 H/transfer_rows.c に置く。C では S の辺だけを実装し、D/V/G の辺は事前 NOSYS にする。D/V/G の辺は F の最初に結線する。360 の SW 結線後の値（§2.4 末尾）は C の最後に返す。|
|D　B後、Cと並行可|H/submit.c の発行部と H/fence.c は今の戻り（INVAL/NOSYS は予約の放棄、他の失敗は gfx2_fence_commit_fail で LOST）のままにする。入口の拒否が done・fence を書かない事も今のまま。直すのは 1 点だけで、束末の kick の故障を rc が負の時にも IO で優先し、最新の発行済み f を失敗として記録する（§2.3 の表、末尾の「既存の直し」。この段で H/submit.c に入れる）。sys/hal/gfx/gfx_hal2.h の GfxBackendV2 の署名と内部 ABI の版は変えない。同期 readback の失敗は H/transfer_rows.c が rc をそのまま返す。新設 G/gf_v2_preflight.c 約105行、G/gf_v2_ops.c 約45行で共通判定と mask を結線。B の planemask と許可集合を使い、G/accel_rop.c の mono 選択を明示する。既存 check/emit と native 判定が同じ値を読む。部分 mask 非対応の提供者で素演算に化けないよう HAL が候補を絞る。|
|E　B と詳細2の面指定後|新設 T/trident_draw_2d.c 約105行で操作→低層引数と同期結果、詳細2の trident_draw.c に呼出し約10行。鍵の物理観測を満たすまでは純粋判定を SW とする。 T/accel.c の poll の期限切れと比較状態の復元を同段で結線する。|
|F　B/C/Dと詳細1/2の rows 後|新設 userland/lib/gfx/v2/extended.c 約50行で SDK のハンドル束縛。F の最初に H/transfer_rows.c の D/V/G の辺を結線し、C が置いた事前 NOSYS を外す。L0 で詳細3が新設した queue.c と詳細8が新設した transfer.c に F で各約60行を追記し、 prefix、帯転送、USER G を扱う。queue.c の同期は §2.3 手順8 の「flush の後、保存した最新の f を 1 回待つ」だけにする。単発 T の画素にも C の演算を使う。|
|各段と同時|tests/support/fixtures/gfx2/ に §5 の機能別 C、tests/gfx/ に runner、tests/registry.toml に sources/basis/mutations。host の故障注入は製品の経路に入れない。|

## 5　受入　順序・host fixture・変異

|段|入力の順序 → 合格の観測|検出する変異|
|---|---|---|
|fixture 先行|実 H/fence.c・H/submit.c と遅延 backend。HW の発行が途中で失敗 → IO、adapter は LOST、失敗した f の wait は STALE、query.failed_upto はその f、旧世代の submit は STALE。公開 f=0 のまま実 GF READBACK の内部 wait が失敗 → IO、失敗した帯の copyout 0、adapter は LOST。成功対照では wait 後に有効 byte を写す。|失敗の登録を落とす、READBACK の失敗で LOST にしない。|
|A|両 CPU の GNU89/Rust で [境目の表 v4](GFX_LIB2_SHARED.md) の S-L-1・S-L-2 と各欄 offset・定数・const 宣言を照合。|同寸の src/mask 欄を入替。|
|C|両 CPU の USER と WM thunk に、正常・誤長・末尾不足の2D payload を渡し [境目の表 v4](GFX_LIB2_SHARED.md) の S-I-5・S-C-1 と照合。誤入力で面・fence 不変。|短い入力で発行する。|
|A/C|常駐表の offsetof(extended)=100 と隣接欄96/104、raw 359/360 の予約番号を [境目の表 v4](GFX_LIB2_SHARED.md) の S-L-8・S-L-32〜S-L-42・S-R-1 と照合。|隣接欄を使う、予約された3Dを発行する。|
|F|実 SDK extended.c から resident GX で有効な拡張を実行。署名別の表 stub で欄23だけ1回、隣の22/24は各0、引数と rc の伝達を照合。|SDK の呼出し先を隣の欄へずらす。|
|B|全束の最後に不正文法・別 owner・失効・経路無しを各々置く → INVAL/BUSY/STALE/NOSYS、先頭未実行、done=0、fence は束の前の最新の発行済み f（先に 1 束を発行しておき、その f が返る事を照合）。故障中の有効世代は、361 が IO、空の submit は今の submit.c のとおり 0・done=0・fence=最新の発行済み f（§2.3 手順4）。2回 SET_PATTERN の間と後で異なる画素、次束には持越し0。|先頭を先行発行、最後の柄を双方に使用、拒否の時に fence を 0 にする。|
|B|先頭 FILL、後続の4面 HOSTDATA 有効行末に16 → INVAL、done=0、書込み0。padding の16は無視。READBACK の出力先を後続の HOSTDATA の入力と重ねた束は今のとおり成功し、HOSTDATA は READBACK が書いた値を読む。重ねた値が 16 以上（0x6d）の時も束は成功で、専有4面には下位 4 bit（0x0d）が書かれる。|rows まで番号検証を遅延、rows が 16 以上を拒む。|
|B|361 と単発 submit の SET_PATTERN、柄なし PAT、書込み不可な末行の READBACK、実面不適合を比較。照会時の割当・kick・wait・柄・dirty 更新は全て0。|361 で待ちを呼ぶ、単発間で柄を保持。|
|B/C|実 GF readback・HAL SW・native rows それぞれで、(sx,sy)=(3,2)、幅5・高さ3の行別画素を INDEX8 の1行帯へ読み、caller pitch=13 で返す。終端の各 rect=(3,2+y,5,1)、pitch=5、有効5B、kernel 帯末尾・caller padding・別 caller の番兵を照合。USER と常駐表（通常／USER frame を残した WM）で成功。末行だけ USER の PTE を書込不可にし、361/submit とも INVAL、全行の終端・copyout 0回。常駐（WM）は TRUSTED（詳細8 §2.3、境目の表 S-C-1）で APP 帯の事前の番地検査を足さず、有効な領域で caller pitch・padding と保存 USER frame に影響されない事を照合する。|GF/SW に元 op を渡す、native に caller pitch を渡す、常駐で保存 USER frame を選ぶ。|
|B/C・P2-1|非零原点 (3,2) の G から原点 (0,0) の予約 V へ COPY/wait。GF と SW の帯 hook で src・sv・rect を採取し、V の元画素列だけが caller に届くことを照合。元 G の (0,0) には別色の番兵を置く。|元の ex.src または ex.sv を残す。|
|C と詳細1/2 の DRAW・部分 present 結線後|同じ行に MONO の離れた1bit、閉区間鍵の COPY、外に未確定番兵 → 成功通知の区間と部分 present の実 front、穴の旧色、次の present で外の番兵を確認。旧 dirty のある穴はその旧 dirty の意味を保持。|外接矩形通知、全透過で dirty を消す。|
|C|ROP3 の全真理値、ROP4 の bit7/bit0、柄の x=7/8 と y=7/8、双鍵の同番号と同RGB別番号、HOSTDATA/READBACK の padding 番兵 → 独立な期待 byte 列と一致。|P/S 入替、鍵端の排除、padding の転送。|
|C/F|両 CPU の公開 create→put→copy→get。INDEX8 番号1=RGB(1,2,3) を ARGB8888 に無鍵 COPY → byte 03 02 01 ff。ROP4 は rop=aa66、D=ff020201 なら mask bit=1 は00030002、bit=0 はff020201。A8=80 と ARGB8888 成分 mask も公開 create/put→COMPOSITE→get で照合。|異形式を元 cpp で memcpy、生番号を XOR、S を provider fmt で拒否。|
|C/F|負 dx=-1、元 L8=[0,200]→幅3 の双線形は元の出力 [0,100,200]、clip 後 [100,200]。横帯幅1でも同じ。ALPHA は黒の565先に premul R=15,A=128（ALPHA_PIXEL 有り）、opacity=128 → 最終R=8、raw=0800。MONO の帯境界を bit3、線の帯境界をタイに置く。|半画素減算を削る、ALPHA の元を先に565化、bit/線誤差を帯先頭で初期化。|
|C|COMPOSITE の src=a848290d、dst=c1381d2f、成分 mask=bbf16735。rule 0..12 の期待 ARGB は 00000000 7b441103 c1381d2f df59262c df492130 5d330d02 5d230806 1e110401 64151529 c148222b 7b340c07 8226192a ff7c2e32。各 W は下位 byte から GET。|RGB に一律 mask.A、rule の係数入替。|
|C/E|水平・垂直・斜め8象限・タイ・長さ0、mask=0/全幅/交互で FILL/COPY/LINE → 終点と非選択 bit が保持される。HW 適合の tri 面と base/pitch 違いの面を隣接配置。|終点を含む、塗りだけ mask を無視、CLIENT 固定。|
|C|定色と同じ premul 画素面、A8=0/1/127/128/254/255、成分マスク各1チャネル、全13規則 → 定色と面が一致。Over の S=(128,64,0,0)、D=(255,0,0,64)、A8=128 は (255,32,0,48)。565 の境界と palette 同距離は一度だけ量子化。|先に量子化、共通の mask.A を使う、元 RGB に α を二重乗算。|
|C/F|異なる sid が同じ backing の後続行を指す。両局所 y=0、dst.base=src.base+pitch と逆の組。先行 FILL で元行を0x11から0x72へ更新してから横・縦重複 COPY、ALPHA/STRETCH、mask が先の書込みと重なる合成 → FILL 後・対象命令の最初の PUT 前に元、旧先、mask、フィルタの隣接標本を同時に保存して計算した参照画像に一致。scratch 不足は NOSPC、書込み0。|局所 y だけで行順決定、束入口で画素を退避、退避を PUT 後へ移す。|
|D|画面端をまたぐ不透明 MONO、内側 CLIP、非安全な重複 COPY、丸めを表せない scale → GF preflight 不適合、CPU 可視面では361=HOW_SW→HAL 単発 submit 成功、GX T=0。元 bit・端・外側番兵が参照と一致、GF 状態設定・LOST 0回。|MONO の端判定を emit だけに残す。|
|D|純粋 geom に仮想元幅4097で sx=4095/4096・幅1、同一 DMA の半開区間の隣接/1B交差、倍率4095:1/4096:1を与え、各対の前者だけ許可。実面は幅4096以下、整列済みの隣接 allocation と同一 backing の交差 alias で試す。565、sr=(3,2,3,2)、dr=(1,1,3,2)、元6色を行ごとに変え、周囲を別色にして登録後の GET が6色の順と外側番兵に一致。負 dr、部分 clip、非等倍、filter、未登録候補は HW 発行0。|12.4 切捨て、矩形だけで交差判定、sr 原点無視。|
|D/C|CPU 可視な GF 実面へ SET_PATTERN(10100000、透明 bg) と幅8 STRETCH を同じ raw 束で submit。GF emit=0、HAL SW の書込み区間は [0,1),[2,3)、他6画素不変。色柄・不透明 mono は全8画素。SRCKEY/DSTKEY の GX 単発 T は §5 F の HOW_NOSUPPORT 対照で各々通過画素だけ PUT。|柄束を単発化、透明区間を全面 PUT。|
|D|実 submit.c＋fence.c と遅延 backend。束の途中の HW の発行が失敗 → IO、done は失敗の前までの件数、adapter は LOST、後続の発行と再送は各0回。f1 を受理した後に次の emit が副作用前 NOSYS を返した対照は、予約を放棄して NOSYS/1 を返し、LOST にならない。|失敗の後に後続を発行する、副作用前の NOSYS で LOST にする。|
|D|先頭 1 件の HW を受理（f1）→次の emit が副作用前 NOSYS→束末の kick を故障させる。IO、done=1、fence=f1、adapter は LOST、wait(f1) は STALE、query の failed_upto=f1。kick が成功する対照は NOSYS/1 で LOST にならない。|rc が負の時に kick の故障を捨てる、失敗区間を記録しない。|
|D|旧束の HW 書込み f1→新束先頭の CPU/native 読取り、旧束の HW 読取り f1→新束先頭の同期書込み。同期辺は f1 の完了後に実行し、画素が参照と一致する。待ちの故障は IO、同期辺・後続0。|束内の発行だけを待つ、書込み前の last_read を無視、依存故障後に同期辺を呼ぶ。|
|D/E|GF の INDEX8/565 V で別色柄→部分 mask FILL/COPY→全幅 COPY→別色柄。PATCOPY/SRCCOPY（ALU=3）と試験登録した非 copy（例 XOR=6）で custom/ALU_KEEP 呼出し0、低層 alu と正規化 mask を採取。各登録候補 ALU で全 S,D bit 対、mask=交互/その反転、選択 bit の結果と非選択 bit の保存を実画素 GET で検査。不合格組は SW。登録前後に caps、32bit/LINE の SW、次命令の ROP を検査。Trident は 下記の鍵対照、鍵0xff、画面原点からずれた柄、逆向き線を検査。|GF mask=~0u 固定、鍵の向き反転、off/pitch を省略。|
|E|実 T/accel.c と fake GE で BUSY 固定＋リセット成功/失敗 → 両方 IO、adapter は LOST、再送0。idle が期限前に出た対照だけ成功。|リセット成功を完了成功として返す。|
|E|鍵付き COPY→無鍵 COPY。k=7、(S,D)=(2,3),(2,7),(7,3) の物理画素は SRCKEY で 2,2,3、DSTKEY で 3,2,3。実書込み通知の穴、idle 後の OPERMODE と後続画素を照合。透明柄は x=7/8 をまたぐ穴も照合。|比較状態を残す、事後差分で通知。|
|E|clean な DRAW に DSTKEY で S=D=k を含める → GE 発行0、SW の同色画素が dirty に加わる。SRCKEY の S=D=k は SW を選んだ対照で対象 GE 発行0、 dirty 増分0。先行 FILL が D を k に変え、計画時に組を確定できない DSTKEY も対象 GE 発行0、SW は FILL 後の D で同色を含む通知を出す（命令別に採取）。別の GE 許可鍵で BLT idle 後の OPERMODE 復元だけ失敗 → IO、次命令の発行0。|同色セルを clean に残す、復元の失敗を成功として返す。|
|F|[境目の表 v4](GFX_LIB2_SHARED.md) の S-Q-1・S-Q-2 の満杯→空→借用、HW prefix→INVAL→次の同期、別 backing への単発再送を実 queue.c で検査。同期点が保存 f を 1 回待ってから進む事を、画素と rc で照合する。|返却0で保存 f を消す。|
|F|64/65件、8192/8193B、入力を呼出し後に変更。prefix 成功→NOSYS→単発 T→残り、単発 IO・NOSPC・STALE と prefix wait 失敗も注入（T/次の発行0）、how=0 と未発行 NOSYS だけ T=1。画素・順序と各発行回数を照合。raw 柄束は分割0回。|prefix 再送、先行待ち失敗で T、USER VA を持越し。|
|F|鍵付き単発を含む独立 queue で束内の HW prefix 受理後、対象命令の開始前拒否 NOSYS→GX が保存 f を 1 回待つ→361=HOW_NOSUPPORT→T=1。対照は同じ鍵・GF 不適合でも可視面で361=HOW_SW→HAL submit=1、T=0。単独の照会は両 how とも submit/T=0。|照会だけで再送開始、GF 拒否を HAL 拒否にする。|
|F|raw359 と GX T で未 map G と借用 DRAW、src/aux/dst の同時予約不足、辺の不適合を試す。NOSPC/NOSYS 時の未発行・T 再入0。G→V→GET と PUT→V→G の全辺で待ちを注入、4面/packed の端と行 padding を照合。最後の待ち前に V 解放0、事前不足 NOSPC、resident G 拒否。|一辺の待ちを削除、帯全体を書き戻す。|
|C/D/F・P2-2|非 CPU 可視の実 V に対する361の密な INDEX8 HOSTDATA は幅64・pitch=64、255/256行を直接照会し、PCI staging 無しで HW/NOSPC を照合。raw359 は本人の未 map G 宛の定色 Src、mask 無しで旧 D の GET 0。実 planner の各 PUT 断片 (rowbytes,rows) を採取し、全断片が IFC 条件内なら転送列と計画列の一致・画素一致、境界以上の断片を含み staging 無しなら事前 NOSPC・全発行0。全幅1行帯なら各断片の総量で判定する。幅・予約可能量を変えて実断片で16384Bの直下と境界を検査し、staging 有りでは PCI 側の byte も照合する。|実断片を1行扱いする、IFC 総量条件を落とす、適合と転送で別の断片を使う。|

実装受入のゲストは両 CPU で同一の小画像を作成→put→演算→get→部分 present。GET は DRAW、物理は別に画面採取で確認。Trident 鍵の向きは GE の設定列を記録する host 試験と、書込みを識別できる3組の物理画素の両方で判定する。根拠が揃わない向きは SW のまま受入可能。

## 6　既存検査と固定

基点 tests/registry.toml の sources と runner の実入力から次を引き継ぐ。変えた入力に依存する検査を実装の各段で完走し、新設・変更検査は --mutate も完走する。

|段|検査と追従内容|
|---|---|
|A|gfx2_abi、gfx2_kapi_guard、gfx2_caps_size、gfx2_module_abi/text。80B と359–362の型を維持し、拡張 payload だけ別々に固定。|
|B/D|gfx2_batch_snapshot、gfx2_submit_scan、gfx2_pattern、gfx2_unsupported、gfx2_how、gfx2_backing_submit、gfx2_gart_visible、gfx2_shim、gfx2_sync_publish、gfx2_cpu_end。shape と実面を区別し、実 backing を期待に置く。|
|B|gfx2_sw.h が sources に入る gfx2_heap、gfx2_format_id、gfx2_enum_bounds と下段の gfx2_sw_* 11件を型変更時に回す。C は画素経路変更後に対応分を再実行する。|
|C|gfx2_sw_fill/copy/rop/rop4/mono/hostdata/readback/stretch/ckey/alpha/line（各独立 ID）、gfx2_format、gfx2_format_id、gfx2_user_color。外接矩形だけの固定に実区間を追加。従来の幅・bit順、鍵端、div255 の変異を移設先へ追従。|
|C|gfx2_alloc_rollback（pitch overflow・失敗解放）、gfx2_alias_owner（画面 owner）、gfx2_alias_update（世代・scan sid・借用解放）、gfx2_surface_state（LOCKED→LOST）。tests/registry.toml（gfx2_alloc_rollback・gfx2_surface_state） の surface.c を組む各 fixture と対応変異を維持する。|
|C|surface.c を組む gfx2_scan_release、gfx2_detach_failure、gfx2_free_order、gfx2_rebind。scan 解放・detach 失敗時の保持・解放順・再 bind の既存期待と変異を維持（tests/registry.toml（gfx2_scan_release・gfx2_detach_failure・gfx2_rebind・gfx2_free_order））。|
|C|surface.c の変更後には gfx2_register_twice、gfx2_owner_release（D でも実行）、gfx2_shim、gfx2_sync_publish、gfx2_gart_visible、gfx2_backing_submit（B/D でも実行）を完走する。|
|D|gfx2_cpu_end と gfx2_module_abi は、D が fence.c・GfxBackendV2 の署名と内部 ABI の版を変えないので、今の期待のまま回す（tests/registry.toml（gfx2_module_abi・gfx2_cpu_end））。gfx2_fence_order/failure/wrap、gfx2_owner_release、gfx2_lost、gfx2_quarantine_owner、gfx2_register_twice、gfx2_gf_channel/range/readback/rop3、gfx2_fault_submit、gfx2_fault_refresh。次命令の ROP 再設定を実出力で判定する。|
|E/F|trident_sync、kdebug_display、gfx2_staging_failure、gfx2_final_i1/i2/i3。trident_sync は present.c/regs.c と fake sync の publication/clear/generation（tests/registry.toml（trident_sync））。GE idle/期限切れと鍵解除は E の新 fixture が実 accel.c を組み、kdebug_display の GE 計数変異は維持する。詳細1/2の rows と新旧の dispatch を通す。旧口の引退は詳細8。|
|各段|src_owner、build_sources、include_layers、link_layers、共通なら ppc_common_compile。最終変更後に両機種 make all、像の容量を確認。設計稿では実行せず、試験結果は実装段に帰属する。|

## 7　未決

ユーザー判断を要する項目は0件。実装者が止まらないよう、次を決めておく。

- Trident の比較方向は §5 の物理観測で判定する。観測は実機の回に行い、E の実装はそれを待たない。観測が済むまで鍵付き COPY は SW のままで E を受け入れる。
- GF の部分 mask と scale の登録表は空で始める。実機の画素が一致した組だけを後から足す。空のままで D を受け入れ、360 の code1 の第2欄は0を返す。
- H/transfer_rows.c の D/V/G の辺は F の最初に結線する（§4 の C・F）。
- 装置の故障と STALE の後、GX は rc を返すだけにする。取り直しは [詳細8](GFX_LIB2_D8_DESIGN.md) §2.3 の手順が持つ。

## 既存の直し (台帳の候補)

- 1件（段 D）。sys/hal/gfx/v2/submit.c（gfx2_submit）の束末の kick。今は rc が 0 の時だけ kick の故障を採り、失敗区間を記録しない。kick が故障したら、rc が NOSYS/INVAL でも IO にし、最新の発行済み f を gfx2_fence_commit_fail で失敗として記録する（§2.3 の表）。
- sys/hal/gfx/v2/fence.c の gfx2_fence_wait_k と refresh は直さない。[境目の表 v4](GFX_LIB2_SHARED.md) の S-F-1・S-F-2 の順（失敗区間の判定が先、新しい故障を検出した回は失敗を返す）になっている。

## 段 0 への問い

0件。

## SHARED への問い

0件。

## 確定時の PM の反映 (sol の CHECK.r6 より)
- P2・実 GeForce の故障応答は、実 `gf_v2_fence_state` に poll の故障を注入する fixture（tests/registry.toml の gfx2_fault_refresh）で通す。照合するのは今の fence.c の戻り（故障を検出した回は失敗、adapter は LOST、失敗した f の wait は STALE）。

**ユーザーの選択の反映 (2026-12-05)**　GeForce の拡大縮小は全機種で同じ画素を返す。ユーザー確認済み。

## シングルタスクの棚卸し (2026-12-06)
ユーザー指示 (2026-12-06)「設計書のシングルタスクで過剰な部分を訂正」による。本文は書き換え済み。

| 節 | 削った物 | 代わりに足りる物 |
|---|---|---|
| §1・§2.3 手順1・2・§3・§4 B | 束の入力行と柄の snapshot、柄の版、gfx2_input_view の snapshot 欄、H/submit_snapshot.c | 入口の範囲の確かめ 1 回と直読み。op は今の gfx2_submit の写し |
| §2.2・§5 C | 359 の header を再読しない事の確かめと変異 | 入口の範囲の確かめと正長の照合 |
| §2.3 手順4・§5 D | gf_plan が未回収の IRQ を調べて 361 で IO を返す経路。発行直前の故障の位置で返す f を分ける fixture | 入口の LOST の判定と、既存の gf2_fault_check・fence の待ち |
| §2.3 手順4・7・§3 | 失敗の後に V・staging・AS を「停止確認済みだけ解放、未停止は隔離」と分ける状態 | adapter の LOST（gfx2_adapter_lost）と既存の解放の経路 |
| §2.3 手順6・§4 D・§6 D | 対象の開始位置と kick 済みを低層から返す出力。GfxBackendV2 の署名の変更と内部 ABI の版上げ。同期辺の前の明示の kick。依存の f と返却 f の区別 | 今の run_one（INVAL/NOSYS は予約の放棄、他の失敗は commit_fail で LOST）。gfx2_cpu_begin・gfx2_surf_quiesce の待ち。提供者の fence_wait の kick |
| §2.3 手順8・末尾の表・§5 F | 待ち・query・dispatch の前後の登録と世代の再照合。STALE の後の query で IO と STALE を分ける分岐。待ち中の登録差替えの試験 | 同期点で保存 f を 1 回待つ。失効は kernel の各口の入口の STALE |
| §2.4「GE の完了と鍵」・§5 E | 復元の失敗の後の DRAW の隔離、通知の破棄、確定画像から新しい DRAW の bind と再描画の通知 | IO を返して adapter が LOST |
| r5→r6・§4・§5 冒頭 | fixture 先行の 3 行（失敗区間の下限と同一 refresh の通知順、対象 packet の開始位置、READBACK の停止失敗の後の隔離） | 今の fence.c・submit.c の戻り（IO・LOST・STALE）を照合する 1 行 |
| §5 D | 故障の注入点ごとの done と f の組、束末 kick の回数、別面の backing の保持、失敗の境界 f1/f2 を照合する 5 行 | 途中の失敗 → IO・LOST・後続 0 の 1 行と、依存の待ちを画素で照合する 1 行 |
| 確定時の PM の反映 | 同一 refresh の「f1 通知→未完宛先の閉鎖→f2 記録→LOST」の順の fixture と変異 | gfx2_fault_refresh の今の fence.c の戻りの照合 |

### 埋めた欠け
- §2.3（2026-12-06、K1c の洗い出し 35 件。詳細1 の同じ日の項目と同じ基準）: 361 の「柄設定をしない」「保持なし」は、次の公開の呼出しに効かないという意味（K1c は既存の check_one を共用し、static の柄は書かれるが頭で空にされる）。361 は負 rc で how を書かない。submit の入口の拒否の順は本体の順で、USER の不正な出力先と ops の範囲は生成 wrapper の kill が先。SRCKEY は転送元の値で比べる。
- §2.3・§5（2026-12-06 の総点検）: READBACK の出力と後続の入力の重なりを拒む規則は、今のコードに無く、既存の fixture（gfx2_submit.c の試験 10）が重なった束の成功を固定していた → 規則を外した（拒まない。後続は READBACK が書いた値を読み、rows は下位 4 bit を書く）。
- §2.3 末尾の表・§2.4: 「#7」が指す先が本文に無かった → T の条件は §2.3 末尾の表、STALE・IO の後の取り直しは詳細8 §2.3 とした。GX は自動で再 bind・再送をしない。
- §4 C・F・§7: H/transfer_rows.c の D/V/G の辺は「揃った時点で結線」で、結線する段が決まっていなかった → F の最初に結線する。360 の SW 結線後の値は C の最後に返す。
- §2.2: COMPOSITE の mask 面の形式集合の登録が「実装段」だった → 段 C。
- §3: 像の上限の確認の時期と、見積もりを超えた時の扱いが無かった → 各段の make all で確認し、物理の上限に触れる時だけ止まる。
- §7: Trident の鍵の物理観測と GF の登録表が揃う前の受入が決まっていなかった → SW のまま（登録表は空のまま）で E・D を受け入れる。
- §4 fixture 先行: 実装済みかどうかと照合の範囲が書かれていなかった → main の gfx2_fault_submit・gfx2_fault_refresh で、今の戻りだけを照合する。
- 既存の直し: fence.c の wait と refresh の直しが台帳の候補に残っていた → 今のコードが S-F-1・S-F-2 の順なので fence.c は 0 件。束末の kick の故障の扱いが決まっていなかった → submit.c の 1 件。
- §2.3: 拒否の時の fence の出力が段0（最新の発行済み f）と食い違っていた → 全部の戻りで最新の発行済み f とし、束の結果ごとの表を置いた。
- §2.3 手順1: 同じ束の READBACK の出力が後続の入力を書き換える場合 → 今のとおり通す（走査1は番号の検査 1 回だけ。既存の gfx2_submit の試験 10）。
- §2.4: ge_poll の期限切れの戻りの記述が今のコードと違っていた → 期限切れの失敗を返す今の形に合わせ、E はそれを IO に写すだけにした。

### 後で削る候補（実装済みのコードと試験）
コードと試験はこの棚卸しでは直していない。
- userland/lib/gfx/v2/queue.c の gx_wait_prior・gx_flush_prior: 待ち・照会の前後の registration の繰り返しと、STALE の後に gfx2_fence_query で IO と STALE を分ける分岐。kernel の入口の STALE の 1 回で足りる。tests/registry.toml の変異 gfx2_draw_l0_query_gen、gfx2_mpeg_prefix_lose_io_fence。
- tests/registry.toml の gfx2_fault_submit: 変異 gfx2_fault_early_start_report・gfx2_fault_partial_start_report・gfx2_fault_start_before_reserve と、開始位置の出力を待つ期待 RED。開始位置で戻りを分けない。停止を確認していない backing の再利用を見る gfx2_fault_reuse_held_backing は残す（早期の再利用は実害）。
- tests/registry.toml の gfx2_batch_snapshot の変異 gfx2_batch_snapshot_skip。柄の snapshot を設計から外した。
