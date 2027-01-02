# gfx2 描画ライブラリ　段0の約束（第8稿）

> 出所: gfx-lib2 の DESIGN.final.md（2026-12-05、fable reviewer 全体承認、P1 0件）。
> 状態: **現行 (2026-12-06)** — 2026-12-05 の版が fable reviewer の全体承認版。段の状態は TASK_GFX_LIB2 に記録する。 2026-12-06 にユーザー指示でシングルタスクの棚卸しをして本文を書き換えた（末尾の節）。承認と確定は 2026-12-05 の版に対する物。この版は sol のレビュー r1〜r4（要修正）の直しと 2026-12-06 のユーザー決定 3 件を反映した所で、確定は再レビューの後。

| 設計 | 全文 |
|---|---|
| 段0の約束（公開 ABI・内部の表・不変条件） | [GFX_LIB2_DESIGN.md](GFX_LIB2_DESIGN.md) |
| 境目の表 | [GFX_LIB2_SHARED.md](GFX_LIB2_SHARED.md) |
| PC-98 の4面 | [GFX_LIB2_D1_DESIGN.md](GFX_LIB2_D1_DESIGN.md) |
| packed 描画面と表示切替 | [GFX_LIB2_D2_DESIGN.md](GFX_LIB2_D2_DESIGN.md) |
| 2D 画素演算 | [GFX_LIB2_D3_DESIGN.md](GFX_LIB2_D3_DESIGN.md) |
| 動画面・拡縮 | [GFX_LIB2_D4_DESIGN.md](GFX_LIB2_D4_DESIGN.md) |
| 保持型動画表示とカーソル | [GFX_LIB2_D5_DESIGN.md](GFX_LIB2_D5_DESIGN.md) |
| MPEG-2 のブロック復元 | [GFX_LIB2_D6_DESIGN.md](GFX_LIB2_D6_DESIGN.md) |
| Curie 3D スタブ | [GFX_LIB2_D7_DESIGN.md](GFX_LIB2_D7_DESIGN.md) |
| WM・描画ライブラリの移行と旧 KAPI の引退 | [GFX_LIB2_D8_DESIGN.md](GFX_LIB2_D8_DESIGN.md) |

**r6→r7 の変更**（基点 7c2a38d0e）
- A・C で装置故障を IO、失効世代を STALE とし、SW 再送を許す NOSYS の条件を揃えた。
- B・C で run_native が HAL に実書込み範囲を通知する型を定めた。密な更新は矩形、疎な更新は各行の連続区間で表す。

## A　公開 ABI

PC-9821 と PowerMac G4 は ILP32、native endian、C ABI。公開 C ヘッダは GNU89、Rust は extern "C" と repr(C)。W は unsigned long/u32、I は int/i32。const 入力は *const、出力は *mut。sdk/kapi.json を正典とし、 K0 の機能版は98、容量384。

|署名（戻り I）|公開契約|
|---|---|
|gfx2_display_enter(W mode,W *adapter,W *gen)|out 各4B、相互非重複、成功時だけ公開。|
|gfx2_display_leave(W adapter)|out なし。各口で呼出者を解決。|
|gfx2_palette_get(W a,W first,W count,W *rgb)|out len=count,unit=4。count=0,first=0,NULL は有効色数。|
|gfx2_session_info(W a,GFX2_SessionInfo *out)|out 32B。順に W owner_app,adapter_gen,display_fmt,transfer_fmt,colors,lease_mask,lease_first,lease_count。offset 0,4,8,12,16,20,24,28。adapter が登録済みなら成功し、LOST の間も読める。呼び手は照合しない。owner_app は画面の owner、adapter_gen は今の世代、display_fmt は head 0 の今の mode の fmt（専有4面は 0）。出所は、head 0 の今の mode の欄が非 0 ならその mode の fmt（既存の mode_find）、0 なら既存の sys/include/gfx_hal.h（gfx_backend_mode）が返す mode の format（選択中の mode が無い提供者では、この関数は今のとおり既定の mode を返す）。transfer_fmt は rows の形式で、display_fmt が 0 か INDEX8 なら INDEX8、ほかは display_fmt。colors と lease の 3 欄は display_fmt から定数で返す（0 は 16 と 0xFF7E/0/0、INDEX8 は 256 と 0/16/240、ほかは全部 0）。これが色の N と貸せる範囲の出所で、K1c-確定の session_palette.c は gfx2_session_info でこの値を読む（別の表には結ばない。詳細1 §2.4、詳細2 §2.6）。K1c の間の packed は上の定数のまま。head をまたぐ規則（head 0 が TrueColor でも head 1 が INDEX8 なら colors=256・lease 0/16/240）は K1b-核から（詳細2 §2.6・§4）。adapter が LOST の間は、owner_app と adapter_gen だけを埋め、残りの 6 欄は 0（解除された部品の v1 を読まない）。adapter が OK でも mode の出所が無い時（head 0 の今の mode の欄が 0 で gfx_backend_mode も NULL を返す時と、欄が非 0 でも mode_find が該当なしの時。どちらも mode の表を空にした提供者だけで、of_fb の子の leave が表示を止めてから親の復帰までの間）は、同じく owner_app と adapter_gen だけを埋めて 6 欄 0 で成功する。最後の mode を控える欄は足さない。今は NOSYS の予約で、実体は K1c-登録が入れる（詳細1 §4）。|
|osri_show(const char *path,W duration_ms)|gfx_osri_show 同様 path は in.target=true、target=kapi_osri_show。|
|gfx2_extended(W a,W gen,const GFX2_ExtHeader *cmd)|新設 GFX2_ExtHeader（C/Rust 共通）は W code,bytes の8B、in size=8。code@0、bytes@4。payload は各詳細票。|
|gfx2_ext_caps(W a,W gen,W code,GFX2_ExtCaps *out)|out 16B、W hw,now_hw,now_sw,exact。offset 0,4,8,12、各0/1。hw は当該装置で証拠あり、now は現在の提供経路の存在、exact は公開の厳密結果を提供可。個々の面での発行可否は別途判定。|
|gfx2_check_actual(W a,W gen,const GFX2_Op *op,W *how)|in 80B/out 4B。実 sid・owner・pool・範囲・alias を submit と同じ planner で解決する読み取り専用照会。割当・発行・fence・dirty の変更なし。how を書くのは 0 を返す時だけで、負 rc では出力に触れない。|
|gfx2_present_draw(W a,W head,i16 x,i16 y,u16 w,u16 h)|引数は gfx2_present と同型。所有者の有効 grant で、現 DRAW の dirty を現 front へ確定。戻りは確定の発行まで。present は同期。GeForce と Rage 128 の対応する経路は present_emit で発行までにし、画面の面と描画面の fence を CPU アクセス・flip・解放の前に待つ。入口は既存の context を owner の照合つきで通す（raw の gfx2_present は owner を照合しない。詳細1 §2.3 の手順 1）。|
|gfx2_surface_free_ref(W a,W alloc_ag,W sid,W sg,W *gone)|USER 専用、out 4 B。K0a の版98で予約し4aまでは NOSYS・out 不変。4a は受理時に 0/gone=1、消滅は STALE/1、生存する所属・世代違いは STALE/0、他 owner は BUSY/0。出力範囲は回収前に検証。|

USER の呼出しは、本体の前に既存の生成 wrapper（sys/kapi/kapi_generated.c）を通る。wrapper は出力先の範囲（gfx2_session_info の out、gfx2_check_actual の how、submit の done・fence、gfx2_palette_get の rgb）と構造体の入力の範囲（gfx2_check_actual の op 80 B、gfx2_extended の cmd 8 B、submit の ops）を先に確かめ、外れていれば呼び手を kill する（戻らない。gfx2_palette_get は count>256 の INVAL も wrapper が先、詳細1 §2.4）。上の表と各詳細・境目の表が書く rc の順は、wrapper を通った後の本体の順で、照合する所は HAL の直呼び（host の fixture）と WM の表の thunk。USER の不正な出力先は、本体の INVAL ではなく kill になる（今の動き。KAPI の宣言と wrapper は変えない）。op の中の data（HOSTDATA の入力、READBACK の出力先、SET_PATTERN の柄）の範囲は本体が確かめて INVAL。

SDK の描画口（slot なし）。put/mono は呼出しから戻るまでに入力を取り込み、get は同期する。GXRect は16B（x@0,y@4,w@8,h@12）、GXColor は8B（kind@0,value@4）。Rust も同じ opaque ハンドルと値渡し型を使う。
```c
/* os32_gfx2_draw.h（新設）。W はこの宣言例の unsigned long。 */
typedef struct GX GX;
typedef struct GXSurface GXSurface;
typedef struct { int x,y,w,h; } GXRect;
typedef struct { W kind,value; } GXColor;
int gfx2_draw_enter(W mode,GX **out);
int gfx2_draw_attach(W adapter,GX **out);
int gfx2_draw_borrow_display(GX *owner,GX **out);
int gfx2_draw_screen(GX *g,GXSurface **borrowed);
int gfx2_draw_mode(GX *g,W id);
int gfx2_draw_close(GX *g);
int gfx2_draw_create(GX *g,int w,int h,W fmt,W usage,GXSurface **out);
int gfx2_draw_free(GXSurface *s);
int gfx2_draw_palette(GX *g,W first,W n,const W *rgb);
int gfx2_draw_fill(GXSurface *d,GXRect r,GXColor c);
int gfx2_draw_line(GXSurface *d,int x,int y,int u,int v,GXColor c);
int gfx2_draw_copy(GXSurface *d,GXRect dr,GXSurface *s,GXRect sr,const GXColor *raw_key);
int gfx2_draw_stretch(GXSurface *d,GXRect dr,GXSurface *s,GXRect sr,int filter);
int gfx2_draw_alpha(GXSurface *d,GXRect dr,GXSurface *s,GXRect sr,unsigned int opacity);
int gfx2_draw_mono(GXSurface *d,GXRect r,const void *bits,W pitch,GXColor fg,const GXColor *bg);
int gfx2_draw_put(GXSurface *d,GXRect r,const void *pixels,W pitch);
int gfx2_draw_get(GXSurface *s,GXRect r,void *pixels,W pitch);
int gfx2_draw_flush(GX *g);
int gfx2_draw_finish(GX *g);
int gfx2_draw_present(GX *g,const GXRect *r);
```
|公開定数（C マクロ／Rust u32 定数、同名同値）|呼出しでの意味|
|---|---|
|GX_COLOR_ARGB=0、GX_COLOR_INDEX=1|GXColor.kind が value を 0xAARRGGBB または論理色番号として選ぶ。未知 kind は INVAL。|
|GX_USAGE_CPU=0、GX_USAGE_REUSE=1|create の CPU 用は S。窓は [配置の条件](SURFACE_PLACEMENT.md) に従い REUSE を試し、INVAL・NOSYS なら CPU で再試行する。再利用用は同形式 PUT/GET 可能な V を優先し、不足・非対応なら S。未知 usage は INVAL。|
|gfx2_draw_present(g,NULL)|現 DRAW の全 dirty。矩形指定時は dirty との交差。成功確定した部分だけ clean。|
gfx2_draw_extended と gfx2_draw_cursor_image/move/show の名前を予約し、署名は担当詳細票で確定する。enter の mode=0 は preferred。screen_surface の role は DISPLAY=1、CLIENT=2、GFX2_ROLE_DRAW=3。既存 GFX2_Op は80B、submit の署名と形式は sdk/include/os32/os32_gfx2.h の通り。
GFX2_ModeInfo の末尾 reserved（offset 36、W）を scan_pool とする。全体は40 B。非零は SCANOUT 候補面の作成に使う pool。0 は現 head の表示 sid を使う固定 scan で、候補面の確保・返却は不要。fmt=0 は専有4面、packed fmt は固定 packed を表す（[境目の表](GFX_LIB2_SHARED.md) S-H-2）。どちらも mode_set に渡す sid は head_info の scanout_sid で、DRAW の sid は adapter が OK の間 INVAL（標準4面で LOST の間は、既存の検査を通れば shim の NOSYS。flip は context の IO が先。詳細1 §2.1・境目の表 S-H-2・S-F-2）。固定 scan の head の scanout_sid は既存の DISPLAY の alias の sid（K1c-登録が接続する。固定 scan の head は提供者の登録の印で見分け、印の無い GeForce・of_fb は scan の参照が無ければ今の 0。境目の表 S-H-2、詳細8 §2.3）。
拡張番号は独立の GFX2_EXT_*。1 MASKED_ROP、2 COMPOSITE、3 VIDEO_UPLOAD、4 OVERLAY_SET、5 OVERLAY_OFF、6 MPEG_BLOCK、7 VIDEO_BLIT を予約。32〜42 は順に 3D_DRAW、3D_RASTER、3D_VERTEX、3D_TEXTURE、3D_PROGRAM、3D_CONSTANT、3D_TARGET、3D_CLEAR、3D_DEPTH_STENCIL、3D_BLEND、3D_QUERY。未知 code・不正長は INVAL。K0 の予約口は active/gen と header（bytes=8）確認後 NOSYS、出力・状態・fence は不変。3D は全機種で now_hw=now_sw=exact=0。NV44A の hw は確認済み分類だけ。2D・動画の payload、能力の入力別細分は詳細票で追加する。3D の予約口と能力のこの期待は 2026-12-06 の段の物 (今は 32〜42 の単独指定は INVAL、束は [GFX3D_DESIGN](GFX3D_DESIGN.md) §4.1)。
8 は照会専用 GFX2_EXT_TILED_SURFACE。ext_caps(8) の hw は装置の tiled 面対応の証拠、now_hw/now_sw は現提供経路で公開 tiled 面を割当・利用できるか、exact は公開 layout 契約の充足。初期 linear のみなら now と exact は0。extended(8) は INVAL。3D_TEXTURE（35）はテクスチャ命令の能力を返す。詳細7で両 code を別々に照合する。
公開エラーは INVAL（-9、引数・形式・長さ）、VERSION（-12、GUI 版不一致）、BUSY（-17、他 owner・排他・復帰中）、STALE（-11、失効・世代違い）、NOSPC（-4、資源不足）、NOSYS（-10、正当な入力に対応経路なし）、IO（-1、装置故障）。LOST は装置状態。実面照会の how は NOSUPPORT=0、SW=1、HW=2。
TIMEOUT（-19）は、提供者の装置の待ち（帰線・GE の idle・DDC など）が既存の上限の中で終わらなかった時に、提供者の rc をそのまま返す値。HAL は旧表示への復元をしない。fence の待ちの期限切れは装置故障として IO。
公開の mode_set は同期で、戻った時に結果が決まっている。公開の flip は、提供者（GF）が引数の期限の中で着地を確認できなかった時に AGAIN を返す。要求は pending のまま残り、次の flip・vblank_wait・fence_query が既存の gfx2_flip_poll で着地を確かめて旧 scan を退役させる。pending の間の flip は BUSY。flip_done を持たない提供者は flip が同期で、戻った時に着地している。DRAW の binding を持つ head の flip は BUSY（詳細2 §2.5）。旧表示への巻戻しは持たない。
有効世代で判明した装置故障は発行前でも IO、失効世代は STALE。 SW 再送を許すのは、有効な同一世代で対象命令が副作用前の不適合 NOSYS を返し、先行 HW fence がないか正常完了した場合だけ。

submit の done は受理済みの件数、fence はその adapter の最新の発行済み fence（今の gfx2_submit の戻り。HW の発行が一度も無い adapter では0）。入口の拒否（出力先の不正・adapter の番号の不正・未 ACTIVE・旧世代・n と ops の範囲）は done・fence を書かない。走査で束が発行前に拒否された時は done=0。GX は非零の fence を保存し、次の同期で 1 回待つ。同じ adapter の失敗として記録済みの f は wait(f) が STALE、query が failed_upto を返す。完了済みの f の wait は adapter が LOST でも 0。束の結果ごとの done・fence・adapter の状態は詳細3 §2.3 の表。束の中で、READBACK の出力先のメモリが後続の命令の入力（HOSTDATA・MONO・柄）のメモリと重なる時は、今のとおり通し、後続は更新後の値を読む（詳細3 §2.3 手順1、既存の gfx2_submit の試験 10）。

GUI protocol 3 を os32_gui_shared.h と gui/proto.rs で共有する。offset は各16KiB slot 先頭からのバイト数。version@0 は u16、req@16、resp@528、ring@1040。gui_call の戻りは i32。INIT 以外の公開 op は、kernel が渡す呼び手の owner で slot を引く。版の照合は INIT の 1 回。窓を指定する op は、WM が窓の持ち主を 1 回照合する（[境目の表](GFX_LIB2_SHARED.md) S-C-2）。

|op・arg|要求|応答・戻り|
|---|---|---|
|1 INIT、arg=3|なし|version=3、adapter@528、adapter_gen@532、window_fmt@536（各 u32）。戻りは slot 0..3。異版は VERSION。|
|16 WIN_CREATE、arg=0|GuiWinSpec@16（54B）。title@16、rect@56、flags@64、min_w@66、min_h@68。|result@528:i32、window@532:u32。成功は window ID。|
|17 WIN_DESTROY、arg=window|window@16:u32|既存の gui_call の戻り。|
|26 WIN_BIND、arg=0|window@16、adapter@20、adapter_gen@24、sid@28、surface_gen@32、w@36、h@40（各 u32、28B）。|result@528:i32=戻り値。有効登録への BIND は BUSY。|
|19 WIN_RESIZE、arg=0|26 と同じ28B。新 client 寸法と新 sid。|result@528:i32=戻り値。失敗時は旧寸法・sid・issued を保持。|
|4 COMMIT、arg=window|既存の issued/visible と要求の交差。|確定の結果を gui_call で返す。途中の負 rc はそこで止めて返し、WM は残りを確定も記録もしない。アプリが呼び直す（ユーザー決定 2026-12-06、詳細8 §2.4）。|
|27 WIN_BIND_INFO、arg=0|window@16:u32|adapter@528、adapter_gen@532、window_fmt@536、w@540、h@544、bound@548（各 u32、24B）。成功0。bound は WM が窓ごとに持つ値（登録済み1・未登録0）。bound=1 の後でも、S だけが失効していれば次の COMMIT が STALE を返し、その時 bound=0 になる（詳細8 §2.4）。|

内部通知 OWNER_EXIT（80）は kernel 専用。USER gui_call からは拒否する。

## B　内部の表の型

native_ops は kernel と提供者（組込・部品）の間の内部の表で、版・size の欄を持たない。offset とバイト数は C の宣言が正。渡す場所は、組込も部品も、既存の GfxBackend（sys/include/gfx_hal.h）の末尾の欄。宣言の違う部品は、読み込み時の module ABI の世代の照合が拒む。世代の入力に型のヘッダを足す段は [境目の表](GFX_LIB2_SHARED.md) S-R-5。WM の表（WmGfx）は実装済みの version@0・size@4 の欄を持ち、取得口 gfx_table_get(version, required) が 1 回だけ照合する。利用者は欄ごとに見直さない。どちらの表も新しい関数は末尾に追加する。ILP32 の関数ポインタは4B。

組込と module は同じ native_screen と native_ops を使う。native_mode・bind_screen・palette は provider、ほかは bind が返す head/mode の ctx を受ける。
```c
struct native_changes { /* HAL が渡す実書込み範囲の通知先 */
    void *ctx;
    void (*rect)(void *ctx,const struct gfx2_rect *r);
};
struct native_screen {
    struct gfx2_alias_desc draw;
    u32 display_fmt, transfer_fmt;
    void *ctx; /* この head/mode の描画・確定用。提供者所有 */
    struct gfx2_surf *backing; /* HAL の入力。提供者は借りる */
};
struct native_ops {
    int (*native_mode)(void *provider,u32 head,u32 fmt,u32 index,GFX2_ModeInfo *out);
    int (*bind_screen)(void *provider,u32 head,const GFX2_ModeInfo *mode,struct native_screen *out);
    int (*check_native)(void *ctx,const struct gfx2_exec *ex,u32 *how);
    int (*run_native)(void *ctx,const struct gfx2_exec *ex,const struct native_changes *changed);
    int (*rows)(void *ctx,u32 write,const struct gfx2_rect *r,u8 *p,u32 pitch);
    int (*present)(void *ctx,const struct gfx2_rect *r);
    int (*palette)(void *provider,u32 first,u32 count,const u32 *effective_rgb);
    int (*base_row)(void *ctx,int x,int y,u32 n,void *out);
    int (*front_row)(void *ctx,int x,int y,u32 n,const void *in);
    int (*origin)(void *ctx,int row); /* -1 で通常の走査に戻す */
    int (*present_emit)(void *ctx,const struct gfx2_rect *r); /* 任意。NOSYS なら present を使う */
};
```
native_ops は11欄。check_native は副作用なし。成功時の how は HW/SW/NOSUPPORT。rows の write=0 は p への読出し、1 は p からの書込み、pitch はバイト数。present は指定交差の同期完了を返し、present_emit は DRAW から画面への写しの発行まで。
native_changes は ILP32 で8B（ctx@0、rect@4）。通知先は run_native の呼出し中だけ有効で、r は通知中だけ有効。各通知は宛先面座標のクリップ済み非空矩形を表し、その和集合は実際に書き込んだ画素に一致する (この一致は run_native が 0 を返した時の契約。失敗時の通知は採用しない)。書込み範囲が分からない失敗 (発行後の期限切れなど) は装置の故障で、IO を返し adapter は LOST になる。以後の口は IO か STALE を返す。DRAW ごとの隔離の状態は持たない。CPU が直に書く提供者 (PC-98 の4面・PEGC・of_fb) にこの失敗は無い。密な矩形は1件、疎な行の連続区間 [x0,x1) は {x0,y,x1-x0,1} の1件。読取りのみ・全画素透過なら0件。
run_native と rows は、戻った時に完了している。完了を待たない発行は emit/kick/fence と present_emit だけ。

常駐 WM は shell_service.h の取得口から gfx 表を受け取る。gshell/src/ffi.rs では repr(C)、各欄は unsafe extern "C" fn。欄は下表の左から右、上から下の順で offset=8+4×通番（0起点）。32欄、初版136B。SDK 同名欄の名前は A または os32_gfx2.h の関数から gfx2_ を除き、署名は元の関数と同じ。追加4欄も戻り I。今は欄 0・1・23・24 と末尾の 32・33 だけが実体で、残りは予約（NOSYS）。差し替える段・それまでの戻り・実体の関数は詳細8 §2.3 の「WM の表の欄の担当」の表（欄 2〜22 は K1c-登録、28〜31 は K1c-確定、25〜27 は詳細5 の 5d）。

|欄の番号（0起点）|名前・署名|
|---|---|
|0–7|display_enter, display_leave, adapter_gen, caps, session_info, mode_count, mode_get, mode_set|
|8–13|screen_surface, surface_create, surface_desc, surface_free, lock, unlock|
|14–18|check_op, check_actual, submit, fence_wait, fence_query|
|19–27|palette_get, palette, present, present_draw, extended, ext_caps, cursor_image, cursor_move, cursor_show|
|28–30|bind_window(W window,W a,W ag,W sid,W sg,W w,W h), copy_window(W window,GXRect src,I dx,I dy), unbind_window(W window)|
|31|palette_replace(W a,W count,const W *rgb)|

## C　不変条件

- 全画面の子が画面を取れるのは、親 WM がその子の起動のために譲った 1 回だけ。新 enter と旧 init は同じ判定の関数を通る。 （詳細8）
- 物理の復元 (mode・scan・色) は kernel が 1 回だけ行う。WM は復帰の中で表示を変える口を呼ばず、取り直すだけ。 （詳細8）
- WM が窓の描画を止めた時は、その窓の持ち主を必ず起こす。 （詳細8）
- 別の持ち主の面を読めるのは copy_window だけ。通常の submit の面の解決は持ち主をまたがない。copy_window はどの提供者でも結果を出す (native の COPY が無ければ rows)。 （詳細1・2）
- run_native と rows は、戻った時に完了している。完了を待たない発行は emit/kick/fence と present_emit だけ。 （詳細1・2）
- 公開の mode_set は同期。公開の flip は着地を確認できなければ AGAIN を返し、pending は次の poll で退役する。巻戻しは持たない。 （詳細2）
- screen_surface(DRAW) で取った DRAW は 0 で始まり、bind は画面に触らない。画面は owner の最初の present まで前のまま。binding を持つ head の mode_set は、確保を物理の設定の前に済ませる。 （ユーザー決定 2026-12-06、詳細1・2）
- WM は全画面の子に譲る直前に自分の描画を全部確定し、失敗したら子を起動しない。復帰はその像 1 枚を出す。WM は空の DRAW を得た時（起動の時と自分の mode_set の後）に全面を塗って合成し、親の復帰では戻された DRAW を引き継ぐので、DRAW は常に WM の全面を持つ。 （ユーザー決定 2026-12-06、詳細1・2・8）
- 有効世代で判明した装置故障は発行前でも IO、失効世代は STALE。 （詳細3）
- 画面変更は有効な owner/grant に限る。物理切替後の旧 alias は失効する。切替は 1 回の呼出しの中で終わる。 （詳細2・8）
- scan・fence・DMA が参照する backing と AS は、使用中は解放も再利用もしない。 （詳細2・8）
- 所有 GX と同じ AS の借用 GX は queue と画面を共有する。mode/leave は所有者専用、screen は借用面で free 対象外。 （詳細8）
- WM の表は resident の AS・owner で S/V と借用 DRAW を扱い、USER の G は本人の AS に帰属する。 （詳細2・8）
- 窓 BIND は本人の S・装置世代・面世代・client 寸法・形式に結ぶ。同一装置世代で条件が保たれた窓面は全画面往復で存続する。 （詳細8）
- 書込み範囲が分からない IO は装置の故障で、adapter は LOST になる。回復のための状態は持たない。 （詳細1・2・3）
- DRAW の dirty は実書込み画素を表し、透過・色鍵で飛ばした画素の dirty は変わらない。DRAW と確定画像は独立し、部分 present と窓 COMMIT は確定した交差だけを clean にする。外側の画素・未確定分は保持する。 （詳細1・2・5・8）
- PC-98 の4面とページは機種が所有する。専有 DRAW の転送は1画素1番号（0..15）、通常面の fmt0 は INVAL。 （詳細1）
- 色表は session が adapter に 1 つ所有し（head ごとに持たない。実体はシステムに 1 配列の影で、enter が既定に戻す。詳細1 §2.4）、窓の有効 lease と通知は全色更新の成否に一致する。 （詳細1・2・8）
- GeForce 6200 を機能の基準とし、厳密な結果を出せる実面だけ HW に渡す。残る2Dは整数優先の SW で提供する。動画の SW は後段に送る。 （詳細1・2・3・4・5・6）
- 再送できるのは有効な同一世代で対象命令が副作用前の不適合 NOSYS を返し、先行 HW fence がないか正常完了した場合だけ。部分発行済みの命令は再送しない。 （詳細3）
- 32〜42 の単独指定は INVAL、束は [GFX3D_DESIGN](GFX3D_DESIGN.md) §4.1。tiled 面の能力とテクスチャ命令の能力は独立する。 （詳細7）
- 両 CPU は同じ公開 ABI と利用者入口を使い、旧 gfx_* 23口は全機能・呼び手の移行完了まで維持する。 （詳細8）


確定前の PM の反映 (2026-12-05、sol 第 7 回の P1 1 件、sol の推奨どおり): native_changes の一致は成功時の契約 (B と C に 1 行ずつ)。範囲不明の IO の扱いは 2026-12-06 の棚卸しで adapter の LOST に書き換えた。

確定 (2026-12-05、fable reviewer の承認、ユーザー指示「fable reviewerがapproveするまで繰り返して」)。P1 なし。申し送り: (1) 表題を第 8 稿に (済) (2) 構造体の値渡し (WM 表の copy_window の GXRect、SDK の GXRect・GXColor) がPC-98 の静的リンク・shlib と PowerMac の静的リンクで、各 C/Rust 間 で同じ渡し方か、K0 の実装の最初に offset の検査と同じ所で確かめる。通らなければポインタ渡しに替える (A/B の変更なので fable reviewer に知らせる) (3)・(4) は詳細 8 へ。

**ユーザーの選択の反映 (2026-12-05)**　4面・packed・2D を先行し、詳細4〜6は予約の NOSYS。GeForce の拡縮は全機種で同じ画素。 PowerMac は静的リンク。MPEG-2 復元核はユーザーランド、装置別実装は module。Ra266 は使用可能で、実機観測を受入に残し操作は個別承認（ROLES §6）とする。

## シングルタスクの棚卸し (2026-12-06)
ユーザー指示 (2026-12-06)「設計書のシングルタスクで過剰な部分を訂正」による。本文は書き換え済み。公開 KAPI v98 と GUI protocol 3 の形は変えていない。

| 節 | 削った物 | 代わりに足りる物 |
|---|---|---|
| B | native_ops の version/size の欄と、受け手の版・size の照合 | 部品の読み込み時の module ABI の世代の照合 |
| B | WM の表の利用者が欄ごとに size を見直す事 | 取得口 gfx_table_get の 1 回 |
| B・C | 範囲不明の IO の後の DRAW の隔離と復旧 | adapter の LOST |
| C | 仮所有中の画面の非公開の状態 | 切替は 1 回の呼出しの中で終わる |
| A | submit の fence を「束の最後の HW fence」「失敗対象を含む fence」に作り替える事 | 今の gfx2_submit の戻り。GX は非零なら保存して 1 回待つ |
| A・C | flip・mode_set が「期限内に着地か巻戻しを終える」事、TIMEOUT の前の旧表示への復元、flip の AGAIN の禁止 | 今の gfx2_flip・gfx2_flip_poll（AGAIN と次の poll での退役）。mode_set は同期。TIMEOUT は提供者の待ちの rc をそのまま返す |
| A | INIT 以外の op ごとの版の照合 | INIT の 1 回。窓の持ち主は WM が 1 回照合する |

### 埋めた欠け
- A・C（2026-12-06、K1c の洗い出し 35 件。詳細1 の同じ日の項目と同じ基準）: USER の呼出しは生成 wrapper が先で、不正な出力先は本体の INVAL ではなく kill（今の動き）。各文書の rc の順は本体の順。gfx2_check_actual は負 rc で how を書かない。色表の「adapter に 1 つ」の実体はシステムに 1 配列の影。
