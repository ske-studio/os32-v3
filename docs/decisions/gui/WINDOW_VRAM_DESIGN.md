# 窓の面をカードに置く
> 状態: **実装済み (2026-12-29)**。NP21/W の hal-emu で確かめた。実機の GeForce と Rage 128 は未確認 (持越し台帳の WIN-VRAM-RH)。
> 決まりは [画面の面の置き場と合成](SURFACE_PLACEMENT.md) が正典。ここは直す所だけを書く。HAL の契約は [HAL v2](HAL_V2_DESIGN.md)、親子の交代は [GUI 親子の表示引き継ぎ](GUI_HANDOFF_DESIGN.md)。

## 1. 骨組み
1. 窓を作る時に、まずカードの面 (`GX_USAGE_REUSE`) を作ってつなぐ。**カーネルの `gfx2_bind_window` が「この窓を装置だけで描けて写せるか」を見て、だめなら NOSYS を返す。** 窓の側は主記憶の面で 1 回だけやり直す。
2. カードの窓から描く面への写しは装置の COPY。主記憶の窓は今の CPU の道のまま。
3. 全画面の子に画面を渡す直前に、カーネルが窓の面を主記憶の空の面に差し替える。番号・大きさ・1 行の長さは同じ。**中身は写さない。**
4. GUI に戻ったら、今ある作り直しの道 (`drop_bind` → `rebind` → 全面の描き直し) で全部の窓を作り直す。

KAPI・ドライバの口・WM の表・`gfx2_draw_create`・各ドライバは変えない。
```
今:      アプリ → 窓 (主記憶。CPU が描く) → CPU が行ごとに送る → 描く面 (カード) → 画面
新しい:  アプリ → 窓 (カード。装置が描く) → 装置の COPY         → 描く面 (カード) → 画面
```
カードの面に CPU で描く受け皿 (`plan_actual.c` の `gfx2_plan_route` の HW → SW → BAND) はもうあるので、描く側の共通のコードは足さない。

### この形で成り立つ理由
- **モードが窓のある間に変わるのは、全画面の子の時だけ。** GUI 自身のモードの設定は `screenmode.rs` の `enter_screen` だけで、窓が無い時に走る。だから、つないだ後に描く面が主記憶へ落ちる事は、子から戻った時にしか無い。
- **描き直しは今も必ず頼んでいる。** `window_bind.rs` の `after_restore` は、戻った時に全部の窓へ全面の Paint を出す。
- **アプリが止まる所は決まっている。** WM がアプリを止めるのは待ち (`OP_WAIT`) の中だけで、`client::wait` はその前に命令を送り終えている。`after_restore` は WM の top-level だけで走るので、その時アプリは全部待ちの中にいる。起きたアプリは次の `client::poll` の頭で `rebind` を通り、そこで受けた Paint を描いて commit する。待ちの後に poll をしないで commit すると STALE になるが、Paint は poll でしか来ないので、普通のアプリはこの順になる (入力の試験 `guiprob` だけが外れる。全画面の子とは組まない)。
- **全画面の間も裏の窓のアプリは時間切れで動く。** 面を消すだけだと、その描く命令が STALE になってアプリの周回が終わる。だから消さずに、同じ番号のまま主記憶へ差し替える。
- libos32gui は窓の面を lock しないので、アプリの番地に張られた窓の面は無い。

## 2. カーネル
### `sys/hal/gfx/v2/window_copy.c`
**`copy_exec`** (新、static) — 窓から描く面への COPY を組んで、装置に聞く。
```
int copy_exec(a, s, draw, GXRect src, GXRect dst, GFX2_Op *op, struct gfx2_exec *ex)
  d = draw->backing;  d が NULL なら NOSYS
  op = { COPY, rop = SRCCOPY, src = s->sid, dst = draw->alias->sid, 両方の矩形 }
  ex = { op, src = s, dst = d, sv・dv = それぞれの w・h・pitch・fmt・kva, clip = dst の矩形,
         planemask = gfx2_surface_mask(a, s), plan.dense = 1 }
  rc = gfx2_check_exec(a, ex, &ex->how);  rc があればそれ。HW なら 0、ほかは NOSYS
```
`op->dst` は**別名の番号**、`ex->dst` は**裏の面の実体**にする。`gfx2_emit_hw` はこの 2 つが違う時に、描く面へ変わった範囲を付ける。

**`card_window`** (新、static) — 窓をカードに置いてよいか。
```
  gfx_screen_owner() が APP_ID_SHELL でなければ NOSYS        (全画面の子の間は子に譲る)
  copy_exec を、窓と描く面の両方に入る大きさ (幅・高さの小さい方、原点 0,0) で聞く
  MONO を 1 回 gfx2_check_exec で聞く (地を塗る形。3 装置とも、地を残す形と判定が同じ)
     op = { MONO, dst = s->sid, dw = 窓の幅, dh = 1, pitch = (幅 + 7) / 8 }
     ex = { op, dst = s, dv, clip = 0,0,幅,1, cpu_pitch = op.pitch, planemask = 同上 }
  2 つとも rc 0 で how == GFX2_HOW_HW なら 0、違えば NOSYS (rc が NOSYS 以外の負ならそれ)
```
塗り・置き・読みは聞かない。描く面がカードにある事 (`draw->backing`) が、同じ形式でその 3 つを受ける証拠になる (`draw_bind.c` の `prepare_backing` が HW を確かめている)。

**`gfx2_bind_window`** — 断る条件を `s->pool != GFX2_POOL_SYSMEM` から `s->pool == GFX2_POOL_GART` に替える。形式の照合の後、表へ書く前に、`s->pool == GFX2_POOL_VRAM` なら `card_window` を呼び、0 以外はそのまま返す。成功の後に `KDEBUG_MEASURE` の時だけ `[gfx2] window=%x pool=%u` を 1 行出す (描く面の `DRAW pool=` と同じ形)。

**`gfx2_copy_bound_rect`** — 頭の `rect_fits` 2 つの後に枝を足す。残りの行は 1 文字も変えない。
```
  if (s->pool == GFX2_POOL_VRAM) {
      a = gfx2_adapter_get(s->adapter);
      rc = copy_exec(a, s, draw, src, dst, &op, &ex);
      if (rc == OS32_ERR_NOSYS) return OS32_ERR_STALE;      番地の無い面を CPU の道に入れない
      return rc ? rc : gfx2_emit_sync(a, &ex);
  }
```
変わった範囲の記録・送り出し・待ち・失敗の時の `gfx2_adapter_lost` は `gfx2_emit_sync` の中で済む。主記憶の窓は、装置が主記憶の面を写せる場合も今の CPU の道を使う。

**`gfx2_windows_to_ram(a)`** (新、公開、戻り値なし)
```
窓の表の 1 行ずつ:
  s = window_surface(sid, 世代)。無い / 別の装置 / VRAM でない なら次へ
  gfx2_surf_quiesce(s, 1 秒) が失敗なら次へ
  ram = *s;  gfx2_sysmem_alloc(&ram, s->owner) が失敗なら次へ (カードに残す)
  a->be->release(a->ctx, s) が失敗なら gfx2_sysmem_free(&ram)、次へ
  gfx2_heap_free(&a->heap, s->heap_off)
  s の pool = SYSMEM、kva・sys_pfn・sys_n = ram の値、gpu_off・heap_off・priv = 0
```
- `release` には必ず元の `s` を渡す (装置が面の番地で予約を引く)。`ram` は控えにだけ使う。
- sid・gen・owner・alloc_ag・pitch・bytes は変えない。1 行の長さは、どちらの置き場でも同じ `pitch_align` で決まる。
- `gfx2_sysmem_alloc` が 0 で埋めるので、差し替えた窓は黒い。

### ほか
| ファイル | 変更 |
|---|---|
| `sys/hal/gfx/gfx_core.c` `capture_parent` | 最後の `*out = image;` の直前で `gfx2_windows_to_ram(a)`。`gfx2_draw_wait` と `gfx2_layer_park` が通った後なので、控えに失敗した時は窓に触らない |
| `sys/hal/gfx/v2/session.h`・`gfx2_int.h` | `gfx2_windows_to_ram` の宣言 (`struct gfx2_adapter` の前方宣言も)。`struct gfx2_surf` の pool・gpu_off・heap_off・sys_* の註に「窓は `gfx2_windows_to_ram` で差し替わる」を足す |
| `sys/hal/gfx/v2/a0_weak.c` (試験だけが結ぶ。製品のビルドは外している) | `gfx2_emit_sync`・`gfx2_check_exec`・`gfx2_surface_mask` の弱い既定 (NOSYS・NOSYS・0)。`window_copy.c` は結ぶが `extended_2d.c` や `check_op.c` は結ばない試験の組が約 20 あるため |
| `tests/support/fixtures/gfx2/gfx2_session_switch.c` | `gfx2_windows_to_ram` の空の定義を **`weak` で** 1 行。`gfx2_session_switch` は `window_copy.c` も `a0_weak.c` も結ばない。同じファイルを取り込む `gfx2_packed_core`・`gfx2_draw_backing`・`gfx2_gf_display` は `window_copy.c` を結ぶので、weak でないと二重になる |

この場所で足りる: 初回の交代は、結び直し (`rebind_child`) も止めて始め直す道も必ず `capture_parent` を通る。控えが済んだ後の失敗も `Restored` の通知になり、GUI は §3 の作り直しに入る。

## 3. GUI
### `userland/rust/libos32gui/src/surface.rs`・`window.rs`
- `create` に `usage` の引数を足す。`create_surface` と `create_window_surface` は `GX_USAGE_CPU` を渡し、今と同じ。`alloc` の後半 (表に番号を取る所) を `add(surf, w, h, is_window)` に分ける。
- **`place(op, id, w, h)`** (新、`window.rs`): 面を作ってつなぐ所を 1 つにする。
```
usage を REUSE、CPU の順に:
    create(w, h, true, usage) → gfx2_draw_fill(surf, 全面, 番号 0) → client::flush() → bind(op, id, surf, w, h)
    どこで失敗しても、作った面だけを返す (前の面とつなぎには触っていない)
    REUSE で INVAL か NOSYS なら CPU でやり直す。ほかの失敗はそのまま返す。成功なら surf を返す
```
  - NOSPC の時の主記憶への切替は `gfx2_draw_create` がもうしている。INVAL は、装置の面の大きさの上限を超えた窓のため。0 で塗るのは、カードの面に前の中身が残っているため。**塗って送り終えてからつなぐ**ので、塗れない面が窓になる事も、WM が塗る前の中身を写す事も無い。
- `bind_new` は `place` の後に `add` で番号を取る。表が満杯なら面を返して FULL (その窓は `create_raw` が閉じる)。
- `exchange` は `create` と `bind` の代わりに `place`。使うのは大きさの変更だけになるので、`op` の引数を消す。
- `rebind` の終わり: つなぎが無い窓は、**手元の古い面を先に返して** (`destroy_surface`) から `bind_new`。世代が変わった時の道と同じ 1 本になる。古い面の中身はもう使わないので、返した分がそのまま新しい面の場所になる。窓の `SurfaceId` は変わる。
- `client.rs` の `poll`: `rebind` の **NOSPC だけは失敗にしない**。その窓は面が無いまま残り、アプリは続く。`commit(0)` は面が無い窓 (`surface` が NULL) を飛ばす。面の無い窓に Paint は来ない。もう一度試すのは次の `poll` (入力・時計・ほかの窓の用で起きた時)。`wake` は立て直さない。立てたままだと、足りない間ずっと待ちがすぐ戻って回り続ける。

### `userland/gshell/src/gx.rs`・`window_bind.rs`
- `Gx` に `card: bool` (初め false)。`refresh_info` で `desc` を読んだ後に `x.card |= desc.pool == GFX2_POOL_VRAM`。**一度立ったら下ろさない**。戻った時に描く面が主記憶へ落ちても、カードの窓を作り直させるため。
- `after_restore` の条件を `if card || b.a != a || b.ag != ag { drop_bind(st, i, true); }` にする。`composite_full` → `after_restore` の順は変えない。
- 描く面が主記憶の装置では `card` が立たず、今と同じ。Cirrus は描く面だけが装置のメモリなので `card` が立つ。窓の中身は残っていてすぐ出て、面の作り直しが 1 回増えるだけなので、分けない。

### `userland/rust/libos32gui/src/icon.rs`
`draw_icon16` は 1 画素ずつ最大 256 回の塗りを出している。1 行の中で**同じ色で mask が続く並びを 1 回の塗り**にまとめる。並びは窓のクリップで切ってから塗る。画素と透明の扱いは同じ。点線の枠 (`draw_rect`) は続きが無いので 1 画素ずつのまま。出るのは選んだ部品だけ。

## 4. 装置ごとの見込み
| 装置 | 窓 | 窓から描く面へ | 変わる事 |
|---|---|---|---|
| GeForce | カード | 装置 | バスを渡る画素が無くなる。CPU の番地は無い。抜き色の写し (`blit`、使うのは試験だけ) は BAND になり、前より遅くなり得る |
| Rage 128 | カード。16 MB で描く面が主記憶になる 1600×1200・1920×1200 の 32 bit では主記憶 | 装置 / CPU | 同上。常設の番地の外の面も同じ扱い |
| hal-emu | カード (主記憶の一部)。描く面が入らない大きさでは主記憶 | 装置 / CPU | CPU の写しが減る。写しは見えている断片ごとに装置の命令 1 つなので、細かく割れた小さい窓は前より遅くなり得る。装置の名前で分ける例外は置かない |
| Trident・Cirrus・PEGC・標準 16 色・OF の画面 | 主記憶 | CPU | 無し。貸すメモリを持たない。窓を作る時にカードの確保を 1 度断られる分だけ増える |

カードの残りは早い者勝ち。窓が多いと、窓の中の 3D や動画が面を取れず CPU の道になる事がある (今は窓が主記憶なので起きない)。

## 5. 失敗の道
| 場面 | 起きる事 |
|---|---|
| 窓を開く・大きさを変える時、カードが足りない | その窓だけ主記憶。主記憶も足りなければ今と同じく NOSPC で、大きさの変更は前の面のまま |
| 差し替えの主記憶が足りない | その窓はカードに残る。子の大きいモードが断られる事がある |
| 子のモードが入らない | 今と同じ。GUI の表示の面はカードに残るので、2 枚が入らない大きさは断る |
| 戻った時、描く面が主記憶に落ちた | `card` が立っているので全部の窓を作り直し、主記憶になる。新しい面がどこにも取れない窓は中身が空のまま残り、アプリは続く。次に起きた時にまた試す |

見た目で変わるのは 1 つ: カードを使う装置で全画面のアプリから戻ると、窓は描き直すまでの間だけ黒い (今は前の絵がすぐ出る)。 ユーザー決定 2026-12-29「windowsでもそうなので大丈夫」。

## 6. 段
| 段 | する事 | ファイル | 行数 (見積もり) |
|---|---|---|---|
| 1 | §2。窓はまだ主記憶なので、動きは変わらない | `window_copy.c`・`gfx_core.c`・`session.h`・`a0_weak.c`・`gfx2_int.h` と模型 1 本 | 足す 80 |
| 2 | §3 | `surface.rs`・`window.rs`・`client.rs`・`icon.rs`・`gx.rs`・`window_bind.rs` | 足す 52、直す 25 |
| 3 | §7 の検査の合わせと文書 | — | 検査 約 30 と文書 |

1 つの候補で main に入れる。KAPI の版と ABI の世代は変わらない。カーネルと GUI のライブラリは同じビルドで配る。

## 7. 触る今ある検査と文書
新しい検査は足さない。
- `gfx2_gui_client` (`gui_client.rs`): `gfx2_draw_create` の期待の usage を 0 から 1 に、つなぐ前の塗りと flush の記録を並びに足す。つなぎ直しの失敗と再試行の 2 か所は、古い面の解放が先に来る並びに直す。模型の失敗の番号は INVAL・NOSYS でないので、やり直しの分は増えない。
- `window_copy.c`・`window_bind.rs` の変異の目印 (`if (!rect_fits(src,`・`cpp = fmt.cpp;`・`y < src.h`・`pixels, s->pitch);`・`*slot = (struct window_binding){window`・`b.a != a || b.ag != ag`) は行をそのまま残す。
- `gfx2_wm_resume` と WM の模型は、面の置き場が 0 のままなので `card` が立たず、直さない。`gfx2_packed_core` ほか主記憶の窓の場面はそのまま。`gfx2_session_handoff`・`gfx2_session_switch`・`gfx2_draw_abi` を回して変わらない事を見る。ほかは差分から引く。

| 文書 | する事 |
|---|---|
| `docs/decisions/gui/SURFACE_PLACEMENT.md`・`WINDOW_VRAM_DESIGN.md` | この 2 本を置く。`INDEX.md` の正典の表と `docs/design/gfx/README.md` の索引に 1 行ずつ |
| `HAL_V2_DESIGN.md` §7 の頭 | 「どの面をカードに置くか、いつ手放すかは SURFACE_PLACEMENT が正典。ここは確保・解放・写像の手順」。§7-1 と §11-2 に、窓の面だけは pool が差し替わる事 |
| `GUI_HANDOFF_DESIGN.md` §2・§4 | 控えの最後に窓を主記憶へ差し替え、戻った後に作り直す事を 1 行ずつ |
| `GFX_LIB2_DESIGN.md` の「窓は S」、`GFX_LIB2_D8_DESIGN.md` の「窓の面は SYSMEM に限る」「GX_USAGE_CPU」「rows の 1 経路」の 4 か所 | 今の形に直す |
| `backend_geforce.md`・`RAGE128_DRV_DESIGN.md` §7・`hal_emu.md` | 1 行: 「SURFACE_PLACEMENT §3 の 4 つを受ける」と、その装置の癖 (番地が無い / 一部だけ / 全部ある) |
| `TRIDENT_FULL_DESIGN.md`・`backend_cirrus.md`・`backend_pegc.md`・`backend_pc98.md`・`RAGE128_DRV_DESIGN.md` §4 (OF の画面) | 1 行: 「面に貸すメモリは無い。窓は主記憶 (同 §3)」 |

## 8. 確かめ方
両機種の `make all` と §7 の検査の後、同じ手順を NP21/W の hal-emu、実機の GeForce、PowerMac の Rage 128 でする。256 色と 32 bit で 1 回ずつ。速さは、段 2 の前後で同じ操作を目で比べる。
1. 窓を 5 枚開き、重ね・移動・大きさの変更・文字の入力・スクロールをする。絵が崩れない。計測入りのカーネルなら `window=… pool=1` (カード) が出る。
2. `g3ddemo` と動画を窓で動かし、上に別の窓を重ねる。
3. 窓を開いたまま全画面のアプリを起動し、別の大きさのモードにして戻る。全部の窓が元の絵に戻り、ログがまた `pool=1` になる。時計など、裏で時間切れで動く窓を 1 つ混ぜる。モードを替えない全画面のアプリと、起動に失敗する全画面のアプリでもする。
4. hal-emu で描く面が主記憶になる大きさ (RAM 64 MB の構成の 1920×1200・32 bit) にして 1 と 3 をする。`pool=3` (主記憶) で動く。
5. hal-emu を外した NP21/W (PEGC か Cirrus) で 1 と 3 をし、前と同じ事を見る。

## 9. 入れない物
| 物 | 理由 |
|---|---|
| 窓の中身を写して主記憶へ移す | 戻った時に必ず全面を描き直すので要らない。読み戻し・帯・写像の扱いが丸ごと消える |
| カードが足りない時に、ほかの窓を追い出す | 中身を写す移動が要る。入らない窓だけを主記憶にすれば動く |
| アプリの絵 (`create_surface`) をカードに置く | 使うのは試験だけ。使うアプリが出たら足す |
| GUI の表示の面を子の間だけ手放す | 戻る時に取り直せない場合の戻り方が要る別の仕事 |
| 写しの断片ごとの待ちを無くす (後の段) | `gfx2_copy_bound_rect` の `gfx2_emit_sync` を `gfx2_emit_hw` と `kick` に替える (約 5 行)。画面へ出す `draw_dirty.c` の `present` が `gfx2_draw_wait` で 1 回待つので足りる。減るのは待ちだけで、命令の数は同じ。測ってから |
| 子が別の装置に画面を替える間、裏の窓の描く命令が断られてアプリが終わる事 | 前から同じ (`gfx2_submit` は面の置き場を見ずに装置で断る)。替えるのは内蔵の画面の診断だけ。自分で GX や 3D を開いたアプリ (`g3ddemo`) は、戻った後も古い世代で終わる。同じ装置の往復では世代が進まず、どちらも起きない。持越し台帳に 1 行 |
