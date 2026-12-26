# 共通の GUI の面を高い RAM にも置けるようにする

> **最初の段の記録。** 800x600 を超える画面の裏の面の設計は両機種共通で見直した (ユーザー 2026-12-25「svga以上のバックバッファの設計を見直し。」)。この段はその最初の段として入れる。§1・§3 の予算の表は int-1225f より前の値。

> 状態: **確定 (2026-12-24)** — fable 起草、Opus と sol のレビュー、Opus の第 2 回で確定、本線の PM の了承。実装は 1 段、[16 MiB を超える RAM](PPC_HIGH_RAM_DESIGN.md) の後。票 TASK_PPC_ALIGN_X86。
> 末尾の「確定」の節が本文より優先。ただし §2-1 の機種ごとの口は作らない — int-1225f が共通の 5 か所を両機種とも `pgalloc_limit_pfn()` にしたので、残るのは PowerMac の試験と受入だけ (2026-12-25)。親の画面の控え (S4) も 1 頁になった。§3 の頁の数は変更前の値。面が取れない時の動き (rc=-4 → 文字のシェルへ戻る) は変えない。

## 1. 面の一覧 (1920x1200x8: 全画面 1 枚 = 563 頁、OF の行 2048 B なら 600 頁)

### 1-1. 共通 (sys/hal/gfx)。`pgalloc_arena_end()` で頭打ちは 5 か所 (grep で他に無い。gart.c は別の決まり、§2-2)
| # | 所 | 何 | 大きさ (1920x1200x8) | 連続 | いつ | 番地を使う者 |
|---|---|---|---|---|---|---|
| S1 | v2/layer_head.c `pages_alloc` | 画面の下地 (layer_head.c) と カーソルの絵 (cursor_layer.c) | 下地 563 頁、カーソルは絵の大きさ (数頁) | 連続 | DRAW を開く時 (draw_bind.c) / カーソルを替える時 | CPU だけ (P2V。layer_present.c、layer_direct.c、cursor_blend.c、装置の層は P2V で読む — trident/layer_cursor.c、geforce/layer_cursor.c) |
| S2 | v2/sysmem.c `gfx2_sysmem_alloc` | SYSMEM の面 (surface.c、trident_draw.c、gf_draw_bind.c) | 面ごと。全画面なら 563 頁 | 連続 | アプリが面を作る時 | CPU (`kva`)。ring3 へは lock.c が頁ごとに写す |
| S3 | v2/lock.c | lock の staging | 面と同じ | 連続 | VRAM・GART の面を lock した時 | CPU。ring3 へ lock.c が写す |
| S4 | gfx_core.c `capture_parent` | 子を起こす間の親の画面の控え | 1 + (頭 + bb + 描画の面) = **約 1,165 頁** (bb 600 + 描画 563) | **連続** | 子のセッションを始める時 (gfx_core.c の表、:823) | CPU だけ (kmemcpy、:494) |
| S5 | v2/video_snapshot.c | 動画の 1 枚の控え | 枚の大きさ | 連続 | 動画を読む時だけ | CPU だけ |
5 か所とも向きは 0 = `LEDGER_BOTTOM_UP` (pgalloc.h)、下端は `MEM_PHYS_EXEC_FLOOR` (5 MiB)。
- S2 の使い手に**文字の画面**を足す: sys/kern/console/gfx_console.c が INDEX8・SYSMEM の全画面 (**563 頁**) を作る (PowerMac は platform/powermac/console_text.c 経由)。GUI に入る時は fbcon.c の park で参照を外すだけで、頁は GUI 中も残り、戻る時に console_text.c が閉じて作り直す。
### 1-2. PowerMac の機種の側 (N9 の §3-5 で `pgalloc_limit_pfn()`・TOP_DOWN。この設計では触らない)
画面の影 600 頁 (display_provider.c)、退避 563 頁 (of_fb/backend_of_fb.c)、描画の面 563 頁 + 頭 (of_fb_draw.c)。端末のヒープ 256 頁 (1 MiB)。
ヒープの中 (頁の合計に**足さない**): 常駐の字形 約 296 KiB (font_source_kcg.c)、升 2 組 2×240×75×4 B = 144,000 B (fbcon.c、fbcon.h)、dirty 288,000 B。残り 約 313 KB (見積もり。字形の正確な大きさは未確認)。起動の絵の 128,000 B は一時の確保 (gfx_osri_view.c)。
### 1-3. どの時点で何を取るか (コードを追った。動かしてはいない)
- `os32gui` → gshell (lib.rs) → `gx::enter` (gx.rs) → draw_bind.c `layer_head_new` (S1 の下地 563) → :258 `bind_screen` (描画の面 564)。カーソル (gx.rs) は S2 と S1 を数頁ずつ。**ここでは S4 を通らない。**
- 通常の窓: アプリの面は S2 (userland/rust/libos32gui/src/surface.rs、userland/lib/gfx/v2/surface.c)、窓の大きさ分。S3 は同期の対象か直接描画の層が在る時だけ (lock.c)。gshell 自身の窓は面を作らない。
- 全画面の子 (`guiprob.bin full`、userland/ppc/guiprob.c): gfx_core.c `enter_display` → v2/session.c `gfx2_session_start` が先に `capture` (**S4 約 1,165 頁の連続**) → `rebind` で子の下地 563 と描画の面 564。親の下地・描画の面がこの間に返るかは追い切れていないので、下の表は**返らない**として数える (上限)。

## 2. 案 (第 1 案で確定へ)
### 2-1. 上端を機種の口で渡す。PC-98 は今の値のまま
```c
/* sys/platform/pc98/platform_gfx_init.h */      static inline u32 platform_gfx_surface_end(void) { return pgalloc_arena_end(); }
/* sys/platform/powermac/platform_gfx_init.h */  static inline u32 platform_gfx_surface_end(void) { return pgalloc_limit_pfn(); }
/* S1〜S5 の 5 か所: pgalloc_arena_end() → platform_gfx_surface_end()。下端・向き (下から)・失敗の戻り値は変えない */
```
- PC-98: 渡る値が同じなので番地も配置も不変。host の模型 (tests/support/fixtures/gfx2/gfx2_sysmem.c は上端も照合している) もそのまま。
- PowerMac: 下から探すので低位に入る物は低位、入らない物 (S4 の連続など) だけ 16 MiB より上へ。貸し出し・監査・持ち主の検査・解放に低位の決め打ちは無い (lock.c、paging_gfx2.inc、map_audit.c、pgalloc_surface.inc、pgalloc_owner.inc — sol の確認)。

### 2-2. PC-98 で「低位に居る」事を前提にした物 (面が高位へ行っても困らない事の控え。第 1 案では PC-98 の面は動かない)
| 物 | 所 | 面 S1〜S5 が高位へ行くと |
|---|---|---|
| 8237 の DMA (FDC・CS4231・USB の池) | dev/dma/dma8237_math.c、dev/block/fdc.c、dev/sound/cs4231/pcm_cs4231.c、platform/pc98/usb_resident.c、池 [0x7E0000,0x800000) (memmap.h) | 困らない。面は DMA に渡さない。池は自前で 16 MiB 未満を取る |
| e82557 の DMA | dev/net/e82557/e82557.c (`E82557_DMA_LIMIT`) | 困らない (同上) |
| GeForce の GART | hal/gfx/v2/gart.c (1 頁ずつ `DMA_PHYS_LIMIT` 未満)、geforce/gf_v2_gart.c が PFN を装置の表へ | 困らない。GART は S1〜S5 と別の取り方で、**この設計では触らない** |
| GeForce・Trident への転送、CRTC | 面の物理番地を装置へ渡す所は無い (sys/dev/video・sys/hal/gfx で `sys_pfn`・`staging_pfn`・`base.pfn` を使うのは P2V と lock.c だけ。trident_command_test.c の V2P は診断の表示) | 困らない |
| PEGC・WAB・Trident の窓 | 15-16 MiB の system space と別名 (memmap.h、backend_pegc.c)、Xe10 の WAB (platform/pc98/wab_xe10.h、cirrus/backend_cirrus.c「16MB 超の RAM と重なるため移した」)、`MEM_TRIDENT_LFB_VA` (memmap.h) | 困らない。窓は装置の番地で、面の RAM とは別。RAM の登録が system space を除いている (memory_boot.c) |
| V86 | 低位 1 MiB だけ (memory_boot.c) | 困らない (面は 5 MiB より上) |
| 恒等の写し | 高位は stage_online が全部張る (pgalloc.c)。`pgalloc_alloc_phys` は既に limit まで配る (pgalloc_owner.inc) | 困らない |
| ring3 への貸し出し | lock.c が頁ごとの物理番地で写す。番地の高さに依らない | 困らない |
| PC-98 の機種の面 (bb・planar・PEGC・Trident・GeForce) | platform/pc98/gfx_surfaces.c、video/planar_mode.c、video/pegc_draw.c、dev/video/trident/resources.c、geforce/geforce_module.c | 触らない |
| 速さ | — | 番地の高さで変わる所は読んだ範囲に無い。測ってはいない |

## 3. PowerMac の予算 (N9 の後、1920x1200x8。128 MiB でも 1.5 GiB でも要る頁は同じ)
| 時点 | 共存する面 (頁) | 合計 | その時点で新しく要る最大の連続 | ヒープ (別。1 MiB = 256 頁の中) |
|---|---|---|---|---|
| 起動 (文字の画面) | 影 600 + 退避 563 + 文字の S2 563 | **1,726** | 600 (影) | 字形・升・dirty で約 735 KB、残り約 313 KB |
| 窓 1 つ (gshell + 端末など) | 上 + 下地 563 + 描画 564 + カーソル 約 8 + 窓の面 S2 (640x400 なら 63) | **約 2,925** | 564 | 同じ |
| 全画面の子の最中 | 上 + S4 1,165 + 子の下地 563 + 子の描画 564 | **約 4,090** (16 MiB) | **1,165** (S4) | 同じ |
| | 128 MiB (QEMU) | 1.5 GiB (G4) |
|---|---|---|
| 登録する RAM (N9) | 29,736 頁 | 390,184 頁 |
| 16 MiB より上の連続の塊 | 12,256 頁と 13,400 頁 (段 0 の実測の区間) | QEMU の -m 1536 では [72 MiB, 1532 MiB)。G4 は未採取 |
| 入るか | 入る (5,220 頁は RAM の 18%、1,165 頁の連続も入る) | 入る (G4 の連続は採取の後に確かめる) |
低位だけ (今の上端) では 128 MiB で 2,319 頁・1.5 GiB で 1,769 頁、連続は最大 1,033 頁 (N9 §8・N3) → 窓 1 つの時点で既に足りず、S4 は必ず入らない。

## 4. 変更・段・検査・受入 (段は 1 つ。KAPI は変えない)
| ファイル | 変更 | 行 |
|---|---|---|
| sys/platform/{pc98,powermac}/platform_gfx_init.h | `platform_gfx_surface_end()` (+ `pgalloc.h` の include) | +6 |
| sys/hal/gfx/v2/layer_head.c・sysmem.c・lock.c・video_snapshot.c、sys/hal/gfx/gfx_core.c | 上端の呼び出しを替える | ±5〜9 |
| tests/support/fixtures/gfx2/gfx2_of_model.inc (:78 の近く) | `pgalloc_limit_pfn` を `pgalloc_arena_end` と**別の値**で返し、`pgalloc_alloc_n_owner` の模型が `end` を照合 | +8 |
| tests/support/ppc_vm.py | `-g` を引数に | +3 −1 |
| (PR の木) tests/system/ppc_gui_product.py (:81 の 800*500、:165 の組) と registry | 1920x1200・7400 の回 (週次専用) と下の手順 | +35 |
| docs/02_memory.md・ARCH_COMPAT_CONTRACT §9 | 追従 | +8 |
- -Isys/platform/powermac で組む host の検査の棚卸し (口の inline が模型の記号を引くので、`pgalloc_limit_pfn` の stub が要るかを 1 つずつ): gfx2_of_session・gfx2_sdk_golden・gfx2_video_sdk・gfx2_video_alloc・gfx2_gx_queue・gfx2_pixel_ops・tests/support/gfx2_ext2d.py。PC-98 の側の stub (gfx2_sysmem.c・gfx2_lock.c・gfx2_sync_lock.c) は不変。
- 触る既存の検査 (os32-touched-checks、r1 と同じ): 直接 67 件 (gfx2_* が主)、週次専用 27 件、CI に任せる 5 件 (c_dialect・gfx_provider_boundary・include_layers・link_layers・x86_pcat_common_compile)。名前の全部は実装者が同じ道具で引く。
- 変異 (2 本、どちらも host の模型で落ちる): ① PowerMac の口を `pgalloc_arena_end()` に → gfx2_of_session が上端の違いで落ちる ② S4 (gfx_core.c) だけ `pgalloc_arena_end()` のまま → 同じ模型で親の控えの上端が違う。
- 受入 PowerMac (QEMU、1920x1200・7400・-m 128、週次専用、guiprob は試験の置き方で製品の荷物に入れない): `os32gui` で GUI が出る → 端末の窓 1 つ → 空き頁を控える → 親の GUI を生かしたまま `guiprob.bin full` → **右下の隅 (1919,1199) まで塗れている** → 終了 → **親の画面が前と同じ** (子の前の絵と比べる) → 文字のシェルへ → もう一度 `os32gui` → 空き頁が控えと同じ。800x600 の今の回は不変。
- 受入 PowerMac (実機 G4、手): 1920x1200 で GUI・端末の窓・全画面の子・戻る。
- 受入 PC-98: カーネルの機械語が前と同じ事を build_compare で関数ごとに確かめる。同じなら NP21/W で `os32gui` → 窓 → 戻るを 1 回。違えば理由を書き、PEGC と GeForce で 1 回ずつ。

## 5. 未決 (ユーザーの判断)
無し。
## 確かめていない事 (V4)
- 頁の数はコードを追った数。全画面の子の間に親の下地・描画の面が返るか (返れば 5,220 → 約 4,090)、カーソルの絵の大きさ、字形の正確な大きさ。
- G4 の available の形。PC-98 の機械語の一致。gfx2_of_session が今の模型で上端を見ていない事は sol の指摘で、自分では :78 の 1 行 (`~0u`) だけ見た。
## 反論
無し。

## 確定 (2026-12-24、Opus の第 2 回、PM が反映。ここが本文より優先)
- R1: 全画面の子は `guiprob.bin full` でなく **gxfull** (userland/diag/gxfull.c、`--gfx`)。guiprob は印が無く S4 に届かない。gxfull に右下の隅の塗りを 1 つ足す。guiprob.c・ppc_gui_accept.py は変えない。
- R2: 「親の画面が前と同じ」は端末の窓と時計を除いて比べる。空き頁は同じ状態同士 (子の前と後、1 回目と 2 回目の os32gui の直後) で比べる。
- R3 (PM 決定): gxfull は 2 台目の試験用の ext2 の像に入れて mount して起こす (ppc_gui_product が format の試験に使う 2 台目と同じ置き方)。製品の荷物には入れない。
- R4: stub の表に gfx2_backing.c (gx_queue・pixel_ops・ext2d が使う) と gfx2_of_pixels.c を足す。v2 の 4 本には `platform_gfx_init.h` の include が必須。
- R5: 受入で `kmalloc_peak_bytes` を 1 回記録する。PowerMac の描画の口は draw_bind.c の packed の道 (`gfx2_bind_prepare`)。
- 子の間、親の下地と描画の面は返る (gfx_core.c の `rebind_child`)。§3 の 3 段目は約 4,090 頁。
- 実装は本線 (os32pm) が見てから。N9 の後の main に載せる。
- 本線の PM の了承 (2026-12-24): 第 1 案で進める。PowerMac の機種の側の 4 か所は次のとおり。
  - sys/dev/video/of_fb/backend_of_fb.c (退避)・of_fb_draw.c (描画の面)・sys/platform/powermac/display_provider.c (画面の影): 1920x1200 で要る面なので、N9 の段 2 で上端を `pgalloc_limit_pfn()` に広げる。この段で `platform_gfx_surface_end()` に揃える (値は同じ)。
  - sys/platform/powermac/ppc_kernel.c の端末のヒープ (1 MiB): 面ではないので `pgalloc_limit_pfn()` のまま (N9 の段 2)。
- PC-98 だけのコード (pegc_draw.c・planar_mode.c・gfx_surfaces.c・trident・geforce) は変えない。
