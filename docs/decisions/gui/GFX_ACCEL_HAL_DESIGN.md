> 出所: `~/os32-tmp/run/gfx-accel-hal/DESIGN.final.md` (Claude 起草、codex astra のレビュー 3 回で確定、2026-11-08)。段の状態は票 TASK_GFX_ACCEL_HAL が持つ。
> 状態: **現行 (2026-11-08)** — HAL に織り込む描画の高速化 (DIRECT/SHADOW) の確定設計。

# GFX の描画を PCI を渡らない形にする — HAL に織り込む詳細設計 (確定版)

> r3 に、第 3 回レビュー (REVIEW.r3) の条件 4 件を反映した (末尾の「確定」の節)。

> 前提: シングルタスク・協調切替、9801 互換は見ない、整数演算だけ、[C1]〜[D3]・[HW1]、KAPI は [ABI] (末尾追加・版上げ)。
> ユーザー決定 (2026-11-08、原文): 「すべて要ります。重要度別に分けて機能実装。あ、でもHALに織り込んだほうが良いのかも？」
> ユーザー決定 (2026-11-08、原文): 「HALが実装された場合はネイティブやPEGCなど機能的にバッファリングした方が良いものが利用する方にします。つまり、十分に描画が早い場合はHALからのグラフィックへの書き込みのみに出来るようにする方を正にします。」
> ユーザー決定 (2026-11-08、原文): 「cirrusは物理デバイスがないのでそのままでいいです。」→ Cirrus は今の経路のまま。
> ユーザー決定 (2026-11-08、原文): 「GeforceはHALからVRAM」→ GeForce の既定は DIRECT。計測は効果を記録するためだけに行い、切り替えの条件にはしない。

## r1→r2 の変更 (19 件、要約)
台帳は RAM の CLIENT を残して DISPLAY に書く。写像の入口を断る。DIRECT 用の attach。世代。XOR の ROP。同期の GET。dirty と flush。検査の式。部分失敗。透過は CPU に残す。移動の複写元。計測の区間。見積もり。非 INDEX8 は GUI 不可。スクロールのプロトコル。モジュールの検査。試験と変異。実寸。Trident の 80ns。中身は r2 と同じなので、本文に取り込んである。

## r2→r3 の変更 (REVIEW.r2 の指摘ごと)
1. P1 回復: 方式も世代も `libos32gfx_check` の 1 か所で見る。CPL=0 と CPL=3 で同じ扱い。NOSYS・STALE・gfx_lost のどれでも、束を捨てて attach し直し、描き直しの旗を立てる。SHADOW 側では `gfx_direct=0` に戻す → §3-3a
2. P1 flush の入口: C の `gfx_present`・`getchar`・`trygetchar`・`yield`・`halt` も `libos32gfx_check` を通るので、そこで flush する。64 本に満たない束を試験に入れた → §3-3a、§8
3. P1 データの持ち主: PUT・MONO のデータは積む時点で束の区画 (4KiB) に写す。大きいものは行で分けて写す。呼び出し側の VA は持たない → §3-3b
4. P1 移動の順序: 旧の vis を控える → 位置を変える → `recompute_and_expose` (ほかの窓の露出) → COPY → 合成 → 移動した窓の Paint。Paint の重なりはそのまま許す → §3-5
5. P1 スクロールの範囲: `cp = translate(valid∩rect, d) ∩ rect ∩ vis`、`Paint = (rect∩vis) − cp`。rect の外が変わらないことを試験する → §3-6
6. P1 SCROLL の前の flush: flush が成功したときだけ SCROLL を送る。失敗したら送らず、rect を INVALIDATE する → §3-6
7. P1 常設の写像の外: その面では DIRECT にしない (`direct_ok` に条件を足す)。page_flip で写像の外へ出たら SHADOW に、戻ったら DIRECT に戻す。往復を試験する → §3-1、§5
8. P2 query: 断るのは lease・bundle・bridge の側だけ。共通の認可は変えない。DIRECT 中も query が通ることを受入に入れた → §3-4
9. P2 done: CPL=3 なら、何かを実行する前に done の 4B が書けるか確かめる。確かめた後は 0 から数える → §3-2
10. P2 見積もり: submit の数・命令の数・backend の呼び出しの数・GPU の同期の数・PCI のバイトを分けて、D1・D2・D4 ごとに出した → §4
11. P2 試験: 先に取った lease の旧 VA と token が失効すること、CPL=3 の attach、Trident の SHADOW の回帰、残った指摘ごとの変異を足した → §8
12. ユーザー決定: §9-1 を閉じた。GeForce の既定は DIRECT。P0 は効果を記録するためだけに回す → §4、§9

## 1. 実物の確認 (r2 と同じ。r3 で足した行だけ)
- r2 の §1-1〜§1-4 はそのまま有効。食い違いは 4 件 (GeForce の fill/blit の書き先、M2MF では CPU が空かない、gfx_hal.h、Trident の間隔: main は待ち無し・wt/tri-gap は 80ns)。
- userland/lib/gfx/libos32gfx_core.c `libos32gfx_check`: CPL=0 で ready なら何も見ずに 0 を返す。同ファイル内 `gfx_present` は dirty を積むだけ。`libos32gfx_getchar()` の getchar・trygetchar・yield・halt は呼んだ後に `libos32gfx_check` を通る。
- sys/hal/gfx/gfx_core_surface.inc `gfx_reinit_surface_roles`: (0) で `lease_revoke_surface` (写像を外す)、(1) で `ledger_surface_regen` (世代を上げる)、最後に `gfx_bind_client`。
- sys/kern/exec/surface_query.c: `surface_query` も `surface_query_authorize`  を通る。lease は `surface_api_lease()`、bundle は `surface_api_bundle()`。
- userland/gshell/src/visible.rs-: `recompute_and_expose` が全部の窓の vis を計算し直し、露出した所を dirty に足す。vis と dirty はクライアントのローカル座標 (wm.rs)。

## 2. 方式 (決定済み)
| backend | 正 | 書く経路 |
|---|---|---|
| GeForce (INDEX8・640×480・常設の写像の中) | **VRAM (DIRECT、既定)** | HAL の口 → DISPLAY |
| GeForce (常設の写像の外・全画面の間) | RAM (SHADOW) | 今の CLIENT と present (backend_geforce.c) |
| Trident・Cirrus・PEGC・PC-98 | RAM (SHADOW) | 今のまま |
- 契約 G4: DIRECT の間、CPL=3 は CLIENT も DISPLAY も写像しない。RAM の CLIENT は登録したまま残し、SHADOW に戻るときと全画面アプリが使う。DIRECT の間は中身が古い。
- 読むのは GET だけ。XOR は ROP、透過は key 付きの PUT か透過の MONO で行う。

## 3. 契約の変更

### 3-1. GfxBackend (末尾に足す。hwdev_layout.json から作り直す)
```c
#define GFX_POLICY_SHADOW 0
#define GFX_POLICY_DIRECT 1
#define GFX_ROP_COPY 0
#define GFX_ROP_XOR  1                    /* dst ^= color (GXxor) */
    u8   policy;                          /* gfx_policy_reeval だけが書く */
    int  (*direct_ok)(void);
    int  (*fill_rop)(int x, int y, int w, int h, u8 color, u8 rop);
    int  (*put)(int x, int y, int w, int h, const u8 *src, u32 pitch, int key); /* 終わりに WC を吐き出す */
    int  (*mono)(int x, int y, int w, int h, const u8 *bits, u32 pitch, u8 fg, int bg,
                 int cx, int cy, int cw, int ch);  /* 不透明 (bg>=0) だけ。透過は呼ばない */
    int  (*get)(int x, int y, int w, int h, u8 *dst, u32 pitch);
/* sys/dev/video/geforce/gf_direct.c */
int gf_direct_ok(void)
{
    return selected_front.fmt == GF3_INDEX8 && selected_front.width == GF_WIDTH &&
           selected_front.height == GF_HEIGHT &&
           gf_front_in_cpu_map(&selected_front);  /* off+bytes が常設の写像 (起動時の framebuffer) の中 */
}
```
- DIRECT に必須の口は fill_rect・blit・fill_rop・put・get・direct_ok。**能力の検査は、backend が登録時に保存した DIRECT 用の hook の組 (`direct_ops`) に対して行う**。今の表の fill_rect・blit は見ない (SHADOW の間は NULL のため)。一つでも欠けると `gfx_policy_reeval` は SHADOW にし、kprintf を出す。表の hook は、切り替えが確定したときに gfx_policy.c だけが方式に合わせて書き換える (§3-4)。
```c
/* sys/include/gfx_hal.h、末尾追加。backend は prepare/init で 1 回だけ埋め、あとは書き換えない */
typedef struct GfxDirectOps {
    int (*fill_rect)(int, int, int, int, u8);
    int (*blit)(int, int, int, int, int, int);
    int (*fill_rop)(int, int, int, int, u8, u8);
    int (*put)(int, int, int, int, const u8 *, u32, int);
    int (*mono)(int, int, int, int, const u8 *, u32, u8, int, int, int, int, int); /* 任意 */
    int (*get)(int, int, int, int, u8 *, u32);
} GfxDirectOps;
    const GfxDirectOps *direct_ops;                   /* GfxBackend の末尾。NULL = DIRECT にならない */
    int (*shadow_fill_rect)(int, int, int, int, u8);  /* SHADOW のときの表の値 (CLIENT が RAM なら NULL) */
    int (*shadow_blit)(int, int, int, int, int, int);
```
- GeForce は backend_geforce.c で表を直接書くのをやめる。代わりに `direct_ops` を埋め、`shadow_*` は NULL にする。走査面の確定は `gfx_policy_reeval` に任せる。
- fill_rop・mono・put・get の色・鍵・画素は **INDEX8 専用** (§3-7)。
- `mono` は任意。透過、または `mono==NULL` のときは、カーネルの gfx_hw_mono_cpu.c が展開する。1 は fg、0 は `fg^1` にして、行を束ねた小片 (4KiB) ごとに `put(key = bg<0 ? fg^1 : -1)` を呼ぶ。不透明なら 0 を bg にする。
- `fill_rect`・`blit` の書き先: DIRECT なら DISPLAY。SHADOW で CLIENT が VRAM の backend なら CLIENT。SHADOW で CLIENT が RAM なら NULL (GeForce の SHADOW も NULL)。

### 3-2. KAPI (os32-kapi-add、version 82→83)
```c
#define GFX_CAP_DIRECT 0x0010   /* GFX_ScreenInfo.reserved[0] = 方式の世代 (u16、方式の切り替えと走査面の変化のたびに上げる、0 は使わない) */
#define GFX_CMD_FILL 1
#define GFX_CMD_COPY 2
#define GFX_CMD_PUT  3
#define GFX_CMD_MONO 4
#define GFX_CMD_MAX  64
typedef struct { u16 op, rop; i16 x, y, w, h, sx, sy; u32 color; i32 key; u32 data, pitch; } GFX_Cmd; /* 32B */
int gfx_hw_submit(const GFX_Cmd *cmds, u32 n, u32 gen, u32 *done);   /* kapi.json 末尾、done は出力 */
int gfx_hw_get(int x, int y, int w, int h, u8 *dst, u32 pitch, u32 gen);
```
```c
/* sys/hal/gfx/gfx_hw_submit.c の入口 (この順) */
int user = ring3_call_from_user();
if (user && !ring3_user_range_writable((u32)done, sizeof(u32))) return OS32_ERR_INVAL; /* 何も実行しない */
*done = 0;
if (g_backend->policy != GFX_POLICY_DIRECT) return OS32_ERR_NOSYS;
if (gen != gfx_policy_gen) return OS32_ERR_STALE;
if (n > GFX_CMD_MAX || (user && !ring3_user_range_ok((u32)cmds, n * sizeof(GFX_Cmd))))
    return OS32_ERR_INVAL;
for (u32 i = 0; i < n; i++) { int rc = submit_one(&cmds[i], user); if (rc) return rc; *done = i + 1; }
return 0;
```
- 命令ごとの検査は r2 の表のとおり。COPY は 2 つの矩形を一緒に削る。PUT は `w ≤ pitch` で範囲が `(h-1)*pitch+w`、MONO は `(w+7)/8 ≤ pitch`、GET は書けること。どれも u32 のあふれを見る。読みの検査は既存の `ring3_user_range_ok` (sys/kern/exec/exec.c) を使う (H2 の着地、sys/hal/gfx/gfx_hw_submit.c)。
- `*done` は全部終わった先頭の数。`cmds[*done]` は途中まで書いたかもしれないので、再送しない。

### 3-3. libos32gfx・libos32gui・WM の境目

#### 3-3a. 確かめる所を 1 つにする (libos32gfx_core.c `libos32gfx_check` を置き換える)
```c
int libos32gfx_check(void)
{
    GFX_ScreenInfo si;
    if (gfx_stopped) return OS32_ERR_INVAL;
    if (gfx_direct && gfx_flush() == 0) {}            /* 溜まった束を出す (失敗は下で拾う) */
    gfx_api->gfx_screen_info(&si);
    int want = !!(si.flags & GFX_CAP_DIRECT);
    if (gfx_ready && !gfx_lost && want == gfx_direct &&
        (!want || si.reserved[0] == gfx_gen)) {
        if (gfx_cpl() == 0 || !gfx_attach_port || want) return 0;
        return gfx_refresh();                          /* SHADOW の CPL=3 は今どおり lease の世代を見る */
    }
    gfx_cmd_drop(); libos32gfx_detach(); gfx_direct = 0; gfx_lost = 0;  /* SHADOW 側の旗も消す */
    int rc = libos32gfx_attach_checked();             /* DIRECT か SHADOW かはここで決め直す (r2 §3-3 の分岐) */
    gfx_regen = 1;                                     /* 呼んだ側が描き直す */
    return rc;
}
int libos32gfx_take_regen(void) { int r = gfx_regen; gfx_regen = 0; return r; }
```
- `gfx_flush()`: 区画を submit する。成功なら 0。NOSYS・STALE・そのほかの誤りでは、束を捨てて `gfx_lost=1` にし、負の値を返す (次の check で attach し直す)。
- check (= flush) を通る所: C の `gfx_present` (:204)・`libos32gfx_getchar`・`trygetchar` (キーがあったとき)・`yield`・`halt` (:210-234、**呼ぶ前**に flush、呼んだ後に check)。Rust の client.rs の COMMIT・WAIT・POLL の前。wm.rs の前。filer_core.c・tilemap_compose.c (tilemap_present()) の前。libos32gfx の detach・終了。束が 64 本を超えるとき、または区画があふれるとき。
- 描き直しの順は**固定**: check → (成功したら) take_regen → 描き直し。flush だけでは回復しない (flush は gfx_lost を立てるだけで、attach し直すのは check)。
  - gshell: 各周の頭 (wm.rs の周の入口、同ファイル内 付近の wm_cycle の先頭) と flush_present  で `libos32gfx_check()` を呼ぶ。0 が返ってから `take_regen` を見て、立っていれば `composite_full` と `invalidate_all_clients` を呼ぶ。check が負なら、その周は描かずに次の周で check をやり直す。
  - libos32gui: client.rs の WAIT・POLL (:331 付近) から戻ったら、`libos32gfx_check()` → 0 なら `take_regen` → 立っていれば自分の窓を全面 INVALIDATE する。COMMIT の前は flush だけを行う。
```rust
// userland/rust/libos32gui/src/client.rs: WAIT/POLL の戻りの共通の後処理
fn after_return() {
    if unsafe { ffi::libos32gfx_check() } == 0 && unsafe { ffi::libos32gfx_take_regen() } != 0 {
        invalidate_all_own_windows();
    }
}
```
- 書く命令は今どおり `gfx_add_dirty_rect` も積む。GeForce の DIRECT の present_rect は commits を数えるだけ。

#### 3-3b. 束のデータ (userland/lib/gfx/draw/gfx_cmd.c)
```c
static GFX_Cmd q[GFX_CMD_MAX]; static u32 nq;
static u8 arena[4096]; static u32 used;                /* 積んだ時点で写す。呼び出し側の VA は持たない */
static void push_rows(u16 op, ..., const u8 *src, u32 pitch, u32 rowbytes, int h)
{
    while (h > 0) {
        u32 rows = (sizeof arena - used) / rowbytes;
        if (!rows || nq == GFX_CMD_MAX) { (void)gfx_flush(); continue; }  /* 空けてから */
        if (rows > (u32)h) rows = (u32)h;
        for (u32 r = 0; r < rows; r++) kmemcpy_u(arena + used + r * rowbytes, src + r * pitch, rowbytes);
        q[nq++] = (GFX_Cmd){op, ..., (i16)rows, ..., .data = used /* 区画の中の位置 */, .pitch = rowbytes};
        used += rows * rowbytes; src += rows * pitch; y += rows; h -= (int)rows;
    }
}
/* gfx_flush: data を (u32)(arena + data) に直して submit し、終わったら nq = used = 0 */
```
- rowbytes の最大は PUT で 640、MONO で 80 なので、4096 に必ず 1 行は入る。
- 一時の小片 (文字列の 1bpp、回転の RAM の小片) は push が返ったらすぐ使い回してよい。

### 3-4. 方式の切り替え (sys/hal/gfx/gfx_policy.c の `gfx_policy_reeval`、入口はこれだけ)
| いつ | 向き |
|---|---|
| GUI に入る・全画面から GUI に戻る・page_flip/set_mode で写像の中に戻る | 共通の条件 (下) を満たせば DIRECT |
| 全画面に入る (gfx_core.c `appslot_gfx_claim`)・GUI を出る・`gfx_shutdown` ・写像の外への page_flip/set_mode (backend_geforce.c)・backend の誤り | SHADOW |
- 呼ぶ側は向きを決めない。どの契機でも `gfx_policy_reeval()` を呼び、向きは下の共通の条件だけで決める (走査面の確定が「全画面中は SHADOW」より優先されることは無い)。
```c
/* DIRECT へ移る共通の条件: GUI が画面を所有し、全画面の所有者がいない (surface_query.c:96-103 と同じ判定の材料) */
static int gfx_direct_wanted(void)
{
    const GfxDirectOps *d = g_backend ? g_backend->direct_ops : 0;
    return con_sink_is_enabled() && !gfx_fullscreen_owner() &&    /* appslot_gfx_owner() が GUI 以外を指していない */
           d && d->fill_rect && d->blit && d->fill_rop && d->put && d->get &&  /* 保存した DIRECT 用の hook を見る */
           g_backend->direct_ok && g_backend->direct_ok();
}
void gfx_policy_reeval(void)
{
    u8 want = gfx_direct_wanted() ? GFX_POLICY_DIRECT : GFX_POLICY_SHADOW;
    if (want == g_backend->policy) { if (gfx_scan_changed) gfx_policy_gen_bump(); return; }
    if (want == GFX_POLICY_DIRECT) {
        gfx_reinit_surface_roles(0, 0);   /* lease_revoke_surface: CLIENT・DISPLAY の旧 VA の PTE を外す */
        gfx_reinit_surface_roles(1, 0);   /* ledger_surface_regen: 旧 token を失効させる */
    }
    /* 切り替えが確定してから、表の hook を方式に合わせて書く (この順) */
    const GfxDirectOps *d = g_backend->direct_ops;
    g_backend->fill_rect = want ? d->fill_rect : g_backend->shadow_fill_rect;
    g_backend->blit      = want ? d->blit      : g_backend->shadow_blit;
    g_backend->fill_rop  = want ? d->fill_rop  : 0;
    g_backend->put       = want ? d->put       : 0;
    g_backend->mono      = want ? d->mono      : 0;
    g_backend->get       = want ? d->get       : 0;
    g_backend->policy = want;
    gfx_policy_gen_bump();                /* 0 を飛ばす */
}
/* 写像を断る所 (query と共通の認可には入れない) */
static int gfx_policy_blocks_map(u32 role)
{
    return g_backend && g_backend->policy == GFX_POLICY_DIRECT &&
           (role == LEDGER_ROLE_CLIENT || role == LEDGER_ROLE_DISPLAY);
}
/* sys/kern/exec/surface_query.c surface_api_lease・:259 surface_api_bundle の先頭、
   gfx_core_bridge.inc:9 と CPL=3 からの gfx_get_framebuffer: */
if (gfx_policy_blocks_map(role)) return OS32_ERR_NOSYS;   /* bridge・get_framebuffer は 0 で埋める */
```
- 全画面アプリの DISPLAY の lease (surface_query.c) は SHADOW の中で今どおり。契約は縮めない。

### 3-5. 窓の移動 (userland/gshell/src/movecopy.rs、input.rs:896-926 と wm.rs から呼ぶ)
```
old_outer = w.outer(); old_org = w.client_origin(); old_vis = w.vis      // ローカル座標
cursor::hide; drop_drag_frame                                            // 枠の消去で生じた dirty も下で引く
if gfx_flush() < 0 { 今の手順 (set_dirty_full) で終わる }
flush_present()
ok = old_vis − w.dirty − w.issued − topmost_local(old_org)               // 有効な旧の画素
w.x, w.y = 新しい位置
visible::recompute_and_expose(st)          // 全部の窓の vis を作り直し、ほかの窓の露出を dirty に
ok = ok ∩ w.vis;  if ok.capped { ok = ∅ }  // ローカル座標なので位置が変わっても対応する
for r in sort(ok, d=新−旧):                // dy>0 は下の行から、dy<0 は上から。dx も同じ
    gfx_copy_rect(dst = r + new_org, src = r + old_org)
composite_rect(old_outer); composite_rect(w.outer())   // デスクトップとクロームだけ。クライアントの中は描かない (wm.rs:921-)
add_dirty(w, w.vis − ok)                   // recompute が足した分と重なってもよい (add_dirty で結合される)
st.dirty_screen(old_outer); st.dirty_screen(w.outer()); configure_pending; cursor::show
```
- COPY を合成より先にするのは、旧の外形の合成が複写元を塗り潰すから。旧の位置で露出したほかの窓は、recompute が足した dirty から次の周で Paint される。

### 3-6. GUI_OP_SCROLL (= 82、`GuiReqScroll {u32 window; GuiRect16 rect; i16 dx, dy;}` 16B、ローカル座標)
- クライアント側 (libos32gui/src/scroll.rs):
```rust
pub fn scroll(win: u32, rect: Rect, dx: i16, dy: i16) -> Result<(), i32> {
    if unsafe { ffi::gfx_flush() } < 0 { invalidate(win, rect); return Err(OS32_ERR_STALE); } // 送らない
    call_req(GUI_OP_SCROLL, &GuiReqScroll { window: win, rect: rect.into(), dx, dy })
}
```
- WM (gshell/src/scroll_op.rs): その窓の issued を COMMIT と同じく出してから、次を行う。
```
rv    = rect ∩ w.vis
valid = rv − w.dirty − w.issued − topmost_local
cp    = translate(valid, d) ∩ rect ∩ w.vis          // rect の外へは書かない
if |dx| ≥ rect.w || |dy| ≥ rect.h || capped { cp = ∅ }
for r in sort(cp, d): gfx_copy_rect(r + org, r − d + org)
add_dirty(w, rv − cp)                               // Paint で返す
```
- 戻り値: 0、INVAL、STALE。呼び出し元は U3・U4 (widget.rs:498-501、edit_gui/src/lib.rs:256、filer/src/lib.rs:358・1401)。

### 3-7. 色の形式の境目 (今回は INDEX8 専用、将来の形式付きの口は別の版で)
- 今回足す口 (GfxBackend の fill_rop・put・mono・get、GfxDirectOps、KAPI の GFX_Cmd の FILL・PUT・MONO、gfx_hw_get) は **INDEX8 専用**。色は u8 の index。鍵と bg は -1〜255 で、負の値が「透過」を表す。`direct_ok` は INDEX8 でなければ偽なので、ほかの形式の面にこれらの口が届くことは無い。
- 高色深度は将来、**形式付きの別の口**として足す。形はこう決めておく: 画素の値は u32、透過は画素の値とは別の旗 (`GFX_CMD_F_TRANSPARENT`)、形式は書き先の面から決まる。名前は `GFX_CMD_FILL32` 等、または KAPI の別の入口とし、末尾追加・版上げで足す。今回の口の意味は変えない (u8 と負の値を広げて使い回さない)。
- 今回は高色深度を実装しない。

## 4. 重要度別の段と効果の見積もり
記号: t_k は KAPI 1 回、t_f は GPU の同期 1 回、t_d は WC の吐き出し 1 回 (BAR0 の read)。PCI の書きは 24µs/KB。P0 で測るのは**効果の記録のため**で、切り替えの条件ではない。
| 段 | 操作 | 今 (SHADOW) | DIRECT: submit / 命令 / backend の呼び出し / GPU の同期 / PCI |
|---|---|---|---|
| D1 | 背景の全面 | 300KB = 7.37ms | 1 / 1 / fill 1 / 1 / 40B |
| D1 | 1 文字 (32×32 に丸め) | 1KB = 24µs | 1 / 1 / put 1 (CPU の展開) / 0 + t_d / 約 0.13KB |
| D2 | 320×240 の窓の移動 | 約 170KB = 4.1ms + アプリの全面の描き直し | WM 2〜3 + アプリ 1 / 15〜35 / blit 1〜4・fill と put 10〜30 / blit と fill の数 / 2〜6KB |
| D2 (D1 の文字) | 600×400 を 16 行スクロール | 240KB = 5.9ms | 2 (アプリ 1 + WM の SCROLL) / 3 / blit 1・fill 1・put 3 (16 行 × 600B を 4KiB の小片で) / 2 + 3 t_d / 約 9.7KB = 0.23ms |
| D4 | 同じスクロール | — | 2 / 3 / blit 1・fill 1・mono 1 / 3 / 約 1.3KB |
| D5 | 64KB の不透明の画像 | 1.5ms | 16 (区画ごと) / 16 / M2MF 16 / 16 / 64KB (CPU は空かない) |
- D3 (変わった所だけ、SHADOW の側) は Trident・PEGC・GeForce の SHADOW に効く。対象は P0 で「塗った面積に対する送った面積の比」が 1.5 を超えた操作。
- P0 は r2 のとおり (区間は入力 → GPU の完了、warmup 10・本番 50、Trident は 80ns の版)。D1 の後に回し直して t_f が大きければ (命令数 × t_f が SHADOW の present を超える操作があれば)、「束の中では待たない」口を層 3 の別票にする。これは性能の改善の票で、既定を DIRECT にすることは変えない。

## 5. backend ごとの対応
| backend | 方式 | 中身 |
|---|---|---|
| GeForce | **DIRECT が既定**。`direct_ok` が偽 (写像の外・非 INDEX8・寸法違い) または全画面の間は SHADOW。非 INDEX8 と寸法違いは今どおり GUI 不可 (backend_geforce.c) | fill・blit・fill_rop は gf3 (GXcopy/GXxor)、put は CPU の dword + WC で key は画素を飛ばし最後に t_d、get は UC の読み (写像の中だけなので常に可)、mono は D4 で不透明だけ gf3_mono、hw_ops を数える |
| Trident | SHADOW (ram_fallback・GE 無効・80ns) | 変えない (方式は常に SHADOW、lease も今どおり) |
| Cirrus・PEGC・PC-98 | SHADOW | 変えない |

## 6. 部品の大きさ (r2 から変わらず)
vmkernel +3KB (FD に入る。FD_MIN_FREE_KB=64 を check-packages-host で確かめる)。geforce.mod +5KB (FD の外)。libos32gfx +3KB・libos32gui.shlib +2KB・gshell +5KB (CD)。kdebug.bin・trident.mod・cirrus.mod は 0。

## 7. ファイルごとの変更一覧 (1 行 = 1 段 = 1 実装者、POLICY_DEV §2。全 31 段)
| 段 | ファイル | 中身 | 依存 | 行 |
|---|---|---|---|---|
| P0a | userland/gshell/src/typical_ops.rs (新、feature gf_accel_accept) | 6 操作の台本、区間は入力 → GPU の完了 (§4) | — | 180 |
| P0b | drivers/video/geforce/gf_accept_prim.c (新) | t_f・t_k・t_d、全面の fill/copy、mono、put を CPU と M2MF で | — | 150 |
| H1 | sys/include/gfx_hal.h、sdk/kapi.json と生成物、os32_kapi_shared.h、tools/hwdev_layout.json、tools/module_schema.py の版 | §3-1・§3-2・§3-7 の宣言だけ (os32-kapi-add) | — | 90 |
| H2 | sys/hal/gfx/gfx_hw_submit.c (新) | §3-2 の入口の順と命令ごとの検査、gfx_hw_get | H1 | 220 |
| H2a | sys/kern/exec/exec.c | 不要で閉じた (H2 が読みに既存の `ring3_user_range_ok` を使って着地) | — | 0 |
| H3 | sys/hal/gfx/gfx_hw_mono_cpu.c (新) | 透過も不透明も小片にまとめて put | H1 | 80 |
| H4 | sys/hal/gfx/gfx_policy.c (新) | §3-4 の `gfx_direct_wanted`・`gfx_policy_reeval`・hook の差し替え・世代 | H1 | 140 |
| H5 | sys/kern/exec/surface_query.c、gfx_core_bridge.inc、gfx_core_framebuffer.inc (gfx_get_framebuffer()) | `gfx_policy_blocks_map` (共通の認可には入れない) | H4 | 30 |
| H6 | sys/hal/gfx/gfx_core.c | 全画面に入る・出る、GUI に入る・出る、shutdown から `gfx_policy_reeval` を呼ぶ | H4 | 20 |
| G1 | sys/dev/video/geforce/gf_direct.c (新) | `gf_direct_ok` (写像の中という条件を含む)・put・get・`direct_ops` | H1 | 200 |
| G2 | sys/dev/video/geforce/gf_hook.c | 書き先を DISPLAY に、fill_rop (GXcopy/GXxor)、hw_ops を数える | H1 | 50 |
| G3 | backend_geforce.c (`gf_hook_scan_changed()`・`geforce_query()`・present)、geforce_module.c | 走査面が確定したら `gfx_policy_reeval()` を呼ぶ (向きは決めない)。表への直書きを外して `direct_ops` を登録、能力ビット、present は数えるだけ、新しい口の `module_text_contains` | G1・G2・H4 | 60 |
| L0 | userland/lib/gfx/libos32gfx_core.c | §3-3a の check・take_regen、DIRECT の attach・detach、gfx_present・getchar・trygetchar・yield・halt の前に flush | H1 | 70 |
| L1 | userland/lib/gfx/draw/gfx_cmd.c (新) | §3-3b の束・区画への写し・行での分け・gfx_flush | H1 | 170 |
| L2 | userland/lib/gfx/draw/gfx_draw.c | 点・線・矩形・get_pixel の振り分け | L1 | 60 |
| L3 | userland/lib/gfx/geom/gfx_fill.c・gfx_circle.c・gfx_bezier.c | 水平の区間 → FILL | L1 | 50 |
| L4 | userland/lib/gfx/text/gfx_font.c・gfx_kcg.c | 文字列を 1bpp の小片に並べて MONO 1 本 | L1 | 70 |
| L5 | userland/lib/gfx/draw/gfx_blt.c・gfx_sprite.c・gfx_surface.c・gfx_rotate.c | 面 → PUT (色鍵) | L1 | 70 |
| L6 | userland/lib/gfx/draw/gfx_copy.c (新) | gfx_copy_rect (SHADOW / DIRECT) | L1 | 60 |
| L7 | userland/lib/filer/filer_core.c、userland/lib/tilemap/tilemap_compose.c | 前に gfx_flush | L1 | 10 |
| U1 | userland/rust/libos32gui/src/draw.rs | fb_base の 12 か所を振り分け、XOR は fill_rop、失敗したら INVALIDATE | L1 | 90 |
| U2 | libos32gui/src/client.rs・scroll.rs (新) | COMMIT の前に flush、WAIT・POLL の戻りで check → take_regen → INVALIDATE、§3-6 のクライアント側 | L0・W3 | 80 |
| U3 | libos32gui/src/widget.rs:498-501 | リストのスクロールを U2 で | U2 | 30 |
| U4 | edit_gui/src/lib.rs:256、filer/src/lib.rs:358・1401 | U2 を使う | U2 | 40 |
| W1 | userland/gshell/src/movecopy.rs (新) | §3-5 の順 | L6 | 160 |
| W2 | gshell/src/input.rs:896-926、wm.rs | W1 を呼ぶ、flush_present の前と各周の頭で check → take_regen → 描き直し | W1・L0 | 50 |
| W3 | gshell/src/scroll_op.rs (新)・handler.rs の表・reqs.rs、os32_gui_shared.h・proto.rs | §3-6 の WM の式、GUI の proto の版を上げる | W1 | 140 |
| W4 | gshell/src/cursor.rs | DIRECT の下地は gfx_hw_get を 1 回 (160B) | L1 | 30 |
| S1 | sys/platform/pc98/video/gfx_vram.c・userland/gshell/src/damage.rs | D3。P0 の機種×操作で対象を決める。packed の候補は sys/hal/gfx/gfx_present.c、gfx_vram.c は PC-98 所有 | P0 | 未定 |
| G4m | sys/dev/video/geforce/gf_hook.c・gf_direct.c | D4: 不透明の mono を gf3_mono で | G3 | 60 |
| G5m | sys/dev/video/geforce/ (gf_direct.c の PUT/GET 結線) | D5: PUT/GET は方向別の実測で PM が採否・境界・形状を決める | G3・P0 | 70 |
- 並列: P0a・P0b・H1・H2a は最初に同時に出せる。H1 の後に H2・H3・H4・G1・G2・L0・L1 を同時に。H4 の後に H5・H6。L1 の後に L2〜L7・U1・W4 を同時に。W1 の後に W2・W3。U2 は L0 と W3 の後で、U3・U4 はその後。G4m・G5m は G3 の後。

## 8. 受入 → 試験・変異 (r2 の表に足す。変異は製品の行を 1 つずつ変える)
| 指摘 | 試験 | 変異 |
|---|---|---|
| r2-1 回復 | host: DIRECT → SHADOW (submit は NOSYS) → DIRECT を CPL=0 と CPL=3 の両方で回し、毎回 attach し直し・gfx_direct の値・regen が 1 回立つことを見る。gfx_lost からも回復する | check の `want == gfx_direct` の比べを外す / detach の後の `gfx_direct = 0` を外す |
| r2-2 flush の入口 | host: FILL 3 本 (64 本未満) → `gfx_present` / `yield` / `getchar` / client の WAIT の後で、偽の VRAM に出ていること | gfx_present の前の flush を外す / yield の前の flush を外す |
| r2-3 データの持ち主 | host: PUT・MONO を積んだ後、flush の前に元の小片を書き換えても絵は元のまま。5KB の PUT が 2 本に分かれ、絵が一致する | push_rows の写しをやめて元を指す / 行の分けの `rows` から 1 を引く |
| r2-4 移動の順 | host (wm_composite_tests): 3 窓。旧の位置で露出した窓に dirty が立つ、COPY の後に合成している、移動した窓の Paint は `vis − ok` を含む | recompute の呼び出しを COPY の後へ動かす / composite を COPY の前にする |
| r2-5 スクロールの範囲 | host: 窓の中の部分 rect を右へ 8px 動かし、rect の外の画素が変わらない、Paint が `(rect∩vis) − cp` | 式の `∩ rect` を外す |
| r2-6 SCROLL の前の flush | host: FILL → scroll。flush の前に SCROLL が出ないこと。flush が失敗したら送らずに INVALIDATE | scroll.rs の flush の検査を外す |
| r2-7 写像の外 | host (gf_accel 偽物): page_flip で off≠0 → SHADOW・世代が上がる → off=0 に戻る → DIRECT、どちらも regen | `gf_front_in_cpu_map` を外す |
| r2-8 query | host: DIRECT 中も `surface_query` は 0、lease・bundle・bridge は NOSYS | blocks_map を authorize へ動かす (query が NOSYS になって落ちる) / lease の検査を外す |
| r2-9 done | host: done が読み取り専用・NULL なら INVAL で何も実行しない。検査に落ちたら done=0、3 本目で失敗したら 2 | done の検査を実行の後へ動かす |
| r2-11 失効 | host (gfx_reattach_host.c): SHADOW で CLIENT・DISPLAY・bridge を取得 → DIRECT → 旧 VA の PTE が無い・旧 token の lease_view が STALE・CPL=3 の attach が lease を取らずに ready | `gfx_reinit_surface_roles(0,0)` を外す |
| r2-11 Trident | host (backend_trident の偽物): 方式は常に SHADOW、lease は通る、fill/blit は ram_fallback で NULL。実機 Ra266: Trident を選んだ GUI の起動と操作 | Trident の query で GFX_CAP_DIRECT を立てる |
| r3-1 能力の検査と hook の順 | host: SHADOW (表の fill_rect・blit は NULL、`direct_ops` は揃っている) から、走査面を変えずに GUI に戻ったら DIRECT になり、そのとき初めて表の hook が `direct_ops` の値になる。DIRECT → SHADOW で表の hook が `shadow_*` (GeForce では NULL) に戻る。`direct_ops` に 1 つ欠けがあれば SHADOW のまま | `gfx_direct_wanted` で `direct_ops` ではなく表の `fill_rect` を見る / hook の差し替えを世代を上げた後や revoke の前へ動かす |
| r3-2 全画面の間 | host: 全画面アプリが CLIENT・DISPLAY を lease 中に、写像の中へ page_flip (走査面が確定) しても方式は SHADOW のまま、lease・PTE・token が生きていて、世代だけ上がる。全画面を出ると DIRECT になる | `gfx_direct_wanted` から `!gfx_fullscreen_owner()` を外す / G3 で `gfx_policy_reeval` ではなく向きを渡す |
| r3-3 回復の呼び順 | host (実際の経路): (a) gshell の周を偽の世代の変化の後で 1 回回すと、check → take_regen → composite_full・invalidate_all_clients がこの順に 1 回ずつ起き、flush だけでは終わらない。(b) libos32gui のアプリが POLL だけで回っていても、POLL の戻りで attach し直して自分の窓を INVALIDATE する。(c) check が負の周は描かない | wm.rs の周の頭の check を外す (flush だけ残す) / client.rs の after_return を WAIT だけにする / take_regen を check の前に置く |
| r3-4 INDEX8 の境目 | host: 非 INDEX8 の走査面では `direct_ok` が偽で、submit は NOSYS。KAPI の生成物に GFX_Cmd の key が i32・色が u32 のまま (下位 8 ビットだけ使う)、範囲外の値 (key 256・-2) は INVAL | submit の key の範囲検査を外す / `gf_direct_ok` の INDEX8 の条件を外す |
- 実機 Ra266 (ノート、シリアル + カメラ): GeForce の既定 DIRECT で GUI↔全画面↔CUI、page_flip の往復、6 操作 (効果を記録するため)。

## 9. 未決
- なし。GeForce の既定 DIRECT はユーザー決定で閉じた (「GeforceはHALからVRAM」)。M2MF を使う大きさは P0 の実測から PM が決める。Cirrus は今のまま。

## 将来への申し送り (今回の範囲外)
- 3D・浮動小数点の口について、ユーザー決定 (2026-11-08、原文): 「HALではCPUチェックを行いMMX Pentium以上から受け付けるのが現状良いと思います。それ以下は大きめのテーブルを用意して計算させるほうが実用的に思います。」— その口を設計するときに、CPU の検査 (MMX Pentium 以上) と、それより下の CPU に向けた表引きの経路を入れる。

## 反論
- なし (REVIEW.r2 の 11 件・REVIEW.r3 の 4 件はすべて採った)。

## 確定 (2026-11-08、codex astra 第 3 回、条件 4 件を反映)
1. P1 能力の検査: 保存した `direct_ops` に対して検査し、切り替えが確定してから表の hook を方式に合わせて書く (§3-1、§3-4)。走査面を変えない SHADOW→DIRECT を試験 r3-1 で見る。
2. P1 移る条件: DIRECT へ移る共通の条件に「GUI が画面を所有し、全画面の所有者がいない」を足した。呼ぶ側は向きを決めない (§3-4)。全画面中の写像の中への flip で SHADOW と lease が保たれることを試験 r3-2 で見る。
3. P1 回復の順: WM の各周と WAIT・POLL の戻りを「check → 成功なら take_regen → 描き直し」に固定した (§3-3a)。flush だけで回復を待たないことを、実際の経路の試験 r3-3 で見る。
4. P2 INDEX8: 今回の口は INDEX8 専用。高色深度は、u32 の画素値と独立した透過の旗を持つ形式付きの口を別の版で足す (§3-7)。今回は実装しない。

## 追記 1 (2026-11-08、P0a・P0b の欠けの決定と P0c の分離)


## P0a 典型操作の台本 (DESIGN.final §7 P0a を置き換える)
1. **操作は 6 本**。§4 の表は効果の例で、操作の一覧ではない。台本の名前と中身は次のとおり。`move` は最前面の窓を右へ 64px 動かして戻す (`wm::move_window`、wm.rs)。`scroll` は焦点の edit_gui に warmup から連続して PageDown 8 回・PageUp 8 回を繰り返す。各回の GOP1 末尾に D/U を記録し、全回と向き別に集計する。`menu` はスタートメニューを開くキー (kbdnav の割り当て) を押して開き、もう一度押して閉じる。`desktop` は `wm::composite_full` (wm.rs)。`char` は焦点の edit_gui に `a` と BS を交互に入れる。`list` は焦点の filer に ↓。
2. **起動の入口は gserial の動詞** `ops <名前> <回数>` だけにする (gserial.rs:128-142 の parse に 1 行、:229-272 の dispatch に 1 行)。シェルの命令・起動引数・/api/key は使わない。実機 (ノートのシリアル) と NP21/W は同じ経路で動く。
3. **前提は呼ぶ側が整える**: edit_gui・filer の起動と焦点は、既存の `key`・`type` で台本の前に済ませておく。焦点の窓の持ち主が違えば `error "pre" 3`。gf_accept (wm.rs) の計測中なら `error "busy" 4`。
4. **入力**: キーは `Cmd::Key` と同じ注入の経路 (gserial.rs (execute())) で入れる。move と desktop は WM の関数を直接呼ぶ。
5. **計測の状態の持ち主は `GuiState.ops`**。feature gf_accel_accept のときだけ、wm.rs の GuiState にフィールドを 1 つ足す。
```rust
// userland/gshell/src/typical_ops.rs (新)
pub struct Run { op: u8, warm: u8, left: u16, i: u16, t0: u64, deadline: u32,
                 base: GfxStats /* present_bytes, commits, hw_ops */, id: [u8; 8], active: bool }
pub fn start(st: &mut GuiState, id: &[u8], op: u8, n: u16) -> Result<(), u8>; // gserial から
pub fn on_cycle_end(st: &mut GuiState);   // wm.rs の周の関数 (:1180 付近) の最後、flush_present の後に 1 行
```
6. **始まりと終わり**: 始まりは注入の直前の `now()` と `gfx_stats` (wm.rs の now と同じ時計)。終わりは、注入の後の周で次の 4 つがそろい、その周の flush_present が済んだ時点。(a) 全部の窓の `dirty`・`issued` が空、(b) リングに配っていない物が無い、(c) `configure_pending` が無い、(d) その周で COMMIT が 1 回以上あった (desktop と move は WM の flush でよい)。開始時に `GOP1 <名前> timeout_ticks 1000` を出す。1 回 1000 論理 tick (10 秒) で打ち切り、その回は `FAILED` として記録する。次の回は、終わった次の周で入れる。
7. **回数と出力**: warmup 10 回の後に本番 n 回 (既定 50)。1 回ごとに `GOP1 <名前> <i> <µs> <Δpresent_bytes> <Δcommits> <Δhw_ops>` を出す (`serial_puts`、GFW1 と同じ出し方、wm.rs)。全部終わったら `reply(id, "end 0")`。DIRECT の量 (PUT・MONO・GET のバイト) の列は G 段で数が揃ってから末尾に足す。今は出さない。
8. **触ってよいファイル**: typical_ops.rs (新)、gserial.rs (parse・dispatch の 2 行と `Cmd::Ops`)、wm.rs (GuiState のフィールド 1 つ・on_cycle_end の呼び出し 1 行)、lib.rs (`#[cfg(feature = "gf_accel_accept")] mod typical_ops;`)。ほかのファイルには触らない。host の試験は gshell/host/ に typical_ops_tests.rs を新しく足す (parse、終わりの 4 条件、打ち切り)。

## P0b HAL の素の時間 (DESIGN.final §7 P0b を置き換える)
1. **置き場**: `drivers/video/geforce/gf_accept_prim.c` をやめ、**sys/dev/video/geforce/diag/gf_prim_bench.c (新、hwdev.mod)** にする。既存の層 3 の受入 (sys/dev/video/geforce/diag/gf_accel_test.c) と同じく、module の境界は `geforce_accel_ops()` (gf3_test_ops) と `geforce_foundation_ops()` だけを通る。dispatch の検査は gf_accel_test.c と同じ条件を自前で持つ (static は共有しない)。
2. **線 (wire)**: sys/dev/video/geforce/diag/gf_command_wire.h の `enum gf2_case` の末尾に `GF6_PRIM` を足す。tools/hwdev_layout.json の enum の並びを作り直す。シェルは userland/shell/cmd_gf2.c の `cases[]` の末尾に `"prim"` を足し、`shell_cmd_gf2()` の上限を `GF6_PRIM` にする。`gf2 prim <項目>` の項目の番号は session に入れる。
3. **振り分け** (sys/dev/video/geforce/diag/gf_command_test.c (phase())- に 1 つ足す):
```c
if (q.size == sizeof(q) && q.test == GF6_PRIM && !q.rc) {
    int rc = gf_prim_bench(q.session);   /* sys/dev/video/geforce/diag/gf_prim_bench.h: int gf_prim_bench(u32 item); */
    request->session = 0; request->rc = rc; return rc;
}
```
4. **ビルド**: build/hwdev.mk の `HWDEV_GF` に `gf_prim_bench` を足す。test_kdebug_imports.py (旧版 ec2d8a4c41b3) の許可の一覧に、新しく使う名前があれば足す。
5. **項目** (session、0 は全部): 1 `fence` (1×1 の fill = t_f)・2 `fill` (全面)・3 `copy` (全面、重なり無し)・4 `mono` (1KB の不透明)・5 `ifc` (64KB の upload、force_m2mf=false)・6 `m2mf` (64KB の upload、force_m2mf=true)・7 `bar0` (BAR0 0x000000 の 32 ビットの読み = t_d)。書き先は `o->test_surface` で、表示面には書かない。test_surface が 640×480 より小さいときは、面の寸法で測って寸法も出す。
6. **時計と回数**: `f->io.timing.clock_us` (gf_accel_test.c と同じ)。1 本が短いので、100 本を 1 組として組の時間を測る。warmup 1 組の後に本番 50 組。
7. **CPU の WC の put は測らない**: test_surface の写像は WC の窓 (512KiB) の外なので、値が違ってしまう。DESIGN の 24µs/KB (TASK_GF_ACCEL 段 0、全面 7.37ms) をそのまま使う。
8. **出力**: `GFP1 <項目> <組> <組の µs> <1 本の ns> <rc>`。終わりに `GFP1 done rc=<rc>` (serial_puts_polled)。
9. **t_k は CPL=3 の別の段 P0c で測る** (kdebug はカーネルの中なので測れない)。userland/diag/kapi_cost.c (新、40 行): `gfx_screen_info(&si)` を 1000 回呼び、前後を `sys_time_now` で測って 1 回の ns を出す。副作用の無い今の KAPI を使い、新しい submit は待たない。DIRECT の submit の実際の t_k は H2 の後に P0a を回し直して得る。

## 追記 2 (2026-11-08、PEGC の実測と「書くだけの DIRECT」の方向)

- 実測 (Ra266、全画面 640x480x8 を 8 回): 書き込み rep movsd・dword 14.1ms、word 23.6ms、byte 46.9ms、間隔 0〜600ns でも欠け 0。読み出し rep movsd・dword 89.0ms、word 176.9ms、byte 352.7ms。
- ユーザー (原文):「測ってよいですが、RAMの状態を管理しない書き込み方法として用意するのは？」「ゲームなどの場合毎秒レンダリングし続けなければならない時があるからです」「２．は必要でしょうね」(vsync)。
- 方向: PEGC に書くだけの DIRECT を足す (blit は申告しない = 描き直し、XOR・半透明は避ける、カーソルの下の退避は読む、vsync を併用、アプリが方式を選ぶ問い合わせ)。詳細の追記は別に書く (票 TASK_GFX_ACCEL_HAL)。

## 追記 3 (宣言の段 A0)

2026-11-09。第 2 波の共有契約を以下に固定する。A0 は宣言・状態の置き場・リンクできる仮実装までで、方式切替・描画・束の実装は各所有者の段で置き換える。追記 2 の PEGC の「書くだけの DIRECT」は取り消し、PEGC は §2 の SHADOW のまま。

- `sys/include/gfx_hal.h` と `sys/hal/gfx/gfx_core.c` の `g_backend` は `GfxBackend *` に揃える。backend 自体は元から可変であり、表のコピーや別の切替入口は作らない。policy と方式に応じた active hook を更新するのは H4 の `gfx_policy_reeval` だけ (§3-4)。既存の初期化・登録経路の振る舞いは A0 では変えない。
- `sys/hal/gfx/gfx_core_surface.inc` の既存 `void gfx_reinit_surface_roles(int finish, int display_only)` を非 static にし、`sys/hal/gfx/gfx_internal.h` に宣言する。所有者は core (H6 の接続、H4 から呼ぶ)。通常文脈で `finish=0` の revoke → `finish=1` の regen の順。`display_only=0` は CLIENT/DISPLAY、1 は DISPLAY だけ。既存の実体を使い、revoke/regen の処理は変更しない。
- H4 の置き場は `sys/hal/gfx/gfx_policy.h` / `.c`。`extern u16 gfx_policy_gen` (初期値 1、世代は u16 で 0 を飛ばす)、`int gfx_direct_wanted(void)`、`void gfx_policy_reeval(void)`、`int gfx_policy_blocks_map(u32 role)`。wanted は真偽、blocks_map は LEDGER_ROLE_* に対する真偽で query の認可には使わない。A0 では wanted/blocks_map は 0、reeval は何もしない。
- H4 の同じヘッダに `int gfx_fullscreen_owner(void)` (GUI 以外の全画面所有者があれば非0、H4 が appslot の所有者から判断) と `extern int gfx_scan_changed` (H4 が実体を持つ、初期値0) も置く。H6/G3 は確定した走査面変更後に旗を 1 にして `gfx_policy_reeval()` を呼ぶ。H4 は同方式でも旗が立てば世代を上げ、処理後に旗を消す。向きを指定する別入口は作らない。A0 の fullscreen_owner は 0、通知・旗の消費は H6/G3・H4 の実装に残す。
- H3 は `sys/hal/gfx/gfx_hw_mono_cpu.h` / `.c` の `int gfx_hw_mono_cpu(int x, int y, int w, int h, const u8 *bits, u32 pitch, u8 fg, int bg, int cx, int cy, int cw, int ch)` を実装し、H2 が検査後に呼ぶ。bits は MSB-first、pitch はバイト、bg=-1 は透過、他は INDEX8。clip は画面座標。選択 backend の put を同期的に使い、bits を返却後に保持しない。0 成功、負値失敗 (部分描画はありうる)。A0 は NOSYS。policy と mono の `.c` はカーネルの sources/common.mk・order.mk に登録済みで、H2 は H3/H4 の実装前でもリンクできる。

libos32gfx の内部共有ヘッダは `userland/lib/gfx/gfx_direct_internal.h`。L0 は `libos32gfx_core.c` の `int gfx_direct`、`u16 gfx_gen`、`int gfx_lost` の実体と attach/recovery を所有する (A0 は全て 0)。gfx_gen は screen_info.reserved[0] の非0世代で、KAPI の u32 gen に渡す際に拡張する。L1 は送信/GET の失敗時に gfx_lost を立て、回復と旗の消去は L0 に任せる。再描画旗は L0 の非公開状態とし、`int libos32gfx_take_regen(void)` で一度だけ取得・消去する (A0 は 0)。check → 成功 → take_regen → 再描画の順は §3-3a のまま。

次の関数は全て `int` で、0 成功・負値失敗。L1 の置き場は `userland/lib/gfx/draw/gfx_cmd.c`、宣言は内部共有ヘッダ (flush は公開 `libos32gfx.h` からも見える)。L2〜L6 はこの口を使う。

```c
int gfx_cmd_enqueue_fill(int x, int y, int w, int h, u8 color, u8 rop);
int gfx_cmd_enqueue_copy(int dx, int dy, int sx, int sy, int w, int h);
int gfx_cmd_enqueue_put(int x, int y, int w, int h, const u8 *src, u32 pitch, int key);
int gfx_cmd_enqueue_mono(int x, int y, int w, int h, const u8 *bits, u32 pitch,
                         u8 fg, int bg, int cx, int cy, int cw, int ch);
int gfx_cmd_get(int x, int y, int w, int h, u8 *dst, u32 pitch);
int gfx_flush(void);
void gfx_cmd_drop(void);
```

- FILL の rop は COPY=0/XOR=1。COPY の座標は書き先→読み元。PUT の key=-1 は鍵なし、MONO の bg=-1 は透過、それ以外は INDEX8。MONO のビット順・clip は H3 の口と同じ。clip は L1 で適用し、必要なビット列を詰め直してから MONO 命令にする。MONO の fg は color、bg は key に入れる。画面内の寸法で PUT は最大640B/行、MONO は最大80B/行とする。
- PUT/MONO は enqueue 中に 4KiB の区画へコピーし、呼出側のポインタを保持しない。行の分割と自動 flush は L1 が所有し、順序を保つ。検査に失敗する値や GFX_Cmd の i16 に表せない値を暗黙に切り詰めない。失敗前に先頭の命令が送信された可能性があるため、呼出側で再送しない。
- GET は同期で、flush 成功後だけ KAPI の gfx_hw_get を呼び、dst を返却後に保持しない。drop は区画と命令を捨てるだけで送信しない。flush の失敗時は捨てて gfx_lost を立てる。A0 は空の flush が0、drop が何もしない、enqueue/get は NOSYS。
- L6 の `int gfx_copy_rect(int dx, int dy, int sx, int sy, int w, int h)` は `draw/gfx_copy.c`、宣言は `libos32gfx.h`。同じ画面内の COPY を SHADOW/DIRECT に振り分ける口で、0 成功・負値失敗。A0 は NOSYS。`gfx_flush`・`libos32gfx_take_regen` と併せて後続の C/Rust/WM が呼ぶ入口で、共有ライブラリや Rust への結線は各後続段で行う。既存の check/attach/detach の宣言と動作は維持する。
- G2 の `int geforce_fill_rop(int x, int y, int w, int h, u8 color, u8 rop)` は既存の fill/blit と同じ共有ヘッダ `sys/dev/video/geforce/accel.h`。G1 の `int gf_direct_ok(void)` と `extern const GfxDirectOps gf_direct_ops` は `sys/dev/video/geforce/geforce_module.h`。G1/G2 の実体をここに複製しない。`gf_direct.o` の build/geforce-module.mk への追加・登録・module text の検査は G3 の所有のまま。

## 追記 4 (2026-11-09、PM 決定)

- FILL は画面内に削ってから命令の範囲を検査する。COPY は書き先・読み元の両方を画面内に削り、片方の削りに合わせて他方もずらす。画面内に残らなければ命令を積まず成功とする。座標と寸法の計算で int をあふれさせない。
- `libos32gfx_check` は `gfx_lost` が立っていた回に `gfx_regen` を立てる。方式や世代が変わらなくても、捨てられた命令の描き直しが必要である。
- U1 の draw.rs は失敗時に窓 ID で INVALIDATE しない。失敗は `gfx_lost` に残り、次の check が `gfx_regen` を立てる。U2 の WAIT・POLL の戻りで check → take_regen → 自分の窓を全面 INVALIDATE の順に回復する。§7 の U1 の「失敗したら INVALIDATE」はこの意味に読み替える。

## 確定の後の追記 (2026-11-10、今の main cfb9cec3 との前提の照らし直し、PM 決定)
- **H2a は不要で閉じる**: H2 は命令の読みの検査に既存の `ring3_user_range_ok` (`sys/kern/exec/exec.c`) を使って着地した (`sys/hal/gfx/gfx_hw_submit.c`)。「要れば `ring3_user_range_readable`」の条件は満たされないので H2a は出さない。§3-2 の断片と §7 の H2a の行を書き換えた (writable は今 `sys/kern/exec/exec.c`)。
- **S1 と PPC**: `sys/platform/pc98/video/gfx_vram.c` は PC-98 の表示の装置のソース (PowerPC では組まない)。`_flush_dirty_queue()` の `_memcpy_w` は `arch_copy16` 経由。S1 は共通の `gfx/` に asm・pc98 のヘッダを足さない (足すと層の検査 `include_layers` と PowerPC の `common-compile` が止める)。damage.rs のパスは `userland/gshell/src/damage.rs`。
- **G4m・G5m の位置**: GeForce の PCI の位置は `recover_gf_dev()` (`sys/dev/video/geforce/diag/recover.h`) で決まる。新しい段は 0:13 の直値を書かない (`sys/dev/video/geforce/gf_accept.c` の型を真似ない)。

## レビュー案 (2026-11-28) — G4m の結線と S1・G5m の計測

診断の pixels・reference では、計時の外で scan と CLIENT の RLE を分割送信し、受信側が排出できる待ちを挟む。画素行の直後に `GXT-pixel-waits N` でその行の待ち回数を記録する。画素行と区間タグの形式は共通で、p50/p95 は本番入力の成功標本から求める。


### G4m — INDEX8 の不透明 MONO

G3 の `gf_direct_ops` (sys/dev/video/geforce/gf_direct.c) に mono を置く。backend_geforce.c は既にこの表を公開し、gfx_policy.c が DIRECT に入る時だけ mono を写す。gf_hook.c 内に実体を置けば、現走査面・ctx・温度 poll・deadline の所有者を増やさずに済む。新規ファイル案からの変更はこの一点。公開 ABI と v2 の emit は対象外。

1. submit は世代と元の strided RAM extent を検査する。submit は画面との交差が空なら hook を呼ばず成功を返す。hook は渡された可視矩形 (cx, cy, cw, ch) を使い、dx=cx−x、dy=cy−y とする。背景は key=0..255、前景は color の下位 8 bit。key=-1 は既存の gfx_hw_mono_cpu が透明画素を保存する。空の交差は成功、転送 0。
2. gf3_mono は符号なしの原矩形全体を surface_check してから clip する。負の原点を cast しない。各回の可視帯だけを r と clip の両方に渡す。元の左上からの差を dx,dy とし、dx が 8 の倍数なら bits + dy*pitch + dx/8 を借りる。ram.pitch は元 pitch、ram.bytes は (ch−1)*pitch + ceil(cw/8)。積と加算は検査済み元範囲内に収まることを確認する。
3. dx%8 が非ゼロの時は可視行を MSB 左で詰め直す。出力 bit j は元 bit dx+j、各行の末尾の使わない bit は 0。最後の有効 bit を越えて次バイトを読まない。固定長の作業域に収まる行数ずつ送り、r.y と元行を共に進める。同期呼出の復帰後に作業域を再利用する。作業域は 256 B 固定、DIRECT の幅は 640px 固定で、詰め直した ram.pitch=ceil(cw/8) は最大 80 B。帯高は残り行数と 256 / ram.pitch の小さい方（整数）、ram.bytes=帯高×ram.pitch。追加 stack は作業域込み 512 B 以下をコンパイラの stack-usage で確認し、16 KiB の kernel stack に対する呼出鎖も点検する。走査面全体分の一時領域は不要。
4. active・INDEX8・ctx を確認し、各帯の送出前に fill と同じ poll と期限取得を通す。poll の rc はそのまま、期限取得失敗と GF の非ゼロ rc（期限切れを含む）は fill と同じ OS32_ERR_IO。gf3_mono の fence 待ちまでを hook の寿命とする。途中の IO・期限切れは上へ返す。当該命令を done に含めず、既に書いた帯を CPU で再送しない。
5. 登録案 gfx_v1_mono_clip。公開 submit から CPU と GF の結果を同じ番兵面で比べる。幅 1,7,8,9,31,32,33、左欠け 0..7、上下・右欠け、pitch の余白、末尾ぴったり、複数帯、背景 0/255/透過を含む。画素差・範囲外変更とも 0。透明時 GPU 呼出 0、不透明・無欠け時は元 pitch の借用経路で 1。変異は左欠けを byte に切り捨てる、透明を HW に送る、帯 2 の失敗を成功にする。帯 2 の失敗では帯 1 が残り、後続帯の送出 0、done は直前の命令まで。Ra266 GF の DIRECT で公開 submit に不透明 MONO を渡し、GF 発行と背景を含む READBACK 一致を採る。別に通常の PageDown で gfx_draw_font の key=-1、GF MONO 呼出 0、露出帯と周囲の画素一致を採る。§4 D4 の約 1.3KB は、背景が確定した露出帯を不透明命令にするクライアント変更後の見積もり。今回の hook 単独の合否には用いない。

### S1 — SHADOW で転送が増えた場所を決める

以下は 11-28 の計測案。PC-98 PLANAR4 は [S1 の結論](GFX_S1_PLANAR_DESIGN.md#結論-2026-12-04) で閉じた。PEGC・Trident の D3 と G5m は [持越し台帳](../../tasks/DEFERRED_TESTS.md) の GFX-D3・GFX-G5M を参照。

転送の観測点は診断の像だけに組み込む。S1・G5m の実機計測には `make kernel-gfx-measure-diag` の `build/out/gfx-measure-diag/` 一式を os32-realhw-update の診断像の手順で渡す。

同じ画面寸法・配置・入力で P0a の move / scroll / menu / desktop / char / list を PEGC (NP21/W)、Trident (Ra266、gap 80ns)、GF (Ra266、SHADOW を確認) で採る。PEGC は PACKED8。NP21/W の PLANAR4 構成も別枠で同じ操作を採り、gfx_vram.c の候補判定に使う。各操作 warmup 10、本番 50。開始と終了は P0a §6、GOP1 の時間・present_bytes・commits・hw_ops の差と有効数を保存する。FAILED と焦点不足は原因を記録して採り直す。

S1 は kdebug の対の部品を常駐契約で登録し、カーネル側の backend present 入口で丸めた後の矩形、gfx_vram.c の plane 転送入口で実転送を採る。シングルタスクでは WM の矩形は present 入口とほぼ一致するため WM 側は採らず、不足があれば後で検討する。矩形の和集合・画素比較・統計はホストで求める。

診断版 gshell (`GF_ACCEPT_ID`・`GF_ACCEPT_MODE` を設定し、`CARGO_PROFILE_RELEASE_OPT_LEVEL=s make gshell GSHELL_FEATURES=gf_accel_accept` でリンク) で `gf2 trace on` の後に対象操作を再生する。GOP1 の本番入力ごとに開始・終了を通知し、描画中は kdebug の RAM に矩形を保存して採時後にシリアルへ出す。画素照合は同じ入力列の別走行で `gf2 trace pixels` を選ぶ。各 present の完了時（PLANAR4 は描画頁が表示頁になる直前）に走査画素と CLIENT 全面を採り、INDEX8 に展開した可逆 RLE で出す。画素採取の時間は性能値から外す。`gf2 trace off` で終了する。一操作のシリアルログは `python3 -B tools/gfx_measure.py decode trace.log --size 640 480 --format INDEX8` で JSON に戻る。PLANAR4 の場合は実際の高さと形式を指定する。入力境界・転送バイト・画素長の不一致や採取領域のあふれは欠測とする。比較用には decode に同じ `--machine` と `--initial`（保存済み初期画面・台本の識別子）を指定する。`compare` の JSON に採時走行 before/after、画素走行 before_pixels/after_pixels、同じ開始状態で `gf2 trace reference` を選び、各フレームで CLIENT 全面を転送した走行 reference を渡す。reference を省いた単独の転送検査は同じ flip の CLIENT 全面と照合する。

packed の dirty present は、完了した矩形だけをキューから外す。失敗した矩形とその後ろを次回に再送し、一括 commit は全体が完了した時に数える。別の画素走行で `gf2 trace retry` を指定すると、本番の最初の packed dirty present を一回だけ失敗させる。decode の結果を `tools/gfx_measure.py retry` に渡し、失敗が一回、次の転送がその領域を覆い、全画素が CLIENT と一致することを確かめる。

1. 一回の入力につき、各フレームの present 入口の矩形を clip し、その和集合の画素数 P を合計する。転送画素数 T は同じ画素へ二度書けば二度数える。PLANAR4 は plane ごとの実バイトとページを記録し、4 plane 一組の 1 byte 幅を 8px と換算する。前ページ差分・端数の丸めも含める。packed INDEX8 は実 payload 1B=1px。pitch の穴は実際に書いた時だけ加算する。P=0,T=0 と P=0,T>0 を分け、後者の bytes を不要転送・必須ページ復元に追跡する。
2. 基準ランの初期状態・入力列と各入力の P を P基準 として保存し、変更後の実描画 P は診断に併記する。機種・操作ごとに基準ランの ΣP基準 > 0 かつ ΣT/ΣP基準 > 1.5 の組を対象にする。増分が最初に出る段を選ぶ。WM の結合が原因なら damage.rs、packed present なら sys/hal/gfx/gfx_present.c、PLANAR4 の前ページとの差なら sys/platform/pc98/video/gfx_vram.c。頁交替に必要な差分も含めた完全描画との照合を優先する。
3. 受入案は対象の同じ 50 入力を再生し、変更後の ΣT/ΣP基準 ≤ 1.5、基準より実書込バイト減、全画素差 0、失敗 0。初期画面と 50 入力列を保存し、同じ初期状態から全画面を再描画した各 flip の期待画素と比較し、C14 混在も照合する。ΣP基準=0 の組には比を使わず、必須ページ復元を差し引いた余分な書込バイト 0 と各 flip の全画素一致で判定する。別の画素試験で present を一度失敗させ、次回の dirty 再送後に完全描画と一致することを確認する。6 操作のうち非対象の組も bytes と p50/p95 を併記する。必要なページ復元だけで 1.5 を超える組は、その下限の実測を PM に戻し、合格値を再決定する。

### G5m — PUT と GET の切替点

Ra266 GF の DIRECT・INDEX8・走査面と同じ VRAM・形式・pitch の画面外の面で CPU 行転送と同期 M2MF を交互に測る。P0b の prim 5/6 は試験面への IFC/M2MF upload であり、WC PUT と GET の比較値はここで採る。強制経路・採時・入口の分布採取は kdebug 有効時の診断部品に置く。受入用プローブで同じ検査済み矩形を両経路に渡し、CPU GET は使用中の読出写像属性を記録する。M2MF PUT は gf3_upload の force_m2mf=true で IFC を排除する。PUT は最後の WC drain/fence 復帰、GET は dst の最終行が読める時点まで計時する。staging への写し、行 pitch、poll と待ちを含める。ほかの診断を止めた間だけ、kdebug の道具が GF サービスの既存の共用試験面を借りる。M2MF または fence が一度でも失敗したら、その回を無効と記録する。道具の static な印で再起動まで PUT・GET 両方の G5m 計測を止め、再起動を求める一行を出す。未完了の DMA が後から書き込んでも表示画素を壊さないよう、試験面を走査面から分ける。

DIRECT の公開入口の分布は `gf2 trace on` で対象クライアントを動かし、`gf2 trace off` で出す。続いて他診断が停止した状態で `gf2 g5m` を実行する。試験面の使用範囲が既存 WC 窓に収まることを確認し、最初の同期 GET の成功後に初期化する。G5M1 の各行は方向・幅・高さ・RAM pitch・ずれ・経路・組番号・完了本数・µs・rc・画素差・guard 差・同期回数。GXT1 と G5M1 を合わせて decode し、`python3 -B tools/gfx_measure.py g5m trace.json` で方向別に集計する。

- 各方向で 160B、1/2/4/8/16/32/64KiB を掃引する。下表の二形状とも RAM pitch=w と w+7、RAM 先頭ずれ 0/1/3、試験面は現行 pitch を記録する。各矩形が試験面内に入ることを起動時に確認する。比較単位は clip 後の w*h。通常の lib の PUT は 4KiB に分かれるので、公開 submit/get と通常クライアントで実際に届くサイズの分布も記録する。
- P0b と同じ 100 本を 1 組、warmup 1 組、本番 50 組。組ごとに方向・寸法・pitch・転送方式・同期回数・µs・rc を記録する。転送後に別手段で payload とガードを照合し、差 0、失敗 0 を必須とする。
- PM に渡す候補 T_put と T_get は、採用する形状集合のうち当該サイズ以上の全組で M2MF の p50 と p95 がともに CPU 未満となる最小 payload。境界付近を細分し T−1/T/T+1 で選択と画素を確認する。同点・逆転・未測定範囲は CPU を既定とし、全点で勝てない方向は切替を導入しない。色鍵 PUT と短い転送は CPU。送出前に DMA 利用不可なら CPU、送出後の失敗は返す。公開入口で観測した (w,h,pitch,ずれ) のうち、その方向で実測した p50・p95 がともに勝った組だけを形状ガードの許可表にする。byte 境界だけで疎な点間を補間しない。採用後は境界前後と表外の同一 payload で経路・画素を記録する。最終票には PM の方向別採否、byte 境界、適用表と機種・SHA・測定表を添える。

| payload (B) | 多行 w×h | 少行 w×h |
|---:|---:|---:|
| 160 | 8×20 | 160×1 |
| 1024 | 16×64 | 512×2 |
| 2048 | 32×64 | 512×4 |
| 4095 / 4096 / 4097 (staging 1頁前後) | 63×65 / 64×64 / 17×241 | 455×9 / 512×8 / 241×17 |
| 8192 | 64×128 | 512×16 |
| 16384 | 64×256 | 512×32 |
| 32768 | 128×256 | 512×64 |
| 65536 | 256×256 | 512×128 |

境界 T±1 に試験面内の因数形状が無い場合は選択関数の byte 境界を host で検査し、実機では表内外それぞれの到達可能な直近形状で画素を採る。
