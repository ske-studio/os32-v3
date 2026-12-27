# PowerMac G4 の ATI Rage 128 Pro の表示ドライバ

> 状態: **確定 (2026-12-27)**。起草 fable、レビュー Opus・sol、採否 Opus、確定 PM。組んでも動かしてもいない。行数は見込み。
> 前に読む物: [RAGE128_HW.md](RAGE128_HW.md) (以下 HW)、[RAGE128_HAL.md](RAGE128_HAL.md)、[DISPLAY_PROVIDER_DESIGN.md](../gui/DISPLAY_PROVIDER_DESIGN.md) (以下 供給)。CCE・重ね合わせ・拡大・3D の手順は [RAGE128_HW2.md](RAGE128_HW2.md) (以下 HW2)。3D の口の設計は [GFX3D_DESIGN.md](../gui/GFX3D_DESIGN.md) と [GFX3D_RECORDS.md](../gui/GFX3D_RECORDS.md) (以下 3D)。
> 出典の略号: X = xf86-video-r128 (524f48c4f7c8)、N = NetBSD r128fb.c 1.51、F = FreeBSD drm stable/12、K = xorg-server 1.5.0 の KDrive ATI、H = Haiku の ati、M = Mesa の r128。関数名で指す。
> メーカーの資料と GPL の実装は使わない (U162)。**食い違う所は、PowerMac で動いている N を先に採る。** モードの設定だけは N に無いので X。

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
5. カードの側の番地は、VRAM の頭を 0 とする位置。0x02000000 から先は GART。GART の番地に 0x02000000 を足す所は 1 つの関数にする。
6. VRAM の時刻・MPLL・AGP の橋・NVRAM には書かない。
7. 時計で上限を見る (回数で見ない)。待ちの短い物は 200 µs 空回しし、超えたら `idle_wait_step` で眠る (起きるのは 1 kHz の DEC)。
8. カーネルに浮動小数点の演算を入れない。3D の頂点は語として写すだけ。

## 3. 構造と渡す物

| 部分 | 置き場 | 中身 |
|---|---|---|
| 部品 | `sys/dev/video/rage128/` → `/boot/rage128.mod` | レジスタ・時刻・色・カーソル・描画・割り込み・重ね合わせ・3D |
| 常駐の読み込み | `sys/dev/video/rage128/rage128_module.c` | `gfx_module_load` を呼ぶ (`cirrus_module.c` の形、約 60 行) |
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
| `irq` | 線の番号、無ければ 0xff | R5 |
| `dma_sync(va, bytes, 向き)`・`ring`・`gart` | 掃きと、輪・表の VA と物理 | R4c |

番地 (全部が装置の帯の中で、RAM の量が 128 MB〜2 GB のどれでも当たらない。`hw` の窓は動かさない):

| 物 | 物理 | 仮想 | 量 |
|---|---|---|---|
| レジスタ | BAR 0x18 | 0xFE3CB000 | 4 頁 |
| カーソルの絵 | BAR 0x10 + VRAM の量 − 4 KB | 0xFE3CF000 | 1 頁 |
| VRAM の窓 | BAR 0x10 の頭 | 0xFE800000 | 8 MB |

写すのは `pm_rage128_load` の中、部品を読む前 (`pm_console_text_start` の頭で、アプリの表がまだ無い間)。`paging_map_phys(…, PAGE_RW | PTE_PCD)`。

## 4. 選び方と、画面が出なくなった時の戻し方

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
- 使い方: rshell か端末で `gfxmode rage128` → `reboot`。もう 1 度試す時も同じ 2 行。選択肢は `platform_bootgfx.h` の `auto`・`of_fb`・`rage128`。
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
| `rage128_body.c` (新) | 部品の入口。5.4 を呼び、**R0 の間は 1 を返す** (後端を登録しない) |
| `r128_reg.h` (新) | 使う番地だけ書き起こし。X の許諾の文を頭に置く |
| `r128_snapshot.c` (新) | 控えと出力 |
| `r128_clock.c` (新) | §6 の PLL・DDA・CRTC の純粋な計算。R2a がそのまま使う |
| `console_text.c`・`display_provider.c`・`platform_bootgfx.h` | §4 の選び方、表の行 (`v1`・`kind`・`load`・`driver = "rage128"`・`ver_name = "Rage128"`・`auto_probe = false`) |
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
7. 1 を返す。

### 5.5 自己照合
選ばれた組 (PLL の 4 + DIV_SEL) を `div` とする。`rd = PLL3 & 0x3ff`、`fb = div & 0x7ff`、分周の符号 = `div` の bit 16-18。
- **先に復号**: 画素の周波数、水平 = 画素 ÷ 水平の全体、垂直 = 水平 ÷ 垂直の全体、XCLK。0・予約の符号 (5) なら計算せず生の値だけ。
- **独立の照合**: 復号した垂直と 5.4 の 5 の実測が ±0.5 % で合うか。EDID が在れば、その詳細の時刻の画素の周波数・全体とも並べる。
- **式の照合**: 1920x1200x8 の行 (§6.4) を `rd`・XCLK・MEM_CNTL の実値で計算し、`div`・02e0・02e4・0200・0204・0208・020c が控えと同じか。語ごとに `ok` か `want/got`。022c と 0224 は OF の 1 行 (2048 → 0x100) と窓の後ろ半分 (0x8000) の見込みなので、値だけ出す。
- 合わなくても失敗にしない。合わない語の入力 (rd・XCLK・メモリの表・極性) を R2a の前に直す。

### 5.6 出力と受入
1 行は `[rage128] ` + 番地=値 を 4 組まで、全体で 60 行以内。
**実機で見る事**: (1) 画面は今のまま、文字も GUI も出る。(2) `/var/log/boot.log` の `[rage128]` の行。(3) 起動の後に `GFX` が `of_fb` へ戻っている。(4) もう 1 度 `reboot` すると `[rage128]` の行が出ない。人がする事は、起動の操作だけ。
**決まる値**: VRAM の量 (00f8)・メモリの種類・rd・XCLK・DIV_SEL・窓の前半と後半 (0100・0104・0108)・CONFIG_CNTL・DAC の 8 bit・CCE と bus master の今の状態・FIFO の数・EDID の有無・2 つ目の CRTC の材料。

## 6. 計算 (整数だけ。単位は 10 kHz、`Div(a,b)` = 四捨五入の割り算)

10 kHz 単位なら途中の最大は 14000 × 128 << 9 = 917,504,000 で、全部 u32 に収まる。kHz のままだとあふれる。

### 6.1 PLL (X `R128InitPLLRegisters`)
分周を **1, 2, 4, 8, 3, 6, 12 の順** (符号 0, 1, 2, 3, 4, 6, 7) に試し、画素 × 分周が 12500〜25000 に入る**最初**の物を採る (最小の物ではない)。
`fb = Div(rd × 画素 × 分周, 2950)`、PPLL_DIV_3 = `fb | 符号 << 16`、HTOTAL_CNTL = 0。`rd` は OF の値 (見込み 65)。

**書く順** (X `R128RestorePLLRegisters`): VCLK_ECP (PLL 8) の下位 2 bit = 0 → PPLL_CNTL (2) に bit 0・16・17 → 0008 の DIV_SEL = 3 → REF_DIV (3) の下位 10 bit → DIV_3 (7) の下位 11 bit、bit 16-18 → REF_DIV の bit 15 が 0 になるのを待つ → bit 15 に 1 → また 0 を待つ → HTOTAL (9) = 0 → PPLL_CNTL の bit 0・1・16・17 を落とす → 5 ms → VCLK_ECP の下位 2 bit = 3。
- どれも「読む → 欄だけ替える → 書く」。待ちは各 10 ms まで。DIV_0 は書かない (X が書くのは控えた値の戻しだけ)。
- VCLK_ECP の bit 8-9 (重ね合わせの分周) は別に、画素が 125 MHz 未満 0、250 MHz 未満 1、以上 2。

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
| 0224・0228・022c | 走査の面の位置 (8 の倍数)・0・1 行の画素 ÷ 8 |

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

### 7.1 VRAM の割り当て (位置と 1 行は 32 byte の倍数)

| 段 | 頭 | 中 | 最後の 4 KB |
|---|---|---|---|
| R1〜R3 | 走査 (窓の 8 MB まで) | heap は出さない | カーソルの絵 |
| R4a から | `[0, 0x240000)` 内蔵の走査 (8 bit、1920x1200 = 2,304,000 byte)、`[0x240000, 0x280000)` 作業域 (256 KB) | heap | 同じ |

- 台帳の面は 1 組。DISPLAY = 窓 8 MB (種別 rage128、1 行 = 幅)、CLIENT = 影 (RAM、OF の 幅 × 高さ、持ち主は `LEDGER_OWNER_BOOT` で GUI の開始に gshell へ移る)。R2a の小さい行は同じ影の中に入れる。OF の画面より大きい 8 bit の行は R2a の一覧に出さない。
- 走査 1 枚の大きさ: 1280x1024x32 = 5,242,880、1600x1200x32 = 7,680,000、1920x1200x16 = 4,608,000、1920x1200x32 = 9,216,000 byte。窓に入らないのは最後の 1 つだけなので、**1920x1200x32 は R4a から一覧に出す**。
- **32 MB の時**: heap は 30.9 MB。1920x1200x32 の走査と裏 (18.4 MB) が同時に入る。
- **16 MB の時**: heap は 14.2 MB。1600x1200x32 と 1920x1200x32 は走査 1 枚だけが VRAM で、裏は RAM に落ちる (共通の側が今している形。帯ごとに HOST_DATA で送る)。大きい行どうしのモード替えの足りなさは §11 の 1。

### 7.2 VRAM へ入る道・出る道は 1 本ずつ
- **書く**: 窓に全部入る面は素の写し。はみ出す面は HOST_DATA (面の途中で切り替えない)。
- **読む**: 窓に入る面は「描画を待って掃く → 読む」。はみ出す面は「作業域へ帯で写す → 待って掃く → 作業域から読む」。帯は 1 行 7680 byte でも 34 行入る。
- `platform_vram_va` (3D の H2) は、窓の中の物理なら窓の VA、外は NULL。アプリの写像は物理の番地で作るので、窓の外の面もアプリからは読み書きできる。

### 7.3 どの口が、いつ写すか
| 面 | 口 | 動き |
|---|---|---|
| SYSMEM の走査 (文字の画面・起動の絵・v1 のアプリ、R3 までは GUI も) | `mode_set` | 全行を内蔵の走査へ写す |
| 同じ | `front_row`・`rows`・`present`・v1 の `present_rect` | 汚れた行だけ写す |
| 同じ | `flip` | 新しい面の全行を写す |
| VRAM の走査 (R4a から) | `mode_set`・`flip` | CRTC_OFFSET を面の `gpu_off` に。写さない |

`front_row` の `ctx` は NULL で来るので使わない。

### 7.4 例外の行
常駐の 1 変数 (走査の VA・1 行・幅・高さ・画素の byte 数・CRTC_OFFSET の番地・内蔵の走査の VA) を、`mode_set` と `flip` の終わりに部品が書く。`fault_line` はこれだけを読み、CPU で描く。走査の面が窓の外 (VA = NULL) なら CRTC_OFFSET に 0 を書いて内蔵の走査を出し、頭の行を塗ってから描く。描画の回路・色表は使わない (直接色は 0xFF と 0x00 で埋める)。組を of_fb で取った時は今の of_fb の番地を同じ変数に入れる。

## 8. 各段

### 8.1 R1 骨 (8 bit、OF の解像度のまま)

**受け皿** (共通の `sys/hal/gfx/provider.c` と `sys/include/display_provider.h`): 変数 1 つと `display_provider_fallback()`・`display_provider_set_fallback(be)` の 2 本。初期値は `DISPLAY_FALLBACK_BACKEND`。gfx_core.c と .inc の、初期値以外の使う所をこの関数に替える (供給 §8 の残り)。PC-98 は set を呼ばないので今のまま。GUI の入口 (`shell_loop_ops.c`)・2 画面の問い (`display_dual.c`)・`public_init_ok`・`present_ok`・影の転送・`default_mode_from_config` も同じ関数を通す。`display_provider_builtin_pref` は受け皿の種別を返す。

**表の rage128 の行に足す欄**: `client_before_init = true` (最初の `init` が影を読む)、`scan_pool = GFX2_POOL_SYSMEM`、`leave_on_switch = true`、`bundle_role = LEDGER_ROLE_CLIENT`、`connector_type = GFX2_CONN_VGA`、`sync = rage_sync`、`apply_palette = session_palette` (今の `of_fb_session_palette` を改名して 2 行で共用)。部品は `native_provider = ctx->backend` を入れる。

**of_fb の口が今している仕事の引き継ぎ** (無いと、GUI を閉じた後に文字の画面が戻らない)
- `display_text_hide()` は、PowerMac の `display_provider.c` に `display_provider_post_init()` (gfx_core.c に既にある weak の口) を定義して呼ぶ。of_fb の `enter` からは消す。部品は呼ばない。
- `display_provider_set_palette`・`display_provider_restore_palette`: 今の受け皿が of_fb でなければ `gfx2_palette_update_v1(gfx2_active(), first, count, rgb)` を返す。set は先に `display_provider_present_ok()` を見て、偽なら BUSY。
- `of_fb_leave_palette` の 3 か所は `display_provider_fallback()->leave()` にする。rage128 の `init` と `leave` は `ctx->clut` の 256 色を書く (文字の色は OF の色表の番号)。`enter` は `gfx_palette_default256` の 256 色を書き、`gfx2_pal_set` にも入れる (`of_fb_enter_frame` と同じ)。
- `shutdown` は走査を止めない。次の `probe` は 1。
- `init` の失敗は `[rage128] init step=%s rc=%d` を 1 行出し、以後 `probe` は 0。`display_provider_init_failed` は渡された後端の `shutdown()` を呼ぶ。
- v1 の縦の巻き (`display_scroll`) は R1 では動かない (of_fb だけの口)。R2a で受ける。

**順** (B と C はカードに書かない。書くのは R0 の診断の 0008・00b0 の番号の口だけ)

A. `pm_console_text_start` (`console_text.c`): 順を変えない。`GFX` を読む → `gfx_set_backend_pref` → `display_provider_load_modules` → 字形 → `gfx_boot_reserve` → `gfx_console_init`。

B. `pm_rage128_load` (`rage128_boot.c`)。戻り値は今のまま (0 = 登録まで済んだ、ほか = 失敗)。
1. カードを引く、BAR 2 本、1 回きりの書き戻し、PCI の ID と Command、レジスタの 4 頁 (R0 のまま、§5.3 の 1〜5)。
2. 00f8 を読む = VRAM の量。8 MB 未満・64 MB 超・頁の倍数でない時は `[rage128] vram=%x` を出して -1。
3. 窓 8 MB (0xFE800000) とカーソルの 1 頁 (0xFE3CF000) を `paging_map_phys`。失敗は今の `[rage128] map failed` で -1。
4. 文脈に `vram`・`window_bytes`・`cursor`・`scan_view`・`backend` を入れて `rage128_module_load`。部品の入口 `rage128_module_init` は、頭で `r128_snapshot` (R0 の診断) → **要る物が揃わなければ `[rage128] no %s -> of_fb` を出して 1** (`ctx->clut` が無い = OF の 256 色が採れていない、OF の画面の幅・高さが 0) → 後端の表を埋める → 0 を返す。D に入る前に分かる足りない物は、全部ここか B の中で断る (窓は 0 になり、C は of_fb の記述で今のとおり通る)。`gfx_module_load` は口の検査と登録の参照が通った後にだけ `gfx_backend_rage128` へ写す。
5. 今の `[rage128] diag end rc=%d` を出す。新しい `pm_rage128_window()` (weak、`rage128_boot.c`) は、rc が 0 だった時だけ BAR0 の物理を返し、ほかは 0。

C. `display_provider_boot_reserve` (PowerMac の `display_provider.c`)。今の of_fb の手順を、記述 (種別・資源の範囲・DISPLAY の頁数と頭のずれ・1 行) だけ替えて 1 度通す。
1. 頭の検査は今のまま (OF の画面が 8 bit で開いている事)。二度目を断る条件は `saved.display` から「組を取った種別」の変数に替える。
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
| B4 部品が無い・版が違う・メモリ不足・口の検査・OF の色表が無い | 台帳は空。部品は `module_abort` で外れ、`gfx_backend_rage128` は空のまま。入口まで届いていれば診断の行は出ている | of_fb。同上 |
| C1 OF の画面が無い、C3 窓の資源、C4 影・面が取れない | C4 は窓の資源 1 件 (面は後始末の 2 行で返る) | 無し。of_fb だけの版でも同じ結果 (of_fb の影は 1 行が OF の値なので、同じか大きい)。`FB off step=target`、起動は続く |
| D `probe`・`init` | 組と部品 | 無し。起動は続き、起動ログは保存される。次の起動は of_fb (§4) |

- **最初の `mode_set`** (N `r128fb_init`): 消灯 (0054 の bit 10) → 掃き → CONFIG_CNTL の下位 2 bit = 0、0228 = 0、0224 = 0、022c = 幅 ÷ 8 → 描画の既定 (8.5) → 色表 256 個 → 影と全行を黒にする → 点灯 (0054 の bit 8〜10 = 0)。時刻は触らない。OF の画面が無い時 (C1) は R2a で時刻を書くようになるまで文字の画面なし。
- **色** (N `r128fb_putpalreg`): 0058 の bit 5 = 0・bit 8 = 1 (bit 0-2 は保つ) → 00b0 = 番号 → 00b4 = `R<<16 | G<<8 | B`。替わった番号だけ。
- **`dpms`**: 0054 の bit 8-10 だけ。
- **V2 の口**: 中身があるのは caps・enum・mode_set・flip・flip_done・palette・dpms・stop。残りは部品の text の中の既定。列挙の終わりは INVAL。`caps.heads = 1`。`native_ops` は必須の口を全部書く (描画は NOSYS)。
- 実機: 起動の絵・文字・GUI が今と同じ。`ver` が `Rage128 1920x1200x8`。赤い文字。アプリを例外で落とし、行が読める。起動ログに R0 の行と `takeover` の行。

### 8.2 R2a 解像度 (8 bit)
- **順**: 消灯 → CONFIG_CNTL → OVR_CLR = 0 → DDA → CRTC → PLL → DAC → 色表 → 写す → 点灯。CCE が動いている段 (R4b から) は「止める → 替える → 始める」で囲む。
- FP_GEN_CNTL ほかは OF の値のまま (接続は CRT)。出ない行が在れば X の共通の段を足す。
- **失敗**: PLL の待ちが切れた・読み返しが違う → 直前の行を同じ順で書き戻し、INVAL。その行は起動の間、一覧から外す。**行の ID は振り直さない**。
- `default_mode_from_config` は bpp を見ず (文字の画面はいつも 8 bit)、周波数は無し・60 を受ける。`gfxmode set` は `@60` を付けて保存するので、今のままだと捨てられる。
- 実機: `gfxmode list` に 8 行。各行を `gfxmode test` で出し、モニターの表示の解像度と周波数、640x400 の上下の黒、10 秒で戻る事。1 行を `set` して起動し、文字の画面の桁。

### 8.3 R2b 16・32 bit、R2c EDID
- R2b: 深さの欄・同期の補正・DDA を深さで計算し直す。色表は直線 (32 bit は 0〜255、16 bit は赤青を 8 個ずつ・緑を 4 個ずつ同じ値)。8 bit に戻る時は保存した色を書き直す。形式は RGB565 と XRGB8888。実機: 赤・緑・青・白の帯の順。
- R2c: OF の写し → 無ければ DDC (HW §9、線の組 2 通り、全体 100 ms)。頭と checksum を確かめてから使う。範囲で行を絞る。範囲の記述が無い時は絞らない。`edid.c` の `gf4_edid_range` の中の計算と `in_range` の比べだけを `sys/hal/gfx/v2/` へ出し、GeForce と両方から使う (行を作る `gf4_range_modes` は GeForce に残す)。実機: 一覧が 8 行のまま、出所の 1 行。

### 8.4 R3 カーソル (N `r128fb_set_cursor`・`r128fb_set_curpos`、X `r128_crtc_set_cursor_position`)
- 64x64、1 行 16 byte = AND 8 + XOR 8。**バイト列**で、各組の byte 0 の上位 bit が左端。0/0 = CLR0、0/1 = CLR1、1/0 = 透明。LE の絵からこの 2 面を作る。64 より小さい絵の外は透明。3 色以上・半透明・64 より大きい絵は `check` で SW。
- 位置: 0268 (錠) → 0264 (錠) → **0260 (錠なし) を必ず最後に**。左にはみ出す量は 0268 の欄へ、上は 0260 に 16 × 行を足す。960x600 では y を 2 倍 (X と同じ)。絵の縦の見え方が半分・倍になったら、この行だけ SW にする。
- 絵を替える時は、消す → 書く → 出す。
- 実機: 四隅の切れ方、960x600 での形、GUI を閉じた後に残らない事。

### 8.5 R4a 2D (MMIO の送り)
- **描画の既定** (引き取りと、描画部のリセットの後): 1a00 = 0、AUX_SC_CNTL = 0、切り抜き 0〜0x1fff、DP_WRITE_MASK = 全部、DP_DATATYPE = 0 (host data は LE)、色の比べ無し。
- **組む側**は type 0・type 3 を CPU の語順の束に組む。type 0 = `(n−1)<<16 | 番地>>2`、bit 15 を立てると同じ番地へ n 回。**送る側**は `send・idle・stop` の 3 つ。MMIO の送りは type 0 だけを解いて書く。
- 空き: GUI_STAT の下位 12 bit > 要る数 (N `r128fb_wait`)、分けて送る単位は 32 語まで。上限 100 ms。
- **塗り** (N `r128fb_rectfill`)・**写し** (N `r128fb_bitblt`): GMC に bit 0・1 と先の形、元・先の PITCH_OFFSET = `(1 行の画素 ÷ 8)<<21 | 位置>>5`、DP_CNTL の向き、`x<<16|y`、`w<<16|h` (最後に書くと始まる)。重なる時は末端から逆向き。
- **画像の書き込み**: 1 行を 4 byte の倍数に切り上げ、余りは切り抜きの右端 (SC_RIGHT) で捨てる。HOST_DATA0 へ §2 の 1 の語。1 bit の字は 32 画素に切り上げ、各 byte の上位 bit が左 (GMC の bit 14 = 0)。左右で形の違う字で確かめる。
- **完了**: `fence_emit` は GUI_SCRATCH_REG0 (15e0) に番号を書く。番号が読めても描き終わりではないので、**完了と答えるのは「番号が届いた → 空き 64・GUI_ACTIVE = 0 → PC_NGUI_CTLSTAT に 0xff → busy = 0」まで済んだ番号だけ**。`fence_state` は待たずに見て、`fence_wait` は §2 の 7 の待ち方。
- **口**: `check` は FILL・COPY・HOSTDATA・READBACK を、全幅でも 1 画素でも HW と答える (裏を VRAM に置く条件)。表に無い rop・形式が違う写しは NOSYS。`scan_pool = VRAM`、heap を出す。v1 の `direct_ops` は書かない (v1 のアプリは CPU で影に描き、写すだけ)。
- 失敗: 時間切れ → 描画部のリセット (HW §16) を 1 回 → だめなら IO。走査には触らないので文字は出る。
- 実機: 窓を動かす・一覧を送る。1024x768x32 と、窓の外の道を通る 1920x1200x32 の両方で色と位置。

### 8.6 R4b CCE の PIO、R4c PCI GART の輪
- **microcode**: F の 256 組を `r128_microcode.h` に、F の頭書き (著作権と MIT の文) ごと置く。元の形のソースが無い事と出所を `docs/decisions/ppc/rage128/` に書く。07d4 = 0 → 256 回 07dc・07e0。
- **R4b の始動** (K の PIO の道): idle → microcode → 描画部のリセット → 0704 = 0x18000000 → 07f0 を読む → 07fc = 1<<30。送り: 07b8 の空きを見て 1000・1004 に必ず組で (奇数なら type 2 を足す)。idle: 空き 192、bit 16・31 = 0 → 掃き。止め: 07fc = 0 → 0704 = 0x08000000 → リセット。
- CCE が動いている間は**描画のレジスタを直に書かない**。表示の側 (CRTC・色・カーソル・割り込み・重ね合わせ) は直に書く。
- HOSTDATA_BLT (9400、F `r128_cce_dispatch_blit`): GMC・先の PITCH_OFFSET・FFFFFFFF×2・`y<<16|x`・`h<<16|w`・語数・データ、前に 1748 = 7・後に 3。1 命令 4096 語なのでデータは 4088 語まで、行の単位で分ける。1 bit は別の並び (HW2 §1.7)。
- **始動の確かめ**: scratch に番号を送り、100 ms で読めなければ 1 つ前の送りで続ける。QEMU の ati-vga (CCE が動かない見込み) と、初回の見分けのため。
- **R4c の頁** (起動の時、16 MB 未満): 輪 64 KB + 後ろの複製 128 byte (17 頁)、表 32 KB (8 頁)。取れなければ PIO のまま。
- **R4c の始動** (F `r128_cce_init_ring_buffer`・`r128_do_cce_start`): PIO を止める → 機種の側が PCI Command の bit 2 を立てて読み返す → 0a18 の bit 21-23 を立てる → 017c = 0 → 表 (`頁の番号 << 12` を LE、残りは 0) を書いて掃く → 017c = 表の物理 → 0700 = 0x02000000 | 輪の位置 → 0714・0710 = 0 → 0708 = 0x02020204 → 07f0 を読む → 0030 の bit 6 を**落とす** → 0704 = 0x2800000d (方式 2 = 192BM、64 KB) → 07f0 → 07fc = 1<<30。
- 送り: 語を LE で置く → 輪の頭の 32 語は終わりの後ろにも写す → 書いた範囲 (複製も) を掃く → 0714 = 書き位置 → 読む。読み位置は 0710 を読む。`reboot` と停止の前に、idle → 止め → Command の bit 2 を落とす。
- アプリの GART の面: `gart_bind` は表の 17 番から使う。`gart_pfn_limit` = 16 MB。面の掃きは共通の側 (3D の H3)。
- 実機: 起動ログの `cce pio ok`・`ring ok`。R4a と同じ操作で絵が同じ。CCE の間のモード替えとカーソル。

### 8.7 R5 割り込み
- 線: `pci_function` の採取の条件に 1002:5046 を足す。`pm_irq_pci` が 0xff なら割り込み無しで動く。
- 順 (F `r128_driver_irq_preinstall`・`r128_enable_vblank`): 0040 = 0 → 0044 = 1 → `pm_mpic_line_add` → `irq_register` (登録で線が開く) → 0040 = 1。外す時は 0040 = 0 が先。
- 手続き: 0044 の bit 0 が立っていれば 1 を書いて消し、0044 を 1 回読み、待っている flip の CRTC_OFFSET を書いて数を 1 増やす。立っていなければ `IRQ_NONE`。
- `flip` は位置を預けるだけ、`flip_done` は書かれたかを見る。**50 ms で書かれなければ `flip_done` がその場で書いて終わらせる** (残ると次の flip が BUSY になる)。線が無い時は、すぐ書いて終わり。`vblank_wait` は数が増えるまで眠る (上限 50 ms)、線が無い時は 0044 の bit 2 を消して見る (X `R128WaitForVerticalSync`)。
- 許した後 100 ms で数が増えなければ許しを落とし、線なしの道へ。
- 実機: 1 秒の数が 59〜61。全画面の flip で裂けない。

### 8.8 R6 重ね合わせ (YUV)
- 初期化・計算・書く順は HW2 §3.2〜3.4 (式は X `R128DisplayVideo422`・`420`、形は H)。YUY2・UYVY・4:2:0。`h_inc = (W << (12+ecp)) / DW`、`v_inc = (H << 20) / DH` (行の 2 度出しは 19)。ecp は毎回計算する。
- `check`: 面が VRAM にあり、位置が 16・1 行が 16 byte (4:2:0 の Y は 32) の倍数、元 2048x2048 まで、縮小 1/16 まで。合わなければ SW。
- **錠 (0410) の待ちは `prepare` で行う** (20 ms)。切れたら錠を外して NOSYS → SW。`display` は書いて外すだけ (`display` の失敗は LOST になるため)。
- 面は写さずに借りる。同じ形の SET は BUF0〜2 だけ替える。鍵は `key_mode` = 1 なら `key` を GRAPHICS_KEY_CLR へ、マスクは深さの bit (32 bit は 24)。
- モード替え: 切る → 計算し直す → 出す。
- 実機: YUY2 の等倍 → 拡大 → 4:2:0。窓を動かす・隠す・閉じる。1920x1200 で元が大きい時に乱れたら、その大きさを `check` で断る。

### 8.9 R7 拡大・α・鍵・合成 (K `R128DisplayVideo`)
- 準備: 142c → 146c = `0x38CC30F2 | 先の形<<8` → 16c0 = 3 → 1a00 = 0x00010040 (最近傍は bit 8) → 1c9c = 0x00800000 → 1a20 = 元の形 → 199c = 元の 1 行の画素 ÷ 8 → 19a0・19a4 = `(元<<16)/先` → 19a8・19ac = 0。
- 矩形: 1994 = `h<<16|w`、1998 = 元の始点の **byte 位置**、19b0 = `x<<16|y`、19b4 = `h<<16|w` (最後)。
- 切り抜きは矩形を刻まず、先の矩形 1 つと切り抜きのレジスタで行う (刻むと端数がずれる)。効かなければ K の形 (刻む)。
- 元と先が重なる時は別の面へ写してから。元の形は RGB565・ARGB1555・ARGB8888・YUY2・UYVY。INDEX8 は NOSYS。
- α・鍵 (拡張 2・3) と合成 (拡張 2 の規則) は同じ回路の混ぜの係数で受ける。受けられない規則は NOSYS で CPU へ。
- `engine_use` (2D / 拡大 / 3D) を替える時だけ状態を積む。戻る時は 1a00 = 0 と 8.5 の既定。
- 実機: 等倍 → 2 倍 → 半端 → 縮小。CPU の時と同じ位置に出る。

### 8.10 R8 3D
GFX3D_DESIGN §7 の R8a〜R8d の 4 段。記録・`layout`・能力の答えは 3D が決める。ここの約束:
- CCE が要る (PIO で足りる)。立たなければ `tier3d_now` = 0。
- 役が 3D のままでも、描き先・texture・束が替わったら状態を積み直す。2D → 3D・3D → 2D とも 1748 = 3 と状態一式 (HW2 §7.2・§7.7)。束の全部を `check` してから `emit` する。
- 三角形の列は、頭・形・制御の 3 語を引いた 4093 語の中で 3 頂点の倍数に切る (10 語の頂点なら 408)。帯・扇を切るのはライブラリ。
- GART の頂点 (2300) は R4c の後、無ければ束に埋める (2500)。深度の面は並びが装置の物なので CPU で触らない。
- 実機: 単色の三角形 → texture → 深度。GUI に戻って 2D が崩れない。

## 9. 段の表

| 段 | 触るファイル (「R/」= `sys/dev/video/rage128/`、「P/」= `sys/platform/powermac/`) | 前に要る物 → 後 | 読む節 | 触る既存の検査 | 行 |
|---|---|---|---|---|---|
| R0 | §5.1 の表 | 供給の段 1〜4 が main に → 全部 | §2〜§6 | ppc_g4_boot、ppc_dac_window、bootcfg、gfx_provider_boundary、gfx2_of_session、awacs_boot (部品の表) | 550 |
| R1 | R/`r128_v1.c`・`rage128_body.c`・`r128_v2.c`・`r128_draw.c`・`r128_dac.c`、P/`rage128_boot.c`・`display_provider.c`・`console_text.c`・`shell_loop_ops.c`・`display_dual.c`、`gfx_core*.inc`、`provider.c`・`display_provider.h` | R0 の値、NVRAM の自動起動 (推奨) → R2a・R3 | §3、§4、§7、§8.1、供給 §8 | gfx_provider_boundary、gfx2_of_session、gfx2_of_dac、gfx2_session_switch、gfx_powermac_shell、ppc_fb_band、ppc_gui_product | 600 |
| R2a | R/`r128_mode.c`・`r128_clock.c`、P/`console_text.c` | R1 → R2b・R2c | §6、§8.2 | gfx2_of_session | 300 |
| R2b | R/`r128_mode.c`・`r128_dac.c`・`r128_draw.c` | R2a → R4a・R6 | §2、§7.3、§8.3 | — | 100 |
| R2c | R/`r128_ddc.c`、`geforce/edid.c`、`sys/hal/gfx/v2/` に 1 本 | R2a | §8.3 | gfx2_gf_range、gfx2_gf_modes | 150 |
| R3 | R/`r128_cursor.c` | R1 | §8.4 | — | 150 |
| R4a | R/`r128_pkt.c`・`r128_send_mmio.c`・`r128_2d.c`・`r128_v2.c` | R2b、3D の G0・H1・H2 → R4b・R7 | §2、§7、§8.5 | §11 の 1 を入れる時は gfx2_gx_extended | 500 |
| R4b | R/`r128_send_cce.c`・`r128_microcode.h` | R4a → R4c・R8 | §8.6、HW2 §1.1〜1.3・1.7・1.8 | — | 350 |
| R4c | R/`r128_send_ring.c`、P/`rage128_boot.c` | R4b、3D の H3 | §8.6、HW2 §1.4・1.6 | ppc_dma_pool | 300 |
| R5 | R/`r128_irq.c`、P/`pci_capture.inc`・`rage128_boot.c` | R1、3D の H4 | §8.7 | ppc_g4_boot | 200 |
| R6 | R/`r128_overlay.c` | R2b と R4a (VRAM の面)、3D の C4a | §8.8、HW2 §3、GFX3D_DESIGN §4.4 | — | 300 |
| R7 | R/`r128_scale.c` | R4a、合成は 3D の C5a | §8.9、HW2 §4.1 | — | 250 |
| R8a〜d | GFX3D_DESIGN §7 の R8a〜R8d | R4b、3D の C3b (texture は C2) | §8.10、GFX3D_RECORDS §5、HW2 §7 | — | 1,150 |

- 検査は足さない (U156)。表の検査は期待を直す見込みの物で、回す物は段ごとに差分から引く。§6 の式は R0 の自己照合が実機で確かめる。
- 並べて書ける組: R1 の後は {R2a → R2b・R2c}・{R3}・{R5}。R4a の後は {R4b → R4c}・{R7}・{R6}。実機の受入は 1 台なので番号の順。
- 実機で確かめる事は §5.6 と §8 の各段の末尾。受入の入口は両機種で同じ `gfxmode list`・`test`・`set`・`set default` と Settings、`ver`。足すコマンドは無い。

## 10. 危険と、起きた時

| 起きる事 | 段 | 戻り方 |
|---|---|---|
| モニターが「範囲の外」 | R2 | `gfxmode test` の間は 10 秒。それ以外は電源 (§4) |
| 部品の中で止まる | R0〜 | 電源 (§4)。LAN は表示より前に開くが、起動の途中では rshell は届かない |
| 最初の `init` の中で核ごと止まる | R1 | 起動ログは残らない。値は R0 の版を先に 1 回起動して採る。画面の写真を撮る (OF の絵が残る = 消灯の前、真っ黒 = 消灯〜点灯の間)。電源 |
| 描画が止まる | R4a〜 | リセット 1 回 → IO → 文字は出る |
| DMA が RAM を壊す | R4c〜 | 表に載せるのは自分で取った頁だけ。電源 |
| 割り込みが鳴り続ける | R5 | 100 ms の確かめで許しを落とす |

## 11. 決めた点 (PM、2026-12-27)

1. **VRAM が 16 MB だった時のモード替え**: ライブラリの `gfx2_draw_mode` は新しい走査の面を取ってから古い面を返す。1280x1024x32 (走査 + 裏 10.5 MB) → 1600x1200x32 (7.7 MB) は 14.2 MB に入らず、NOSPC で前の画面のまま断られる。R0 で 16 MB と出たら R4a で、NOSPC の時だけ同じ幅と高さの INDEX8・SYSMEM の行を 1 度経由して取り直す (共通のライブラリに約 15 行、画面が 1 回多く消える)。32 MB なら要らない。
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
