# 描き先の色の鍵 (GFX2_F_DSTKEY) の COPY をカードで動かす — 確定稿

> 状態: **実装済み**。NP21/W の hal-emu の 4 形式は §7 の場面 33 件が一致。実機は未確認 (持越し台帳の WIN-VRAM-RH)。HAL の口は [HAL_V2_DESIGN](HAL_V2_DESIGN.md)、記録の意味は [GFX3D_RECORDS](GFX3D_RECORDS.md)。

略: V = `sys/hal/gfx/v2`。S = 元、D = 先、W = VRAM の作業の面、K = 描き先の鍵、C = 切り抜いた後の矩形 (`ex->clip`)。

## 1. 決めた形
1. D が K の画素だけ S に替える処理を、中核の 3 つの写しで作る: **S→W、D→W (D が K の画素は飛ばす)、W→D**。要るのは「元の色の鍵つきの写し」だけなので、GeForce と Rage 128 の両方で動き、装置のコードは変えない。
2. **計画 (走査 1) は変えない。** 経路は今のまま CPU の道に決まり、帯や退避のメモリも今のとおり取る。実行の直前に 3 つの写しを試し、だめなら計画済みの CPU の道をそのまま走る。W が取れない時も束は止まらず、絵も同じ。
3. W は使う時に取り、束の中で使い回し、束の終わりに返す。常の費用は 0。
4. 照会 (`gfx2_check_actual`) は確保も発行もしない。形と装置の `check` の答えだけで HW と返す。
5. 先は VRAM の普通の面と、画面 (DRAW)。画面は裏の面に描き、C 全体を汚れにする (§4)。
6. 装置が DSTKEY を自分で受ける時 (hal-emu の普通の面、鍵 1 色) は、今のとおり装置の命令が先に選ばれ、ここへ来ない。

KAPI・ABI・HAL の口・SDK・GX の関数は変えない。範囲の鍵・STRETCH・FILL の DSTKEY、画面への SRCKEY だけの COPY は今のまま。

## 2. 3 つの写し
どれも `op = GFX2_OP_COPY`・`rop = GFX2_ROP_SRCCOPY`・幅と高さは C と同じ (`sw = dw = C.w`、`sh = dh = C.h`)。命令は 0 から組み、元の命令の旗 (DSTKEY・CLIP) を持ち込まない。`planemask` は全部の bit。

| 番 | 元 → 先 | `sx, sy` | `dx, dy` | `clip` | 旗と鍵 |
|---|---|---|---|---|---|
| 0 | S → W | `o->sx + C.x − o->dx`, `o->sy + C.y − o->dy` | 0, 0 | {0, 0, C.w, C.h} | 無し |
| 1 | D → W | C.x, C.y | 0, 0 | {0, 0, C.w, C.h} | SRCKEY、`skey = o->dkey` |
| 2 | W → D | 0, 0 | C.x, C.y | C | 元の命令に SRCKEY があれば SRCKEY と `o->skey`、無ければ無し |

- D≠K なら W は D の色なので、書いても同じ色。D=K なら W は S の色で、S が元の鍵の色なら 2 で飛ぶ。両方の鍵の論理積になる。
- S と D が同じ面で重なっても、0 で S を取り終えてから D に書くので正しい。
- D に書くのは最後の 1 回だけ。CPU は途中で待たない。fence は最後に 1 つ。

## 3. 変えるファイル
### 3.1 V/submit.c (中心。新しいファイルは作らない)
```c
static struct gfx2_surf *dkey_work;   /* 1 回の呼出しの中だけ */

/* fence 0 は聞くだけ。 */
static int dkey_copies(struct gfx2_adapter *a, const struct gfx2_exec *ex,
                       struct gfx2_surf *w, u32 fence)
{
    const GFX2_Op *o = ex->op;
    const struct gfx2_rect c = ex->clip;
    for (u32 i = 0; i < 3; ++i) {
        GFX2_Op op = {.op = GFX2_OP_COPY, .rop = GFX2_ROP_SRCCOPY,
                      .sw = c.w, .sh = c.h, .dw = c.w, .dh = c.h};
        struct gfx2_exec e = {.op = &op, .planemask = ex->planemask,
            .src = i == 0 ? ex->src : i == 1 ? ex->dst : w,
            .dst = i == 2 ? ex->dst : w,
            .clip = i == 2 ? c : (struct gfx2_rect){0, 0, c.w, c.h}};
        op.src = e.src->sid;
        op.dst = e.dst->sid;
        /* §2 の表の sx・sy・dx・dy・flags・skey をここで入れる */
        int rc = fence ? a->be->emit(a->ctx, &e, fence) : a->be->check(a->ctx, &e);
        if (rc) return fence && i ? OS32_ERR_IO : rc;
    }
    return 0;
}
```
発行の途中 (1・2 番) の失敗は IO にする。0 番は積み終わっているので、`gfx2_emit_hw` の「放棄」に入れない。

- **`int gfx2_dkey_check(a, const struct gfx2_exec *ex, struct gfx2_exec *hw)`** — 確保しない。できれば 0 と、面を替えた `*hw`。できなければ `OS32_ERR_NOSYS`。順に:
  1. `a->state` が OK、`ex->op->op` が COPY、DSTKEY あり、`dkey.v == dkey.x`、F_PAT なし、`ex->clip` の幅と高さが正。ほかは NOSYS。
  2. `*hw = *ex`。`src`・`dst` が `GFX2_ROLE_DRAW` なら、その head の `binding.backing` に替える。NULL なら NOSYS。
  3. `hw->dst` が VRAM で `GFX2_SF_ALIAS` でない、`src` と `dst` の `fmt` が同じ、`ex->planemask == gfx2_surface_mask(a, ex->dst)`。ほかは NOSYS。
  4. `struct gfx2_surf w = *hw->dst; w.sid = 0;` を W の代わりにして `dkey_copies(a, hw, &w, 0)`。0 以外は全部 NOSYS にする。D の写しを使うのは、GeForce の `check` が予約の番号まで照合するから。大きさは D の中に収まるので範囲の検査も通る。
- **`int gfx2_dkey_run(a, const struct gfx2_exec *ex)`** — 0 = 出した。`OS32_ERR_NOSYS` = 何もしていない (呼び手は CPU の道へ)。ほかは故障。
  1. `gfx2_dkey_check` が 0 でなければ NOSYS。
  2. `dkey_work` が無い・`fmt` が違う・幅か高さが C に足りない時は、`gfx2_dkey_end()` の後に `gfx2_surf_new(a, C.w, C.h, hw.dst->fmt, GFX2_POOL_VRAM, GFX2_USE_RENDER2D, LEDGER_OWNER_KERNEL, &dkey_work)`。失敗は NOSYS。前の W を使う命令はもう発行済みなので、束の途中で返してよい (下の CLOSING)。
  3. `hw.work = dkey_work; hw.plan.dense = 1;` で `gfx2_emit_hw(a, &hw, true)`。0 以外はそのまま返す。
  4. `dkey_work->last_write = dkey_work->last_read = a->fence.issued`。
  5. `a->be->kick(a->ctx)`。0 以外なら `gfx2_fence_commit_fail(a, a->fence.issued, NULL, NULL, rc)` をして返す。ここで送るので、束の終わりの `k_hw` は変えない。
- **`void gfx2_dkey_end(void)`** — `dkey_work` を NULL にし、面があれば `gfx2_surf_destroy`。0 以外 (まだ描いている) なら `gfx2_surf_state_set(w, GFX2_ST_CLOSING)`。後は今の掃除 (`gfx2_closing_sweep`。束の終わり・fence の照会・確保が足りない時) が返す。
- **`gfx2_emit_hw`** — `a->be->emit(a->ctx, ex, f)` を `ex->work ? dkey_copies(a, ex, ex->work, f) : a->be->emit(a->ctx, ex, f)` にする。S・D の印と、画面の汚れ (`plan.dense` と `backing` の行) は今の行がそのまま付ける。
- **`run_one`** — `ex.clip` が空なら返る行の直後に足す:
```c
    if (ex.plan.route != ROUTE_HW) {
        rc = gfx2_dkey_run(a, &ex);
        if (rc != OS32_ERR_NOSYS) return rc;
    }
```
- **`gfx2_submit`** — 走査 2 の後の `gfx2_closing_sweep(a)` の直前に `gfx2_dkey_end()`。W は走査 2 でしか取らないので、`goto out` の側には要らない。

### 3.2 ほか
| ファイル | 直し |
|---|---|
| V/gfx2_sw.h | `struct gfx2_exec` に `struct gfx2_surf *work; /* DSTKEY を 3 つの写しにする時の作業の面。ほかは NULL */`。関数 3 つの宣言 |
| V/extended.c `gfx2_check_actual` | `if (!rc) *how = ex.how;` の後に、`!rc && ex.how == GFX2_HOW_SW` で `gfx2_dkey_check(adapter, &ex, &hw)` が 0 なら `*how = GFX2_HOW_HW`。今の行は変異の目印なので動かさない |
| V/extended_2d.c `gfx2_ext_2d` | COMPOSITE の HW の枝の後、`gfx2_work_reserve` の前に、code が MASKED_ROP で `route != ROUTE_HW` なら `rc = gfx2_dkey_run(a, &r.ex); gfx2_dkey_end();`、`rc != OS32_ERR_NOSYS` なら `rc ? OS32_ERR_IO : 0` を返す。GX から DSTKEY を出せる口は今 `gfx2_draw_extended` だけなので、ここにも要る |
| V/a0_weak.c | 仮の実体 3 つ (`check`・`run` は NOSYS、`end` は空) |

製品のコードは約 90 行。カーネルの増は 1 KB 前後の見込み (推測)。

## 4. 画面 (DRAW) が先の時
- 装置が実際に書いた画素は分からないので、C 全体を汚れにする。LINE・ROP4・透明の MONO と同じ扱い。
- 余分に付いた印が起こす事は、書いていない画素を裏から表へもう 1 度写す事だけ。その画素は、印が無ければ裏と表が同じ値なので絵は変わらない。全部の画素が鍵で飛んでも、次の present は C を写す (前は 0)。
- 例外は、アプリが同じ画面の DISPLAY の別名へ直に書いていて、裏と表が違う時。その画素は裏の値に戻る。DRAW の値が正という今の約束 (同色の上書きも「書いた画素」として通知する) と同じ向きなので、変えない。
- `gfx2_plan_draw_hw` と `dense_output` は変えない。SRCKEY だけの COPY は今のとおり帯で描く。

## 5. 形式ごとの可否
| D (S も同じ形式) | GeForce | Rage 128 | hal-emu |
|---|---|---|---|
| INDEX8 | CPU (3D で読めず描けない) | カード | カード |
| RGB565 | カード | カード | カード |
| XRGB8888 | カード (X は比べない) | カード (X も比べる) | カード (X も比べる) |
| ARGB8888 | CPU (α も比べる決まり) | カード | カード |
| XRGB1555・ARGB1555 | CPU | カード | CPU |

- 鍵が範囲、S と D の形式が違う、模様つき、一部の bit だけ、D が主記憶か DISPLAY・CLIENT の別名、裏が主記憶にある画面: CPU。S の置き場は装置の `check` に任せる (主記憶の S は GeForce・Rage 128 では CPU)。
- Trident・Cirrus・PEGC・標準・of_fb は、D の条件か `check` で外れて今のまま。
- **XRGB8888 の X**: GeForce は RGB だけを比べる。元の色の鍵で今もそうなっている。D に通した画素の X も装置が書く値になる。画面には出ない。約束として「XRGB8888 の X は色に数えない。鍵と画素の X は 0xff に揃える」(GX の色の変換が作る形) を文書に書く。実機で X が 0xff でなかったら、CPU の比べから X を外す直しを別に立てる。

## 6. 検査と文書
**検査は足さない。** `tests/support/fixtures/gfx2/gfx2_submit.c` は `surface.c` を組まないので、`gfx2_surf_new`・`gfx2_surf_destroy`・`gfx2_surf_state_set` の、呼ばれたら止まる仮の実体を足す (使う検査: gfx2_batch_snapshot・gfx2_submit_scan・gfx2_pattern・gfx2_unsupported・gfx2_how)。期待の値は変わらない見込み。gfx2_draw_backing の鍵つきは SRCKEY なので、帯のまま。
回す物: 上の 5 本と gfx2_packed_prefix・gfx2_draw_backing・gfx2_plan_actual・gfx2_masked_rop・gfx2_ext2d_entry・gfx2_pixel_ops・gfx2_packed_core・gfx2_submit_fault・gfx2_reserved_status・gfx2_gx_extended・gfx2_gf_route と、差分から引いた物。
submit.c・extended.c・extended_2d.c には変異の目印が多い。今の行は書き換えず行を足す。足す行に、目印と同じ文字列 (`if (kick_rc) {` など) を作らない。

| 文書 (`docs/decisions/` の下) | 直し |
|---|---|
| gui/HAL_V2_DESIGN.md §5-2 の鍵の項 (正) | 「DSTKEY は先に装置へ聞き、断られたら 3 つの写し、だめなら CPU。絵は同じ。装置を足す人は、VRAM どうしの COPY と 1 色の SRCKEY つき COPY を `check`・`emit` で受ければ DSTKEY が付く」と、X の約束 |
| 同 §11-6-1 の表と「色鍵・α を HW にしない理由」 | 色鍵の COPY は 3D の四角で受ける、に合わせる |
| gui/GFX_LIB2_D3_DESIGN.md §2.3 の 5 | 「DSTKEY の DRAW は全体を SW」を §4 の形に替える。2 に「DSTKEY の HW は見込みで、W が取れなければ CPU で描く」。§3 以下の段 E (Trident、持越し) の行は触らない |
| gui/GFX3D_DESIGN.md §5.1 の 2 | C 全体を汚れにする物に、DSTKEY つきの COPY を足す |
| gui/GFX3D_GEFORCE.md「受けない物」 | DSTKEY は中核が 3 つに開く、を一言 |
| gui/HAL_EMU_OFFLOAD_DESIGN.md「残る CPU の仕事」 | 画面が先の DSTKEY と両方の鍵は中核の 3 つの写し。ALPHA は CPU のまま |
| ppc/RAGE128_DRV_DESIGN.md §8.5 の表 | COPY・「ほか」の行の DSTKEY に同じ一言 |

## 7. 段と確かめ方
**段は 1 つ。** 両機種の `make all` と §6 の検査の後、受入に出す。

使い捨ての小さいプログラムを 1 本作り、両機種で同じ物を使う (リポジトリには入れない)。S と D を VRAM の普通の面に置き、形式ごとに `gfx2_submit` で描き、READBACK して、プログラムの中で計算した期待と比べる。
- 場面: 先の鍵だけ / 両方の鍵 / 左上が負の `dx, dy` と CLIP / S と D が同じ面で重なる / 1 束に小→大→小の 3 枚 / D に鍵の画素が 1 つも無い / 先が画面 (present して目でも見る)。`gfx2_draw_extended` からも 1 回。
- カードで描いた事: 命令 1 つの束で、返る fence の番号が前からちょうど 1 進む。`gfx2_check_actual` は HW。
- 範囲の鍵は CPU に落ちるので、同じ絵の対照に使う (上の端の値の画素を D に置かない)。

| 所 | 見る物 |
|---|---|
| NP21/W の hal-emu | 4 形式。普通の面の「両方の鍵」と「先が画面」が 3 つの写しを通る。「先の鍵だけ」の普通の面は装置の命令 |
| 実機 PC-98 の GeForce | RGB565 と XRGB8888。565 の抜けた画素が元の値のまま。XRGB8888 は下位 24 bit と X を分けて記録。INDEX8・ARGB8888 は CPU で同じ絵 |
| 実機 PowerMac の Rage 128 | INDEX8・RGB565・XRGB8888 で全部の bit が一致 |

hal-emu で通っても、GeForce の 3D の比べと 565 の往復、Rage 128 の比べの回路は確かめた事にならない。実機の分は持越しの台帳に行を立てる。
