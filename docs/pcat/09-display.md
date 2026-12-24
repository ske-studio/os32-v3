# PC/AT の画面

> 状態: **現行 (2026-12-25)** — この章は VGA の文字画面、VBE、Multiboot のフレームバッファ、固有のドライバの段分けと、それを OS32 の表示の口に載せる形を持つ。未確認は [未] で示す。

## 要点

- PC/AT は PowerMac の形に近い。**起動の段で線形のフレームバッファ (LFB) を決め、カーネルは番地・1 行の幅・寸法・深さだけを受け取る**。`of_fb` と `fbcon` がそのまま土台になる。
- VBE は実モードの BIOS の口。カーネルに入った後は呼ばず、ローダか Multiboot のローダが 1 回だけ使う。V86 と保護モードの口は最初の段では作らない。
- VGA の文字画面は漢字を持てない。使うのは LFB が無い時と、LFB の前の停止の表示 (ASCII だけ) に絞る。日本語は OS32 のフォントを LFB に描く。
- 新しく要る主な物は、起動の情報から `of_fb` を結ぶ薄い提供者、VGA の DAC のパレット書き、VGA 文字画面の非常用の出力。
- 8 bpp が取れない機械だけ、出す時に 16・32 bpp へ直す変換が要る。
- 固有のドライバ (Cirrus・UniChrome・GeForce) は後の段。どれも BIOS の VBE が LFB を出せば画面は出る見込みで、出すかは起動の時に 4F00h・4F01h で見る (KM400 と手持ちの GeForce は [未])。

## 3 機種の違い

| 項目 | PC-98 | PowerMac | PC/AT |
|---|---|---|---|
| 文字画面 | 文字 0xA0000・属性 0xA2000 (`TVRAM_CHAR_BASE`・`TVRAM_ATTR_BASE`)。1 文字 2 バイト、属性は別の面 | 無し | 0xB8000。文字と属性が 1 バイトずつ交互 [1] |
| 漢字 | 文字 VRAM に JIS コードを置くとハードウェアが描く | フォントのファイルから描く | ハードウェアには無い (字形は 256 個、最大 512 個) [1]。フォントのファイルから描く |
| 属性 | 表示・点滅・反転・下線・縦線・色 3 bit (`TATTR_*`)、背景色は無い | `fbcon` が `TATTR_*` と同じ並びを解く | 前景 4 bit + 背景 4 bit (点滅を使う時は 3 bit) [1][2] |
| カーソル | GDC (`console_hw_cursor_enable`) | `fbcon` が描く | CRTC の番号 0Ah・0Bh・0Eh・0Fh [3]。LFB では `fbcon` が描く |
| 図形の画面 | GDC の面、PEGC、Cirrus、GeForce | Open Firmware が決めた 8 bpp の線形の画面 | VBE か Multiboot のローダが決めた線形の画面 |
| 画面の決め手 | カーネルのドライバ | ファームウェア | 起動の段の BIOS |
| 色の表 | `display_palette4_write` ほか | QEMU の std VGA は BAR2 の DAC (`display_provider.c` の `std_vga_write`)、ほかは決められた色の中の近い色 | VGA の DAC (3C8h・3C9h) |
| フォント | 内蔵の漢字 ROM (`sys/dev/video/kcg/`) かファイル | ファイル (`kcg_file_api`) | ファイル (`kcg_file_api`) |
| PCI の画面の初期化 | PC の BIOS が走らない。GeForce は自前で初期化 (`devinit.c`) | ファームウェア任せ | BIOS が電源投入の時に済ませる |

## ハードウェアの事実

### VGA の文字画面

- カラーの文字画面は B8000h から [5]。1 桁は「文字、属性」の 2 バイトで、80×25 は 4000 バイト [1]。白黒の画面は扱わない。
- 属性は bit 3〜0 が前景、bit 7〜4 が背景。属性制御器の点滅の設定が入っていると bit 7 は点滅になり、背景は 8 色になる [1][2]。
- 字形は VRAM の面 2 に置く。同時に使えるのは 256 個、属性の bit 3 を字形の組の選択に使えば 512 個 [1]。漢字の表示には足りない。
- 番号の口は 3D4h、値の口は 3D5h (白黒は 3B4h・3B5h) [3]。使う番号は次だけでよい。

| 番号 | 意味 | 使う時 |
|---|---|---|
| 0Ah | カーソルの開始の走査線。bit 5 = 1 で消す [3] | 停止の表示の前に消す |
| 0Bh | カーソルの終わりの走査線 [3] | 形を変える時 |
| 0Ch・0Dh | 表示の開始位置の上位・下位 [3] | 0 に戻す |
| 0Eh・0Fh | カーソルの位置の上位・下位 [4] | 位置はバイトでなく桁の番号 |

- DAC は 3C8h に書く番号、3C9h に赤・緑・青の順で 3 回 (口は [5]、順は今の `std_vga_write` と同じ)。VBE で画面モードを決めた直後は 6 bit ずつ [6]。PC-98 のアナログのパレットとは口も並びも別。
- 垂直帰線は 3DAh の bit 3 で見る [5]。VBE の画面で使えるのは下の「VGA の口を直に触ってよい条件」を満たす時だけ。満たさない画面モードで待つと、待ちが終わらない事がある [6]。

### VBE 2/3

呼び方は実モードの INT 10h、AH=4Fh。戻りの AL が 4Fh なら口が在り、AH が 0 なら成功 [6]。

| 機能 | 内容 [6] | OS32 で使うか |
|---|---|---|
| 4F00h | 制御器の情報 (512 バイト)。呼ぶ前に先頭へ `VBE2` を置くと 2.0 以後の欄が入る。画面モードの番号の表への遠いポインタ (FFFFh で終わり)、VRAM の量 (64 KB 単位)、Capabilities | 使う |
| 4F01h | 1 つの画面モードの情報 | 使う |
| 4F02h | 画面モードの設定。BX の bit 0〜8 が番号、bit 14 = LFB、bit 15 = VRAM を消さない | 使う |
| 4F03h | 今の画面モード | 確かめに使う |
| 4F04h | 状態の保存と復元 | 使わない |
| 4F05h | 64 KB の窓の切替 | 使わない (LFB だけ) |
| 4F06h・4F07h | 1 行の幅・表示の開始位置 | 最初は使わない |
| 4F08h・4F09h | DAC の幅・パレット。設定し直すと 6 bit に戻る。4F09h の並びは青・緑・赤・空き | VGA 互換の画面モードならカーネルが DAC を直に書く。そうでなければローダが 4F09h で色の表を決める |
| 4F0Ah | 保護モードから呼べる 4F05h・4F07h・4F09h の写し。3.0 では任意 | 使わない |
| 4F15h | DDC/EDID。任意の機能で、中身は別の規格 (VBE/DDC) | 後の段。画面の寸法の案内 |

4F01h の情報で見る欄 [6]:

- ModeAttributes の bit 0 (今の装置で使える)、bit 4 (図形)、bit 7 (LFB が在る)。3 つとも 1 の物だけを候補にする。
- 寸法、1 画素の bit 数、MemoryModel (04h = 詰めた画素、06h = 直接の色)、NumberOfPlanes、色の位置と幅。04h だけでは 1 バイトの番号の色と決まらないので、**8 bit・面 1 枚**も確かめる。
- PhysBasePtr (2.0 から) が LFB の物理番地。
- 1 行の幅は BytesPerScanLine。3.0 では LFB 用の LinBytesPerScanLine と LFB 用の色の欄が別にあり、3.0 以上ならこちらを使う。**幅 × 深さで計算しない**。
- 規格の番号のうち 8 bpp は 100h = 640×400、101h = 640×480、103h = 800×600。24・32 bpp の番号は機械ごとに違うので、番号を固定せず 4F00h の表をたどる。
- 4F02h の後の VRAM は消えていない事があるので、自分で消す。
- Capabilities の bit 0 は DAC を 8 bit にできる印、bit 1 は制御器が VGA 互換でない印。
- **VGA の口を直に触ってよい条件**: Capabilities の bit 1 と、選んだ画面モードの ModeAttributes の bit 5 (その画面モードが VGA 互換でない印) が**両方 0** の時だけ、DAC (3C8h・3C9h) と 3DAh を使う。制御器が互換でも、画面モードごとに互換でない事がある [6]。ローダはこの判定を起動の情報に入れて渡す。

4F15h の使い方 (FreeBSD のローダの実装 [7]): BL=00h で対応を問い、BL=01h・CX=0・DX=塊の番号・ES:DI=128 バイトの場所で EDID を読む。先頭の決まった 8 バイトを確かめてから使う。

### いつ BIOS を呼べるか

| 形 | 要る物 | 判断 |
|---|---|---|
| 実モード | ローダが保護モードに入る前に呼ぶ | **採る**。ほかの物が要らない |
| V86 | V86 の監視部、BIOS の番地の 1 対 1 の写像、ポートの許可、BIOS が使う割り込みの転送 | 採らない。今の V86 は PC-98 の BIOS と装置に合わせてある (`sys/platform/pc98/legacy/`) |
| 4F0Ah の写し | 4F0Ah を実モードで 1 回呼んで写す | 採らない。画面モードの設定は含まない |
| VBE 3.0 の保護モードの口 | BIOS の写し、BIOS のデータ域の代わり、16 bit のセグメント、専用のスタック、最初に初期化の入口 [6] | 採らない。任意の機能で、呼べる機能も限られる |

画面モードを変えるのは起動し直す時だけになる。動いたまま変える機能は固有のドライバの段で足す。

### Multiboot のフレームバッファ

- Multiboot 1 のヘッダの flags の bit 2 で、望む種類 (0 = 線形の図形、1 = 文字)・幅・高さ・深さを書ける。**望みであって約束ではなく**、別の寸法で来る事がある [8]。
- 渡される情報は flags の bit 12 が 1 の時だけ有効で、番地 (64 bit)・1 行の幅・寸法・深さ・種類が入る。種類は 0 = 番号の色 (色の表つき)、1 = 直接の色 (位置と幅つき)、2 = 文字画面。種類 2 の寸法は桁と行で、画素ではない [8]。
- flags の bit 11 の VBE の情報は、4F00h・4F01h の情報を置いた所の物理番地と、画面モードの番号。VBE でない画面でもローダが VBE に見せた情報を作る事がある [8]。DAC を直に触る判定には、合成かもしれない事を含めて使う。
- カーネルは、種類・深さ・番地が 4 GB 未満・1 行の幅 × 高さが窓に入る事を見てから使う。種類 2 は文字画面の道へ回す。bit 12 が無い時に文字画面だとは決まっていない。Multiboot 1 は起動の時の画面モードを約束しないので、文字画面を使うなら自分のローダで画面モード 3 に決めた時だけにし、分からない時はシリアルだけに出す。
- QEMU の `-kernel` で起動した時にフレームバッファの情報が来るかは [未]。来ない前提で、画面の確かめは起動の像 (BIOS からローダを通す道) で行う。

### 装置ごとの事実

| 装置 | 見分け方 | LFB | 固有のドライバで得る物 |
|---|---|---|---|
| QEMU の std VGA (既定) | PCI 1234:1111 [9] | BAR0 (既定 16 MB)。BAR2 の 4 KB に EDID・VGA のポート・画面の寸法のレジスタの写し [9] | BIOS 無しの画面モードの変更 |
| QEMU の Cirrus (`-vga cirrus`) | PCI 1013:00B8 (GD 5446) [10][11] | BIOS が出す見込み [未] | 矩形の塗り・写し。PC-98 用の `sys/dev/video/cirrus/` が使える |
| VIA UniChrome (KM400 内蔵) | PCI 1106:7205 [11] | BIOS が出すかは [未]。レジスタは PCI の領域 1、VRAM は領域 0 (後の世代は 2) [12] | 画面モード、2D の塗り・写し |
| GeForce 6200 (手持ち、NV44A) | PCI 10DE:0221 [11] | BIOS が出すかは [未] | 今の GeForce のドライバの機能 |

- std VGA の寸法のレジスタは、番号 1 = 幅、2 = 高さ、3 = 深さ、4 = 有効 (bit 0 = 有効、bit 5 = DAC 8 bit、bit 6 = LFB、bit 7 = 消さない)。無効にしてから寸法を書き、最後に有効にする [13]。ポートは 1CEh・1CFh、BAR2 では 500h から 2 バイトずつ [9]。
- UniChrome は、KM400 そのもののレジスタの資料を見つけていない (公開されているかは [未])。手本は openChrome の KM400 の分岐 [12] と、後の世代の公式の資料 [14]。NetBSD の `unichromefb` は 7205 を対象にしていない。
- GeForce は、PC-98 では BIOS が走らないので自前の初期化が要った。PC/AT では VGA の BIOS が先に初期化する。だから **PC/AT では VBE の LFB が出ればそれで始め、`devinit` を通さない**。後で今のドライバを載せる時は、初期化済みのカードから始める道が要る。

## OS32 で要る実装

### 段分け

1. **文字画面だけ**: 0xB8000 に ASCII で起動の跡と停止の理由を出す。
2. **LFB の端末と GUI**: ローダか Multiboot が決めた画面を `of_fb` に結ぶ。最初の版はここまで。
3. **固有のドライバ**: Cirrus (QEMU で確かめられる) → 手持ちのカードか内蔵の画面。速さと、動いたままの画面モードの変更が目当て。

### 使い回す物と書く物

| 要る物 | 今ある口 | 使い回せる物 | 新しく書く物 |
|---|---|---|---|
| 線形の画面の土台 | `struct of_fb_desc`、`of_fb_bind`・`of_fb_present`・`of_fb_scroll`、`gfx_backend_of_fb` (`sys/dev/video/of_fb/backend_of_fb.c`) | 8 bpp ならそのまま。RAM の裏の面と実の画面を分ける形も同じ | 起動の情報を `of_fb_desc` に入れる提供者。手本は `sys/platform/powermac/display_provider.c` の `display_provider_boot_reserve` |
| 画面の写像 | `paging_device_map`、台帳 (`ledger_device_commit`・`ledger_surface_create`) | そのまま | LFB の番地を PCI の BAR と突き合わせて予約する。書き込みをまとめる設定 (WC) は後の段 |
| 色の表 | `of_fb_register_palette` | 登録の口 | VGA 互換の画面モードだけ、3C8h・3C9h に書く関数 1 つを登録する。互換でない時は登録せず、**実の色の表を `of_fb_desc.clut` に渡す**。`nearest_clut` はこの表と比べて近い色を選ぶので、表が実物と違うと色が狂う。作り方は下の「`clut` の作り方」 |
| 16・32 bpp の画面 | `gfx2_fmt_info`・`gfx2_from_argb` (`sys/hal/gfx/v2/format.c`) | 形式の表 | 裏の面 (番号の色) から直接の色へ直しながら写す関数。256 個の変換表を色の表の更新で作り直す |
| 文字端末 | `fbcon_attach` (`sys/kern/console/fbcon.c`)、`con_backend_*` (`console_backend.h`) | そのまま。640×400 で 80×25 | 端末を結ぶ手順だけ。手本は PowerMac の `console_text.c` |
| フォント | `kcg_file_api` (`sys/kern/console/font_source_kcg.c`)、`SYS_FB_FONT` | そのまま | PowerMac の `kcg.c` と同じ薄い結び |
| 平面の口 | `platform_display.h` の `display_*` | — | PC-98 の平面の関数の空の実装 (PowerMac の `display.c` と同じ形) |
| 非常用の表示 | `platform_emergency.h`・`platform_kprintf.h`・`platform_display_fallback.h` | 口だけ | 0xB8000 の ASCII の出力。LFB に替えた後は 0xB8000 が見えないので、LFB の時は `fbcon` とシリアルに出す |
| 起動の画面の選択 | ローダ (起動の章) | — | 4F00h〜4F02h を呼び、選んだ物を起動の情報に写す |
| Cirrus | `wab_cirrus.c`・`backend_cirrus.c` と `struct WabGlue` (`wab_glue.h`) | レジスタの扱いと塗り・写し | PC/AT 用の `WabGlue`: ポートは 1 対 1、番地は PCI の BAR。5446 と、今の対象 5430 の差の確かめ |
| GeForce | `sys/dev/video/geforce/` | 層 1〜4 | 初期化済みのカードから始める道と、PC/AT の PCI の資源の結び |
| UniChrome | 無し | GfxBackend の口 | 画面モードと 2D。必要になった時だけ |

### `clut` の作り方

`of_fb_desc.clut` は**赤・緑・青の 3 バイト × 必ず 256 個、成分は 0〜255** (`nearest_clut`・`of_fb_enter_frame`・`send_boot_colors` が 256 個を読む)。起動の側の表は形が違うので、写す時に直す。

- **VBE (自分のローダ)**: 4F09h の表は 1 色 4 バイトで、青・緑・赤・空きの順。成分は DAC の幅で、画面モードを決めた直後は 6 bit (0〜63) [6]。
  1. 画面モードを決めた後、4F08h の BL=01h で今の幅を得る。広げないなら 6 bit のまま。
  2. 決めた 256 色を、その幅の値で 4F09h の BL=00h に渡して書く (読み出しの BL=01h は 3.0 で必須でなくなったので当てにしない [6])。
  3. 書いた値から `clut` を作る。並びを赤・緑・青に替え、空きを捨て、6 bit の値 v は `(v << 2) | (v >> 4)` で 0〜255 に広げる。8 bit ならそのまま。
- **Multiboot の種類 0**: 表は赤・緑・青の 3 バイトで並びは同じだが、色の数 (`framebuffer_palette_num_colors`) は決まっていない [8]。表は起動の情報の置き場に在るので、早い段で自分の場所へ写す。
  - 256 個: そのまま写して使う。
  - 256 個未満: そのまま渡すと表の外を読む。残りを適当な色で埋めるだけでも、埋めた番号の実の色が分からず、画面の色が合わない。DAC を直に触ってよいと分かっている時だけ、自分の 256 色の表を `clut` にし、`of_fb_register_palette` で全部書く。分からない時はこの画面を使わず、シリアルだけに出す (図形の画面なので 0xB8000 の文字も見えない)。

### 画面モードの口との合わせ方

- 今の決まりは [GFX_MODES_DESIGN](../decisions/gui/GFX_MODES_DESIGN.md)。形式は表で持ち、ドライバが自分の出せる物を申告し、予約に入らない物は断る。
- PC/AT の LFB の段は「1 つの画面モードだけを申告する」ドライバになる。PowerMac と同じ形で、共通の側は変えない。
- 裏の面の大きさは今の決まりに従う。画面の方が大きい時の見せ方も PowerMac と揃える。
- 選ぶ順の案: 8 bpp・LFB の 640×480 → 8 bpp のほかの寸法 → 32 bpp → 16 bpp → 文字画面。8 bpp を先にするのは、変換が要らず `of_fb` がそのまま動くから。

### 範囲外

- UEFI の画面の口 (GOP): BIOS 起動だけを的にするので扱わない。
- 平面 16 色の VGA の図形画面と 64 KB の窓の切替: LFB を持つ機械だけを的にするので扱わない。
- 複数の画面: OS32 は画面 1 つの前提。

## 確かめ方

| 内容 | QEMU の pc | 実機 |
|---|---|---|
| 文字画面とカーソル | 確かめられる | — |
| VBE の選択、LFB、8 bpp の色の表 | std VGA の BIOS で確かめられる | 機械ごとの画面モードの表・1 行の幅・DAC の幅 |
| 32・16 bpp の変換 | 深さを選んで確かめられる | 色の位置の並び |
| Cirrus のドライバ | `-vga cirrus` で確かめられる | 5446 の実機が在る時だけ |
| EDID | std VGA は EDID を持つ [9]。BIOS の 4F15h が返すかは [未] | モニターごとの差 |
| UniChrome・GeForce | 確かめられない | 実機だけ |
| LFB への書きの速さ | 目安にならない | 実機だけ |

## 未確認

1. [未] QEMU の `-kernel` (Multiboot 1) がフレームバッファの情報を渡すか。
2. [未] QEMU の std VGA の BIOS が 4F15h に答えるか。
3. [未] QEMU の Cirrus と KM400 の内蔵の画面の BIOS が 8 bpp の LFB を出すか。
4. [未] 手持ちの GeForce 6200 の BIOS の画面モードの表 (8 bpp の LFB の有無、VRAM の量の申告)。
5. [未] KM400 のレジスタの資料が公開されているか。
6. [未] VBE/DDC の規格の本文。4F15h の引数は FreeBSD の実装から取った。
7. [未] 今の Cirrus のドライバが 5446 でそのまま動くか。ソースの註は 5446 で動きが分かれる所を挙げている。

資料の食い違い: VBE 3.0 の本文では ModeAttributes の bit 7 が LFB の有無、bit 3 はカラーの印。FreeBSD のローダ [7] の `vbe_mode_is_supported` は 08h (bit 3) を見て「LFB が無い」と註を付けている。OS32 は規格の bit 7 に従う。

## 出典

1. FreeVGA Project「VGA Text Mode Operation」 <http://www.osdever.net/FreeVGA/vga/vgatext.htm> (メーカー資料の代わりの二次の資料。[4]・[5] の BSD のソースと合わせて読む)
2. 同「Attribute Controller Registers」 <http://www.osdever.net/FreeVGA/vga/attrreg.htm>
3. 同「CRT Controller Registers」 <http://www.osdever.net/FreeVGA/vga/crtcreg.htm>
4. NetBSD `sys/dev/ic/mc6845reg.h` (39e07532) <https://github.com/NetBSD/src/blob/39e07532/sys/dev/ic/mc6845reg.h>、FreeVGA「Manipulating the Text-mode Cursor」 <http://www.osdever.net/FreeVGA/vga/textcur.htm>
5. FreeBSD `sys/dev/vt/hw/vga/vt_vga_reg.h` (release/14.3.0) <https://github.com/freebsd/freebsd-src/blob/release/14.3.0/sys/dev/vt/hw/vga/vt_vga_reg.h>
6. VESA「VBE Core Functions Standard」3.0 (1998-09-16)、§3 (画面モード)、§4 (4F00h〜4F0Bh)、保護モードの口の章 <https://pdos.csail.mit.edu/6.828/2018/readings/hardware/vbe3.pdf>
7. FreeBSD `stand/i386/libi386/vbe.c` (release/14.3.0) <https://github.com/freebsd/freebsd-src/blob/release/14.3.0/stand/i386/libi386/vbe.c>
8. 「Multiboot Specification」0.6.96、ヘッダの図形の欄と情報の構造体 <https://www.gnu.org/software/grub/manual/multiboot/multiboot.html>
9. QEMU「QEMU Standard VGA」 <https://www.qemu.org/docs/master/specs/standard-vga.html>
10. QEMU「Invocation」の `-vga` <https://www.qemu.org/docs/master/system/invocation.html>
11. PCI ID Repository `pci.ids` <https://pci-ids.ucw.cz/>
12. openChrome 0.6.0 (MIT、2017-03-07) `src/via_ums.c`・`src/via_display.c` <https://www.x.org/releases/individual/driver/>
13. NetBSD `sys/dev/pci/bochsfbreg.h`・`bochsfb.c` (39e07532) <https://github.com/NetBSD/src/blob/39e07532/sys/dev/pci/bochsfb.c>
14. VIA「Open Graphics Programming Manual: UniChrome Pro II」Part I、R1.08a (後の世代 CX700/VX700 の物) <https://www.x.org/docs/via/>
