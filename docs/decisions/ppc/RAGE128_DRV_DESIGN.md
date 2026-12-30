# PowerMac G4 の ATI Rage 128 Pro の表示ドライバ

> 状態: **確定 (2026-12-27)**。起草 fable、レビュー Opus・sol、採否 Opus、確定 PM。R7 と 3D (R8a〜R8d) まで実装済み (2026-12-28)。実機では動かしていない。PC-98 はビルドだけで、段は [RAGE128_PC98_DESIGN](RAGE128_PC98_DESIGN.md)。2026-12-29 に今のコードに合わせて畳んだ。畳む前の版は `git show e216a2a55:docs/decisions/ppc/RAGE128_DRV_DESIGN.md`。
> 前に読む物: [RAGE128_HW.md](RAGE128_HW.md) (以下 HW)、[RAGE128_HAL.md](RAGE128_HAL.md)、[DISPLAY_PROVIDER_DESIGN.md](../gui/DISPLAY_PROVIDER_DESIGN.md) (以下 供給)。CCE・重ね合わせ・拡大・3D の手順は [RAGE128_HW2.md](RAGE128_HW2.md) (以下 HW2)。3D の口の設計は [GFX3D_DESIGN.md](../gui/GFX3D_DESIGN.md) と [GFX3D_RECORDS.md](../gui/GFX3D_RECORDS.md) (以下 3D)。
> 出典の略号: X = xf86-video-r128 (524f48c4f7c8)、N = NetBSD r128fb.c 1.51、F = FreeBSD drm stable/12、K = xorg-server 1.5.0 の KDrive ATI、H = Haiku の ati、M = Mesa の r128、XO = xf86-video-r128 6.8.4 の r128_accel.c、K0 = K の前の版の r128_blendtmp.h。関数名で指す。ソースの略号: R/ = `sys/dev/video/rage128/`、P/ = `sys/platform/powermac/`、V/ = `sys/hal/gfx/v2/`、GF/ = `sys/dev/video/geforce/`。レジスタの番地と語の値は 16 進。「type 0 (番地, n)」は `(n−1)<<16 | 番地>>2` の頭と n 語。
> メーカーの資料と GPL の実装は使わない (U162)。**食い違う所は、PowerMac で動いている N を先に採る。** モードの設定だけは N に無いので X。

**要点**
- 部品 `/boot/rage128.mod` の独立の後端。`GFX=rage128` は受入が済むまで 1 回きり (§4)。戻る先は of_fb。
- 起動の部品は R0 の診断 (§5) を出した後、要る物が揃えばそのまま後端を登録して画面を引き取る (§8.1)。
- 描画は CCE のパケットの形で組み、送り方は MMIO・CCE の PIO・PCI GART の輪の 3 つ (§8.5・§8.6)。`RAGE128_STEP` で止める段を選べる (§8.5)。
- **実機では 1 度も動かしていない**。確かめる事は §5.6、§8 の各段の末尾、§12。

| 何をする時 (症状・機能・ソース) | 読む節 |
|---|---|
| 画面が出ない・固まった・戻し方・`GFX=rage128` の選び方 | §4、§10 |
| 部品が読めない・引き取らない、起動の順、失敗の表 (`rage128_boot.c`・`rage128_body.c`・`r128_v1.c`・`display_provider.c`) | §3、§8.1 |
| 起動ログの `[rage128]` の診断の行 (`r128_snapshot.c`) | §5 |
| モード・PLL・DDA・CRTC の計算と行の表 (`r128_clock.c`・`r128_mode.c`) | §6、§8.2、§8.3 |
| パレット・色が違う (`r128_dac.c`) | §2、§8.1、§8.3 |
| EDID・DDC・一覧から行が消える (`r128_ddc.c`・`edid_range.c`) | §8.3 |
| カーソル (`r128_cursor.c`) | §8.4 |
| VRAM の割り当て・写し・例外の行の表示 (`console_text.c`・`lock.c`) | §7 |
| 2D の命令・fence・リセット (`r128_2d.c`・`r128_send_mmio.c`・`r128_pkt.c`・`r128_v2.c`) | §8.5 の小見出し |
| 裏と走査・flip・子の画面 (`r128_draw.c`) | §8.5「画面の裏と走査の面」、§7 |
| CCE・PCI GART (`r128_send_cce.c`・`r128_send_ring.c`) | §8.6 |
| 割り込み・帰線待ち (`r128_irq.c`) | §8.7 |
| 重ね合わせ YUV (`r128_overlay.c`) | §8.8 |
| 拡大・α・合成 (`r128_scale.c`) | §8.9 |
| 3D (`r128_3d*.c`) | §8.10、GFX3D_RECORDS §5 |
| 段の記号 → 触るファイル・検査 | §9 |
| 実機で確かめていない事 | §12 |

## 1. 結論

- Rage 128 を、GeForce と同じ「部品で配る独立の後端」(`/boot/rage128.mod`) にする。部品が読めて、台帳の組を rage128 で取れた時は、文字の画面・起動の絵・v1 のアプリも含めて全部 Rage 128 が担う。読めない時・カードが無い時・`GFX=of_fb` の時は今の of_fb。
- 段は R0 (診断、読むだけ) → R1 (骨) → R2 (解像度) → R3 (カーソル) → R4 (描画、CCE) → R5 (割り込み) → R6 (重ね合わせ) → R7 (拡大・合成) → R8 (3D)。
- 描画の命令は CCE のパケットの形で 1 度だけ組み、送る所を MMIO → CCE の PIO → PCI GART の輪 と替えて行く。UniNorth の AGP の橋には触らない。
- **受入が済むまで `GFX=rage128` は 1 回きり**。部品を読む前に `GFX=of_fb` へ書き戻すので、どこで止まっても次の起動は今の画面で出る (§4)。
- HAL の形は変えない。共通の側の直しは 3D の段 (G0・H1〜H4・C4a・C5a) が持ち、ここは前提にするだけ。

## 2. 決まり (全段で守る)

1. **画素は全機種で LE のバイト列**。CONFIG_CNTL (00e0) の下位 2 bit を 0 にし、RAM と VRAM の間は入れ替えずにそのまま写す。HOST_DATA へは「RAM から LE で読んだ語」をレジスタと同じ LE で書く (N の stream 書きと同じバイトの並び。先の画素が下位)。
2. レジスタは `mmio_rd32_le` / `mmio_wr32_le`。1 語ごとに `sync`・`eieio` が付くので、VRAM の写しには使わず、素の u32 の写し (of_fb の転送と同じ) を使う。
3. **PLL の番号は 0008 の下位 8 bit だけ**。bit 8-9 は使う分周の組の選択 (DIV_SEL)。「0008 を読む → 下位 8 bit だけ替えて書く → 000c を読み書きする」の関数 1 組に閉じる。書く時は番号に 0x80 を足す。
4. **面の位置は毎回積む**。描画の命令は、元・先とも PITCH_OFFSET を積み、GMC の bit 0 (元)・bit 1 (先) を立てる。DEFAULT_OFFSET・DEFAULT_PITCH に頼る枝を作らない。走査の位置 (CRTC_OFFSET) は面の `gpu_off`。
5. カードの側の番地は、VRAM の頭を 0 とする位置。0x02000000 から先は GART。GART の番地に 0x02000000 を足す所は `r128_card_addr(面)` の 1 つだけ (VRAM の面は `gpu_off`、GART の面は 0x02000000 + `gpu_off`)。
6. VRAM の時刻・MPLL・AGP の橋・NVRAM には書かない。
7. 時計で上限を見る (回数で見ない)。待ちの短い物は 200 µs 空回しし、超えたら `idle_wait_step` で眠る (起きるのは 1 kHz の DEC)。
8. カーネルに浮動小数点の演算を入れない。3D の頂点は語として写すだけ。

## 3. 構造と渡す物

| 部分 | 置き場 | 中身 |
|---|---|---|
| 部品 | `sys/dev/video/rage128/` → `/boot/rage128.mod` | レジスタ・時刻・色・カーソル・描画・割り込み・重ね合わせ・3D |
| 常駐の読み込み | `sys/dev/video/rage128/rage128_module.c` | `gfx_module_load` を呼ぶ (`cirrus_module.c` の形) |
| 機種の側 | `sys/platform/powermac/rage128_boot.c` | カードを引く、写す、VRAM の量、窓の物理を返す `pm_rage128_window`、PCI の Command、割り込みの線、DMA の頁、1 回きりの書き戻し |
| 供給の表 | `display_provider.c` (PowerMac) | rage128 の行を of_fb の**前**に足す。台帳の組は起動ごとに 1 つ (§8.1 の C)。組を取った行がその起動の受け皿で、rage128 で取れなければ最後の行 (of_fb) |

`struct rage128_context` (機種 → 部品。部品は PCI も OF も触らない):

| 欄 | 中身 | 使う段 |
|---|---|---|
| `mmio` | レジスタの VA (4 頁) | R0 |
| `pci_command`・`bar0`・`bar2` | R0 の表示用 | R0 |
| `ref_khz` | `ATY,RefCLK`、無ければ 29500 | R0 |
| `edid[128]`・`edid_bytes` | OF の写し。無ければ長さ 0 | R0 |
| `of_width`・`of_height`・`of_stride`・`clut` | OF の画面。開いていなければ 0 / NULL | R0 |
| `now_us()`・`udelay(us)` | TB の時計と空回し | R0 |
| `vram`・`window_bytes`・`cursor` | VRAM の窓と、最後の 1 頁の VA | R1 |
| `backend` | 常駐の `gfx_backend_rage128` の番地。影の番地と 1 行は `bb_base`・`bb_pitch` から読む | R1 |
| `scan_view` | 例外の行のための常駐の 1 変数 (§7.4) の番地 | R1 |
| `irq` | MPIC の元の番号、無ければ 0xff。機種の側が `pm_irq_pci` で引き、0xff でなければ `pm_mpic_line_add` を済ませてから渡す | R5 |
| `dma_sync`・`bus_master`・`ring`・`ring_phys`・`gart`・`gart_phys` | `void (*dma_sync)(void *va, u32 bytes, int to_device)` (`arch_dma_flush` をそのまま呼ぶ)。`int (*bus_master)(int on)` (PCI の Command の bit 2 を立てる・落として読み返し、合えば 0、違えば IO)。`u32 *ring` = 輪 17 頁の VA、`ring_phys` = その物理。`u32 *gart` = 表 8 頁の VA、`gart_phys` = その物理。頁が取れなかった時は `ring` = `gart` = NULL (部品は PIO のまま) | R4c |

番地 (全部が装置の帯の中で、RAM の量が 128 MB〜2 GB のどれでも当たらない。`hw` の窓は動かさない):

| 物 | 物理 | 仮想 | 量 |
|---|---|---|---|
| レジスタ | BAR 0x18 | 0xFE3CB000 | 4 頁 |
| カーソルの絵 | BAR 0x10 + VRAM の量 − 4 KB | 0xFE3CF000 | 1 頁 |
| VRAM の窓 | BAR 0x10 の頭 | 0xFE800000 | 8 MB |

写すのは `pm_rage128_load` の中、部品を読む前 (`pm_console_text_start` の頭で、アプリの表がまだ無い間)。`paging_map_phys(…, PAGE_RW | PTE_PCD)`。

**R4c の頁** (`pm_rage128_load`、`rage128_module_load` の前): `pgalloc_alloc_n_owner(LEDGER_OWNER_KERNEL, 25, 0, 0x1000, LEDGER_BOTTOM_UP, &pfn)` で 16 MB より下に続きの 25 頁を取る (持ち主は KERNEL。`LEDGER_OWNER_GFX` は装置の持ち主なので pgalloc が断る)。頭の 17 頁が輪、後ろの 8 頁が表。VA は `P2V`。0 で埋めて `dma_sync(…, 1)`。取れなければ 4 つの欄を NULL・0 にして続ける (起動ログに `[rage128] ring pages none`)。起動の間は返さない。

**R5 の線**: `pci_capture.inc` の `pci_function` は、OHCI と 1002:5046 に `pci_irq()` を呼ぶ (`PM_IRQ_ROWS` は 8 のままで足りる)。`pm_rage128_load` はカードを引いた時の host・bus・dev・fn で `pm_irq_pci` を呼び、0xff でなければ `pm_mpic_line_add` を呼んでから `ctx.irq` に入れる。

## 4. 選び方と、画面が出なくなった時の戻し方

OF の画面では面に貸すメモリは無い。窓は主記憶に置く（[SURFACE_PLACEMENT §3](../gui/SURFACE_PLACEMENT.md)）。

**選び方**: `pm_console_text_start` の頭 (root の mount の後、`gfx_boot_reserve` の前) で `GFX` を読み、`display_provider_pref_named` → `gfx_set_backend_pref` → `display_provider_load_modules`。rage128 の行は `auto_probe = false` なので、名指しの時だけ読む。

**1 回きり** (rage128 の行の `load` の中、部品を読む前):
1. `bootcfg_update("GFX", "of_fb", 0)`。
2. `vfs_sync()`。
3. `bootcfg_get("GFX", …)` で読み直し、`of_fb` である事を見る。
4. どれかが失敗したら `[rage128] one-shot write failed, not loading` を 1 行出し、**カードに触らず部品も読まない** (of_fb で起動する)。

- **成り立つか**: 成り立つ。`bootcfg_update` はカーネルに在り、この時点で root は mount 済み。同じ起動の中で起動ログも vfs で書いている。
- **書けない場合**: CD・網の root は読むだけなので、必ず 4 になる。Rage 128 は HDD から起動した時だけ試せる。書きの途中で電源が切れて設定が壊れた時も、`GFX` が無い = 自動 = of_fb なので安全の側に倒れる。
- **電源の入れ直しで戻る事**: OF がカードを毎回組み直すので、こちらが書いた値は残らない。次の起動は of_fb。ただし**電源だけで HDD から上がるには、NVRAM の自動起動 ([G4_PROCEDURE.md](../../tasks/ppc/G4_PROCEDURE.md) 7 章、ユーザーが打つ) が要る**。それまでは OF で 1 行打つ。止まった後の起動では fsck が走り得る。
- `GFXMODE` の誤りも、of_fb の側は自分の一覧に無い値を無視するので無害。
- 使い方: rshell か端末で `gfxmode rage128` → `reboot`。もう 1 度試す時も同じ 2 行。選択肢は `platform_bootgfx.h` の `auto`・`of_fb`・`rage128`・`geforce` (geforce は [07_shell](../../07_shell.md))。
- **外す時**: §11 の 2。`auto_probe = true` にし、1〜4 を消す。

起動の途中の独立のリセットや、期限で安全な行へ戻す仕組みは作らない (上の 1 つで足りる)。`gfxmode test` の 10 秒は今のまま。

## 5. R0 — 診断 (これだけで書ける)

**目的**: OF が設定した今の値を起動ログに残し、§6 の式が正しいかを確かめ、R1 以降の値を決める。戻る道 (§4) も最初に確かめる。
**読むだけの範囲**: 書くのは 0008 の下位 8 bit (番号。bit 7 は 0) と 00b0 (色表の読み位置) の 2 つだけで、どちらも最後に元の 32 bit を書き戻す。どちらも番号の口で、画面には出ない。0044 は消さない。VRAM は写さない。PCI の設定空間は読むだけ。

### 5.1 書く物

| ファイル | 中身 |
|---|---|
| `sys/kern/mm/pgalloc.h` | `LEDGER_SF_RAGE128` を 1 行 |
| `sys/include/config.h` | `SYS_RAGE128_MOD "/boot/rage128.mod"` |
| `pci_capture.h`・`pci_capture.inc` | OF の性質の採取 (5.2) |
| `dac_window.c`・`.h` | `pm_pci_window(c, 関数の番号, reg, *pa, *bytes)` を出す。`pm_dac_window` の条件は変えない |
| `rage128_boot.c` (新) | 5.3 と、`display_provider.c` の行の `load` |
| `rage128_module.c` (新) | `gfx_module_load`。`gfx_backend_rage128 = GFX_BACKEND_ABSENT` |
| `rage128_body.c` (新) | 部品の入口。5.4 を呼ぶ (その後は §8.1 の B4) |
| `r128_reg.h` (新) | 使う番地だけ書き起こし。X の許諾の文を頭に置く |
| `r128_snapshot.c` (新) | 控えと出力 |
| `r128_clock.c` (新) | §6 の PLL・DDA・CRTC の純粋な計算。R2a がそのまま使う |
| `console_text.c`・`display_provider.c`・`platform_bootgfx.h` | §4 の選び方、表の行 (`v1`・`kind`・`load`・`driver = "rage128"`・`auto_probe = false`) |
| `modules.mk`・`module_schema.py`・`rage128_imports.def`・`ownership.mk`・PowerMac の像の一覧 | 部品 1 本ぶん (`awacs`・`cirrus` の形)。import は `kprintf` だけ |

### 5.2 OF の採取 (起動の前段)
`pci_function` は OF の節を持っている。ベンダー 0x1002・装置 0x5046 の時に、`EDID` → `EDID,A` → `EDID,B` の最初に在った物の頭 128 byte と、`ATY,RefCLK` (節に無ければ親) を `struct pm_pci_capture` の新しい欄へ写す。無い事は失敗にしない (`incomplete` を立てない)。共有の `property` は次の読みで上書きされるので、その場で写す。

### 5.3 機種の側の順
1. 採取の表から 1002:5046 の関数を引く。無ければ `[rage128] no card` で終わり。**出力の節との一致は条件にしない** (OF の telnet から起動すると出力の節が無い)。一致したかは表示だけする。
2. reg 0x18 (メモリ空間、16 KB 以上) と reg 0x10 (メモリ空間、64 MB) を `pm_pci_translate` で CPU の番地へ。頁に揃っていない・枠を出る時は終わり。
3. §4 の 1 回きりの書き戻し。
4. BDF = 割り当ての `hi & 0x00ffff00`。その host の `pm_bridge_lookup` で `struct pm_pci` を組み、`pm_pci_access` で reg 0 (幅 4) を読み、0x50461002 と一致する事を見る (選べない番地は成功 + 全 1 で返るため)。reg 4 (幅 2) を読み、bit 1 (メモリの応答) が 0 なら終わり。
5. レジスタの 4 頁を写す。失敗なら終わり。
6. 部品を読む。`load` は部品の戻り値を返す。`[rage128] diag end rc=…` を出す。

### 5.4 部品の順
1. 0008 を 32 bit で読み、`saved` に置く。DIV_SEL = bit 8-9。
2. PLL を番号順に 02〜09・0a・0d・0f、2a〜2d と読む (§2 の 3 の関数、読みだけ)。0008 に `saved` を書き戻す。
3. レジスタを読む:
   - 表示: 0050 0054 0058 005c 0068 00e0 00f8 0100 0104 0108 0140 / 0200 0204 0208 020c 0210 0224 0228 022c 0230 / 0284 02e0 02e4 0420
   - 描画と DMA: 0030 0170 0174 017c 0184 0704 0710 0714 07b8 07fc 0a18 / 16c4 1740 1a00
   - 割り込み: 0040 0044 (読むだけ、消さない)
   - 2 つ目の CRTC の有無の材料: 0300〜030c 0324 0328 032c 03e0 03e4 03f8 03fc
4. 色表: 00b0 を控える → 00b0 = 0 → 00b4 を 256 回読む (番号は自分で進む) → 00b0 を戻す。0058 の bit 5 (どちらの色表か) も出す。`clut` と違う数と最初の違いを 1 行で出す。
5. 走査の行: 0210 の bit 16-26 を `now_us` で 500 ms の間読み続け、値が前より小さくなった回数と、最初と最後の折り返しの時刻から垂直の周波数を、最大の行の番号と一緒に出す。割り込みの線が無くても測れる。
6. 自己照合 (5.5)。

### 5.5 自己照合
選ばれた組 (PLL の 4 + DIV_SEL) を `div` とする。`rd = PLL3 & 0x3ff`、`fb = div & 0x7ff`、分周の符号 = `div` の bit 16-18。
- **先に復号**: 画素の周波数、水平 = 画素 ÷ 水平の全体、垂直 = 水平 ÷ 垂直の全体、XCLK。0・予約の符号 (5) なら計算せず生の値だけ。
- **独立の照合**: 復号した垂直と 5.4 の 5 の実測が ±0.5 % で合うか。EDID が在れば、その詳細の時刻の画素の周波数・全体とも並べる。
- **式の照合**: 1920x1200x8 の行 (§6.4) を `rd`・XCLK・MEM_CNTL の実値で計算し、`div`・02e0・02e4・0200・0204・0208・020c が控えと同じか。語ごとに `ok` か `want/got`。022c と 0224 は OF の 1 行 (2048 → 0x100) と窓の後ろ半分 (0x8000) の見込みなので、値だけ出す。
- 合わなくても失敗にしない。合わない語の入力 (rd・XCLK・メモリの表・極性) を R2a の前に直す。

### 5.6 出力と受入
1 行は `[rage128] ` + 番地=値 を 4 組まで、全体で 60 行以内。
**実機で見る事 (R0 当時の受入。今の選び方・診断・引き取り・再起動は §4・§8.1 と tasks/ppc/G4_RAGE128_PROCEDURE.md)**: (1) 画面は今のまま、文字も GUI も出る。(2) `/var/log/boot.log` の `[rage128]` の行。(3) 起動の後に `GFX` が `of_fb` へ戻っている。(4) もう 1 度 `reboot` すると `[rage128]` の行が出ない。人がする事は、起動の操作だけ。
**決まる値**: VRAM の量 (00f8)・メモリの種類・rd・XCLK・DIV_SEL・窓の前半と後半 (0100・0104・0108)・CONFIG_CNTL・DAC の 8 bit・CCE と bus master の今の状態・FIFO の数・EDID の有無・2 つ目の CRTC の材料。

## 6. 計算 (整数だけ。単位は 10 kHz、`Div(a,b)` = 四捨五入の割り算)

10 kHz 単位なら途中の最大は 14000 × 128 << 9 = 917,504,000 で、全部 u32 に収まる。kHz のままだとあふれる。

### 6.1 PLL (X `R128InitPLLRegisters`)
分周を **1, 2, 4, 8, 3, 6, 12 の順** (符号 0, 1, 2, 3, 4, 6, 7) に試し、画素 × 分周が 12500〜25000 に入る**最初**の物を採る (最小の物ではない)。
`fb = Div(rd × 画素 × 分周, 2950)`、PPLL_DIV_3 = `fb | 符号 << 16`、HTOTAL_CNTL = 0。`rd` は OF の値 (見込み 65)。

**書く順** (X `R128RestorePLLRegisters`): VCLK_ECP (PLL 8) の下位 2 bit = 0 → PPLL_CNTL (2) に bit 0・16・17 → 0008 の DIV_SEL = 3 → REF_DIV (3) の下位 10 bit → DIV_3 (7) の下位 11 bit、bit 16-18 → REF_DIV の bit 15 が 0 になるのを待つ → bit 15 に 1 → また 0 を待つ → HTOTAL (9) = 0 → PPLL_CNTL の bit 0・1・16・17 を落とす → 5 ms → VCLK_ECP の下位 2 bit = 3。
- どれも「読む → 欄だけ替える → 書く」。待ちは各 10 ms まで。DIV_0 は書かない (X が書くのは控えた値の戻しだけ)。
- VCLK_ECP の bit 8-9 (重ね合わせの分周) は `r128_ecp(khz)` が別に書く: 画素が 125 MHz 未満 0、250 MHz 未満 1、以上 2。

### 6.2 DDA (X `R128InitDDARegisters`)
```
XCLK = Div(2 × Nx × 2950, M × {0,1,2,4,8,3,6,12}[PLL0d & 7])      Nx = PLL0a の bit 8-15、M = bit 0-7
V    = Div(2950 × fb, rd × 分周)
x    = Div(XCLK × 128, V × bpp)            p = (x の bit 数) + 1
t    = Div((XCLK × 128) << (11−p), V × bpp)         ← ずらしてから割る。x をずらすのではない
Roff = t × 28
Ron  = (4×MB + 3×max(Trcd−2, 0) + 2×Trp + Twr + CL + Tr2w + x) << (11−p)
DDA_CONFIG = t | p<<16 | Rloop<<20         DDA_ON_OFF = Ron<<16 | Roff
```
Ron + Rloop ≥ Roff の行は断る。メモリの表 (MB, Trcd, Trp, Twr, CL, Tr2w, Rloop): MEM_CNTL の下位 2 bit が 0・3 = 8,3,3,1,3,1,17 (64 bit SDR 1:1)、1 = 4,1,2,1,2,1,16 (SDR 2:1)、2 = 4,3,3,2,3,1,16 (DDR)。R0 の照合が 128 bit の表 (4,3,3,1,3,1,16) の側に合えばそちらを採る。**深さごとに計算する。**

### 6.3 CRTC (X `R128InitCrtcRegisters`)
| レジスタ | 値 |
|---|---|
| 0050 | bit 24・25、深さ << 8 (8 = 2、16 = 4、32 = 6)、行の 2 度出しは bit 0。カーソルの bit は保つ |
| 0054 | bit 3・6・15 を立てる。**bit 8-10 (消灯) は保つ** |
| 0200 | (全体/8 − 1) \| (表示/8 − 1) << 16 |
| 0204 | (同期の始め − 8 + 補正) \| ((終わり − 始め)/8、1〜63) << 16 \| 負なら bit 23。補正は 8 bit = 0x12、16 = 9、32 = 5 |
| 0208 / 020c | (全体−1) \| (表示−1) << 16 / (始め−1) \| (幅、1〜31) << 16 \| 負なら bit 23 |
| 0224・0228・022c | 走査の面の位置 (8 の倍数)・0・1 行の画素 ÷ 8。R4a-2 から、時刻を書く `program` が書くのは 0228 だけで、0224 と 022c は `r128_front_show` だけが書く (§8.5) |

1 行の画素は 64 の倍数に揃える (800 → 832)。どの深さでも同じ画素数。

### 6.4 行の表と答え
画素 kHz / 水平 表示・始め・終わり・全体 / 垂直 同じ / 極性。下の答えは rd = 65・XCLK 118 MHz・64 bit SDR 1:1 の仮定で計算し直した値 (16 進)。R0 の実値で置き換わる。

| 行 | 時刻 |
|---|---|
| 640x480 | 25,175 / 640 656 752 800 / 480 490 492 525 / −− |
| 800x600 | 40,000 / 800 840 968 1056 / 600 601 605 628 / ++ |
| 1024x768 | 65,000 / 1024 1048 1184 1344 / 768 771 777 806 / −− |
| 1280x1024 | 108,000 / 1280 1328 1440 1688 / 1024 1025 1028 1066 / ++ |
| 1600x1200 | 162,000 / 1600 1664 1856 2160 / 1200 1201 1204 1250 / ++ |
| 1920x1200 | 154,000 / 1920 1968 2000 2080 / 1200 1203 1209 1235 / +− |
| 960x600 | 77,000 / 960 984 1000 1040 / 1200 1203 1209 1235 / +−、bit 0 を立てる |
| 640x400 | 25,175 / 640 656 752 800 / **400 450 452 525** / −− |

| 行 | DIV_3 | 実際の MHz・Hz | DDA 8 bit (02e0/02e4) | DDA 16 bit | DDA 32 bit |
|---|---|---|---|---|---|
| 640x480・640x400 | 000301bc | 25.188・59.97 | 01180258/03c841a0 | 01170258/053041a0 | 01160258/082041a0 |
| 800x600 | 00020161 | 40.052・60.39 | 011702f2/05d05278 | 011602f2/08c05278 | 011502f2/0e805278 |
| 1024x768 | 0001011e | 64.900・59.91 | 011603a3/096065d4 | 011503a3/0f4065d4 | 011403a3/1a8065d4 |
| 1280x1024 | 000101dc | 108.015・60.03 | 0116022f/07e03d24 | 0115022f/0dc03d24 | 0114022f/19003d24 |
| 1600x1200 | 00000165 | 162.023・60.01 | 011502ea/0e805198 | 011402ea/1a005198 | 011302ea/31005198 |
| 1920x1200 | 00000153 | 153.854・59.89 | 01150311/0e8055dc | 01140311/1a0055dc | 01130311/310055dc |
| 960x600 | 00010153 | 76.927・59.89 | 01160311/08e055dc | 01150311/0e8055dc | 01140311/1a0055dc |

| 行 | 0200 | 0204 (8 / 16 / 32 bit) | 0208 | 020c | 022c |
|---|---|---|---|---|---|
| 640x480 | 004f0063 | 008c029a / 008c0291 / 008c028d | 01df020c | 008201e9 | 50 |
| 640x400 | 004f0063 | 同じ | 018f020c | 008201c1 | 50 |
| 800x600 | 00630083 | 00100352 / 00100349 / 00100345 | 02570273 | 00040258 | 68 |
| 1024x768 | 007f00a7 | 00910422 / 00910419 / 00910415 | 02ff0325 | 00860302 | 80 |
| 1280x1024 | 009f00d2 | 000e053a / 000e0531 / 000e052d | 03ff0429 | 00030400 | a0 |
| 1600x1200 | 00c7010d | 0018068a / 00180681 / 0018067d | 04af04e1 | 000304b0 | c8 |
| 1920x1200 | 00ef0103 | 000407ba / 000407b1 / 000407ad | 04af04d2 | 008604b2 | f0 |
| 960x600 | 00770081 | 000203e2 / 000203d9 / 000203d5 | 04af04d2 | 008604b2 | 78 |

XCLK 103・118・140 MHz × メモリの表 4 種 × 全部の行と深さ (288 通り) で条件を満たす (余裕の最小は Roff の 31 %)。
- **960x600** は 1920x1200 の信号の半分の時計 + 行の 2 度出し。モニターから見た信号は 1920x1200 と同じ。垂直は信号の側の 1200 行のまま書く。論理の行には `GFX2_MODE_DBLSCAN` を**立てない** (ライブラリの選び方が飛ばすため)。2 度出しは部品の中の印。
- **640x400** は 640x480 の信号の中央 400 行。上下 40 行は黒 (OVR_CLR = 0)。
- 1920x1200 の 8 bit は、R0・R1 の控えが有効 (CRTC_GEN_CNTL の bit 25 が立ち、復号した幅と高さが同じ) なら控えの時刻と DDA を書く。ほかの深さと、控えが無効の時は計算する。

## 7. 面と写し

[SURFACE_PLACEMENT §3](../gui/SURFACE_PLACEMENT.md) の 4 条件を満たす。CPU から直接使える番地はカードのメモリの一部にだけある。

### 7.1 VRAM の割り当て (位置と 1 行は 32 byte の倍数)

| 段 | 頭 | 中 | 最後の 4 KB |
|---|---|---|---|
| R4a-2 から | `[0, 0x240000)` 内蔵の走査 (8 bit、1920x1200 = 2,304,000 byte)、`[0x240000, 0x280000)` 作業域 (256 KB) | `[0x280000, …)` heap | カーソルの絵 |

- 作業域と heap の頭は R/`r128_send.h` の定数 `R128_WORK_BASE`・`R128_HEAP_BASE` の 2 つ。
- 台帳の面は 1 組。DISPLAY = 窓 8 MB (種別 rage128、1 行 = 幅)、CLIENT = 影 (RAM、OF の 幅 × 高さ、持ち主は `LEDGER_OWNER_BOOT` で GUI の開始に gshell へ移る)。R2a の小さい行は同じ影の中に入れる。OF の画面より大きい 8 bit の行は R2a の一覧に出さない。
- 走査 1 枚の大きさ: 1280x1024x32 = 5,242,880、1600x1200x32 = 7,680,000、1920x1200x16 = 4,608,000、1920x1200x32 = 9,216,000 byte。窓に入らないのは最後の 1 つだけなので、**1920x1200x32 も一覧に出る** (`r128_mode_depths` の条件は `r128_heap_range` の大きさ)。
- **R4a-2 から、16・32 bit の走査は VRAM の面だけ**。内蔵の走査は 8 bit 1 枚の大きさしか無く、広い行を写すと作業域と heap を壊す。`validate` は SYSMEM の面を 8 bit の行の時だけ通す。
- **32 MB の時**: heap は 30,928,896 byte。1920x1200x32 の走査と裏 (18.4 MB) が同時に入る。
- **16 MB の時**: heap は 14,151,680 byte。1600x1200x32 と 1920x1200x32 は走査 1 枚だけが VRAM で、裏は RAM (帯ごとに HOST_DATA で送る)。物の大きさで決まり、ほかの行は裏も VRAM に入る。
- **モードを替えた後も、入る限り裏を VRAM に置く** (共通のライブラリ U/`context.c` の `gfx2_draw_mode`、R4a-2。U/ = `userland/lib/gfx/v2/`)。中核は新しい裏を、古い走査と古い裏がまだある間に取るので、そのままだと 32 MB でも裏が RAM に落ちて遅いまま残る。順は 1 通り:
  1. 新しい走査の面を取る → `mode_set` → 古い走査を返す (`retire_candidates`) → `refresh_draw`。今のまま。
  2. `mode.reserved` (走査の置き場) が VRAM で、DRAW の面の `desc.pool` が VRAM でなければ、**同じ行・同じ走査の面でもう 1 度 `mode_set`** → `refresh_draw`。空いた所に裏が入る。同じ行の `mode_set` は時刻を書かないので画面は消えない。2 回目の `mode_set` が断られても、`apply_scan` が画面を確認できて `g->owner` が残れば、1 回目の裏で成功を返す。2 回目が通ってもまだ RAM ならそのまま続ける。
  3. 1 の面の確保が NOSPC の時だけ回り道をする: 同じ幅と高さの INDEX8 の行を `find_mode` と同じ走査で引く (無ければ NOSPC を返す) → SYSMEM・SCANOUT の面を取って `mode_set` → 古い走査を返す → 目当ての面を取る。まだ NOSPC なら、INDEX8 の同じ行をもう 1 度 `mode_set` (裏が前へ詰まる) して取り直す。取り直しは 2 回まで。取れたら 1 の `mode_set` から続ける。
  4. 回り道の後で失敗したら、元の行へ同じ 3 の取り方で戻し、最初の番号を返す。INDEX8 への `mode_set` が断られた時は、面を返して NOSPC を返す (画面は前のまま)。元の行へも戻せなければ `close_only`。
  - 走査の 24 行 (8 行 × 3 つの深さ) を無作為に 18,000 回替える計算では、アプリがほかに VRAM の面を持たない時、32 MB は裏が全部 VRAM、16 MB は断られる替えが 0 で、入るのに裏が RAM に残るのは 1280x1024x32 の 0.6 %。

### 7.2 VRAM へ入る道・出る道は 1 本ずつ
- **書く**: 窓に全部入る面は素の写し。はみ出す面は HOST_DATA (面の途中で切り替えない)。
- **読む**: 窓に入る面は「描画を待って掃く → 読む」。はみ出す面は「作業域へ帯で写す → 待って掃く → 作業域から読む」。どちらも VRAM の行の頭を 4 byte 境界まで byte で読み、続きは素の u32 で読み、末尾の端数だけ byte で読む。RAM 側が揃わない時は語を一度変数に受けて写す。帯は 1 行 7680 byte でも 34 行入る。
- **アプリの写像** (R4a-2、GeForce と同じ): VRAM の heap の面は、窓の外の物もアプリが錠を取って読み書きできる。写像は物理の番地 (`bar0 + gpu_off`) で作る。効くのは 2 つ。
  - V/`lock.c` の `gfx2_surf_page` の VRAM の枝: 先に `cache = a->be->vram_map_attr` を見て、0 の時だけ `platform_vram_va(phys)` を引く (NULL なら NOSYS、あれば PTE の属性から `cache` を出す)。`platform_vram_va` を先に引くと、窓の外が NOSYS で断られる。
  - 後端の表 `r128_v2` に `.vram_map_attr = PTE_PCD`。
  - `platform_vram_va` は OF の画面の写像だけを知る今の形のまま。GeForce も `vram_map_attr = PTE_PCD` を指定する。`caps.vram_cpu_bytes` は GeForce と同じに 0。

### 7.3 どの口が、いつ写すか
| 面 | 口 | 動き |
|---|---|---|
| SYSMEM の走査 (文字の画面・起動の絵・v1 のアプリ) | `mode_set` | 全行を内蔵の走査へ写す |
| 同じ | `front_row`・`present`・v1 の `present_rect` | 汚れた所だけ写す |
| 同じ | `flip` | 新しい面の全行を写す |
| VRAM の走査 (R4a-2 から) | `mode_set`・`flip` | CRTC_OFFSET を面の `gpu_off` に、CRTC_PITCH を面の 1 行に。写さない |
| 同じ | `front_row`・`rows`・`present` | §8.5 の「画面の裏と走査の面」 |


### 7.4 例外の行
常駐の 1 変数 `pm_scan_view` (走査の VA・1 行・幅・高さ・画素の byte 数・開始位置・CRTC_OFFSET の番地・内蔵の走査の VA) を、部品が書く (`r128_front_show`)。`fault_line` はこれだけを読み、CPU で描く。描画の回路・色表は使わない (直接色は 0xFF と 0x00 で埋める)。組を of_fb で取った時は今の of_fb の番地を同じ変数に入れる。

VA があって `offset_reg` もある時は、先に `pm_scan_view.offset` (その面の開始位置) を `offset_reg` に LE で書く。帰線まで預けた切り替えが残っていても、文字を書いた面が映る。走査の面が窓の外 (VA = NULL) の時の順: `offset_reg` に LE で 0 を書く → `pm_scan_view.va` = 内蔵の走査の VA (幅・高さ・1 行・画素の byte 数は今の値のまま。022c を替えないので合う) → 頭から `PM_RH_TOP + 32 × 倍率` 行を 0 で塗る → 今の道で描く。`va` が NULL でなくなるので、塗るのは 1 回だけになる。
アプリが落ちた時は文を出した後も GUI が続くので、部品の「前面へ書く口」(§8.5) が、`va` が前面の値と違うのを見て `r128_front_show(0)` で元の面へ戻す。

## 8. 各段

### 8.1 R1 骨 (8 bit、OF の解像度のまま)

#### 受け皿と表の行・of_fb からの引き継ぎ

**受け皿** (共通の `sys/hal/gfx/provider.c` と `sys/include/display_provider.h`): 変数 1 つと `display_provider_fallback()`・`display_provider_set_fallback(be)` の 2 本。初期値は `DISPLAY_FALLBACK_BACKEND`。gfx_core.c と .inc の、初期値以外の使う所はこの関数を通す (供給 §8)。PC-98 は set を呼ばないので今のまま。GUI の入口 (`shell_loop_ops.c`)・2 画面の問い (`display_dual.c`)・`public_init_ok`・`present_ok`・影の転送・`default_mode_from_config` も同じ関数を通す。`display_provider_builtin_pref` は受け皿の種別を返す。

**表の rage128 の行に足す欄**: `client_before_init = true` (最初の `init` が影を読む)、`scan_pool = GFX2_POOL_VRAM` (§8.5)、`leave_on_switch = true`、`bundle_role = LEDGER_ROLE_CLIENT`、`connector_type = GFX2_CONN_VGA`、`sync = rage_sync`、`apply_palette = session_palette` (2 行で共用)。部品は `native_provider = ctx->backend` を入れる。

**of_fb の口が今している仕事の引き継ぎ** (無いと、GUI を閉じた後に文字の画面が戻らない)
- `display_text_hide()` は、PowerMac の `display_provider.c` に `display_provider_post_init()` (gfx_core.c の weak の口) の定義が呼ぶ。of_fb の `enter` と部品は呼ばない。
- `display_provider_set_palette`・`display_provider_restore_palette`: 今の受け皿が of_fb でなければ `gfx2_palette_update_v1(gfx2_active(), first, count, rgb)` を返す。set は先に `display_provider_present_ok()` を見て、偽なら BUSY。
- `of_fb_leave_palette` の 3 か所は `display_provider_fallback()->leave()` にする。rage128 の `init` と `leave` は `ctx->clut` の 256 色を書く (文字の色は OF の色表の番号)。`enter` は `gfx_palette_default256` の 256 色を書き、`gfx2_pal_set` にも入れる (`of_fb_enter_frame` と同じ)。
- `shutdown` は走査を止めない。次の `probe` は 1。
- `init` の失敗は `[rage128] init step=%s rc=%d` を 1 行出し、以後 `probe` は 0。`display_provider_init_failed` は渡された後端の `shutdown()` を呼ぶ。
- 縦の巻きは v1 の口 (`display_scroll`) では受けない。VRAM の面の表示の開始位置 (0224) をずらす形で、両機種共通の公開の口から使えるようにする (U164。形と段は [SCROLL_DESIGN](../gui/SCROLL_DESIGN.md)、Rage の分は R4a-2 の直後の SC5)。

#### 起動の順と失敗の表

**順** (B と C はカードに書かない。書くのは R0 の診断の 0008・00b0 の番号の口だけ)

A. `pm_console_text_start` (`console_text.c`): 順を変えない。`GFX` を読む → `gfx_set_backend_pref` → `display_provider_load_modules` → 字形 → `gfx_boot_reserve` → `gfx_console_init`。

B. `pm_rage128_load` (`rage128_boot.c`)。戻り値は今のまま (0 = 登録まで済んだ、ほか = 失敗)。
1. カードを引く、BAR 2 本、1 回きりの書き戻し、PCI の ID と Command、レジスタの 4 頁 (R0 のまま、§5.3 の 1〜5)。
2. 00f8 を読む = VRAM の量。8 MB 未満・64 MB 超・頁の倍数でない時は `[rage128] vram=%x` を出して -1。
3. 窓 8 MB (0xFE800000) とカーソルの 1 頁 (0xFE3CF000) を `paging_map_phys`。失敗は今の `[rage128] map failed` で -1。
4. 文脈に `vram`・`window_bytes`・`cursor`・`scan_view`・`backend` を入れて `rage128_module_load`。部品の入口 `rage128_module_init` は、頭で `r128_snapshot` (R0 の診断) → **要る物が揃わなければ `[rage128] no %s -> of_fb` を出して 1** (`ctx->clut` が無い = OF の 256 色が採れていない、OF の画面の幅・高さが 0、**OF の幅・高さと同じ行が §6.4 の表に無い** = `[rage128] no OF row -> of_fb`、保存した GFXMODE があっても同じ) → 後端の表を埋める → 0 を返す。D に入る前に分かる足りない物は、全部ここか B の中で断る (窓は 0 になり、C は of_fb の記述で今のとおり通る)。`gfx_module_load` は口の検査と登録の参照が通った後にだけ `gfx_backend_rage128` へ写す。
5. 今の `[rage128] diag end rc=%d` を出す。rc が 0 なら、続けて `idle_work_run()` を 300 ms 回す。画面の引き取りで CPU が止まっても、診断の値が LAN のログに残る。`pm_rage128_window()` (weak、`rage128_boot.c`) は、rc が 0 だった時だけ BAR0 の物理を返し、ほかは 0。

C. `display_provider_boot_reserve` (PowerMac の `display_provider.c`)。今の of_fb の手順を、記述 (種別・資源の範囲・DISPLAY の頁数と頭のずれ・1 行) だけ替えて 1 度通す。
1. 頭の検査は今のまま (OF の画面が 8 bit で開いている事)。二度目は「組を取った種別」の変数 (`reserved_kind`) で断る。
2. 記述を選ぶ。`pm_rage128_window()` が 0 でなければ rage128 = `LEDGER_SF_RAGE128`、BAR0 の頭から 2048 頁、ずれ 0、1 行 = 幅。ほかは of_fb = 今の値。
3. `ledger_device_commit(DEVRES_GROUP_FIXED, …)`。0 以外は今と同じに戻る。
4. `ledger_resource_set_map` → 影 (`pgalloc_alloc_n_owner`) → CLIENT → DISPLAY。今のコードと後始末の 2 行のまま。DISPLAY は MMIO・UC・`LEDGER_OWNER_GFX`・貸さない。
5. `bind_client()`。
6. rage128 で取れた時: `display_provider_set_fallback(&gfx_backend_rage128)` と `[rage128] takeover window=%08x shadow=%u` の 1 行。影を `gfxsync_bind("rage128", …)` → `gfx2_sync_publish(LEDGER_SF_RAGE128, 0, …)` に結ぶ (影は動かないので外さない)。of_fb の `saved`・5 つの口・`of_fb_bind`・色の登録はしない。of_fb で取れた時: 今のまま。`scan_view` の変数に of_fb の番地を入れる (§7.4)。

D. `gfx_console_init` → `begin_display(0, display_provider_fallback(), true)` → `probe` → `gfx_bind_client` → v1 の `init` (= 最初の `mode_set`)。**カードに書くのはここから**。戻れる最後の所は C の 6 の後。

**失敗の表** (どの行も、カードには書いていない。D だけ書いた後)

| 失敗する所 | 残る物 | この起動の画面 |
|---|---|---|
| B1 カードが無い・BAR が合わない・書き戻せない・PCI | 台帳は空。書き戻しの後なら `GFX=of_fb` | of_fb。C が of_fb の記述で今のとおり通る |
| B2・B3 VRAM の量・写像 | 台帳は空。写した頁 (使わない) | of_fb。同上 |
| B4 部品が無い・版が違う・メモリ不足・口の検査・clut、使える OF モード、OF と同寸の行のどれかが欠ける | 台帳は空。部品は `module_abort` で外れ、`gfx_backend_rage128` は空のまま。入口まで届いていれば診断の行は出ている | of_fb。同上 |
| C1 OF の画面が無い、C3 窓の資源、C4 影・面が取れない | C4 は窓の資源 1 件 (面は後始末の 2 行で返る) | 無し。of_fb だけの版でも同じ結果 (of_fb の影は 1 行が OF の値なので、同じか大きい)。`FB off step=target`、起動は続く |
| D `probe`・`init` | 組と部品 | 無し。起動は続き、起動ログは保存される。次の起動は of_fb (§4) |

#### 最初の mode_set・色・V2 の口

- **最初の `mode_set`** (N `r128fb_init`): 消灯 (0054 の bit 10) → 掃き → CONFIG_CNTL の下位 2 bit = 0、0228 = 0 → (0224 と 022c は `r128_front_show` が書き、描画の既定はここでは書かない。§8.5) → 色表 256 個 → 影と全行を黒にする → 点灯 (0054 の bit 8〜10 = 0)。時刻は触らない。OF の画面が無い時 (C1) は R2a で時刻を書くようになるまで文字の画面なし。
- **色** (N `r128fb_putpalreg`): 0058 の bit 5 = 0・bit 8 = 1 (bit 0-2 は保つ) → 00b0 = 番号 → 00b4 = `R<<16 | G<<8 | B`。替わった番号だけ。
- **`dpms`**: 0054 の bit 8-10 だけ。
- **V2 の口**: `r128_v2` (R/r128_v2.c)。列挙の終わりは INVAL。`caps.heads = 1`。`native_ops` は必須の口を全部書く。
- 実機: 起動の絵・文字・GUI が今と同じ。`ver` が `rage128 1920x1200x8`。赤い文字。アプリを例外で落とし、行が読める。起動ログに R0 の行と `takeover` の行。

### 8.2 R2a 解像度 (8 bit)
- **行の表**は部品の入口で 1 度作る (`r128_mode_build`)。§6.4 の 8 行のうち、幅と高さが OF 以下の物だけを 8 bit で並べる。`GfxMode.pitch` は全部 OF の幅 (影の 1 行。CLIENT の面は結び直さない)。`hw_mode` は §6.4 の並びの 1〜8 で、これが行の ID (R2b の 16 bit は +8、32 bit は +16)。**8 bit の行を配列の先に置く** (`default_mode_from_config` は幅と高さの最初の一致を取る)。
- **既定** (`default_mode`) は OF と幅・高さが同じ行 (「OF の行」)。無ければ登録を断る (§8.1 B4)。`default_mode_from_config` が後から `default_mode` を書き換えるので、部品は OF の行を自分でも覚える。
- 部品は**「カードに今書いてある行」**を 1 つ持つ。初めは OF の行。v1 の `init` は**毎回**、選ばれた行とこれを比べる。同じなら §8.1 の手順 (時刻は触らない)。違えば下の順で切り替える。GUI を閉じた後は `display_provider_console_return` → `gfx_console_init` → `init` の順で来て、選ばれた行は既定の行に戻っているので、ここで文字の画面の行と 8 bit へ戻る。
- **失敗**の「直前の行」は「カードに今書いてある行」。外す = その行の `format` を 0xff にする。配列は詰めない (ID・`default_mode` の番号・`selected_mode` の指す先が動かない)。OF の行は外さない (R2c の範囲でも絞らない)。外した行が `default_mode` なら `default_mode` を OF の行にする。`init` の中で失敗した時は、返す先が無いので、`selected_mode` を OF の行にして続ける。
- v2 の `mode_set` で 8 bit の行へ替えた時は、of_fb (`of_fb_v2.c` の `shim_mode_set`) と同じに、`selected_mode` と `gfx_current_height` を新しい行にする。`gfx_current_height` は文脈の欄 `int *height` で渡す (GeForce・Trident・Cirrus と同じ)。**16・32 bit の行では書かない** (v1 の側は 8 bit の行のまま)。
- **時刻の行** (`struct r128_mode`) の高さは信号の側の値。960x600 は 1200 (`double_scan` = 1)、論理の高さ (`GfxMode.height`) は 600。640x400 は 400。写しはどちらも 1 行を 1 回 (2 度出しと上下の黒はカードがする。of_fb の倍率・中央寄せは持ち込まない)。
- **走査の 1 行**は幅を 64 画素に切り上げた値 (800 だけ 832)。影の 1 行 (OF の幅) と別なので、写しは「影の 1 行で読み、走査の 1 行で書く」。
- `caps` の最大の幅・高さは OF の値から入れる (§8.5 の「能力と heap」。`shim_caps` は `modes[0]` を読むので、640x480 になってしまう)。
- **順**: 消灯 → CONFIG_CNTL → OVR_CLR = 0 → DDA → CRTC → PLL → DAC → 色表 → 写す → 点灯。CCE が動いている段 (R4b から) は「止める → 替える → 始める」で囲む。
- FP_GEN_CNTL ほかは OF の値のまま (接続は CRT)。出ない行が在れば X の共通の段を足す。
- **失敗**: PLL の待ちが切れた・読み返しが違う → 直前の行を同じ順で書き戻し、INVAL。その行は起動の間、一覧から外す。**行の ID は振り直さない**。
- `default_mode_from_config` は bpp を見ず (文字の画面はいつも 8 bit)、周波数は無し・60 を受ける。`gfxmode set` は `@60` を付けて保存する。
- 実機: `gfxmode list` に 8 行。各行を `gfxmode test` で出し、モニターの表示の解像度と周波数、640x400 の上下の黒、10 秒で戻る事。1 行を `set` して起動し、文字の画面の桁。

### 8.3 R2b 16・32 bit、R2c EDID
- R2b: 深さの欄・同期の補正・DDA を深さで計算し直す。色表は直線 (32 bit は 0〜255、16 bit は赤青を 8 個ずつ・緑を 4 個ずつ同じ値)。8 bit に戻る時は保存した色を書き直す。形式は RGB565 と XRGB8888。実機: 赤・緑・青・白の帯の順。
- 16・32 bit の行は v2 の列挙のために `modes[]` に並べるだけで、v1 は選ばない (`gfx_mode_fits` が CLIENT の形式の違いで断る)。影 (CLIENT) は 8 bit のまま、作り直さない。GUI の面は `bind_screen` が作る (幅 × 高さ × 画素の byte 数。`index8_draw.h` の物は 1 byte 用なので、R/r128_draw.c が自分の物を持つ)。
- カードが 16・32 bit の行の間、v1 の `present_rect` (`r128_present`) は何もしないで 0 を返し、色の口 (`r128_palette`・`r128_enter`・`r128_leave`) は控えに入れるだけで色表に書かない。8 bit の行へ戻る切り替えの中で、控えの 256 色を書く。
- 一覧に出す条件は §7.1。

**R2c の細かい決まり**

- `r128_edid_load()` は部品の入口で 1 回だけ。順: (1) 文脈の `edid_bytes` ≥ 128 なら `edid[]` の頭の 128 byte。(2) それが無いか確かめに落ちたら `r128_ddc_read`。確かめは「頭の 8 byte が `00 FF FF FF FF FF FF 00`」と「128 byte の和の下位 8 bit が 0」。`r128_ddc_read` は**線の組ごとに**この確かめをし、通った組の物を返す (先の組が答えても中身が壊れていれば、次の組を試す)。通った 128 byte を R/r128_ddc.c の static に持ち、0 を返す。どちらも通らなければ NOSYS (行は絞らない)。起動の後は読み直さない。
- `r128_ddc_read` (X `R128I2CPutBits`・`R128I2CGetBits`、線の割り当ては X r128_output.c)。レジスタは GPIO_MONID (0068) の 1 つ。線 n の bit は MASK = 24+n、EN = 16+n、Y = 8+n、A = n。
  - 線の組は 2 通りをこの順に試す: (a) データ = 線 1、時計 = 線 2 (X が 5046 の VGA に使う組)。(b) データ = 線 0、時計 = 線 3。
  - 組ごとの始め: `v = rd(0068)`、`v |= MASK_データ | MASK_時計` を書く → `v &= ~(A_データ | A_時計)` を書く。
  - 線を出す: `v = rd(0068) & ~(EN_時計 | EN_データ)`、時計を 0 にしたい時 `v |= EN_時計`、データを 0 にしたい時 `v |= EN_データ`、書く (EN = 1 で線を 0 に引き、0 で離す)。読むのは `rd(0068)` の Y_時計・Y_データ。
  - I2C は普通の手順: 始め → 0xA0 → 0x00 → 始め直し → 0xA1 → 128 byte (最後の byte だけ NAK) → 終わり。縁ごとに `udelay(10)`。時計を離した後は Y_時計 が 1 になるのを 1 ms まで待つ。番地に ACK が無ければその組は終わり。
  - 上限は 2 組の合計で 100 ms (byte を読むたびに時計を見る)。切れたら・2 組とも確かめを通らなければ NOSYS。次の組へ移る時と終わりは 2 本とも離す (EN = 0)。MASK は立てたまま (X と同じ)。
- 範囲の計算は V/edid_range.c の 3 本 (PC-98 のカーネルにも入る):
  - `gfx_edid_range(block, out)`: 54 byte 目から 18 byte ごとに 4 つを見る。0xfd の記述が 2 つ以上あれば、後の有効な物が勝つ。有効な記述が無ければ `*out` は全部 0。
  - `gfx_range_ok(r, pixclk_khz, htotal, vtotal)`: `r` の 5 欄が全部 0 なら 1。ほかは 64 bit の積で比べる: `khz ≥ h_min_khz × ht`、`khz ≤ h_max_khz × ht`、`khz × 1000 ≥ ht × vt × v_min_hz`、`khz × 1000 ≤ ht × vt × v_max_hz`、`khz ≤ pixclk_max_khz`。**`pixclk_max_khz` が 0 の時は最後の比べをしない** (`GFX2_ConnectorInfo` の「0 = 書いていない」と同じ)。GeForce の `in_range` は「`range_valid` が偽なら通す」を持ち、比べはこれを使う。EDID の読み取りで上限 0 を `~(u32)0` に替え、宣言の範囲は上限がある時だけ渡す。
  - `gfx_edid_name(block, out16)`: 最初の 0xfc の記述、13 字まで、0x20〜0x7e、後ろの空白を落とす。記述が無ければ `out16[0] = 0`。
- `r128_edid_filter(rows, n, keep)`: `gfx_edid_range` の答えが全部 0 なら何もしない。ほかは `format ≠ 0xff` の行を `t = r128_mode_timing(&rows[i])` で引く。OF が今出している信号と走査の周波数・全体の行数が同じ行 (`of = r128_mode_timing(&rows[keep])`、`t->khz × of->ht == of->khz × t->ht` と `vt` の一致) は、大きさと深さを問わず残す。ほかの行は `gfx_range_ok(&r, t->khz, t->ht, t->vt)` が 0 なら §8.2 の外し方 (`format = 0xff`) で外す。2 度出しの行は信号の側の `vt` で比べる。呼び手は `rage128_module_init` で、`r128_mode_build` の後に `if (!r128_edid_load()) r128_edid_filter((GfxMode *)out->modes, out->mode_count, out->default_mode)` (この時の `default_mode` は必ず OF の行なので、外れない)。
- `console_text.c` の `default_mode_from_config` は、`format` が `GFX_FMT_PACKED8` の行だけを比べる (of_fb の行も全部この値)。外した行 (0xff) も 16・32 bit の行も飛ばす (幅と高さだけで比べると、保存した GFXMODE が外した行を指した時に、その行を既定にしてしまう)。
- 後端の `enum_conn` (r128_v2.c): `gfx2_display_enum_conn` の後、EDID を持っている時だけ `edid_blocks = 1` (拡張は読まない)、`gfx_edid_name` で `monitor_name`、範囲が全部 0 でなければ `range_src = GFX2_RANGE_EDID` と 5 欄。EDID が無い時は今のまま (`edid_blocks = 0`、`range_src = GFX2_RANGE_DEVICE`)。
- 後端の `edid` の殻は `r128_edid_block(block, out)` を返す。EDID が無ければ NOSYS、`block` = 0 なら 128 byte を写して 0、ほかは INVAL (中核が `edid_blocks` で先に断るので届かない)。
- 起動ログ: `[rage128] edid of`・`edid ddc a`・`edid ddc b`・`edid none` のどれか 1 行と、外した行の数。
- import (rage128 と geforce の両方の一覧): `gfx_edid_range`・`gfx_range_ok`・`gfx_edid_name`。行を作る `gf4_range_modes` は GeForce に残す。
- 実機: 一覧が 8 行のまま、出所の 1 行。

### 8.4 R3 カーソル (N `r128fb_set_cursor`・`r128fb_set_curpos`、X `r128_crtc_set_cursor_position`)
- 64x64、1 行 16 byte = AND 8 + XOR 8。**バイト列**で、各組の byte 0 の上位 bit が左端。0/0 = CLR0、0/1 = CLR1、1/0 = 透明。LE の絵からこの 2 面を作る。64 より小さい絵の外は透明。3 色以上・半透明・64 より大きい絵は `check` で SW。
- 位置: 0268 (錠) → 0264 (錠) → **0260 (錠なし) を必ず最後に**。左にはみ出す量は 0268 の欄へ、上は 0260 に 16 × 行を足す。960x600 では y を 2 倍 (X と同じ)。絵の縦の見え方が半分・倍になったら、この行だけ SW にする。
- 絵を替える時は、消す → 書く → 出す。
- 実機: 四隅の切れ方、960x600 での形、GUI を閉じた後に残らない事。

### 8.5 R4a-1 2D (MMIO の送り)、R4a-2 VRAM の画面

**切れ目**: R4a-1 = 送り・既定・リセット・2D・番号・能力・heap。R4a-2 = 裏と走査を VRAM へ、flip、モード、子の画面、例外の行、アプリの錠。下の節は、見出しに段を書いた物のほかは R4a-1。

#### 送りの土台 (描画の既定・空き・idle・待ちの上限)

- **描画の既定** (`r128_2d_defaults`、直に書く): 1a00 = 0、1660 (AUX_SC_CNTL) = 0、16e8 (DEFAULT_SC_BOTTOM_RIGHT) = 0x1fff1fff、16ec = 0、16f0 = 0x1fff1fff、16cc = 0xffffffff、16c4 = 0 (host data は LE)、15c0 = 0。16e8 は N・X・XO の全部が書く。GMC の bit 3 を立てない命令はこの値で切られるので、OF やリセットの後の値に頼らない。
- **組む側**は type 0・type 3 を CPU の語順の束に組む。type 0 = `(n−1)<<16 | 番地>>2`、bit 15 を立てると同じ番地へ n 回。2D は CCE でも type 0 の列のまま送る (画像と字の 9400 だけ別)。
- **空きの待ち** (N `r128fb_wait`): GUI_STAT (1740) の下位 12 bit が「これから書く語の数」より大きくなるまで待つ。1 回に書くのは 32 語までで、`r128_mmio_send` の呼び出しごとに空きを 0 から数え、次の組の語数以下の時だけ GUI_STAT を読み直す。書いた語数を空きから引き、同じ呼び出しの次のパケットでも使う。待ちの上限は 100 ms。
- **idle** (X `R128WaitForIdle`、HW §11): GUI_STAT の下位 12 bit = 64 かつ bit 31 = 0 → PC_NGUI_CTLSTAT (0184) に `rd | 0xff` を書く → 0184 の bit 31 = 0。3 つとも済んで idle。
- **待ちの上限とリセットは前面の 2 本だけが持つ。** 送り方ごとの `*_send`・`*_idle` は、渡された上限 (`*_send` の空きの待ちは 100 ms) まで待って、切れたら TIMEOUT を返すだけ。`*_idle(0)` は描画の回路を 1 回だけ見て、動いていれば BUSY。空いていれば 0184 に掃きを書き、その済みだけを 1 ms まで待つ (済めば 0、切れたら BUSY)。掃きを始めてすぐ返すと、聞くたびに掃きから始まって進まない。
  - `r128_idle(dl_us)`: 送り方が無ければ 0 (止めた後は空いている)。あれば min(`dl_us`, 100 ms) でその `idle` を呼ぶ。`dl_us` < 100 ms で切れたら番号をそのまま返す。100 ms 待っても idle にならなければ `r128_engine_reset()` を 1 回呼び、その答えにかかわらず IO。
  - `r128_send(words, n)`: 送り方が無ければ IO。`send` が TIMEOUT なら `r128_engine_reset()` を 1 回呼び、IO を返す (送り直さない。前に送った分ごと失われているので、中核の失敗の道に任せる)。
  - 始動 (`*_start`) と止め (`*_halt`) の中は送り方の関数を直に呼ぶので、リセットに入らない。

#### 振り分けと面の条件

**振り分け (r128_v2.c の殻)**
- `check`: `ex->ext` があれば記録の番号 (`ex->ext->rec->code`) で分ける。43 → `r128_3d_check(ctx, ex->ext)`、2・7 → `r128_scale_ext_check(ex)` (切り抜きが `ex->clip` にあるので `ex` ごと渡す)、ほか (4・6・9 を含む) → NOSYS。`ext` が無ければ `r128_2d_check(ex)`、NOSYS なら `r128_scale_check(ex)` の番号を返す。
- `emit`: 同じ分け方で `r128_3d_emit`・`r128_scale_ext_emit`・`r128_2d_emit`・`r128_scale_emit`。どちらへ行くかは `check` と同じ順で決める (`r128_2d_check` が 0 なら 2D)。`fence` の引数は使わない。
- `ext` がある時は `ex->op` を見ない。
- `kick` は何もしないで 0 (送りは `r128_send` の中で済んでいる)。`release` は何もしないで 0。
- 送り方が無い間 (`r128_send_kind()` = 0) は、`check` が全部 NOSYS。

**面 (2D が受ける条件、`r128_2d_check` の頭)**
- 面は `ex->dst`・`ex->src` から取る (`op->dst`・`op->src` の番号は見ない。裏へ振り替わった時に違う)。op が使う面だけを見る (READBACK は `dst` が NULL、FILL・HOSTDATA・MONO は `src` が NULL)。
- 使う面は置き場が VRAM。GART・SYSMEM の面は NOSYS (中核が CPU で描く)。
- 中核は能力を聞く時に、`cpu` が NULL の `ex` や空の `clip` で `check` を呼ぶ。`check` はどちらも見ない。
- 面の位置 (`gpu_off`) が 32 の倍数、1 行の画素 (`pitch ÷ 画素の byte 数`) が 8 の倍数。違えば NOSYS。
- 形式の番号 (GMC の bit 8-11 と同じ値): INDEX8 = 2、XRGB1555・ARGB1555 = 3、RGB565 = 4、XRGB8888・ARGB8888 = 6。ほかは NOSYS。
- `p_o(面)` = `(1 行の画素 ÷ 8)<<21 | gpu_off>>5`。
- **描く矩形は `ex->clip`** (中核が切った後の先の矩形)。幅か高さが 0 以下なら何も送らず 0。元の矩形は `(op->sx + clip.x − op->dx, op->sy + clip.y − op->dy, clip.w, clip.h)`。切り抜きのレジスタは使わない (1 bit の字だけ別)。
- `ex->planemask` を形式の全部の bit (8 bit = 0xff、15・16 bit = 0xffff、32 bit = 0xffffffff) で and し、全部と違う時だけ、命令の前に 16cc = その値、後に 16cc = 0xffffffff を足す。
- `r128_2d_emit` の頭で `r128_engine_use(0)`。

#### 命令ごとの受け方と語

**命令ごとの受け方と語 (MMIO でも CCE でも同じ type 0 の列。`r128_send` に 1 回で渡す)**

| op | 受ける条件 (ほかは NOSYS) | 語 (この順) |
|---|---|---|
| FILL | `flags` に PAT が無い。`rop` < 0x100 で元に依らない (`((rop>>2) & 0x33) == (rop & 0x33)`。XO の表の 16 個) | 142c = p_o(先) → 146c = `0x300030D2 \| 形式<<8 \| rop<<16` → 147c = `fg.v` → 16c0 = 3 → 1594 = `x<<16\|y` → 1598 = `w<<16\|h` |
| COPY | `ex->src->fmt == ex->dst->fmt` (X と A の組は中核が替える)。`rop` < 0x100 で模様に依らない (`(rop>>4) == (rop & 0xf)`)。`flags` は CLIP と SRCKEY だけ許し、SRCKEY の時は `skey.v == skey.x` (画面への SRCKEY だけの写しは帯へ。DSTKEY は中核が 3 つの写しに分ける) | 1428 = p_o(元) → 142c = p_o(先) → (鍵の時 15c4 = `skey.v` → 15cc = 0xffffffff → 15c0 = 0x01000005) → 146c = `0x320030D3 \| 形式<<8 \| rop<<16` (鍵の時は bit 28 を落とした `0x220030D3 \| …`) → 16c0 = 向き → 1590 = `sx<<16\|sy` → 1594 = `dx<<16\|dy` → 1598 = `w<<16\|h` |
| MONO | `flags` は CLIP だけ。`rop` は見ない | 下の「1 bit の字」 |
| HOSTDATA | `flags` は CLIP だけ、`planemask` が全部。`rop` は見ない | 下の「画像の書き込み」 |
| READBACK | `rop` は見ない | 下の「読み戻し」 |
| ほか (STRETCH・ALPHA は R7 へ。ROP4・LINE・SET_PATTERN・DSTKEY) | COPY の DSTKEY は中核が 3 つの写しに分ける | NOSYS |

- **MONO・HOSTDATA・READBACK の `rop` は見ない**。公開の口は MONO・HOSTDATA・ALPHA・READBACK の `rop` を 0 に決めていて (V/`plan_actual.c` の `fields`)、裏の検査 (`check_backing`) も 0 で来る。0xCC を求めると裏が VRAM に置けない。GMC には、いつも 0xCC を書く。
- COPY の向き (N `r128fb_bitblt`): 元と先が同じ面の時だけ見る。`dy ≤ sy` なら上から (16c0 の bit 1 = 1)、違えば下から (bit 1 = 0、`sy`・`dy` に `h − 1` を足す)。`dx ≤ sx` なら左から (bit 0 = 1)、違えば右から (bit 0 = 0、`sx`・`dx` に `w − 1` を足す)。別の面なら 16c0 = 3。
- 塗りと写しの口は N と同じ X_Y (1590・1594) と WIDTH_HEIGHT (1598)。Y_X・HEIGHT_WIDTH の口と混ぜない。

#### 画像の書き込み・1 bit の字・読み戻し

**画像の書き込み (HOSTDATA、色)**
- 先の面の全体が窓に入る (`gpu_off + bytes ≤ window_bytes − 4096`) 時: `r128_idle(100 ms)` の後、`clip` の行だけを素の写しで VRAM へ書く (§7.2)。行は `ex->cpu + (y − op->dy) × ex->cpu_pitch + (clip.x − op->dx) × 画素の byte 数` から `clip.w × 画素の byte 数`。
- 窓からはみ出す面は `r128_hostdata(ex)`。**画素は行の切れ目なしの 1 本の列**として送る (N `r128fb_putchar_aa`、F `r128_cce_dispatch_blit`)。矩形は `clip` そのまま、切り上げも切り抜きも無い。語の数 = `(clip.w × clip.h × 画素の byte 数 + 3) ÷ 4`。語は §2 の 1 のとおり、列の 4 byte を LE で読んだ値。最後の語の足りない byte は 0 (元の範囲の外を読まない)。
- **語の束の置き場**は R/r128_pkt.c の `u32 r128_words[4097]` の 1 本 (`r128_send.h` に extern。スタックに置かない) で、MMIO・CCE の HOSTDATA と MONO が共に使う。画素は byte で続けて詰め、最後の語の残りを 0 にしてから、語ごとに LE → CPU の語順へ替える。
- MMIO (`r128_mmio_hostdata`。`ex->op->op` で色と 1 bit の字に分ける): 142c = p_o(先) → 146c = `0x33CC30D2 | 形式<<8` → 16c0 = 3 → 1590 = 0 → 1594 = `x<<16|y` → 1598 = `w<<16|h` → HOST_DATA0 (17c0) へ全部の語 (type 0 の bit 15 つき。HOST_DATA_LAST は使わない。N と同じ)。`r128_send` で、データは 4096 語ごとに包みを分ける。

**1 bit の字 (MONO)** (N `r128fb_putchar`、切り抜きの口は XO `R128SubsequentCPUToScreenColorExpandFill`)
- いつも `r128_hostdata(ex)` で送る (窓の中の面でも CPU で描かない)。
- 元は `ex->cpu + (y − op->dy) × ex->cpu_pitch`、bit 0x80 が左。`bg.x & GFX2_CX_TRANSPARENT` なら背景は描かない。
- 送る矩形: `x0 = clip.x − ((clip.x − op->dx) & 7)` (byte の頭に戻す)、`W32 = (clip.x + clip.w − x0 + 31) & ~31`、行は `clip.y` から `clip.h` 行。1 行は `W32 ÷ 32` 語で、元の `(x0 − op->dx) >> 3` byte 目から `(clip.x + clip.w − x0 + 7) >> 3` byte を読み、残りは 0 で埋める。語は 4 byte を LE で読んだ値。
- MMIO: 142c = p_o(先) → 146c = `0x33CC00DA | 形式<<8` (背景を描かない時は `| 0x1000`) → 15d8 = `fg.v` → 15dc = `bg.v` → 16ec = `clip.y<<16 | clip.x` → 16f0 = `(clip.y + clip.h − 1)<<16 | (clip.x + clip.w − 1)` → 16c0 = 3 → 1590 = 0 → 1594 = `x0<<16 | clip.y` → 1598 = `W32<<16 | clip.h` → HOST_DATA0 へ全部の語。GMC の bit 14 は立てない。`x0` は負になり得る (左の切り抜きが byte の途中の時)。座標は 16 bit の符号つきなので (N)、x・y をそれぞれ `& 0xffff` してから詰める。
- 切り抜き (16ec・16f0) は GMC の bit 3 を立てた命令にだけ効くので、後で戻さない。bit 3 を立てる命令は必ず 2 つとも書く。

**読み戻し (`r128_2d_readback(ex, kbuf)`)**
- 出す先は `kbuf + y × op->pitch` に `op->sw × 画素の byte 数`、y = 0〜`op->sh − 1`。
- 元の面の全体が窓に入る時: `r128_idle(100 ms)` → `vram + gpu_off + (op->sy + y) × pitch + op->sx × 画素の byte 数` から読む。
- はみ出す面: 帯 = `0x40000 ÷ 元の pitch` 行 (切り捨て)。帯ごとに、COPY の語で作業域 (位置 `R128_WORK_BASE`、1 行は元と同じ) の (0, 0) へ写す → `r128_idle(100 ms)` → 作業域の行 `row` の頭から `op->sw × 画素の byte 数` だけを、`kbuf + (済んだ行 + row) × op->pitch` へ写す (間の byte には触らない)。作業域の p_o は `(元の 1 行の画素 ÷ 8)<<21 | R128_WORK_BASE>>5`。
- 番号は `r128_idle` の物をそのまま返す。

#### 完了 (fence) とリセット

**完了 (fence)**
- R/r128_2d.c に static 3 つ: `emitted` (最後に送った番号)、`done` (済んだ番号)、`failed` (失われた番号)。初めは全部 0。
- `r128_fence_emit(v2, dl_us)`: type 0 (15e0, 1) と `v2` の 2 語を `r128_send`。0 なら `emitted = v2`。`dl_us` は使わない。
- `r128_fence_state(completed, failed_upto)`: `done == emitted` か `failed == emitted` なら装置を見ない。ほかは 15e0 を直に読み、`emitted` と同じで `r128_idle(0)` が 0 なら `done = emitted`。`*completed = done`、`*failed_upto = failed` で 0。**番号が途中まで届いていても、idle になるまで `done` は進めない** (画素のキャッシュが残るため)。
- `r128_fence_wait(v2, dl_us)`: `(i32)(done − v2) ≥ 0` なら 0。`(i32)(failed − v2) ≥ 0` なら IO。ほかは `r128_idle(dl_us)`。0 なら `done = emitted` で 0。ほかの番号はそのまま返す。
- `r128_engine_reset()` は `failed = emitted` だけを書く。**`done` は進めない**: 中核 (V/`fence.c` の `record_failure`) は「済んだ番号の次から `failed_upto` まで」を失敗と数えるので、`done` も進めると失敗が 0 件になる。

**リセット**

- `r128_engine_pulse()`: HW §16 の手順だけ。0184 に `rd | 0xff` を書き bit 31 = 0 を 100 ms まで待つ (切れても進む) → 0008 を控える → PLL 0f (MCLK_CNTL) を読んで控え、`| 0x00030000` を書く → 00f0 を読んで控え、`| 1` を書いて読む → `& ~1` を書いて読む → PLL 0f を戻す → 0008 を戻す → 00f0 を戻す → `r128_2d_defaults()`。送りには触らない。
- `r128_engine_reset()`: 今の送り方を先に止める。CCE の PIO と輪は `halt` (07fc = 0 → 0704 = 0x08000000 → `r128_engine_pulse()`)、MMIO は `r128_engine_pulse()` を直に。CCE の方式の間は描画のレジスタの直書きが効かない (HW2 §1.8) ので、この順でないと既定が書けない。続けて `failed = emitted` → 今の送り方を「無し」にして `r128_send_start()`。その番号を返す (0 でなければ IO)。15e0 は書き直さない (次の番号が届けば上の式が合う)。microcode は選び直しの中で入れ直す。送り方が下がっても能力は取り直さない (`check` と `gart_bind` が NOSYS と答える)。
- `r128_2d_defaults()` は上の「描画の既定」を直に書き、今の役 `r128_role` (0 = 2D、1 = 拡大、2 = 3D。R/r128_2d.c に置く extern の変数) を 0 に戻す。呼ぶのは `r128_mmio_start` と `r128_engine_pulse` の 2 か所だけ (CCE が動いている間に直書きをしない)。

#### 送りの始め・止め・能力と heap

**送りの始め・止め**

- 送り方は表 1 つ (`struct r128_sender`: `start`・`send`・`idle`・`halt`・`hostdata`) で、MMIO (`r128_mmio`、R4a-1)・CCE の PIO (`r128_cce`、R4b)・輪 (`r128_ring`、R4c) の 3 つ。呼ぶ側は前面の `r128_send_start`・`r128_send`・`r128_idle`・`r128_send_stop`・`r128_hostdata` (R4a-1) だけを使う。
- `r128_send_start()`: 今の送り方があれば何もしないで 0。無ければ `r128_ring` → `r128_cce` → `r128_mmio` の順に `start` を呼び、0 を返した物を今の送り方にする (NOSYS は次へ)。`r128_mmio_start` は `r128_2d_defaults()` を書いて 0 (必ず通る)。
- **`r128_send_start()` を呼ぶのは `r128_mode_light()` の末尾と `r128_engine_reset()` の 2 か所だけ**。点灯は、v1 の `init`・v2 の `mode_set`・`r128_mode_switch` の失敗の道の全部が通る。
- **どこまで始めるかを起動の設定で選べる** (実機の切り分け用、2026-12-28)。`/etc/system.cfg` の整数 `RAGE128_STEP`: 1 = `r128_mmio` だけ、2 = `r128_cce` まで、3 = `r128_ring` まで、4 = 帰線の割り込みまで (既定。無い時とほかの値も 4)。`pm_rage128_load` が読んで `rage128_context.step` に入れ、`r128_send_start` は上の段の送り方を飛ばし、`r128_irq_start` は 4 の時だけ始める。LOG に `[rage128] step=N`、割り込みは `vblank irq=N ok`・`vblank irq none`・`vblank irq no line`・`vblank irq=N register rc=…` のどれか 1 行。3D の能力は CCE が要るので 2 以上。
- `r128_send_stop()`: 今の送り方が無ければ 0。あれば、その `idle(100 ms)` を直に呼ぶ → 0 なら `r128_fence_state` を 1 回呼ぶ (止める前に済んだ番号を `done` に入れる。止めた後は聞けない) → `halt` → 今の送り方を「無し」に。`idle` か `halt` が 0 でなければ IO を返す (送り方は「無し」にする)。`r128_mmio_halt` は何もしないで 0。
- `r128_send_stop()` を呼ぶのは、再起動の前の口 (§8.6) のほかに 3 か所: 後端の `stop` (R4a-1)、v1 の `init` の頭 (R4a-1)、`r128_mode_switch` の頭 (R4b。今の行と同じで何もしない時は呼ばない)。層の止めは中核が先に済ませるので、後端の `stop` からは呼ばない。v1 の `shutdown` は空のまま。
- v1 の `init` (R4a-1): 影の検査の後、最初に `r128_send_stop()` (番号は見ない)。`init` は GUI を閉じるたびに来るので、2 回目からは CCE を止めてから CONFIG_CNTL を書く形になる。
- `r128_send_kind()`: 今の送り方。0 = 無し、1 = MMIO、2 = CCE の PIO、3 = 輪。
- `r128_send` に渡す語は**包みの切れ目で終わる**事 (PIO が奇数を type 2 で埋めるため)。n は 4097 まで。送り方が無ければ IO。`r128_mmio_send` は type 0 だけを解き、ほかの包みは IO。

**止める口は 3 つあり、名を分ける。**

- 後端の口 `GfxBackendV2.stop` = r128_v2.c の static `stop`。中核が喪失と切り離しの時に呼ぶ。中は `r128_irq_stop()` (R5 から) → `r128_send_stop()`。止められなかった時だけ IO を返し、中核が LOST_HELD にする。
- 層の口 `layer_io.stop` = `r128_layers` の `layer_stop` (R3)。中は `r128_cursor_stop` (R3) と `r128_overlay_stop` (R6)。
- 送信側 = 前面の `r128_send_stop()` と、送り方ごとの `r128_mmio_halt`・`r128_cce_halt`・`r128_ring_halt`。**送信側では `stop` という名を使わない** (表の欄は `halt`)。

**能力 (`r128_2d_caps`) と heap**
- `caps2d_hw` に FILL・COPY・MONO・HOSTDATA・READBACK。`fmt_render2d` と `fmt_surface` に INDEX8・RGB565・XRGB1555・ARGB1555・XRGB8888・ARGB8888。`pitch_align` = 32、`offset_align` = 32、`scanout_align` = 32、`max_w` = OF の幅、`max_h` = OF の高さ × 2 (縦の巻きの鏡の面が 2 倍の高さ)、`vram_bytes` = CONFIG_MEMSIZE (00f8) の値、`fence_hw` = 1。`exact` は触らない。
- `r128_heap_range`: `*base` = `R128_HEAP_BASE`、`*size` = `vram_bytes − R128_HEAP_BASE − 0x1000`、`*phys` = 文脈の `bar0` (heap の頭でなく **VRAM の位置 0 の物理**。中核が `gpu_off` を足す)。`vram_bytes` が `R128_HEAP_BASE + 0x1000` 以下なら NOSYS。
- `r128_surf_alloc`: 置き場が VRAM で `gpu_off` が 32 の倍数なら 0 (台帳は持たない)、GART は 0、ほかは INVAL。`r128_surf_kva`: 面の全体が窓に入れば `vram + gpu_off`、入らなければ NOSYS。
- **口**: `check` は FILL・COPY・MONO・HOSTDATA・READBACK を、全幅でも 1 画素でも HW と答える (裏を VRAM に置く条件)。v1 の `direct_ops` は書かない (v1 のアプリは CPU で影に描き、写すだけ)。

#### 画面の裏と走査の面 (R4a-2)

**画面の裏と走査の面 (r128_draw.c・r128_v2.c、R4a-2)**

`display_provider.c` の rage128 の行は `scan_pool = GFX2_POOL_VRAM`。中核 (`prepare_backing`) が VRAM の裏を作って `screen_bind` に渡し、描画は裏へ、`present` で裏から前面へ写す。1920x1200x32 も一覧に出る (§7.1)。

- **前面** = R/r128_draw.c の `static struct gfx2_surf front` の 1 つ。今カードが出している面を、`pool` = VRAM・`w`・`h`・`fmt`・`pitch`・`bytes`・`gpu_off` で持つ。内蔵の走査も同じ形で表す (`gpu_off` = 0、`pitch` = `scan_pixels(行) × 画素の byte 数`)。描く時は `ex.dst = &front` でそのまま渡せるので、内蔵だけの枝は作らない。
- `void r128_front_show(u32 wait)`: `front` をカードに出す。**022c・0224・`pm_scan_view` を書くのはこの関数だけ** (例外の行の §7.4 を除く)。順: 022c の新しい値 (`1 行の画素 ÷ 8`) が今の値と違えば `wait` を 0 にして 022c を書く → `r128_flip_arm(front.gpu_off, wait)` (R5。0 = 預けた、NOSYS = 古い預かりを消した) → NOSYS なら 0224 = `front.gpu_off` を直に書く (縦の巻き (SC5) の間は、位置に `mirror_row × front.pitch` を足す) → `pm_scan_view` = `front` の値 (VA は面の全体が窓に入れば `vram + gpu_off`、入らなければ NULL。`offset_reg`・`builtin` は変えない)。
- `r128_mode.c` の `program` と `r128_v1.c` の `init` は 0224 と 022c を書かない (0228 = 0 は書く)。モードの切り替えに失敗して前の行を書き戻した時も、走査の位置が 0 に落ちず、前の面のまま出る。
- `r128_scan(src, pitch)` (8 bit の行だけで呼ぶ): `front` = 今の行の内蔵の走査 → 全行を前面へ書く (下の「RAM から」) → `r128_front_show(0)`。
- `validate`: 共通の条件 (今の `state`・`fmt`・`w`・`h`・`pitch`・`bytes`) に加え、SYSMEM は「8 bit の行で `kva` がある」、VRAM は「`gpu_off` が 32 の倍数で、1 行が 8 画素の倍数」(`kva` は見ない)。ほかの置き場は INVAL。
- `flip`: VRAM の面なら `r128_front_set` (`front = *s` の上の欄だけ → `r128_front_show`。帰線を待つ形は §8.7)。写さない。SYSMEM の面なら今の `r128_scan`。`mode_set` は今のまま `flip` を呼ぶ。幅 800 の VRAM の面は 1 行が 64 画素の倍数にならない。
- `screen_bind`: GF/gf_draw_bind.c の `bind_screen` と同じ形。`kmalloc` した `struct r128_screen { struct gfx2_surf *surf; struct gfx2_surf ram; }` を持ち、**先に `out->backing` を読む**。あれば `surf` = それ、無ければ `ram` を `gfx2_sysmem_alloc` で取って `surf = &ram`。最後に `*out` を 1 度に書く: `ctx`、`backing` = 読んだ値、`display_fmt` = `transfer_fmt` = `m->fmt`、`draw` = `surf` の w・h・fmt・pool・pitch・bytes・gpu_off と `kva` (RAM の時だけ、VRAM は NULL)。`out` は `kmemset` しない (渡された裏が消える)。`r128_release` は `ram` を使った時だけ `gfx2_sysmem_free`、続けて `kfree`。借りた裏は中核が返す。import に `kmalloc`・`kfree`・`gfx2_sysmem_alloc`・`gfx2_sysmem_free`。
- `screen_rows(ctx, write, r, p, pitch)`: 裏が RAM なら今の写し。VRAM なら読み = `r128_2d_readback`、書き = 下の「RAM から」と同じ HOSTDATA。
- `present(ctx, r)`: 裏が VRAM なら前面への COPY → `r128_idle(100 ms)` (GeForce と同じに、写し終わってから返す)。裏が RAM なら下の「RAM から」。
- `front_row(ctx, x, y, n, p)`: 下の「RAM から」で 1 行。**`ctx` は見ない** (文字の画面は NULL を渡す)。
- v1 の `r128_present`: 前面が 8 bit の時だけ、影から「RAM から」で。違えば今のまま何もしないで 0。
- **RAM から前面へ書く口**は 1 つ (`present`・`front_row`・`r128_scan`・`r128_present` が使う)。HOSTDATA の `r128_2d_emit` で返す。窓に入る面は CPU が書く前に待ち、写しの後に同期する。窓の外は画素を送り切って返す。後の COPY は同じ列で進み、CPU が VRAM を読み書きする時はその手前で待つ。
- 前面へ書く口 (`present` の COPY も) は頭で、`pm_scan_view.va` が `front` から出る VA と違えば `r128_front_show(0)` を呼ぶ (例外の行が内蔵の走査へ替えた後の戻し、§7.4)。
- 上の口が作る `struct gfx2_exec` と `GFX2_Op` は、**呼ぶたびに 0 で初期化した自動変数**に入れる。`op->dst`・`op->src`・`fence` は 0。

| 口 | `ex` | `op` |
|---|---|---|
| `present` (裏が VRAM) | `dst` = `&front`、`src` = 裏、`clip` = 矩形、`planemask` = 全部 | COPY、`rop` = 0xCC、`dx` = `sx` = `clip.x`、`dy` = `sy` = `clip.y`、`dw` = `sw`、`dh` = `sh` = 矩形の大きさ |
| RAM から前面へ | `dst` = `&front`、`clip` = 矩形、`cpu` = 矩形の左上の画素、`cpu_pitch`、`planemask` = 全部 | HOSTDATA、`dx`・`dy` = 矩形の左上、`dw`・`dh` |
| `screen_rows` の書き | 同じで `dst` = 裏 | 同じ |
| `screen_rows` の読み | `src` = 裏 | READBACK、`sx`・`sy`・`sw`・`sh` = 矩形、`pitch` = 渡された 1 行 |
| `child_defaults` の黒 | `dst` = `&front`、`clip` = 全面、`planemask` = 全部 | FILL、`rop` = 0xF0、`fg.v` = 0、`dw`・`dh` = 全面 |

- **子の画面** (`child_defaults`、r128_v1.c): 中核 (`rebind_child`) は親の走査を出したままこの口を呼ぶ。影を 0 で埋める → 前面を FILL で黒 → `r128_idle(100 ms)` → `r128_enter()` → 0 (GeForce の `geforce_clear_fronts` と同じ)。**`r128_scan` を呼ばない**: 16・32 bit の行で内蔵の走査へ全行を書くと heap を壊す。今の `clear()` (影と `r128_scan`) は v1 の `init` だけが使う。
- r128_draw.c の表の `.check_native`・`.run_native` は今の static のまま。裏が VRAM なら中核が後端の `check`・`emit` を使うので、足す物は無い。
- `console_text.c` の `fault_line` の VA = NULL の枝 (§7.4)、V/`lock.c` と `.vram_map_attr` (§7.2)、U/`context.c` の裏の置き直し (§7.1)。

- 縦の巻き (0224 をずらす公開の口、U164) は、[SCROLL_DESIGN](../gui/SCROLL_DESIGN.md) §5・§6 (SC5)。`r128_draw.c` の `origin` が持つ (`gfx2_mirror_new`・`gfx2_mirror_drop` を使う)。
- 失敗: リセット 1 回 → IO。走査には触らないので文字は出る。
- 実機 (R4a-1): 画面・文字・GUI が今と同じ (GUI を閉じて開き直しても)。今の入口で VRAM の面を使う物は無いので、2D の絵が合うかは R4a-2 で見る。
- 実機 (R4a-2) で最初に見る点: (0) `hal_test` が `expected` = HW で通る。(1) 左右で形の違う字。8 の倍数でない x と、切り抜きで左が欠ける位置。(2) 赤・緑・青の塗りと、色の絵の写しの向き。(3) 窓を重なる向き (左上・右下) へ動かす。続けて一覧を送り、1024x768x32 と、窓の外の道を通る 1920x1200x32 の両方で色と位置を見る。800x600 の 3 つの深さで絵が斜めに崩れない事。(4) 32 bit の GUI から全画面のアプリを起こして戻る。(5) アプリを例外で落とし、文が読め、その後 GUI が続く。(6) `gfxmode test` で大きい行どうしを替えた後も窓の動きが遅くならない。

### 8.6 R4b CCE の PIO、R4c PCI GART の輪
#### microcode と始動の確かめ

- **microcode**: F の 256 組を `r128_microcode.h` に、F の頭書き (著作権と MIT の文) ごと置く。元の形のソースが無い事と出所を `docs/decisions/ppc/rage128/` に書く。入れる関数は `r128_cce_microcode()` の 1 本 (R4b と R4c が呼ぶ): 07d4 = 0 → 256 回、07dc = 組の 1 語目・07e0 = 2 語目。
- CCE が動いている間は**描画のレジスタを直に書かない**。直に触ってよいのは、表示の側 (CRTC・色・カーソル・割り込み・重ね合わせ)、15e0・15e4 の読み、0184 の掃き、07b8・0710 の読み、0714 の書き。
- **始動の確かめ**は GUI_SCRATCH_REG1 (15e4) を使う (15e0 は fence の番号なので触らない)。始める前に 15e4 = 0 を直に書き、始めた後に type 0 (15e4, 1) と 0x52313238 の 2 語をその送り方の `send` で送り、15e4 が同じ値になるのを 100 ms まで読む。QEMU の ati-vga (CCE が動かない見込み) と、初回の見分けのため。
- 始動の中の idle は `r128_mmio_idle(50 ms)`。確かめの `send` は送り方の関数を直に呼ぶ (前面の `r128_send` は使わない) ので、切れても (TIMEOUT) リセットには入らず、`start` が NOSYS を返して次の送り方へ行く。

#### R4b: CCE の PIO

**R4b (CCE の PIO、K の PIO の道)**

- `r128_cce_start()`: `r128_mmio_idle(50 ms)` (切れたら NOSYS) → `r128_cce_microcode()` → `r128_engine_pulse()` → 15e4 = 0 → 0704 = 0x18000000 → 07f0 を読む → 07fc = 0x40000000 → 確かめ。通れば 0 と `[rage128] cce pio ok`。通らなければ `r128_cce_halt()` して NOSYS と `cce pio none`。
- `r128_cce_send(words, n)`: 呼び出しごとに空きを 0 から始め、2 語に足りない時だけ PM4_STAT (07b8) の下位 12 bit ≥ 2 を待つ (100 ms)。読んだ空きから 2 を引き、1000 に先の語、1004 に次の語。n が奇数なら最後の 1004 に 0x80000000。
- `r128_cce_idle(dl_us)`: 07b8 の下位 12 bit ≥ 192 かつ bit 16 = 0 かつ bit 31 = 0 → 0184 の掃き (§8.5 と同じ。`dl_us` = 0 の時の決まりも)。
- `r128_cce_halt()`: 07fc = 0 → 0704 = 0x08000000 → `r128_engine_pulse()`。0 を返す。
- `r128_cce_hostdata(ex)` は `ex->op->op` で色と 1 bit の字に分ける。語の束は §8.5 の `r128_words` を使う。色 (F `r128_cce_dispatch_blit`): 行の単位で包みに分ける。1 つの包みの行数 = min(残り, `16352 ÷ (clip.w × 画素の byte 数)`)、語数 = `(clip.w × 行数 × 画素の byte 数 + 3) ÷ 4` (4088 語まで)。包みごとに `r128_send` を 3 回: (1) type 0 (1748, 1)・7。(2) `0xC0009400 | (語数 + 6)<<16`、`0x73CC30F2 | 形式<<8`、p_o(先)、0xffffffff、0xffffffff、`y<<16|x`、`行数<<16|w`、語数、データ。(3) type 0 (1748, 1)・3。データは §8.5 の「行の切れ目なしの列」を包みごとに頭から。
- 同じく 1 bit の字 (包みは (2) だけ。(1) と (3) は送らない): 行数 = min(残り, `4087 ÷ (W32 ÷ 32)` (包みの頭が 10 語で、置き場は 4097 語))。(2) の包みは `0xC0009400 | (語数 + 8)<<16`、`0x33CC00FA | 形式<<8` (背景を描かない時は `| 0x1000`)、p_o(先)、`clip.y'<<16 | clip.x`、`(clip.y' + 行数 − 1)<<16 | (clip.x + clip.w − 1)`、`fg.v`、`bg.v`、`clip.y'<<16 | (x0 & 0xffff)`、`行数<<16 | W32`、語数、データ (`clip.y'` はその包みの頭の行)。**先の p_o と切り抜きの両方を持つ並びは手本に無い** (F は p_o だけ、XO は切り抜きだけ。HW2 §1.7 の「欄の有無は GMC の bit で決まる」から組んだ)。実機で字が崩れたら、CCE の間の MONO を `r128_2d_check` で NOSYS にする (中核が CPU で描いて色の HOSTDATA で送る)。

#### R4c: PCI GART の輪

**R4c (PCI GART の輪、F `r128_cce_init_ring_buffer`・`r128_do_cce_start`)**

- 輪は 16384 語 (64 KB) + 後ろの複製 32 語。GART の表は 8192 語で、番号 0〜16 が輪の 17 頁、17 から先がアプリの面。番号 17 から先は機種の側が起動の時に 0 にし、部品は始動のたびに消さない (結んだ面を、止めて始め直す時に失わない)。
- `r128_ring_start()`: 文脈の `ring`・`gart`・`dma_sync`・`bus_master` のどれかが NULL なら NOSYS。順 (F と同じ並び): `r128_mmio_idle(50 ms)` (切れたら NOSYS) → `bus_master(1)` (0 でなければ NOSYS) → 0a18 に `rd | 0x00E00000` → 017c = 0 → 表の 0〜16 に `ring_phys + i × 4096` を LE で書き `dma_sync(gart, 68, 1)` → 017c = `gart_phys` → 0700 = 0x02000000 → 0714 = 0 → 0710 = 0 → 書き位置 = 0 → 0708 = 0x02020204 → 07f0 を読む → 0030 に `rd & ~0x40` → `r128_cce_microcode()` → `r128_engine_pulse()` → 15e4 = 0 → 0704 = 0x2800000d → 07f0 を読む → 07fc = 0x40000000 → 確かめ。通れば 0 と `[rage128] ring ok`。通らなければ `r128_ring_halt()` して NOSYS と `ring none`。
- `r128_ring_send(words, n)`: 空き = `(rd(0710) − 書き位置) & 16383`、0 なら 16384。`空き > n` になるまで待つ (満杯にしない。100 ms)。語 i を `ring[(書き位置 + i) & 16383]` に LE で置き、置いた番号が 32 未満なら `ring[16384 + 番号]` にも置く。`dma_sync(…, 1)` を、書いた範囲 (終わりをまたぐ時は 2 つ) と、複製を書いた時は `ring + 16384` の 128 byte に。書き位置 = `(書き位置 + n) & 16383` (この値に bit 31 は混ぜない) → 0714 = 書き位置 → 0714 を読む。
- `r128_ring_idle(dl_us)`: 0714 = `書き位置 | 0x80000000` (F `r128_do_cce_flush`) → `rd(0710) == 書き位置` かつ `r128_cce_idle` と同じ 3 条件 → 0184 の掃き。
- `r128_ring_halt()`: `r128_cce_halt()` → 0714 = 0 → 0710 = 0 → 書き位置 = 0 → 0030 に `rd | 0x40` → `bus_master(0)`。`bus_master` が 0 でなければ IO。017c と表はそのまま残す。
- 画像と字の送りは `r128_cce_hostdata` をそのまま使う (表 `r128_ring` に結んである)。
- **アプリの GART の面**: `r128_gart_bind(ctx, pfn, n, gpu_off)` は、輪が今の送り方 (`r128_send_kind()` = 3) でなければ NOSYS。`r128_idle(100 ms)` の後、表の番号 17 から「0 が n 個続く最初の所」を探し (無ければ NOSPC)、`pfn[j] << 12` を LE で書いて `dma_sync` し、`*gpu_off = 番号 << 12` (GART の頭からの byte。輪の 17 頁を含む数え方)。`r128_gart_unbind(ctx, gpu_off, n)` は `r128_idle(100 ms)` (送りを止めた後は 0 を返すので、そのまま外せる) の後、その n 個を 0 にして `dma_sync`。カードから見た番地は `r128_card_addr(面)` = 0x02000000 + `gpu_off` (§2 の 5 の 1 関数)。
- `caps.gart_bytes` = 輪が今の送り方なら `(8192 − 17) × 4096`、違えば 0。`gart_pfn_limit` = 0x1000 (16 MB)。面の掃きは共通の側 (3D の H3)。
- **能力の答えを取り直す**: `gart_bytes`・`tier3d_now`・`vblank_irq` は送り方と割り込みで決まり、それが決まるのは点灯の時。`r128_mode_light` の末尾を 点灯 → `r128_send_start()` (R4a-1) → `r128_irq_start()` (R5) → `gfx2_active()` が自分のアダプタなら `gfx2_caps_refresh` の順。`r128_mode_light` は `init`・`mode_set`・切り替えの失敗の道の全部が通るので、置く所はここ 1 つ。アダプタがまだ無ければ呼ばない (登録の時に中核が `caps` を呼ぶ)。
- **再起動の前に止める**: R/r128_send_ring.c に `static struct reboot_hook hook` と `static int r128_reboot(void *)` (`r128_irq_stop()` → `r128_send_stop()` の番号を返す) を置き、輪が初めて立った時に 1 回だけ `hook.run = r128_reboot` を入れて `sys_register_reboot(&hook)` (import に足す)。PIO と MMIO だけの時は登録しない (バスの主になっていない)。
- 実機: 起動ログの `cce pio ok`・`ring ok`。R4a-2 と同じ操作で絵が同じ。CCE の間のモード替えとカーソル。GART の面を結ぶ・外す・結び直す (§12)。

### 8.7 R5 割り込み
- 線: 文脈の `irq` (§3)。0xff なら割り込み無しで動く。
- `r128_irq_start()` は `r128_mode_light` が毎回、`r128_send_start()` の後に呼ぶ (§8.6 の「能力の答えを取り直す」)。機種の側は `pm_mpic_line_add` が負を返したら `irq` を 0xff にする。もう動いていれば 0。`RAGE128_STEP` が 1〜3 なら試さず NOSYS。4 で `irq` = 0xff・登録の失敗・下の「進まない」のどれかなら、以後は NOSYS (その起動の間は試さない)。起動ログは `vblank irq no line`・`vblank irq=<番号> register rc=<番号>`・`vblank irq none`・成功の `vblank irq=<番号> ok` で区別する。順 (F `r128_driver_irq_preinstall`・`r128_enable_vblank`): 0040 に `rd & ~1` → 0044 = 1 → `irq_register(irq, irq_handler, NULL, IRQ_F_SHARED)` (0 でなければ NOSYS) → 0040 に `rd | 1` (F は全部を上書きするが、bit 0 だけ替える) → 数が進むのを 100 ms まで `idle_wait_step` で待つ。進まなければ `r128_irq_stop()` して NOSYS、起動ログに `[rage128] vblank irq none`。
- 手続き `static int irq_handler(unsigned int irq, void *arg)` (`irq_handler_fn` の型): 0044 を読み、bit 0 が 0 なら `IRQ_NONE`。立っていれば 0044 = 1 → 0044 を 1 回読む → 預かった flip があれば 0224 = その位置、預かりを消す → 数を 1 増やす → `IRQ_HANDLED`。
- `r128_irq_stop()`: 動いていなければ何もしない。0040 に `rd & ~1` → `irq_unregister` (登録と同じ引数) → 預かった flip があれば 0224 に書いて消す。
- 後端の `flip` (VRAM の面): `GFX2_FLIP_VBLANK` のほかの `flags` があれば NOSYS。`r128_front_show(flags に GFX2_FLIP_VBLANK があれば 1)` を呼ぶ (`r128_front_set` 経由)。`front` と `pm_scan_view` は預けた時点で新しい面にしてよい (前の面の返却は中核が `flip_done` まで待つ)。022c が替わる時は預けない (§8.5)。
- `r128_flip_arm(offset, wait)`: 先に前の預かりを消す。`wait` が 0 か割り込みが動いていなければ NOSYS (呼び手が 0224 を直に書く。直に書いた後に古い預かりが上書きする事は無い)。ほかは「位置と今の時刻 (`now_us`) → 旗」の順に置いて 0 (旗を最後にするので、割り込みは止めなくてよい)。手続きが取る時は「旗を消す → 0224 に書く」。呼ぶのは `r128_front_show` だけ。
- `r128_flip_done(ctx, head, retired_sid)`: 預かりが無い (手続きが書いた・直に書いた) → `*retired_sid = 1` で 0。預かりが残り 50 ms 経った → その場で 0224 に書いて消し、`*retired_sid = 1` で 0。ほかは `*retired_sid = 0` で 0。**中核 (`gfx2_flip_poll`) は 0 かどうかだけを見る**ので、済んだ印は 1 を入れる。
- `r128_vblank_wait(ctx, head, after, dl_us, seen)`: どちらの道でも、初めに 数 ≠ `after` なら `*seen` = 数で 0。割り込みが動いている時は min(`dl_us`, 50 ms) まで `idle_wait_step` で眠り、進まなければ TIMEOUT (`*seen` は書かない。GeForce と同じ番号)。動いていない時は 0044 = 4 (bit 2 を消す) → bit 2 が立つのを同じ上限で待ち (X `R128WaitForVerticalSync`)、立ったら数を 1 増やして `*seen` = 数で 0、切れたら TIMEOUT。
- 割り込みが来なくなった時の戻りは上の 2 つ (`flip_done` の 50 ms と `vblank_wait` の上限) で、tick の口は足さない。
- `caps`: `flip_vblank` = 1、`vblank_irq` = 割り込みが動いていれば 1。
- import: `irq_register`・`irq_unregister`。
- 実機: 1 秒の数が 59〜61。全画面の flip で裂けない。

### 8.8 R6 重ね合わせ (YUV)
- 初期化・計算・書く順は HW2 §3.2〜3.4 (式は X `R128DisplayVideo422`・`420`、形は H)。ここは HW2 に無い決まりだけを書く。
- **記号**: W・H = `params.src.w`・`.h`、DW・DH = `params.target.w`・`.h`、箱 = `c->box` (切った後の見える矩形)。`h_inc`・`v_inc` は切る前の W・H・DW・DH から出す。L = `(src.x << 16) + (box.x − target.x) × (W << 16) ÷ DW`、T = `(src.y << 16) + (box.y − target.y) × (H << 16) ÷ DH` (64 bit で計算)。0400 = `box.x | box.y<<16`、0404 = `(box.x + box.w) | (box.y + box.h)<<16`。
- **ecp**: 今の行の画素の周波数 = `r128_mode_timing(r128_mode_now())->khz`。書くのは今ある `r128_ecp(khz)` (PLL の 08 番の bit 8-9。MMIO の 0008 ではない)。OF の行はモードの設定を通らないので、`display` でも呼ぶ。`double_scan` の行は `v_inc = (H << 19) ÷ DH`。
- **面と平面** (`gfx2_video_planes` の形): YUY2・UYVY は `frame[0]` の 1 枚 (XRGB8888 の面で幅は (w+1)/2)。0460 = `frame[0]->pitch`、位置 = `frame[0]->gpu_off + (T >> 16) × pitch + ((L >> 16) & ~7) × 2`、0440 = 位置 & ~15。I420・YV12 は Y = `frame[0]`、U = `frame[fmt == YV12 ? 2 : 1]`、V = 残り。0460 = Y の pitch、0464 = U の pitch、0440 = `Y の gpu_off + (T >> 16) × pitch + ((L >> 16) & ~15)`、0444 = `(U の gpu_off + (T >> 17) × U の pitch + ((L >> 17) & ~15)) | 1`、0448 = V で同じ式。画像の幅 (0494〜049c の式の「幅」) は `c->w`。NV12 は SW。**big endian でも byte は入れ替えない** (面は LE のバイト列)。
- `check`: `params.fmt` が YUY2・UYVY・I420・YV12、W・H と画像の幅 (`c->w`) ≤ 2048、`DW × 16 ≥ W`、`DH × 16 ≥ H`。`frame[0]` がある時はさらに、使う平面の全部が VRAM、`gpu_off` が 16 の倍数、pitch が 16 (4:2:0 の Y は 32) の倍数、U と V の pitch が同じ。合えば `*how = GFX2_HOW_HW`、合わなければ `GFX2_HOW_SW`。どちらも 0 を返す。`params.filter` は見ない (補間は装置の既定。CPU の道の最近傍と見え方が少し違う)。
- **印**は R/r128_overlay.c の static 2 つ: 「出ている」と「錠を持った」。`r->device_res` では見分けられない (`layer_prepare` が先に 2 を入れ、中核は動画の `device_res` を候補ごとに 0 から始める)。ここでは `device_res` に触らない。
- **`prepare`**: 「出ている」が 0 の時だけ HW2 §3.2 の表を書く (0420 = 0x80000000 → 0408 = 0 → 0470 = 0 → 04a0 = 0xf → 04e0 = 0x00101000 → 04f8 = 0)。「錠を持った」が立っていれば、そのまま 0 (断られた候補の後に `release` が来ない事がある)。続けて 0410 = 1 を書き、bit 3 を 20 ms まで待つ。立てば「錠を持った」を立てて 0。切れたら 0410 = 0 を書いて NOSYS → SW。
- **`display`** (失敗は LOST になるので、書いて外すだけ): 錠を持っていなければ自分で 0410 = 1 と 20 ms の待ち (番地だけの更新は `prepare` を通らない。切れたら 0410 = 0 を書き、何も替えずに 0 を返す = 1 枚飛ぶ)。持っている時、前の `display` の控えと `params`・`box`・形式・pitch・大きさが同じなら、面の番地が替わった時に 0440・0444・0448 だけを書く。違えば ecp → HW2 §3.4 の 2〜13 → 鍵 → 14 (0420)。最後に 0410 = 0、「錠を持った」を消し、「出ている」と `r->issued = 1` を立てる (`issued` が無いと中核は番地だけの更新をしない)。
- **鍵**: `key_mode` = 1 は 04ec = `key`、04f0 = 深さの bit (8 bit = 0xff、16 bit = 0xffff、32 bit = 0x00ffffff)、04f4 = 0x50。`key_mode` = 0 は 04f4 = 0 (画面の側を常に負けにする名の値。手本に使った例が無い)。実機で映像が出なければ、`check` が `key_mode` = 0 を SW にする。
- `stop`: 「錠を持った」が立っていれば 0410 = 0 と印を消す。0420 = 0 (X `R128StopVideo`)、「出ている」を消す。`release`: 「錠を持った」が立っていれば 0410 = 0 と印を消すだけ (面は借り物)。
- カーネルが止まった時の表示は、文の前に 0420 = 0 を書く (`scan_view.overlay_reg`。鍵の無い動画は画面より上に出る)。
- モード替え: 切る → 計算し直す → 出す (ecp と `v_inc` が行で変わる)。
- 実機: YUY2 の等倍 → 拡大 → 4:2:0。窓を動かす・隠す・閉じる。1920x1200 で元が大きい時に乱れたら、その大きさを `check` で断る。
- `display` は、出ている動画の面の番地を替えた時だけ、錠を外した後、次の垂直の戻りまで待ってから返す。番地が同じなら書かず、待たない (カーソルを動かすたびにここへ来る) (R5 の数、無ければ 0210 を読む。上限 20 ms)。返った時、前の面はもう使っていない (GFX3D_DESIGN §4.4)。動画の `check` は `frame[]` でなく `params.fmt` で判定する (能力の問いは面なしで来る)。

### 8.9 R7 拡大・α・鍵・合成 (K `R128DisplayVideo`)
**受ける物 (`r128_scale_check`。ほかは NOSYS で CPU へ)**

- 共通: 先と元は VRAM、`gpu_off` は 32 の倍数、先の 1 行の画素は 8 の倍数、元の 1 行の画素は 8 の倍数。先の形式は RGB565・XRGB1555・ARGB1555・XRGB8888・ARGB8888 (INDEX8 は NOSYS)。1 行の画素 = `pitch ÷ 画素の byte 数` (YUY2・UYVY は 2 byte)。元の形式と 1a20 の値: ARGB1555・XRGB1555 = 3、RGB565 = 4、XRGB8888・ARGB8888 = 6、YUY2 = 11、UYVY = 12 (K の使い方。X の名前は逆)。`planemask` が全部。`rop` は STRETCH だけ 0xCC を求め、ALPHA では見ない (公開の口が 0 に決めている)。元の幅・高さは 2048 まで。
- 元に α が無く先に α がある時は NOSYS。ALPHA_PIXEL の無い ALPHA も先に α があれば NOSYS (CPU は先の α を 255 にする)。能力の問いと描画で同じ判定を使う。
- **切り抜きの端数**: `(clip.x − dx) × sw` が `dw` で割り切れ、`(clip.y − dy) × sh` が `dh` で割り切れる時だけ受ける。違えば NOSYS (中核が CPU の道で描く)。途中の端数から始める手順が手本に無く、捨てると窓が隠れた時に絵が 1 画素ずれるため。切り抜きが無ければいつも通る。
- 元と先が同じ面で矩形が交わる時は NOSYS (向きを逆にする手順が無い)。交わらなければ受ける。
- STRETCH: `flags` は CLIP と FILTER だけ (SRCKEY・DSTKEY は NOSYS)。FILTER があれば双線形 (1a00 の bit 8 = 0)、無ければ最近傍 (bit 8 = 1)。
- ALPHA: `fg.x & 255` = 255 の時だけ。ALPHA_PIXEL があれば元は ARGB8888 か ARGB1555。標本は最近傍 (bit 8 = 1。CPU の道も FILTER を受けない)。式は CPU の道 (`gfx2_px_over`) と同じ前掛けの over で、係数は元 1・先 5。一定の α (255 未満) は NOSYS (手本に無い)。
- 拡張 2・7 の口 `r128_scale_ext_check(ex)`・`r128_scale_ext_emit(ex)` は `const struct gfx2_exec *` を受け、記録は `ex->ext`、切り抜きは `ex->clip` から取る。
- 拡張 2 (合成、`r128_scale_ext_check`): `src_kind` = SURFACE、mask 無し、等倍。規則と係数 (K `R128BlendOp`、前掛けの α):

| 規則 | 元 | 先 | 条件 |
|---|---|---|---|
| CLEAR 0 | 0 | 0 | — |
| SRC 1 | 1 | 0 | — |
| DST 2 | — | — | 何も送らず 0 |
| OVER 3 | 1 | 5 | 元に α が無ければ SRC と同じ |
| IN_REVERSE 6 | 0 | 4 | 元に α がある時だけ |
| OUT_REVERSE 8 | 0 | 5 | 元に α がある時だけ |
| ADD 12 | 1 | 1 | — |
| OVER_REVERSE 4 | 7 | 1 | 先が ARGB8888 で、元に α がある時だけ (下の 5 行も同じ) |
| IN 5 | 6 | 0 | 同 |
| OUT 7 | 7 | 0 | 同 |
| ATOP 9 | 6 | 5 | 同 |
| ATOP_REVERSE 10 | 7 | 4 | 同 |
| XOR 11 | 7 | 5 | 同 |

  係数の番号は 0 = 0、1 = 1、4 = 元の α、5 = 1 − 元の α、6 = 先の α、7 = 1 − 先の α。mask つき・単色の元 (`src_kind` = SOLID)・先が ARGB1555 (CPU の道は α が落ちた画素を 0 にする)・上の条件に合わない組は NOSYS。
- 拡張 7 (動画の写し): 形式が YUY2・UYVY (平面 1 枚)、`correct` = 0、`op` = CONVERT か、BLIT で `filter` が NEAREST か BILINEAR。BICUBIC・行列つき・4:2:0・NV12 は NOSYS。元の 1 行の画素は `平面の pitch ÷ 2`。YUV から RGB への式は装置の物で、CPU の道と色が少し違い得る。
- 拡張 4 (OVERLAY_SET) は NOSYS (Rage の重ね合わせは層の口 R6 が受ける。受けない形は CPU の道)。

**語 (`r128_scale_emit`・`r128_scale_ext_emit`。全部 type 0 なので MMIO の送りでも動く)**
- 頭で `r128_engine_use(1)`。
- 切り抜きは K と同じに矩形を刻む (切り抜きのレジスタは使わない): 先 = `ex->clip`、元の始点 = `sx + (clip.x − dx) × sw ÷ dw`、`sy + (clip.y − dy) × sh ÷ dh` (上の条件で割り切れる)、元の残り = `sw − (始点 − sx)`、`sh − (始点 − sy)`。合成は等倍なので端数は出ない。
- YUY2・UYVY は切り抜いた元の始点の x が奇数なら NOSYS (2 画素で色を共有する)。
- 最近傍は画素の中心を取るため、HACC・VACC にそれぞれ 19a0・19a4 の増分の半分を入れる (右へ 1 bit ずらす)。増分と同じ書式で書けるかは実機で確かめる。双線形は両方 0。
- 順: 142c = p_o(先) → 146c = `0x38CC30F2 | 先の形式<<8` → 16c0 = 3 → 1a00 = 下の値 → 1c9c = 下の値 → (混ぜる時だけ 1cb4 = 0) → 1a20 = 元の形式 → 199c = 元の 1 行の画素 ÷ 8 → 19a0 = `(sw << 16) ÷ dw` → 19a4 = `(sh << 16) ÷ dh` → 19a8 = HACC → 19ac = VACC → 1994 = `元の残りの h<<16 | w` → 1998 = `元の gpu_off + 始点の y × pitch + 始点の x × 画素の byte 数` → 19b0 = `clip.x<<16 | clip.y` → 19b4 = `clip.h<<16 | clip.w` (最後に書くと始まる)。
- 1a00: 混ぜない (STRETCH・動画・ALPHA_PIXEL の無い ALPHA・合成の SRC) = `0x00010040`、最近傍なら `| 0x100`。混ぜる = `0x00000040 | 元の係数<<16 | 先の係数<<20`、元の画素の α を使う時 `| 0x40000000`、最近傍なら `| 0x100`。ALPHA_PIXEL は元 1・先 5 (前掛けの over。合成の OVER と同じ値)。
- 1c9c: 混ぜない = `0x00800000`。混ぜる = `0x00800200` (bit 9 = α を入れる、K0 `R128PrepareBlend`)。
- `r128_engine_use(what)`: `what` = 0 (2D)・1 (拡大)・2 (3D)。今と同じなら何もしない。3D から出る時は type 0 で 1748 = 3 → 1a00 = 0 → 16cc = 0xffffffff → 1d44 (3D の色の mask) = 0xffffffff。拡大から出る時は 1a00 = 0。3D へ入る時は 1748 = 3。今の役は `r128_role` (§8.5)。初めと描画部のリセットの後は 0。
- 能力 (`r128_scale_caps`): `caps2d_hw` に STRETCH・ALPHA、`fmt_src_stretch` に上の元の形式、`fmt_surface` に YUY2・UYVY (GeForce と同じに、元にする面を VRAM に作れるように)、`stretch_min_q16` = 1、`stretch_max_q16` = 0x1000000 (GeForce と同じ)。`exact` には入れない。

- 実機: 最近傍で等倍 → 2 倍 → 半端 → 縮小。CPU の時と同じ位置に出る。
- 残す違い: 双線形は CPU と (倍率 − 1) ÷ 2 画素ずれる。

### 8.10 R8 3D
GFX3D_DESIGN §7 の R8a〜R8d の 4 段。記録・`layout`・能力の答えは 3D が決める。ここの約束:
- CCE が要る (PIO で足りる)。立たなければ `tier3d_now` = 0 で、3D はライブラリの CPU の道。
- R7 (§8.9) の全部を使う (2D ↔ 3D の切り替え `r128_engine_use` と、大きさの違う COPY)。
- 役が 3D のままでも、描き先・texture・束が替わったら状態を積み直す。2D → 3D・3D → 2D とも 1748 = 3 と状態一式 (HW2 §7.2・§7.7)。束の全部を `check` してから `emit` する。
- 埋めた頂点 (2500) は 1 つの束の記録が 4092 語までなので、いつも 1 つの包みに入る (能力の `max_inline_words`。切るのはライブラリ)。index つきと GART の頂点 (2300) を包みに分ける決まりは GFX3D_RECORDS §5。
- GART の頂点は輪が今の送り方の時だけ (R4c)。無ければライブラリが束に埋める (`gart_bytes` = 0 で分かる)。深度の面は並びが装置の物なので CPU で触らない。
- 3D の語・状態の持ち場・NOSYS の一覧は GFX3D_RECORDS §5 が正 (R8a〜R8d の細かい決まり)。
- 実機: 単色の三角形 → texture → 深度。GUI に戻って 2D が崩れない。

## 9. 段の表

| 段 | 触るファイル (「R/」= `sys/dev/video/rage128/`、「P/」= `sys/platform/powermac/`) | 読む節 | 触る既存の検査 |
|---|---|---|---|
| R0 | §5.1 の表 | §2〜§6 | ppc_g4_boot、ppc_dac_window、bootcfg、gfx_provider_boundary、gfx2_of_session、awacs_boot (部品の表) |
| R1 | R/`r128_v1.c`・`rage128_body.c`・`r128_v2.c`・`r128_draw.c`・`r128_dac.c`、P/`rage128_boot.c`・`display_provider.c`・`console_text.c`・`shell_loop_ops.c`・`display_dual.c`、`gfx_core*.inc`、`provider.c`・`display_provider.h` | §3、§4、§7、§8.1、供給 §8 | gfx_provider_boundary、gfx2_of_session、gfx2_of_dac、gfx2_session_switch、gfx_powermac_shell、ppc_fb_band、ppc_gui_product |
| R2a | R/`r128_mode.c`・`r128_clock.c`、P/`console_text.c` | §6、§8.2 | gfx2_of_session |
| R2b | R/`r128_mode.c`・`r128_dac.c`・`r128_draw.c` | §2、§7.3、§8.3 | — |
| R2c | R/`r128_ddc.c`、`geforce/edid.c`、`sys/hal/gfx/v2/` に 1 本 | §8.3 | gfx2_gf_range、gfx2_gf_modes |
| R3 | R/`r128_cursor.c` | §8.4 | — |
| R4a-1 | R/`r128_pkt.c`・`r128_send_mmio.c`・`r128_2d.c`・`r128_v2.c`・`r128_v1.c`・`r128_mode.c` | §2、§7.1、§7.2、§8.5 (R4a-2 と書いた節のほか) | — |
| R4a-2 | R/`r128_draw.c`・`r128_v2.c`・`r128_v1.c`・`r128_mode.c`・`r128_2d.c`、P/`display_provider.c`・`console_text.c`、V/`lock.c`、`userland/lib/gfx/v2/context.c` | §7、§8.5 の「画面の裏と走査の面」 | gfx2_gx_extended、gfx2_of_session |
| SC5 | R/`r128_draw.c` | SCROLL_DESIGN §5・§6 | — |
| R4b | R/`r128_send_cce.c`・`r128_microcode.h` | §8.6、HW2 §1.1〜1.3・1.7・1.8 | — |
| R4c | R/`r128_send_ring.c`、P/`rage128_boot.c` | §8.6、HW2 §1.4・1.6 | ppc_dma_pool |
| R5 | R/`r128_irq.c`、P/`pci_capture.inc`・`rage128_boot.c` | §8.7 | ppc_g4_boot |
| R6 | R/`r128_overlay.c` | §8.8、HW2 §3、GFX3D_DESIGN §4.4 | — |
| R7 | R/`r128_scale.c`、R/`r128_v2.c` (能力の 1 行) | §8.9、HW2 §4.1 | — |
| R8a〜d | GFX3D_DESIGN §7 の R8a〜R8d | §8.10、GFX3D_RECORDS §5、HW2 §7 | — |

触るファイルの足し (表に無い物):

- R2a: R/`r128_mode.c`・`r128_clock.c`・`rage128_body.c`・`r128_v1.c`・`r128_v2.c`・`r128_draw.c`・`r128_snapshot.c`・`r128_dac.c`・`r128.h`・`rage128_module.h`、P/`console_text.c`・`rage128_boot.c`、`sys/conf/modules.mk`。
- R2b: R/`r128_mode.c`・`r128_dac.c`・`r128_draw.c`・`r128_v2.c`・`r128_v1.c`。
- R2c: R/`r128_v2.c`・`rage128_body.c`、`geforce/gf_v2_enum.c`、P/`console_text.c`、`tools/prototypes/` の 2 本。
- R3: R/`r128_v1.c` (1 行)。
- R4a-1: R/`r128_send.h`・`r128_reg.h`。
- R4a-2: R/`r128_send.h`・`r128_irq.c` (`r128_flip_arm` の引数)・`r128.h`、`tools/prototypes/rage128_imports.def`。
- R4b: R/`r128_mode.c` (1 行)・`r128_send.h`。
- R4c: R/`rage128_module.h`・`r128_mode.c`・`r128_v2.c`、`tools/prototypes/rage128_imports.def`。
- R5: R/`rage128_module.h`・`r128_mode.c`・`r128_v2.c`、`tools/prototypes/rage128_imports.def`。

関数の宣言は R/`r128.h`・`r128_send.h`・`r128_disp.h` にある。

- 検査は足さない (U156)。表の検査は期待を直す見込みの物で、回す物は段ごとに差分から引く。§6 の式は R0 の自己照合が実機で確かめる。
- 実機の受入は 1 台なので番号の順。
- 実機で確かめる事は §5.6 と §8 の各段の末尾。受入の入口は両機種で同じ `gfxmode list`・`test`・`set`・`set default` と Settings、`ver`。足すコマンドは無い。

## 10. 危険と、起きた時

| 起きる事 | 段 | 戻り方 |
|---|---|---|
| モニターが「範囲の外」 | R2 | `gfxmode test` の間は 10 秒。それ以外は電源 (§4) |
| 部品の中で止まる | R0〜 | 電源 (§4)。LAN は表示より前に開くが、起動の途中では rshell は届かない |
| 最初の `init` の中で核ごと止まる | R1 | 起動ログは残らない。部品は 1 回きりで読み (§4)、引き取りの前の LAN のログと画面の写真を採る。ログが届かなければ値は未取得。画面の写真 (OF の絵が残る = 消灯の前、真っ黒 = 消灯〜点灯の間)。電源 |
| 描画が止まる | R4a-1〜 | リセット 1 回 → IO → 文字は出る |
| DMA が RAM を壊す | R4c〜 | 表に載せるのは自分で取った頁だけ。電源 |
| 割り込みが鳴り続ける | R5 | 100 ミリ秒の確かめで止まるのは割り込みが来ない時。鳴り続ける場合の手当てはこの確かめには無い |

## 11. 決めた点 (PM、2026-12-27)

1. **モードを替えた後の裏の置き場と、VRAM が足りない時の替え方**: 共通のライブラリの `gfx2_draw_mode` を §7.1 の順にする (R4a-2、約 50 行)。VRAM の量に関係なく同じコードで、裏が RAM に落ちた時と NOSPC の時だけ動く。回り道の時だけ画面が 1 回多く消える。
2. **1 回きりを外す時**: R5 の受入の後 (時計・CCE・DMA・割り込みが全部通った時)。R6〜R8 はアプリが使った時だけ動くので、起動は安全。
3. **NVRAM の自動起動 (G4_PROCEDURE 7 章)**: R1 の実機の前に、ユーザーに打ってもらう。R0 は無しでもよい (画面に触らない)。

## 12. 作らない物・確かめていない事

**手元の実装に手順が無いので作らない**: 描き終わりの割り込み、重ね合わせの係数の表・自動フリップ・対比・色相、拡大の途中から始める端数、色表つきの texture と元、MPEG-2 の補助、CCE の SCALING。2 つ目の CRTC は R0 の値を見てから (公開の実装は 5046 に無いとして扱う)。

**確かめていない事**
- 実機の値は全部見込み: VRAM の量、rd = 65、XCLK 118 MHz、メモリの表、窓の前半と後半、割り込みの線。
- モードを替えて PowerMac で絵が出た公開の例は見つかっていない (X の手順は PC の物)。R2a が最初の関門。
- PCI GART の道が PowerMac3,3 で動いた例も見つかっていない。だめなら PIO のまま全機能が動く (アプリの GART の頂点だけ束に埋める形になる)。
- CCE の間に、カーソルとモード替えの直書きが効くか。2 度出しの行のカーソルと重ね合わせの縦の形。
- 起動ログの容量 (R0 の 60 行が入るか) は、R0 の実装の時に見る。
- 供給の段 3・4 は書いている途中の木で読んだ。3D の口は確定の前の稿に合わせて書いた。名前が変われば追う。
- 1 bit の字の 9400 の包みで、先の p_o と切り抜きを両方持つ並び (§8.6)。崩れたら CCE の間の MONO を NOSYS に。
- 描き終わりを待つ `present` (§8.5) の速さ。
- 9400 の包みの語数を切り上げた端数 (最後の語に画素が半端に入る時) を、CCE が正しく捨てるか。
- MONO の先の x が負の時 (切り抜きつき) の絵。N の注は座標を符号つきと言うが、字の命令で使う例は無い。
- 裏の置き直し (§7.1) は計算だけで確かめた。アプリが VRAM の面をほかに持つ時・親の走査が残る子の画面では、入る大きさでも裏が RAM に残る事が増える (遅いだけで絵は同じ)。16 MB で親の走査が大きい時は、替えが NOSPC で断られ得る。
- 16 MB より下の続きの 25 頁が `pm_rage128_load` の時点で pgalloc から取れるか (取れなければ PIO のまま)。
- GART の表を、輪が動いている間に書き換えて効くか (F は起動の時に全部を結ぶ)。結び直した面が古い頁を読む時は、`caps.gart_bytes` を 0 にしてアプリの GART の面を出さない。
- 走査の 1 行が 64 画素の倍数でない面 (幅 800 の VRAM の走査) で絵が出るか (X は 64 の倍数しか使わない)。崩れたら PM へ (800 幅の行の扱い)。
- 重ね合わせ: `key_mode` = 0 の 04f4 = 0、`src.y` ≠ 0 の時に T の整数部を位置に足す形 (X は面を写す時に上を切るので式に出ない)、縦の最近傍。
- 拡大: 最近傍の HACC・VACC の書式を実機で確かめる。縦横とも 3 倍と 1/2 倍で CPU と同じ画素を拾うかを見る。
- 縮小: 実機で 1/16 と 1/32 の絵を見て、増分が収まるかを確かめる。
- 拡大: 縮小の倍率の限り (手本に無い。崩れる倍率を `check` で断る)、YUV → RGB の式、同じ面で交わらない矩形の写し。
- 合成: 先の α を読む規則 (4・5・7・9・10・11) を ARGB8888 の先で使った時の α の値。
- 3D: 表の向きの bit の初めの値 (Mesa から導いた)。帯の奇数番の三角形の FLAT の頂点。隣り合う三角形の継ぎ目 (左上の規則) が CPU の道と同じか。
- 3D: GART の頂点の「位置」の語の基点 (0x02000000 を足すか)。α の無い texture の置き換えを段 1 で使った時。env の「混ぜる」(Mesa の注)。KEY の比べる値の形。霧の係数の向き。Z24S8 の深度か stencil の片方だけの消し。
