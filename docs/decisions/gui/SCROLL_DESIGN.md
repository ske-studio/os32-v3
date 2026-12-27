# 画面の縦スクロール (表示の開始位置) の口 (U164)

> 状態: **確定** (2026-12-27)。SC8 は名前を残して中身を入れ替えた (ユーザー 2026-12-28「スイッチしてから消せませんか？ ようは名前は維持するということです。」)。SC0〜SC8 のコードは入った。エミュレータでは動いた (PC-98 の標準と Cirrus は装置、PEGC と of_fb は写し)。実機では動かしていない。行数は見込み。
書いた時の木は KAPI v121、ABI の世代 8。決定の元: U152・U155・U156・U161・U163・U164、POLICY_DEV §10。
略号: V/ = sys/hal/gfx/v2、GF/ = sys/dev/video/geforce、R/ = sys/dev/video/rage128、TRI/ = sys/dev/video/trident、CIR/ = sys/dev/video/cirrus、OF/ = sys/dev/video/of_fb、P98/ = sys/platform/pc98、U/ = userland/lib/gfx/v2。OS32 のソースはファイルと関数の名で指す。

## 1. 結論
1. アプリの口は 1 本: **`int gfx2_draw_scroll(GX *g, int top);`** (libos32gfx2)。画面の面の `top` 行目を一番上に出し、下の端を越えた分は 0 行目から続く (循環)。横は無い。
2. **KAPI は足さない** (v121・世代 8 のまま)。今ある `gfx2_flip` の `flags` に「行」の欄を 1 つ足す。ライブラリはこれを 1 回呼ぶだけで、状態を持たない。
3. 開始位置を動かすのは後端の 1 関数 **`native_ops.origin(ctx, row)`**。中核は結び (`struct gfx2_binding`) に今の行を持ち、`origin` が無いか VRAM が足りない時だけ、行をずらして写す。
4. 開始番地で折り返せないカードは、後端が **鏡** (同じ絵を上下に 2 回置いた、高さ 2 倍の走査の面) を持つ。アプリにもライブラリにも見えない。
5. 装置の道: PC-98 標準・GeForce・Rage 128 (SC5 から)・Cirrus・Trident。写し: of_fb (今の `of_fb_scroll` の道)・PEGC・鏡が入らない mode。
6. 段は SC0〜SC8、実機で決める XSC1。検査は足さない。

## 2. 公開の口 (段 SC0 が宣言、SC3 が中身)
```c
/* sdk/include/os32/os32_gfx2_draw.h */
#define GFX2_DRAW_SCROLL_OFF (-1)
int gfx2_draw_scroll(GX *g, int top);
/* sdk/include/os32/os32_gfx2.h (gfx2_flip の flags、bit 8〜31)。y は OFF (-1) か 0 以上 */
#define GFX2_FLIP_ROW(y) ((unsigned long)((y) + 2) << 8)
```
Rust は sdk/rust/os32api/src/gfx2.rs に `pub fn gfx2_draw_scroll(g: *mut GX, top: i32) -> i32;` の 1 行。
欄の 0 は「行の指定なし」= 今の flip。OFF は 1、行 0 は 2 なので、3 つを区別できる。

| 項目 | 決まり |
|---|---|
| 意味 | 画面の r 行目に、画面の面の `(top + r) mod 高さ` 行目が出る。面の座標は動かない |
| 単位 | 面の 1 行。PC-98 の 200 行 mode では走査線 2 本、PowerMac の拡大 mode では拡大した後の 2・3 本 |
| 範囲 | `0 ≤ top < 高さ` か OFF。ほかは INVAL |
| 戻り値 | `GFX2_HOW_HW` (装置)、`GFX2_HOW_SW` (写し)、OFF は 0、負は失敗。絵はどれでも同じ |
| 行 0 と OFF | 行 0 はスクロール中のまま (鏡を持ち続ける)。OFF は普通の表示へ戻し、鏡を返す。閉じる時は OFF を呼ばなくてよい |
| 使える人 | 全画面の持ち主だけ。窓のアプリと借り手は BUSY |
| カーソル・動画 | スクロール中は、動画と SW のカーソルを出せない (BUSY)。出ている間はスクロールを始められない (BUSY)。HW のカーソルは出したまま使え、画面の同じ所に留まる |
| 描いてまだ present していない絵 | スクロールで見えるかは決めない (後端で違う)。見せたい物は present する |
| 速さ | 帰線を待つ後端と待たない後端がある (§6)。流す速さは呼び手が時計で決める |
| 失敗の後 | 前の行・前の絵のまま。装置が壊れた時は今の描画と同じ |

使い方の形: `top = (top + 1) % h`、現れる 1 行は面の `(top + h - 1) % h` 行目。「描く → その行を present → scroll」でも「scroll → 描く → present」でもよい。どちらでも、片方の端に 1 枚だけ合わない絵が出る (前者は上の端に次の絵、後者は下の端に前の絵)。面の端をまたぐ絵は呼び手が 2 つに分けて描く。

採らなかった形: 大きい面の窓を見せる口 (PC-98 標準の VRAM に入らない)、新しい KAPI・`ext` の記録 (flip と同じレジスタを 2 つの道で書く)、横のずらし (刻みが装置で違い、行の端に次の行が出る)、アプリの面の中の行を選ぶ形 (使い手が無い)。

## 3. 中核 (段 SC1・SC2)
### 3.1 足す欄と関数
```c
/* V/draw_bind.h: struct native_ops の末尾 */
    int (*origin)(void *ctx, int row);   /* row >= 0: その行を一番上に。-1: 普通の表示へ。
                                            正 = GFX2_HOW_HW / GFX2_HOW_SW、負 = 失敗 (表示は前のまま) */
/* V/draw_bind.h: struct gfx2_binding の末尾 */
    int top;            /* 今の行。3 欄とも、結びの作り直しで 0 になる */
    u8 top_how;         /* 0 = 普通の表示、ほかは GFX2_HOW_* */
    u8 top_copy;        /* 1 = 中核が行をずらして写す (§3.4) */
/* V/gfx2_int.h */
int  gfx_hardware_scroll(struct gfx2_binding *b, int top);
void gfx2_scroll_end(struct gfx2_binding *b);
```

### 3.2 `gfx2_flip` (V/display.c) の頭
`context()` の直後、**`scan_sid` の検査より前**に分ける。画面の面 (DRAW の別名) は SCANOUT の用途が外してあり、PC-98 標準などは `scan_sid` が 0 のままなので、今の検査は通れない。
```c
    struct gfx2_binding *b = &a->head[head].binding;
    if (flags >> 8 && b->alias && sid == b->alias->sid) {
        gfx2_flip_poll(a);
        if (a->head[head].pend_sid) return OS32_ERR_BUSY;
        if (flags & 0xffu & ~GFX2_FLIP_VBLANK) return OS32_ERR_INVAL;
        if (!gfx2_surf_get(sid, c.owner, &rc)) return rc;       /* 持ち主・世代 */
        rc = flip_layers(b);
        return rc ? rc : gfx_hardware_scroll(b, (int)(flags >> 8) - 2);
    }
```
- `flip_layers(b)` は、今の `gfx2_flip` にある 2 つの検査 (全画面の持ち主でなければ BUSY、動画か SW のカーソルが見えていれば BUSY) を static に括り出した物。今の道も同じ物を呼ぶ。
- 画面の面でない sid に行の欄があれば、今の `flags & ~GFX2_FLIP_VBLANK` の検査がそのまま INVAL を返す。行の欄が 0 の、画面の面への flip も今までどおり INVAL。
- スクロール中 (`top_how` が 0 でない) は、ほかの面への普通の flip を BUSY で断る (先に OFF)。
- `be->flip`・走査の参照・`pend_sid`・`scan_sid` は動かさない。`GFX2_FLIP_VBLANK` は有っても無くても同じ (帰線は後端が決める)。`deadline_ms` は使わない (後端の今の期限を使う)。

### 3.3 `gfx_hardware_scroll` の順
1. `top` が -1 未満か高さ以上なら INVAL。
2. **OFF**: `top_how` が 0 なら 0。`top_copy` が 0 なら `ops->origin(ctx, -1)`、負ならそのまま返す (状態も表示も前のまま)。3 欄を 0 にし、写しの道だった時だけ `gfx2_dirty_mark` で全体を印して `gfx2_commit_bound` し、その結果を返す。ほかは 0。鏡の間に元の走査の面を更新しない後端は、`origin(-1)` の中で、元の面を最新にしてから見せる (古い絵が一瞬出ない。共通の側は後端を区別しない)。
3. `top_how` が 0 でなく `top` が同じなら、何もせず `top_how` を返す。
4. `gfx2_draw_wait(b)` (前の描画を待つ)。負なら返す。
5. `top_copy` が 0 なら `rc = ops->origin ? ops->origin(ctx, top) : OS32_ERR_NOSYS`。正なら `top`・`top_how = rc` を書いて返す。負で、既にスクロール中か、NOSYS・NOSPC 以外なら、そのまま返す。
6. 写しの道。`ops->rows`・`ops->front_row` が無いか PLANAR4 なら NOSYS。`top`・`top_how = GFX2_HOW_SW`・`top_copy = 1` を書き、全体を印して commit。失敗ならそのまま返す (写しが失敗するのは装置の故障だけなので、戻す手当ては置かない)。
- **初回が行 0 でも 4〜6 を通る** (行 0 を特別扱いすると、道が決まらないまま次の行で詰まる)。道は 1 度決めたら OFF まで替えない。

### 3.4 写しの道 = `layer_present` (V/layer_present.c、段 SC2)
別の関数にしない (`h->done` を外すと、済んだ行の dirty が消えない)。ループの中の最初の枝に足す。
```c
        if (h->bind->top_copy) {
            u32 pitch = r->w * h->cpp;
            int rows = h->row_bytes / pitch, H = h->bind->screen.draw.h;
            band.h = r->y + r->h - y < rows ? r->y + r->h - y : rows;
            rc = ops->rows(h->bind_ctx, 0, &band, h->row, pitch);
            for (int i = 0; !rc && i < band.h; ++i) {
                rc = ops->front_row(h->bind_ctx, r->x, (y + i + H - h->bind->top) % H,
                                    r->w, h->row + i * pitch);
                if (rc) h->done += i;
            }
        } else if (今の条件) ...
```
まとめて読むのは、裏が VRAM の後端で 1 行ごとに読み戻しを待たないため。層は §3.5 で断るので重ねない。of_fb は `origin` を持ち、`top_copy` が 0 のままなので、ここは通らない (二重にずれない)。

### 3.5 層 (V/layer_head.c の `transition`)
`prepare` のループが終わって最終の `how` が決まった後、frame の検査の隣 (古い層を止める前・塗り直す前) に置く。
```c
    if (h->bind->top_how && (c[0].visible ||
                             (c[1].visible && c[1].how == GFX2_HOW_SW))) {
        rc = OS32_ERR_BUSY; goto reject;
    }
```
入口で見ると、`prepare` が NOSPC で SW に落ちた物を通してしまう。条件は「行が 0 でない」でなく「スクロール中」(鏡には層を重ねない)。

### 3.6 戻す所
`gfx2_scroll_end(b)`: `top_how` が 0 なら何もしない。`top_copy` が 0 で、`gfx2_adapters[b->alias->adapter].state` が `GFX2_AD_OK` なら `ops->origin(ctx, -1)` を呼び、結果は見ない。`top_copy` なら全体を印す (同じ mode の早い戻りで結びが残る時、次の present が全部を描く)。3 欄を 0 にする。

| いつ | どこで | 足す行 |
|---|---|---|
| 閉じる・GUI へ戻る・文字の画面へ・CTRL+STOP・例外・親の復帰・後端の替え | `gfx2_binding_invalidate` (V/draw_bind.c) の alias の検査の直後。どの道も結びを捨てる時にここを通り、`be->stop` より前 | 1 |
| 子への引き継ぎ | `rebind_child` (sys/hal/gfx/gfx_core.c) の `child_defaults` の前に全 head の巻きを終える。鏡から親の絵を戻してから子の画面を黒にする | 2 |
| mode の替え | `gfx2_mode_set` (V/modeset.c)。sid の検査の後、**PLANAR4 の枝の直前**。この関数は先に mode を替えて後で古い結びを捨てるので、invalidate だけでは順が逆になる。「同じ mode なら 0」の早い戻りでも戻る (mode_set は普通の表示にする、と決める) | 1 |
| PC-98 の専有 | `pc98_display` (sys/hal/gfx/pc98_display.c)。`valid()` の後・`ops->run` の前で `op == PC98_BEGIN` の時。断った BEGIN では動かない。`vram_scroll_y` もここで 0 に揃う | 1 |
| ライブラリの mode の替え | `gfx2_draw_mode` (U/context.c)。`gx_quiesce` の後・`surface_create` の前に `(void)gfx2_draw_scroll(g, GFX2_DRAW_SCROLL_OFF);`。鏡が VRAM を持ったままだと、新しい走査の面が NOSPC になり得る | 1 |

mode の替えがこの後で断られた時は、mode と絵は前のまま、行だけが普通の表示に戻る。呼び手はもう 1 度 scroll を呼べばよい。

## 4. ライブラリ (U/draw_display.c、段 SC3)
```c
int gfx2_draw_scroll(GX *g, int top)
{
    if (gx_exclusive(g)) return OS32_ERR_BUSY;
    int rc = gx_live(g);
    if (rc) return rc;
    if (g->kind != GX_OWNER || g->wm) return OS32_ERR_BUSY;
    if (top < GFX2_DRAW_SCROLL_OFF || top >= (int)g->screen->desc.h) return OS32_ERR_INVAL;
    rc = gx_sync(g);
    return rc ? rc : g->api->gfx2_flip(g->a, g->head.head, g->screen->desc.sid,
                                       GFX2_FLIP_VBLANK | GFX2_FLIP_ROW(top), 1000);
}
```
`GX` に欄は足さない。`gfx2_draw_present`・`gfx2_draw_close` は変えない。

## 5. 鏡 (GeForce・Rage 128・Cirrus・Trident)
- 高さ h の絵を y と y + h に置く。`row` が 0〜h-1 のどこでも、`先頭 + row × pitch` から h 行がそのまま循環した絵になる。レジスタは開始番地だけで、行比較は使わない。
- 初めの `origin(row >= 0)`: 面を取る → 裏の絵を上下に写す → 開始番地を書く。途中で失敗したら面を返して負を返す (表示は前のまま)。面が取れない時は NOSPC で、中核が写しへ回す。
- 鏡がある間、後端の `present` と `front_row` は y と y + h の 2 か所へ書く。書く先は**鏡の先頭から**数える (今の開始番地から数えると、行の分だけ二重にずれる)。
- `origin(-1)`: 元の開始番地へ戻してから面を返す。
- 後端が VRAM の面を取る口を V/draw_bind.c に 2 本置く (GeForce と Rage の両方が使う)。
```c
int  gfx2_mirror_new(u32 w, u32 h, u32 fmt, struct gfx2_surf **out);   /* 高さ 2h の面 */
void gfx2_mirror_drop(struct gfx2_surf *s);                            /* NULL 可 */
```
`new` は `gfx2_active()` に `gfx2_surf_new(a, w, 2 * h, fmt, GFX2_POOL_VRAM, GFX2_USE_SCANOUT | GFX2_USE_RENDER2D, LEDGER_OWNER_KERNEL, out)`。INVAL (面の上限を越える) と FULL は NOSPC に替える。`drop` は今の `release_backing` (destroy、だめなら quarantine) の static を外して名を替えた物で、裏の面の返却も同じ物を使う。

## 6. 後端ごと
| 後端 | 道 | 開始番地の書き方 | 帰線 | 段 |
|---|---|---|---|---|
| PC-98 標準 (400・200 行) | 装置 (GDC の 2 分割で循環) | `pc98_select_origin` | 待ってから書く (今のまま) | SC1 |
| of_fb (拡大 mode を含む) | 写し (`saved` を写し直す) | 今の `of_fb_scroll` | 無い | SC1 |
| GeForce 6200 | 鏡 | `gf4_flip` | 1 回待つ | SC4 |
| Rage 128 Pro | 鏡。SC5 までは写し | CRTC_OFFSET (0x0224) に byte の位置 (`r128_front_show`) | R5 (`r128_flip_arm`) まで合わせない | SC5 (R4a-2 の直後の別の差分) |
| Cirrus (640x480x8 だけ) | 鏡 | CR0C・0D・1B・1D、4 byte 単位 | 待たない | SC6 |
| Trident 9682 | 鏡 (8・16 bpp) | CR0C・0D・1E・27、4 byte 単位 | 1 回待つ | SC7 |
| PEGC | 写し | — | 待たない | SC2 (XSC1 で見直す) |

**PC-98 標準** (P98/video/planar_present.c): `int pc98_native_origin(void *ctx, int row)` は `pc98_select_origin(row < 0 ? 0 : row, ctx の height, gfx_display_page)` を呼び `GFX2_HOW_HW`。present は変えない (`vram_scroll_y` を保って頁を替える今の道が、行を保つ)。

**of_fb** (OF/of_fb_draw.c): `static int origin(void *ctx, int row)` は `of_fb_scroll(row < 0 ? 0 : row)` を呼び `GFX2_HOW_SW`。`of_fb_present`・`of_fb_row`・`of_fb_copy` は、既に全部が原点の分だけずらす `transfer` を通る。出るのは提示した絵だけ。Rage 128 が選ばれた時は `of_fb` ではなく R/ の後端なので、これは通らない。

**GeForce** (GF/):
- gf_draw_transfer.c に head ごとの `struct gf_mirror { struct gfx2_surf *surf; struct gf3_surface home; } gf_mirror[GF4_HEADS];`。`front_rows` と `present_bands` を「書く先の面 `front` と、先の y に足す `dy`」を引数で受ける形にし、`gf_draw_present`・`gf_draw_front` (宣言は変えない) が、鏡があれば高さ 2h の鏡の面へ `dy` = 0 と h の 2 回、無ければ今の `state->head[head].front` へ 1 回呼ぶ。`dy` は先の四角と `gf3_copy` の先の y だけに足し、源には足さない。下半分を別の面にしないのは、2D の面の先頭が 256 byte の倍数でなければならず、`h × pitch` がそれに合わない mode があるため。
- gf_draw_bind.c に `static int origin(void *ctx, int row)`: `hold[head].pending` があれば先に `gf4_flip_complete`。初回は `home` に今の `front` を控え、`gfx2_mirror_new`、`gf_draw_present` で全面を写す。`ops->flip(c, head, &front, true, dl)` へ、鏡の `gpu_off + row × pitch`・高さ h の面を渡す。`-1` は、`gf_draw_present` の道で全面を `home` へ写してから `home` を渡し、成功したら `gfx2_mirror_drop`。`dl` は `gf_v2_deadline(..., GF3_TIMEOUT_US, ...)`。中核と後端の `scan_sid`・`pend_sid` は触らない。
- flip が AGAIN (書いた後の確かめの時間切れ) なら `gf4_flip_complete` を 1 回だけ打ち直し、だめなら IO。
- `gf_draw_release` は、鏡が残っていれば `gfx2_mirror_drop`。
- display/flip.c の `gf4_flip`: 読み戻しが合った後、新旧の `reservation_id` と `generation` が同じなら、`gf4_flip_complete` で次の帰線を待たずにその場で確定する (`commit`)。待つのは古い面を返してよい時を知るためで、同じ面の行替えには要らない。これが無いと 2 フレームに 1 行 (約 30 回/秒) になる。
- 部品の輸入の表 tools/prototypes/geforce_imports.def に `gfx2_mirror_new`・`gfx2_mirror_drop`。

**Rage 128** (R/、R4a-2 の直後の別の差分): 全部 `r128_draw.c`。前面の面 `front` と `r128_front_show`・「前面へ書く口」は [RAGE128_DRV_DESIGN](../ppc/RAGE128_DRV_DESIGN.md) §8.5「画面の裏と走査の面」が作る。足すのは static の `struct gfx2_surf *mirror`・`struct gfx2_surf home`・`int mirror_row` と、`static int origin(void *ctx, int row)`。
1. 初回 (`mirror` が NULL で `row >= 0`): `gfx2_mirror_new(front.w, front.h, front.fmt, &mirror)`。0 でなければその番号を返す (NOSPC は中核が写しへ回す)。`home = front` → `front` = 鏡の面 (高さ 2h) → `present` と同じ道で裏の全面を y = 0 と y = h へ書く。失敗したら `front = home`、鏡を返して、その番号 (0224 はまだ替えていないので、出ている絵は前のまま)。
2. `mirror_row = row` → `r128_front_show(1)` → `GFX2_HOW_HW`。`r128_front_show` が 0224 に書く位置と `pm_scan_view` の VA は、鏡の間だけ `front.gpu_off + mirror_row × front.pitch` から出す (窓に入るかは h 行分で見る)。`pm_scan_view` の高さは h。1 行の byte 数は 32 の倍数なので下位 3 bit は 0。
3. 鏡の間、前面へ書く口 (`present` の COPY・`front_row`・v1 の写し) は、先の y に 0 と h を足して 2 回書く。源の y には足さない。
4. `origin(-1)`: `front = home` → `mirror_row = 0` → `present` と同じ道で全面を元の面へ書く → `r128_front_show(0)` → `gfx2_mirror_drop(mirror)` → `mirror = NULL` → `GFX2_HOW_HW`。
5. `r128_release` は、鏡が残っていれば返して `mirror = NULL`・`mirror_row = 0` にするだけで、カードには書かない (その時はもう次の画面が出ている)。`flip` と `r128_scan` が `front` を入れ替える時も `mirror_row = 0` にする。
- 落ちた時の文字 (`fault_line`) に足す物は無い。`r128_2d_caps` の `max_h` は R4a-1 が高さの 2 倍にしてある。輸入の表は rage128_imports.def に `gfx2_mirror_new`・`gfx2_mirror_drop`。
- 鏡は画面 2 枚分の続いた空きが heap に要る。走査・裏と合わせて 4 枚分で、入らない行は写しになる (絵は同じ)。32 MB は 1600x1200x32 (30,720,000 byte) まで、16 MB は 1024x768x32 (12,582,912 byte) までが上限で、断片があればもっと小さい行でも写しになる。

**Cirrus** (CIR/): 表示面 (0) と CLIENT (0x4B000) は隣り合い、合わせてちょうど高さ 2 倍なので、確保は要らない。画面の面がある間、v1 の present は断られ、CLIENT の使い手はツリーの中に無い (§12)。
- wab_cirrus.c: `wab_cirrus_setup_8bpp` の中の開始番地の 4 つの書き込み (CR_START_HI・LO、CR_EXT_DISP、CR_OVERLAY) を `void wab_cirrus_start(WabGlue *g, u32 pitch, u32 start)` に括り出し、setup もそれを呼ぶ。
- cirrus_draw.c: static の `mirror`。初回は表示面 → CLIENT を `wab_cirrus_copy` で 1 回。`present`・`front_row` は `mirror` の間 `CIRRUS_CLIENT_OFF` にも書く。`-1` は開始番地 0 だけ (CLIENT の使い手は無く、次の初回は全面を写し直す)。

**Trident** (TRI/):
- screen.c: `int tri_scan_start(struct trident_device *d, u32 start)`。`base = start >> 2` として CR0C = bit 8〜15、CR0D = bit 0〜7、CR1E の bit 5 = bit 16、CR27 の bit 0〜2 = bit 17〜19 (ほかの bit は保つ)。`trident_adjust_frame(d)` は `return tri_scan_start(d, 0);` にする (名も呼び手も同じ)。4 byte 単位は MIT の手本 `TRIDENTAdjustFrame` から: 9682 は `progClock` が真の側で、8 bpp は `(base & ~7) >> 2`、16 bpp は `>> 1`、32 bpp はそのまま。640 の行は 8 の倍数なので、丸めで欠けない。
- trident_draw.c: `struct tri_draw` に `struct tri_vram_block mirror_block; struct tri_surface mirror; struct GfxSyncCtx *mirror_sync;`。初回は `tri_vram_alloc(d, &block, TRI_VRAM_2D, pitch * 2 * h, pitch * 8)`、`mirror` は表示面の写しで `off`・`height = 2h`・`bytes` を替え、`tri_v_sync_bind`。`off / pitch + 2h` が描画の Y の上限 (`TRI_GE_MAX_Y` 2047) を越えたら返して NOSPC。
- `present` は、V がある時は `tri_copy` の先を `mirror` にして y と y + h の 2 回、無い時と `front_row` は `tri_clear_sync` の後に `gfxsync_write_rows(mirror_sync, ...)` を 2 回と `gfxsync_flush`。
- 帰線は video.c の `video_vblank` と同じ bit を 1 回分だけ待ってから書く。`-1` は、全面を元の表示面へ写し、`tri_scan_start(d, 0)` の後に `gfxsync_unbind`・`tri_vram_free`。`trident_draw_release` も残りを返す。
- VRAM は 2 MB まで: 8 bpp は表示 300 KB + 鏡 600 KB + V 300 KB で入る。16 bpp は鏡が入れば V が取れず、描画は CPU になる (V が先にあれば鏡が入らず、写しになる)。32 bpp は入らず写し。

**PEGC**: `origin` は NULL。640x480 の 2 枚は 512 KB に入らず、GDC の 2 分割が 256 色の走査に効くかの資料が無い。XSC1 で決める。

## 7. 段
| 段 | する事 | 触るファイル | 行 | 前 |
|---|---|---|---|---|
| SC0 | 宣言・定数・欄と §8 のスタブ | os32_gfx2.h、os32_gfx2_draw.h、gfx2.rs、U/draw_display.c、V/draw_bind.h、V/gfx2_int.h、V/display.c、V/draw_bind.c | +45 | — |
| SC1 | 中核 (§3.2・§3.3 の 1〜5・§3.5・§3.6) と PC-98 標準・of_fb の `origin` | V/display.c、V/draw_bind.c、V/layer_head.c、V/modeset.c、sys/hal/gfx/pc98_display.c、P98/video/planar_present.c・planar_mode.c・planar_native.h、OF/of_fb_draw.c | +115 | SC0 |
| SC2 | 写しの道 (§3.3 の 6・§3.4) | V/display.c、V/layer_present.c | +35 | SC1 |
| SC3 | ライブラリ・`gfxdiag scroll`・KAPI_SPEC と GFX3D_LIB の文 | U/draw_display.c、U/context.c、userland/system/gfxdiag.c、docs | +110 | SC1 |
| SC4 | GeForce | GF/gf_draw_transfer.c・gf_draw_transfer.h・gf_draw_bind.c・display/flip.c、geforce_imports.def、V/draw_bind.c (鏡の 2 本) | +95 | SC2 |
| SC5 | Rage 128。**R4a-2 の直後の別の差分** | R/r128_draw.c、rage128_imports.def | +70 | SC4 (鏡の 2 本)、R4a-2 |
| SC6 | Cirrus | CIR/wab_cirrus.c・wab_cirrus.h・cirrus_draw.c | +45 | SC1 |
| SC7 | Trident | TRI/screen.c・trident.h・trident_draw.c・trident_draw.h | +90 | SC2 |
| SC8 | `gfx_hardware_scroll` の中身を新しい縦スクロールに入れ替え、旧い中身を消す (§9) | sys/hal/gfx/gfx_scroll.c、gfx.h、両機種の platform_display_fallback.h、sys/platform/powermac/display.c、OF/ | −45 | SC1 |
| XSC1 | PEGC の実機の確かめ。2 分割が NP21/W と Ra266 の両方で同じに効いた時だけ `pegc_native_ops.origin` | P98/video/pegc_draw.c | +20 | SC3 |

SC0〜SC7 で約 +580 行、SC8 で −45。SC4・SC6・SC7 は互いに独立で並べられる。L6 の段と U/draw_display.c・U/context.c が重なるので、先に入った方に後が合わせる。

## 8. 作る関数の一覧 (U163、SC0 が全部置く)
| # | 宣言 | 置くファイル | 書く段 | 呼び手 | スタブの答え |
|---|---|---|---|---|---|
| 1 | `int gfx2_draw_scroll(GX *g, int top);` | U/draw_display.c | SC3 | `gfxdiag scroll`、アプリ | NOSYS |
| 2 | `int gfx_hardware_scroll(struct gfx2_binding *b, int top);` | V/display.c | SC1、写しは SC2 | `gfx2_flip` (SC1) | NOSYS |
| 3 | `void gfx2_scroll_end(struct gfx2_binding *b);` | V/draw_bind.c | SC1 | §3.6 の 3 か所 (SC1) | 何もしない |
| 4 | `int pc98_native_origin(void *ctx, int row);` | P98/video/planar_present.c | SC1 | `pc98_native_ops.origin` (SC1 が欄に入れる) | NOSYS |
| 5 | `int gfx2_mirror_new(u32 w, u32 h, u32 fmt, struct gfx2_surf **out);` | V/draw_bind.c | SC4 | GeForce (SC4)、Rage (SC5) | NOSPC |
| 6 | `int tri_scan_start(struct trident_device *d, u32 start);` | TRI/screen.c | SC7 | `trident_adjust_frame`・Trident の `origin` (SC7) | NOSYS (SC7 まで呼び手は無い) |

`gfx2_mirror_drop` は今の関数の改名、`wab_cirrus_start` は今の行の括り出しなので、スタブにせず段の中で足す。後端の `origin` は、段が来るまで欄を NULL にしておく。その間も SC2 が入れば、GeForce・Rage・Cirrus・Trident は写しで動く (絵は同じ)。
既存の関数に置く印: `gfx2_flip` に `/* STUB(SC1): 行の欄 */`、`transition` に `/* STUB(SC1): スクロール中の層は BUSY */`、`layer_present` に `/* STUB(SC2): 行をずらして写す */`、Rage の `front_row` に `/* STUB(SC5): 鏡 */`。

## 9. 旧い入口
| 物 | 扱い |
|---|---|
| `gfx_hardware_scroll` | 名前を残し、中身を §3.3 に入れ替える。旧い中身 (差分で動かす計算)、`DISPLAY_SCROLL_OK`、PowerMac の `display_scroll` は消す |
| `of_fb_scroll` | **中身は残す** (of_fb の `origin` が使う)。SC8 では `display_scroll` からの呼び手が無くなるだけ |
| `vram_scroll_y`・`gfx_scroll_init`・`gfx_scroll_reset_origin`、PC-98 の `display_scroll`・`pc98_select_origin`・`PC98_SCROLL`・`pc98_scroll` | 残す (起動の原点・present・専有が使う) |
| KAPI_SPEC の「PowerMac の `gfx_hardware_scroll`」の段落 | SC3 で `gfx2_draw_scroll` の説明を足し、SC8 で外す |

## 10. 検査 (足さない、U156。名は拾った見込み)
| 検査 | する事 | 段 |
|---|---|---|
| `gfx2_mode_set`・`gfx2_flip`・`gfx2_binding_invalidate` を組む fixture (gfx2_backend_reg・gfx2_backing・gfx2_register_twice・gfx2_submit・gfx2_packed_prefix など、`gfx2_binding_invalidate` か `gfx2_draw_wait` の止めを持つ物) | 足した関数の止めを、要る所にだけ 1 行 | SC1 |
| gfx2_gf_flip・gfx2_gf_transfer・GeForce の結びを組む fixture | 同じ予約での 2 回目の帰線待ちを数える場面があれば直す。鏡の 2 本の止めを 1 行ずつ | SC4 |
| gfx2_pc98_bind・gfx2_pc98_pixels の `gfx_hardware_scroll`、gfx2_of_pixels・gfx2_of_session の旧い入口、変異 `gfx2_pc98_legacy_scroll` | bind は `gfx_scroll_init`・`pc98_select_origin` に替え、ほかの場面と変異は外す。`of_fb_scroll` を直に呼ぶ所と、変異 `gfx2_child_of_transfer` の目印は残せる | SC8 |
| 変わらない見込みの物 | 画面の面を flip に渡すと INVAL (gfx2_packed_core・gfx2_trident_draw・gfx2_pegc_draw、行の欄が 0)。gfx2_cirrus_draw。`trident_adjust_frame` の止めと変異 `gfx2_repeat_trident_route` (名と引数を保つ)。変異 `gfx2_scroll_retrace_missing`・`gfx2_scroll_pram_skipped`・`pc98_legacy_sad`、gfx_scroll.c を載せたソースの一覧 (ファイルは残る) | — |

## 11. 受入 (両機種で同じ手順)
文字の画面のシェルから **`gfxdiag scroll [-t 秒]`**。使い方の文の並びに `scroll` を足す。
1. 16 行ごとに色が替わる横縞と、縞ごとの行の番号を描いて present する。
2. `top` を 0 から 1 行ずつ増やして 1 周する (間は時計で決める)。絵が上へ流れ、上から出た縞が下から入る。
3. 半分まで来た所で、現れた帯に白い線を 1 本描いてその帯だけ present し、続けて全面の present を 1 回はさむ。ずれず、線が折り返した所に出る。
4. OFF を呼び、縞が元の位置に戻る。終わると文字の画面が今までどおり戻る。
5. 出力は `gfxdiag scroll driver=<名> route=<device|copy> rows=<高さ>` と `gfxdiag scroll OK`。失敗は今の `gfxdiag scroll FAIL rc=<値>`。
6. 途中で CTRL+STOP で落とし、もう 1 度 `gfxdiag scroll` と GUI の起動。どちらもずれていない。GUI の端末から打った時は、今の全画面の診断と同じ終わり方。

期待する `route`: PC-98 標準・GeForce・Cirrus・Trident (8 bpp)・Rage 128 (SC5 の後) = device、of_fb・PEGC・SC5 の前の Rage = copy。

**機種で違う所**は速さと境目だけ。写しは行を替えるたびに 1 画面を写す。帰線に合わせない後端 (of_fb・PEGC・Cirrus・R5 までの Rage) は、動いている途中に境目が見える事がある。SW のカーソルしか無い後端では、カーソルを出したままスクロールできない。

## 12. 確かめた事・確かめていない事
**ソースと手本で確かめた事**: 画面の面は `scan_sid` と SCANOUT の検査を通れない。走査の面への描画は `layer_raw_busy` が BUSY にするので、鏡をライブラリに置く形は動かない。結びを捨てる道は全部 `gfx2_binding_invalidate` を通る。of_fb は確定済みの画素と原点を持ち、循環してずらす。GeForce は予約の内側の一部を走査の面として受け、面の上限は 4096 行。Cirrus の表示面と CLIENT は隣り合う。Trident の開始番地の bit と単位は MIT の手本にある。

**推測・確かめていない事**
- GeForce: 1 フレームに 1 行 (60 回/秒) 出るか。
- Trident: 高さ 2h の面で `tri_v_sync_bind`・`tri_copy` が通るか (V と同じ作りなので通る見込み)。空きが続いているか。開始番地が帰線の間に効くか。
- Cirrus: NP21/W が、開始番地の替えを次の画面から描くか。CLIENT に書く物が、画面の面の間に本当に無いか (ツリーの中に CLIENT の使い手は無いが、OSRI の表示が 256 色の後端で画面の面の間に断られるかは追っていない)。
- Rage: R4a-2 が入る前なので、`gfx2_mirror_new` と CRTC_OFFSET の形は R4a-2 の設計が正しい事が前提。裏が VRAM なら `present` は COPY 2 回、RAM なら書き込み 2 回になる。
- `gfx2_flip`・`gfx2_mode_set` を組む fixture の数、行数。

**実機で見る事**: (1) PC-98 標準 (NP21/W・Ra266) の 400 行と 200 行で、折り返しの境目と、全面の present をはさんでも行が保たれる事。(2) GeForce・Trident (Ra266) で、裂けない事、HW のカーソルが動かない事、OFF と終わりの後の絵。(3) Cirrus (NP21/W) の 1 周と、終わった後の GUI。(4) PowerMac の of_fb と拡大 mode (960x600・640x400) で、1 行が 2・3 本ぶん動く事。SC5 の日に Rage の 8・16・32 bit。(5) XSC1: GDC の SCROLL の開始位置と 2 分割が PEGC の 256 色に効くか、1 の単位が何 byte か。
