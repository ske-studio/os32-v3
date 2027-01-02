## 第5部 デバイスドライバ

ドライバを書く時の決まり: 装置の速い口から作る (U210)、手本に無い処理を勝手に足さない (U215)。本文は [POLICY_DEV.md](POLICY_DEV.md) §1。
PCI 装置の設計・実装の共通の注意は [POLICY_PCIDEV.md](POLICY_PCIDEV.md)。

### §5-1 キーボード (kbd.c / kbd.h)

PC-98キーボードコントローラ制御。IRQ1割り込みハンドラで入力を取得。

| 項目 | 仕様 |
|------|------|
| I/Oポート | 0x41 (データ), 0x43 (コマンド) |
| 割り込み | IRQ1 (INT 0x21) |
| バッファ | u16リングバッファ (256エントリ) |
| バッファ形式 | 上位8bit=スキャンコード, 下位8bit=ASCII |

**API**:

| 関数 | 説明 |
|------|------|
| `kbd_init()` | キーボード初期化、IRQ1有効化 |
| `input_getchar_kapi()` | ASCII 文字を 1 文字待つ |
| `input_getkey()` | スキャンコードと ASCII を返す |
| `input_peekkey()` | 次の打鍵を取り出さずに読む |
| `input_shift_state()` | 最後に取り出した打鍵の修飾 |
| `input_get_modifiers()` | 現在の修飾状態 (SHIFT 01 / CAPS 02 / カナ 04 / GRPH 08 / CTRL 10) |

**修飾キー**: SHIFT・CTRL・GRPH は make で ON、break で OFF。**カナ・CAPS は機械式ロック**で、ロックすると make、
外すと break が来るので同じく make で ON、break で OFF (方式 B。2026-09-26 までは make で反転して break を捨てていた
ため、外しても ON のままだった)。根拠は BIOS ワークエリア 0000:053Ah (INT 09h が make でセット・break でリセット) と
NP21/W の観測 — 経緯と未確認点 (実機) は 票 TASK_KBD_NAV §2。修飾キーはすべて V86 セッション中も
追う (打鍵データはゲストだけへ渡す)。起動時は `kbd_init` が 053Ah のカナ・CAPS ビットを引き継ぐ (起動行 `[kbd] ... lock=XX`)。

**特殊キー (input_getkey()のスキャンコード)**:

| キー | scan | ASCII |
|------|------|-------|
| ↑ | 0x3A | 0x00 |
| ↓ | 0x3D | 0x00 |
| ← | 0x3B | 0x00 |
| → | 0x3C | 0x00 |
| Home | 0x3E | 0x00 |
| Del | 0x39 | 0x00 |
| Tab | - | 0x09 |
| ESC | - | 0x1B |
| BS | - | 0x08 |
| Enter | - | 0x0D |

### §5-2 フロッピーディスク (fdc.c / fdc.h)

BIOS (INT 1Bh) を使用せず、I/Oポート直接制御および DMA (μPD8237A ch2) 転送による完全なハードウェア制御を実装している。

| 項目 | 仕様 |
|------|------|
| I/Oポート | 0x90 (メインステータス `FDC_MSR`), 0x92 (データ `FDC_FIFO`), 0x94 (コントロール `FDC_CTRL`) |
| 転送方式 | DMA (μPD8237A ch2)。アドレス 0x09 / カウント 0x0B / バンク 0x23 / マスク 0x15 / モード 0x17 / F-F クリア 0x19 (`sys/dev/block/fdc.h`) |
| 割り込み | IRQ11 (`fdc_irq_fired`) を待つ。上限は**機構の最悪値**から導く: SEEK/RECALIBRATE 1.5s (SRT 8ms × 80 トラック)、READ/WRITE 1s (最大 2 回転 + ヘッドロード)、リセット 0.5s (`sys/dev/block/fdc.h`)。以前の 200ms 一本値は NP21/W 基準で実機のシークに足りなかった ([POLICY_DEBUG §4-51](POLICY_DEBUG.md#4-51-fdc-の時間と-dma)) |
| 割り込みの回収 | SEEK/RECALIBRATE の前に SENSE INTERRUPT STATUS で未回収分を排水 (上限 4、ST0=80h で尽きる)。pending 無しの SIS は **ST0 1 バイトだけ**返るので PCN を読まない。タイムアウト後も SIS を 1 回出し、SE が立っていれば取りこぼしとして完了扱い。RECALIBRATE の EC は再試行の合図 (2 回まで)。判定は `sys/dev/block/fdc_decide.c` (純粋関数) |
| リトライ | READ/WRITE は 3 回。失敗した試行の後に `fdc_recover()` (リセット → Specify → 排水 → recalibrate)。最終失敗だけ `[fdc] read fail ... st0/st1/st2` を 1 行出す ([V4]) |
| DMAバッファ | 静的な領域から、最大 1 トラック分 (18 × 512 B、`FDC_DMA_BUF_SIZE`) の窓を 64 KiB の境をまたがない位置に取る ([HW2])。`fdc_init()` が起動時に検査する |

**API**:

| 関数 | 説明 |
|------|------|
| `fdc_init()` | FDCコントローラの初期化 |
| `fdc_read_sector(drv, cyl, head, sect, buf)` | CHS指定で1セクタ読込 |
| `fdc_write_sectors(drv, cyl, head, sect, count, g, buf)` | 同じトラックの続き `count` セクタを 1 回の WRITE DATA で書込。`fdd_write_lba` (`sys/dev/block/fdc_device.c`) が依頼をトラックで切って呼ぶ |

### §5-3 FM音源 (fm.c / fm.h)

YM2203 (OPN) FM音源チップ制御。FM 3ch + SSG 3ch。

| 項目 | 仕様 |
|------|------|
| アドレスポート | 0x0188 |
| データポート | 0x018A |
| FM チャンネル | 3ch (CH1-3) |
| SSG チャンネル | 3ch (A-C) |
| SSG基準クロック | 3,993,600 Hz |

**API**:

| 関数 | 説明 |
|------|------|
| `fm_all_off()` | FM の 3 チャンネルを Key-OFF にする |
| `ssg_all_off()` | SSG の音量を 0 にし、ミキサーを全部 OFF にする |

この 2 本は V86 の出入りの消音だけに使う。アプリは `sndl_chip_*` で chip を開いてレジスタを書く。

### §5-4 RS-232C (serial.c / serial.h)

μPD8251A (USART) 内蔵シリアルポート制御。

| 項目 | 仕様 |
|------|------|
| データポート | 0x30 |
| コマンドポート | 0x32 |
| 信号ポート | 0x33 |
| 割り込みマスク | 0x35 |
| ボーレートタイマ | PIT カウンタ#2 (0x75) |
| 受信バッファ | 256バイト リングバッファ |
| IRQ | IRQ4 |

**API**:

| 関数 | 説明 |
|------|------|
| `serial_init(baud)` | 指定速度で初期化 (起動時の既定は 9600bps) |
| `serial_putchar(c)` | 1文字送信 (TxRDY待ち+hltスリープ) |
| `serial_puts(str)` | 文字列送信 (16Bごとにフロー制御) |
| `serial_getchar()` | 1文字受信 (ブロッキング) |
| `serial_trygetchar()` | 1文字受信 (ノンブロッキング) |

**フロー制御**: `serial_puts`は16バイトごとに`io_wait`を挿入し、NP21/Wのパイプバッファ溢れを防止する。

KAPI の `serial_puts` は共通の port service で文字列を走査し、各バイトの送信前に共通の実行制御で USER 中断要求と GUI の STOP を確認する。送信は `serial_putchar` を使い、送信を試みた 16 バイトごとに PC-98 後端で `io_wait` を 2 回行う。

### §5-5 グラフィック (gfx/ HAL / libos32gfx2)

CPU直接描画＋バックバッファ方式。カーネル層 (`gfx/`) はバックバッファ管理とVRAM転送を担当し、高レベルな描画機能は外部プログラム用ライブラリ `libos32gfx2.a` (`userland/lib/gfx/v2/`) に分離されている。全画面描画は [SDK の例](../sdk/README.md) を参照。

PowerMac の Rage 128 は輪と VRAM の裏面を使え、鏡が無ければ表示の写しを発行して戻る。動画では条件の合う GART の絵をカードが VRAM へ写す ([RAGE128_DRV_DESIGN](decisions/ppc/RAGE128_DRV_DESIGN.md) §8.5・§8.6)。

**HAL バックエンド表 (GUI v1.1、2026-09-06 現行)**: `sys/include/gfx_hal.h` の `GfxBackend`
(probe / init / query / present_rect / set_palette / fill_rect / blit / enter / leave / shutdown、
`bb_base` / `bb_size` / `bb_pitch` / `bb_format`) を装置ごとに持ち、auto では **GeForce → Trident →
hal-emu → Cirrus → PEGC → 9801** で最初に見つかったものを使う。`/etc/system.cfg` の `GFX=pc98|pegc|cirrus|geforce|trident|hal_emu|auto`
(`gfxmode` コマンドが書く) で強制できる。能力は `gfx_screen_info()` (契約 G5) で問い合わせ、
GUI もアプリも 400 ライン / 16 色 / プレーンを決め打ちしない。

表示能力は `GfxBackend` のモード表、形式の bpp・面数は `gfx_format.h` が持つ。
選択時に CLIENT / DISPLAY の予約容量と照合し、不足する候補はハード設定前に標準 planar へ戻す。
起動予約と SURFACE の型板は固定で、planar 200 でも面間隔は 32,000 bytes のまま。
開始後の FB は選択行の幅・pitch と現在高さを使い、未開始の内部 FB は起動時の planar 400 を返す。
`gfx_screen_info()` の高さは描画中は現在高さ、開始前・終了後は既定行 (planar 400 / packed 480)。
高解像度の予約拡大・ハード設定は対象外。詳細は [モードの表](design/include/gfx_mode.md) と [容量の照合](design/gfx/gfx_core.md)。

| バックエンド | 画面 | バックバッファ (CPU が描く面) | 表示面へ | 能力ビット |
|---|---|---|---|---|
| `backend_pc98.c` (9801) | 640×400×16 (4 プレーン) | pool から確保した 32 頁 (SURFACE) | CPU 転送 + ページフリップ | TEXT_OVERLAY, PAGE_FLIP |
| `backend_pegc.c` (9821 PEGC) | 640×480×256 (PACKED8) | 主記憶 300KB (起動時の ⑥ が使える RAM の上端 (`pgalloc_limit_pfn`) から確保、15 MiB 以下の機械では従来と同じ番地、台帳の SURFACE — TASK_T1_LEDGER §3-8) | CPU 転送 (F00000h または FFF00000h (043Bh bit2=1) リニア窓、09A8h・GDC クロック・SYNC・PITCH・SCROLL を明示して 480 ライン) | TEXT_OVERLAY (合成ありと実測) |
| `backend_cirrus.c` (CL-GD5430、Xe10 内蔵) | 640×480×256 | カード VRAM のクライアント面 (リニア窓 0xFE000000 (デバイス窓の帯) + 04B000h、300KB) | エンジン BLT (`present_rect` = 非表示面 → 表示面)。塗り / 転送も HW、256 画素以下は CPU 直書き | HW_FILL, HW_BLT (映像はリレーで切替、TEXT_OVERLAY 無し) |
| `hal_emu.c` (NP21/W の仮想装置) | 640×400〜1920×1200 の 21 の大きさ × 3 形式 (計 63 モード) | 起動時に主記憶の 1/4 (最大 64 MiB) を VRAM に予約 | 装置が塗り・転送・3D 描画・MPEG のマクロブロック復号を行う ([設計](design/drivers/video/pc98/hal_emu.md)) | HW_FILL, HW_BLT |

デバイス窓は master PD に **supervisor + PCD** で張り、CPL=3 に見せるのはクライアント面だけ
(表示面へ直接描かせない = 契約 G4。写像の規則は [02 §2-1](02_memory.md))。counters
(`gfx_stats`: present_bytes / hw_ops / io_accesses / commits) で「CPU が運んだ量」と
「エンジンに任せた回数」を測る (NP21/W では時間が測れないため)。設計と経緯は
設計 `docs/design/include/gfx_hal.md`、Cirrus の資料は `sys/platform/pc98/wab_xe10.h` と
`drivers/video/cirrus/wab_*`。NP21/W では Cirrus は ini の `USEGD5430=true` / `GD5430TYPE=91` (Xe10) を要する ([D2])。

**PEGC 480 ラインの SYNC を実機の ROM から採る — `v86 -g`** (KAPI v68 `v86_gdc_capture`、
`sys/platform/pc98/legacy/v86_gcap.c`、採取の記録は `docs/archive/realhw/TASK_PEGC480_REALHW.md` §3):
`sys/platform/pc98/pegc.h` の 480 ラインの SYNC は実機 Ra266 の ROM から採った値を使う。uPD7220 の SYNC は読み戻せないため、
採取には V86 の監視部で**実機の ROM の INT 18h** を呼ぶ — AH=31h で今のモードを読み、その値の bit の並び
(NP21/W の bit2 / Bible 3-2 の bit3。その並びとして正しい値になるのがちょうど 1 つのときだけ決め、決まらなければ 30h を呼ばない。
AL bit0 = ラスタスキャンはどちらの並びでも許して 30h へ保つ — 実機 Ra266 は AL=0Dh を返す)
から AH=30h の 640x480 の引数を決めて呼び、同じ AH=30h で元のモードへ戻す (480 を断られたら無変化なので戻しは呼ばない。
戻しが 05h で返らなければ `pegc_restore_text_sync` が AH=31h で読んだ周波数の 400 ラインへ — 24kHz 固定にはしない。
戻すのは同期 (09A8h・SYNC・6Ah・GDC STOP) と、PEGC の probe が通った機種では起動時に記録した GDC クロックと
それに合う PITCH だけで、テキスト CRTC とテキスト GDC の PITCH / CSRFORM は戻さない)。その間、
09A8h・09A0h・60h〜7Ah の偶数・A0h〜A6h の偶数を捕まえて**記録してから実機へ幅どおりに**通し、OUT を畳まずに
512 件まで積む (溢れ・INS/OUTS・66h 付きの IN/OUT EAX・AH≠05h は失敗で、列は出さない)。通常の V86 で素通しの
ポート (GRCG 7Ch・7Eh、EGC 4A0h〜、5Fh、パレット、FM) は捕まえないので記録に出ない。ROM の 1 呼び出しは IF を立てたまま
入る (`v86_gcap_keep_if`) ので 3 秒の見切りと脱出ホットキーが効く (ROM が自分で CLI して回るときだけは #GP の番犬頼み)。通常の V86 の開始・終了
(画面を 200 ライン / 400 ライン・16 色へ決め打ち) は通らず、最後に CUI を作り直す。出力は画面と rshell の
両方に出る 1 件 1 行の形。`v86 -g -t` は決まった I/O 列の試験ゲストで記録器を確かめる (実機へ通さない)。
NP21/W の ROM は SYNC を内部状態へ直接書くので、エミュレータでは SYNC の列は採れない (件数は構成次第)。
記録器は KDEBUG 部品の中なので `KDEBUG=1` の起動でだけ動く (OFF は NOSYS)。
[未] ROM の AH=30h の後は VSYNC 割り込みが止まり 0064h への書き込みで再開する ([U] io_disp.md) が、`v86 -g` は CUI を作り直すだけで 0064h を書かない。

**PEGC の 480 ラインへの出入りは起動時の BIOS 状態に頼らず、実機 ROM の OUT 列に合わせる** (2026-09-29〜、経緯は [POLICY_DEBUG §4-62](POLICY_DEBUG.md#4-62-pegc-の実機モード)):
`pegc_apply_timing` が 1 か所で 09A8h → 6Ah GDC クロック (83h・85h = 5MHz) → 両 GDC の SYNC → グラフィック GDC の
PITCH (80) → SCROLL → 表示開始の順に書く (クロックは SYNC の前 — Bible 3-2 表3-2)。戻りは起動時に 09A0h
(sel 09h の bit0 = CLOCK-1、読み値 bit1 = CLOCK-2) で読んだクロックへ戻し、PITCH (書き込み専用)・グラフィック GDC の SYNC・
SCROLL の IM もそのクロックとの組で選ぶ (両方 5MHz なら PITCH 80・C/R 4Eh・IM 1、それ以外は 40・26h・0 — Bible 2-6 表2-27、2-7)。値は [sys/platform/pc98/pegc.h](../sys/platform/pc98/pegc.h) §10 に集約する。480 ラインと 400 ライン・31kHz の戻り (グラフィック GDC 2.5MHz) は実機 ROM の採取値。400 ライン・24kHz と 31kHz の 5MHz 用は実機未採取で、資料・NP21/W 由来の値を使う。GDC へは 1 バイトずつステータスの FIFO を見てから書く (コマンドの前は EMPTY、パラメータの前は FULL でない。
上限 2µs × 5000 回で打ち切って数える — `pegc_gdc_fifo_timeouts`、kernel.map から読める)。09A8h へは bit1,0 だけを書く
(実機の読みは 81h だが bit7〜2 は「常に 0」、PLL を持つ機種がある)。

- **順序と中身**: 入る (`pegc_init`) と戻る (`pegc_text_sync_400`) は同じ `pegc_apply_timing` を値だけ替えて通り、実機 Ra266 の ROM (INT 18h AH=30h) の列の順に書く — 6Ah 拡張モード (07h・21h・06h) と 41h → 表示停止 (68h 0Eh) → 09A8h (今の D0 が目標と違うときだけ、bit1,0 だけ) → GDC クロック → 両 GDC の RESET・MASTER/SLAVE と SYNC → テキスト CSRFORM・グラフィック CSRFORM (L/R = 0) → STOP2 → 両 GDC の PITCH・ZOOM・SCROLL (グラフィック LEN 3FFh) → 68h 08h・6Ah 69h (800 ライン構成)・6Eh (拡張アトリビュート、各書き込みの後に 5Fh の待ち)・テキスト CRTC (70h〜7Ah) → 68h 0Fh → START (ROM は両 GDC を止めたまま返すので、OS32 が呼び手として出す。480 では `pegc_init` が VRAM・文字面の消去とパレットの後に両 GDC、戻りではテキストだけ 6Bh)。ROM の待ちに合わせて 7 か所で VSYNC を待ち、1 回 50ms で打ち切って `pegc_vsync_timeouts` を数える。CUI へ戻るときは ROM の CSRFORM がカーソル非表示なので `console_hw_cursor_enable()` で戻す。
- **ROM の記録が期待値**: 実機 ROM の 480 / 戻りの OUT 列 (各 94 行) は `pegc_mode_host.c (旧版 74eab42d0979)` の `ROM_S480` / `ROM_BACK` に数値のまま残っている。旧版の検査 `check-pegc-mode-host` で実物の列と 1 行ずつ比べた (今は無い)。比べたのは 480 に入る列 (`pegc_apply_timing` と START) と `pegc_text_sync_400()` の頭から終わりまで (MMIO・VRAM クリア・パレット・起動時の記録・診断の 09A0h の読みは外す)。違えてよい行は同じ試験の除外表 (`EDIT_COMMON` / `EDIT_BACK` / `ADD_*`) に理由付きで置く: 09A0h 03h の読み、PC-98GS 用の A46Eh・A660h と ROM バンク 063Ch (記録器が実機へ通していない)、描画コマンド A2h 20h・78h ([HW1])、戻りの 68h 09h (OS32 のグラフィックは 400 ライン)。**6Ah 07h・A0h DFh・A2h 28h・6Ah 06h の組は意味が資料に無い未解明の差分で、送っていない** — 実機で表示が崩れたら最初に疑う。
- 480 ラインのときの液晶の OSD (水平・垂直周波数) は未採取 (TASK_TRIDENT_DRIVER の段 0 の残件)。

| 項目 | 仕様 (9801 バックエンド) |
|------|------|
| 解像度 | 640×400 (`gfx_init`) / 640×200 (`gfx_init_200`、縦は HW が 2 倍表示) |
| 色数 | 16色 (4プレーン) |
| ページフリップ | 両モードで自動有効 (ポート A4h = 表示ページ / A6h = アクセスページ) |
| 描画方式 | システムRAMバックバッファ → VRAM一括転送 |
| プレーンサイズ | 32,000バイト (80×400) |
| パレットI/O | 0xA8 (idx), 0xAA (G), 0xAC (R), 0xAE (B)。PEGC / Cirrus はバックエンドの `set_palette` (256 色、下位 16 はシステム色) |

**ページフリッピング** (DEVELOPMENT.md から 2026-09-05 に移動):
PC-9801 の VRAM は各プレーンに物理 2 バンク (64KB) あり、A4h (表示) / A6h (アクセス) で
切り替えられる。非表示ページへ BB から転送してから切り替える (約 3µs) ので、ティアリングが
無く、表示中ページと CPU の書き込み先が異なるためバス競合も起きない。VSYNC 待ちループ
(最大 17ms) は不要。前フレームのダーティ矩形を次フレームにマージする 2 フレーム追跡で
ステイルページを防ぐ。`gfx_present_raster()` はフリップ転送後に VSYNC 同期でパレット
だけ書き換えるのでフリップと併用できる。外部プログラムへの影響は無い (BB ポインタ不変)。
ハードウェア制約 ([HW1] EGC/GRCG/GDC 描画禁止) の理由は [POLICY_DEV.md §3](POLICY_DEV.md)。

**カーネル層 (gfx/) 主要API**:

| 関数 | 説明 |
|------|------|
| `gfx_init()` | 640x400x16初期化 + バックバッファ確保 |
| `gfx_shutdown()` | テキストモード復帰 |
| `gfx_present()` | バックバッファ全面→VRAM転送 |
| `gfx_present_rect(x,y,w,h)` | 矩形領域のみVRAM転送 |
| `gfx_present_dirty()` | ダーティ矩形のみVRAM転送 (KernelAPI経由) |
| `gfx_add_dirty_rect(x,y,w,h)` | ダーティ矩形の登録 (KernelAPI経由) |
| `gfx_screen_info(si)` / `gfx_hw_fill_rect` / `gfx_hw_blit` / `gfx_stats` / `gfx_lease_palette` | HAL の問い合わせ / HW 塗り・転送 (無いバックエンドは `OS32_ERR_NOSYS`、`gfx_init` 前も NOSYS) / カウンタ / パレットリース (KernelAPI v40〜v42) |
| `gfx_hardware_scroll(b, top)` | 縦スクロール (両機種。アプリは `gfx2_draw_scroll`) |
| `gfx_clear(color)` | 画面クリア (カーネル内部用) |
| `gfx_fill_rect(x,y,w,h,c)` | 矩形塗りつぶし (カーネル内部用) |
| `gfx_draw_sprite(x,y,spr)` | スプライト描画 (カーネル内部用) |

**旧 libos32gfx のモジュール (v102 まで)**:

| モジュール | 説明 |
|------------|------|
| `libos32gfx_core.c` | `libos32gfx_init` (gfx_init + attach) / `libos32gfx_attach` (gshell 配下のアプリと shlib: framebuffer 取り直し + **画素形式 `gfx_packed` の判定** + プール初期化。判定をここに集約しないと PACKED8 で漢字が描けない、2026-09-06) |
| `gfx_draw.c` | 描画プリミティブ (pixel, hline, vline, line, rect, fill_rect)。4 プレーンと PACKED8 の両経路 (`gfx_packed`) |
| `gfx_surface.c` | サーフェス管理 (create, free, clear, pixel, fill_rect) |
| `gfx_sprite.c` | スプライト管理 (create, free, draw, 背景退避/復帰) |
| `gfx_blt.c` | ブリット (矩形の退避/復帰) |
| `gfx_font.c` | KCGフォントレンダリング (ANK/漢字/UTF-8文字列) |
| `gfx_kcg.c` | KCGフォント読み出し (ANK/漢字) |
| `gfx_circle.c` | 円/楕円/円弧/太線円の描画 |
| `gfx_bezier.c` | ベジェ曲線 (2次/3次/太線、de Casteljau整数演算) |
| `gfx_math.c` | 整数sin/cos 互換ラッパー (実体は libos32math/trig.c) |
| `gfx_raster.c` | ラスタパレット管理 (clear, add, present) |
| `gfx_dump.c` | VRAM＋パレットのBMPダンプ出力 |
| `gfx_util.asm` | NASM高速ユーティリティ (memcpy/memset最適化等) |
| `lconsole.c` | グラフィックモード用論理コンソール |

GeForce の GF4 表示試験と GF5 機能試験は `sys/dev/video/geforce/diag/` にあり、PC-98 では kdebug が読み込む `hwdev.mod` に収録する。

### §5-6 ATAPI CD-ROM (atapi.c / atapi.h)

IDE バスに接続された ATAPI CD-ROM を制御する。SCSIコマンド (CDB) をPACKETコマンド経由で発行し、セクタ読み出しを行う。

| 項目 | 仕様 |
|------|------|
| I/Oポート | タスクファイル 0x640-0x64E、代替ステータス/デバイス制御 0x74C。バンク切替は 0x430/0x432 (`IDE_BANK0`/`IDE_BANK1`) で、ここはポートではなくプライマリ/セカンダリの選択に使う (`sys/platform/pc98/platform_ide_ports.h`) |
| コマンドプロトコル | ATA PACKET (0xA0) + SCSI CDB |
| 転送方式 | PowerMac の対応装置は READ(10) に DBDMA を使う。ほかの命令と PC-98 は PIO |
| セクタサイズ | 2048バイト |
| アドレッシング | LBA (READ(10) CDB) |
| 対応CDB | TEST UNIT READY, REQUEST SENSE, START STOP UNIT (開始のみ), READ CAPACITY, READ(10) |

**API**:

| 関数 | 説明 |
|------|------|
| `atapi_init()` | セカンダリバンクを調べ、CD-ROM を検出すれば 1、未検出なら 0 を返す |
| `atapi_drive_index()` | 選択したドライブの番号を返す (マスター 0、スレーブ 1)。[ATAPI の宣言](../sys/dev/ata/atapi.h) |
| `atapi_test_unit_ready()` | メディア挿入確認 |
| `atapi_read_capacity(cap)` | メディア容量取得 (AtapiCapacity構造体)。UNIT ATTENTION は REQUEST SENSE で消して出し直す、NOT READY は ASC 3Ah (媒体なし) だけ `ATAPI_ERR_NO_MEDIA` で確定し、04h/02h (initializing command required) には START STOP UNIT (開始) を 1 回だけ出して待たずに出し直し、他は 250ms 置いて `ATAPI_READY_RETRIES` (20) まで出し直す (待ちの合計は 1 装置あたり最大 5 秒 — トレイを閉じた直後の準備中 2〜5 秒を待ちきる。装置が 2 台なら `atapi_init` で最大 10 秒。`cpu_delay_us` は 1 回 100ms (`CPU_DELAY_US_MAX`) で丸めるので、`atapi_delay_us` が 100ms 以下の塊に分けて回す)。準備中のまま諦めたら `[atapi] NOT READY, gave up drv= st= asc/ascq=04/01` の形で最後の ASC/ASCQ を 1 行出す |
| `atapi_read_sectors(lba, count, buf)` | セクタ読み出し (2048B/セクタ, LBA指定)。連続する count セクタを `ATAPI_READ_MAX_SECTORS` (既定 16 = 32KB) ずつの READ(10) で読む。複数セクタが失敗したらその範囲を 1 セクタずつ読み直し、1 セクタでも落ちればそこで失敗 |
| `atapi_media_gen()` | 媒体の世代。エラーレジスタのセンスキーが UNIT ATTENTION (6) / NOT READY (2) のたびに進む。READ(10) の UNIT ATTENTION は `ATAPI_UA_RETRIES` (3) 回まで出し直す (UA を複数積む装置がある) |

- **DMA の受け取り**は A1h の応答から選んだモードを SET FEATURES で設定できた装置に限る。
  最大 32 KiB の記述子を用意し、Features=01h で PACKET を発行して CDB 送出後に DBDMA を始める。
  4 B 整列で全頁を引ければ直接受け、ほかは踏み台から一括で写す。装置の拒否と BSY の期限切れでは DMA を維持する。
  BSY が消えても ACTIVE が残る期限切れ、完了時の DRQ 残り、DEAD では
  `[atapi] DMA read failed st=%02x, retry PIO` を出し、再初期化まで PIO で読む。
- **PIO の受け取り** (PC-98 と、PowerMac で DMA を使えない時や READ(10) 以外の命令): byte count limit (Cylinder Low/High) には `min(バッファ, ATAPI_PIO_BCL_MAX = 0xF800)` を書き、
  データは DRQ ごとに Cylinder Low/High のバイト数だけ読む。偶数長でバッファ内に収まる DRQ は 16bit で格納し、
  奇数長とバッファを超える DRQ はバイトごとの境界判定で受け取る (余剰は読み捨て)。各ブロックの後に ALT_STATUS の空読みで 400ns 置く
  (置かないと前のブロックの DRQ=1 を次のブロックと取り違える)。受け取ったバイト数がちょうど要求どおりでなければ失敗
- **装置の選択**: `atapi_init` はセカンダリの**マスターとスレーブの両方**のシグネチャを見る (居ない装置は ALT_STATUS が
  0xFF なので BSY を待たない)。2 台あれば READ CAPACITY で**媒体の入っている方** (マスター優先) を選ぶ。
  `atapi_drive_index()` = 0 マスター / 1 スレーブ。
- **PACKET の順序** (`atapi_send_cdb`、ATA の規定): バスがいま選んでいる装置が BSY/DRQ で、それが**シグネチャの出た装置**
  なら終わるのを待つ (0xFF や、居ない装置の値は待たない) → DRV_HEAD → 400ns → 選んだ装置の BSY/DRQ クリア待ち →
  Features / Byte Count → PACKET。`atapi_select_bank(1)` はバンクを切り替えるだけで DRV_HEAD は書かない。
  選択の待ちが期限切れ (下の「待ちの上限」) なら **DEVICE RESET (08h、その装置だけ。BSY でも受ける)** → それでも戻らなければ **SRST** (バンクで選んだ
  バスの 2 台。プライマリの HDD には届かない — UNDOCUMENTED io_ide 074Ch、NP21/W `ideio_o74c`。**同じバンク (セカンダリ) の
  ATA HDD (`ide.c` の drive 2 / 3) も戻す**)。SRST は `cpu_delay_us(ATAPI_SRST_HOLD_US = 10µs)` で保持し (ATA/ATAPI-6 §9.2: 5µs 以上)、
  解いてから 2ms 置き (`ATAPI_SRST_SETTLE_US`)、マスターの BSY=0 を最大 31 秒待ってから
  (マスターが居なければ待たない) 使う装置を選び直す (DRV_HEAD → 400ns → BSY=0)。スレーブの SRST 後の BSY は、選び直した後の
  待ち (`s_wait_limit_us`、ふだん 10 秒) までしか待たない。31 秒経っても BSY なら DRV_HEAD を書かずに
  期限切れを返す (`atapi_srst` の戻り値。`atapi_init` はそこで諦める)。どちらの後も装置は
  UNIT ATTENTION を立てるので、次のコマンドの出し直しは呼び手が行う。
  2026-09-26 まではマスターしか見ず、NP21/W で ide2 が空の CD のまま ide3 (セカンダリのスレーブ) に ISO を付けると
  `cd0: block 1 sects` (NP21/W は空のドライブの容量を 0 と答える) になり、1 セクタも読めなかった
- **待ちの上限 (秒、2026-09-26 TASK_ATAPI_TIMEOUT (アーカイブ: `docs/archive/realhw_v21/TASK_ATAPI_TIMEOUT.md`))**: BSY / DRQ の待ちは ALT_STATUS を
  読み直す間に最初の `ATAPI_FAST_POLLS` (20) 回は `ATAPI_FAST_POLL_US` (10µs)、以後は `ATAPI_POLL_US` (100µs) を
  `cpu_delay_us` で挟み、挟んだ時間の合計で上限を数える (`atapi_wait_clear` / `atapi_wait_drq`)。
  それまでは `IDE_TIMEOUT_LOOP` (100 万回の inp、Ra266 で 0.5〜1 秒) で、実機のスピンアップ (READ(10) で 2〜4 秒 BSY) に足りず
  健全な装置を DEVICE RESET で捨てていた。`tick_count` で数えないのは、呼ばれる文脈 (起動時の `atapi_init`、KAPI 経由の読み) で
  PIT の割り込みが来ていると決められないから (時計は `cpu_delay_us` の 1 本だけ。誤差 ±10% は上限の余裕で吸う)。

  | 上限 | 値 | 根拠 |
  |---|---|---|
  | `ATAPI_CMD_TIMEOUT_US` | 10 秒 | 通常の PACKET・装置の選択・DEVICE RESET の後。スピンアップ 4 秒の 2 倍 + 余裕 (-10% でも 9 秒) |
  | `ATAPI_INIT_TIMEOUT_US` | 5 秒 | `atapi_init` の間だけ (シグネチャ・2 台のときの容量確認)。スピンアップ 4 秒は待ちきり、起動の最悪時間を抑える。電源投入直後の長い BSY は SRST の 31 秒が受け持つ |
  | `ATAPI_SRST_TIMEOUT_US` | 31 秒 | SRST の後のマスターの BSY。ATA の規定の最大 |

  **「遅いだけ」と「固まった」の境目**: コマンドの待ちが期限切れになっても DEVICE RESET はしない (期限切れを返すだけ)。
  次のコマンドの装置選択で**さらに上限まで待っても** BSY / DRQ のときだけ DEVICE RESET する — READ(10) の経路では
  BSY が 20 秒続いた装置だけがリセットされる。スピンアップ 3〜9 秒の READ(10) は 1 回目で読める (ホスト試験 `np2_spinup`)。
  DEVICE RESET / SRST の期限切れ / START UNIT は `[atapi] DEVICE RESET (BSY/DRQ past the limit twice) drv= st= limit=10s`、`[atapi] SRST: BSY did not clear, bus marked dead drv= st= limit=31s`、`[atapi] NOT READY, START UNIT ... asc/ascq=04/02` の行を
  `ATAPI_DIAG_MAX` (8) 行まで出す。

  **バスが死んだ印** (`s_bus_dead`): SRST が 31 秒で期限切れになったら立てる。立っているあいだ `atapi_read_sectors` /
  `atapi_read_capacity` / `atapi_test_unit_ready` はバスに触らず即 `ATAPI_ERR_TIMEOUT` を返し、
  最初の 1 回だけ `[atapi] bus dead since SRST timeout, failing at once until atapi_init drv= st= limit=31s` を出す。
  それまでは `ls /cd0` のたびに約 61 秒 (選択の前後 10 + 10、DEVICE RESET の後 10、SRST 31) 待っていた。解くのは次の
  `atapi_init` だけ (呼び直しがバスの再試行)。ホスト試験 `np2_bus_dead`

  **起動の最悪時間** (`atapi_init`、`cpu_delay_us` が数える時間。ホスト試験 `np2_boot_worst` が同じ数に固定):
  装置なし (浮いたバス 0xFF) は SRST の保持 10µs + 解除後 2ms。2 台とも電源投入から BSY のまま (シグネチャも出ない) は
  マスター 5 秒 + スレーブ 5 秒 + SRST 保持 10µs + 2ms + SRST の後 31 秒 = **41.0 秒**で「CD なし」。2 台ともシグネチャは出るが最初の
  PACKET で固まる形は、容量確認 5 秒 + スレーブを選ぶ前の待ち 5 秒 + DEVICE RESET の後 5 秒 + SRST 保持 10µs + 2ms + 31 秒 = **46.0 秒**
  (これが上限)。どちらも `cpu_delay_us` の誤差 (±10%) と inp の時間 (読み 1 回ごとに約 1µs = +1%) の分だけ前後する。
  居ない装置の ALT_STATUS が BSY に見える機械 (0x80 など) では、居る装置が 1 台でもあればシグネチャの確認が居ない装置の
  分だけ 5 秒延びる。**1 台も居なければ 41.0 秒** — シグネチャが出ないので SRST し、`s_present_mask` が空のまま 0x80 を
  「マスターの BSY」と見て 31 秒待つ (上の「2 台とも BSY」と同じ形。`np2_boot_worst` の (c) 5 秒 / (d) 41.002010 秒、SRST 保持の 10µs を含む)
- **読みの失敗の行**: `[atapi] READ(10) drv= lba= n= ret= st= err= sense= got= req=` を起動から `ATAPI_DIAG_MAX` (8) 行まで出す。
  `lba` / `n` と `st` / `err` / `sense` / `got` は**最後に落ちた READ(10)** (複数セクタが落ちて 1 セクタずつ読み直したなら
  その 1 セクタ) とその終わった時点の値、`req=` は呼び手の範囲。`sense=5` は範囲外か空のドライブ (NP21/W は空のドライブへの
  READ(10) を ILLEGAL REQUEST で返す)、`ret=-1` は待ちの期限切れ (`st` はそのときの ALT_STATUS、`got` はそこまでの数)、
  `got` が n×2048 未満は転送が足りない
- READ CAPACITY は 8 バイトちょうど来なければ失敗 (受け皿の残りを容量にしない)。有効バイト数は Byte Count
  (`xfer_size`) で数え、奇数バイトの DRQ で 1 ワード多く読んでも数に入れない (7 バイトを 8 と数えない)
- **ドライブとの相性で困ったら `ATAPI_READ_MAX_SECTORS` を 1 にする** (`sys/dev/ata/atapi.h` の 1 か所、旧来の 1 セクタずつに戻る)
- **NP21/W は READ(10) で UNIT ATTENTION を返さない** (媒体の交換は TEST UNIT READY だけが報告する)。
  物理 CD の open・stat・一覧の開始時に TEST UNIT READY を出す。NP21/W の DRQ は 2048 バイトずつ
- 試験: CD の読みの host 試験 `cd-read-host` は CI から外した (ユーザー決定 2026-11-20、持越し台帳 CI-DROP-CDREAD-1。組の C の `cd_read_host.c (旧版 9268775a530e)`・`cd_pkg_host.c` と記録 `cd_read_tdd.md (旧版 90e42b81cae2)` は戻す時のために残す)

- **部品**: 両機種ともドライブの制御だけが `/boot/atapi.mod`。常駐の `atapi_module_load` ([atapi_module.c](../sys/dev/ata/atapi_module.c)) が読み、`atapi_module_init` ([atapi_body.c](../sys/dev/ata/atapi_body.c)) がドライブを探す。
  無ければ `[cd] no ATAPI drive; root retained` を出して部品のページを返す。ISO9660 は常駐 ([06 §6-6](06_filesystem.md))

### §5-7 マウス (mouse.c / mouse.h / mouse_bus.c / mouse_seamless.c)

PC-98バスマウスおよびNP21/Wシームレスマウスに対応するポーリングベースのマウスドライバ。
カーネル初期化時に自動検出し、利用可能なモードを選択する。

| 項目 | 仕様 |
|------|------|
| バスマウスI/O | 0x7FD9 (データ `MOUSE_DATA`), 0x7FDD (制御 `MOUSE_CTRL`), 0x7FDF (8255 モード `MOUSE_MODE`)。IRQ13 (スレーブ PIC IR5, INT 0x2D) |
| シームレスマウス | NP21/W拡張 (NP2SysP `getmpos`)。ホストカーソルの絶対座標 (0..65535) を `mouse_poll` ごとに読み、**現在の移動範囲 (`mouse_set_bounds`) へ比例配分**する (2026-09-06 まで 639/399 決め打ちで 480 ラインの下端に届かなかった)。ボタンは両モードとも 8255 ポート A から読む |
| 座標系 | 画面座標 (0,0)-(639,399)。gshell は PEGC / Cirrus で bounds を (639,479) にする |
| 検証 (NP21/W) | ai-debug の `POST /api/mouse`: シームレスには `ax`/`ay` (0..65535 の絶対座標の上書き、`abs=off` で解除)、バスマウスには `dx`/`dy`、ボタンは `btn`/`hold` (両モード共通) |
| ボタン | 左/右/中 (3ボタン) |
| ポーリング方式 | `mouse_poll()` でフレーム単位取得 |

**API**:

| 関数 | 説明 |
|------|------|
| `mouse_init()` | マウス検出・初期化 (シームレス優先、フォールバックでバスマウス) |
| `mouse_poll(info)` | 現在の座標・差分・ボタン状態を `MouseInfo` に取得 |
| `mouse_available()` | マウスの利用可能状態 (0=なし, 1=バス, 2=シームレス) |
| `mouse_set_bounds(x_min, y_min, x_max, y_max)` | 座標クランプ範囲設定 |

**マウスカーソル (カーネル管理)**:

| 関数 | 説明 |
|------|------|
| `mouse_cursor_set_mode(mode)` | カーソルモード設定 (NONE/TEXT/GFX) |
| `mouse_cursor_show()` | カーソル表示 |
| `mouse_cursor_hide()` | カーソル非表示 (画面更新時のhide/showパターン) |

TEXTモードではTVRAM属性反転 (ビット2 XOR) によるカーソル表示を行う。漢字2セル境界を自動検出し、左半分から反転する。

---

### §5-8 RTC (rtc.c / rtc.h)

µPD4990A カレンダ時計をI/Oポート直接制御で操作する (PC9800Bible §2-4, §4-3)。

| 項目 | 仕様 |
|------|------|
| I/Oポート | 書込み 0x20 (`RTC_SET` — DI/CLK/STB/C2-C0 ビット制御)、読出し 0x33 (`RTC_READ` — bit0 = CDAT = DATA OUT) |
| 読み出し | 直列命令 (C2C1C0=111)、時刻読み → シフト → 20 µs → 48 bit → 保持 |
| 書き込み | シフト → 48 bit (年を含む) → 時刻設定 → 保持 |
| API | `rtc_read_date`・`rtc_write_date`。KAPI の `rtc_read` は基点と tick から算出 |

### §5-9 漢字キャラクタジェネレータ (kcg.c / kcg.h)

PC-98内蔵フォントROMの読み出しは `kcg.mod` が担い、64KiB のキャッシュは部品の BSS に持つ (`sys/dev/video/kcg/kcg_body.c`、facade は `sys/dev/video/kcg/kcg_module.c`)。
文字 ROM に無い 35 字は、起動で KCG 部品を読む直前と V86 の復帰時に外字 0x7621〜0x7643 へ書き、68h を CODE にする (`sys/platform/pc98/gaiji.c`。V86 から戻った後の外字の表示は実機で未確認)。V86 の復帰口は部品の有無によらず core でこれを行い、その後に搭載中の KCG facade の `invalidate` で ROM/CG RAM キャッシュを全失効する。通常の CUI 復帰は保存済み BIOS の機能ビットで EGC/GRCG を停止し、9821 のみ 6Ah の標準・400ライン構成へ戻す。CG 窓 WB・VRAM UC は既存のページ属性を維持する。復帰の順と根拠は [display.md](design/platform/pc98/display.md) が持つ。
旧 `.kcgfont` の起動読込・低位 cache/scratch 参照と配布は撤去済み。`kcg_load_font` の旧 slot は起動中も NOSYS、副作用なし。部品欠落・確保失敗・init 失敗時は TVRAM の CUI を維持し、GUI シェルへ入らない。cache は満杯時も既存 slot を置換する。

| 項目 | 仕様 |
|------|------|
| I/Oポート | 0xA1 (JIS下位), 0xA3 (JIS上位-0x20), 0xA5 (ライン+L/R), 0xA9 (パターン) |
| 対応文字 | ANK (8×16) / JIS第1・第2水準漢字 (16×16) |
| API | `kcg_init()`, `kcg_read_ank(ch, buf)`, `kcg_read_kanji(jis, buf)`, `kcg_set_scale(s)` |

### §5-10 NP21/W 通信 (np2sysp.c / np2sysp.h)

NP21/W エミュレータの np2sysp 拡張ポートと通信し、エミュレータの検出とバージョンの取得を行う。

| 項目 | 仕様 |
|------|------|
| I/Oポート | 0x7EF (文字列コマンド/レスポンス), 0x7ED (32bit値シフトレジスタ) |
| API | `np2_detect()`, `np2_get_version()` (カーネルの中だけ。アプリは `kdebug_call` の HOST_EMU で尋ねる) |

### §5-11 デバイス抽象化層 (dev.c)

- PC-98 の IDE は起動時に [HDD の容量制限](decisions/fs/IDE_HPA_DESIGN.md) を電源断まで外す。区画を分ける新規導入の順は [INSTALL](../INSTALL.md#起動区画とデータ区画に分けて入れる-pc-98)。
- `sys/hal/block/dev.c` — ブロック/キャラクタデバイスの登録・列挙 (`dev_count`, `dev_get_info`)。PC-98 は `dev_init` の後に `fd0`・`fd1` を各形式で登録し (`fdc_register_devices`)、形式を替える時は `fdc_set_media` が記述子を更新する。IDE 検出時に `hd0`〜 が追加される

### §5-12 整数数学ライブラリ (libos32math)

FPU非依存の整数数学ライブラリ。KernelAPIへの依存なし。純粋C89整数演算のみで構成され、外部プログラムライブラリ群の最も基底に位置する。

| モジュール | 説明 |
|------------|------|
| `fix16.c` | Q16.16固定小数点四則演算 (64bit中間値でオーバーフロー防止) |
| `trig.c` | sin/cos LUT (512エントリ, 15bit精度, 値域 -32767～+32767) |
| `sqrt.c` | 整数平方根 (ニュートン法) + 高速距離近似 (α-max-plus-β-min) |
| `atan2.c` | CORDIC方式整数atan2 (8回反復, シフト+加算のみ) |
| `recip.c` | 逆数LUT 257エントリ (b=1～256の高速除算) |
| `random.c` | xorshift32擬似乱数 (周期 2^32-1) |
| `vec2.c` | 2Dベクトル演算 (Q16.16ベース, 12関数) |
| `lerp.c` | 線形補間 + 7種イージング関数 |

**依存関係**:

```
libos32math  (依存なし — 最も基底のライブラリ)
     ↑
     ├── libos32gfx2  (trig.c + KAPI)
     ├── libos32tilemap (math + gfx2)
     └── ゲーム本体    (math + 任意のlib)
```

**リソース使用量**: 合計約4KB (コード~1.6KB + LUTデータ~2.3KB)。

関数と値の範囲は `userland/lib/math/libos32math.h` の註が正。

### §5-13 USB (usb_parts.c / usb_load.c)

PCI の USB (OHCI と EHCI) につないだ鍵盤・マウス・Xbox の GIP のパッド・一般の HID のパッド・USB 大容量記憶装置を使う。PC-98 では装置と機器の種類ごとに部品を分ける。
[部品表](../sys/conf/modules.mk) の usb・ohci・ehci・usbkbd・usbstor・usbmouse・xgip・hidpad はすべて [共通規則](../build/module.mk) で組む。
usb.mod は芯の各 .o を直接リンクする。8 部品の生成物は装置 usb に属し、常駐側の sys/dev/usb/usb_load.c が各 import ヘッダを使う。
設計は [USB_PARTS_DESIGN](decisions/usb/USB_PARTS_DESIGN.md) (部品の分け方)・[USB_DESIGN](decisions/usb/USB_DESIGN.md) (列挙・転送・故障の扱い)・[USB_HID2_DESIGN](decisions/usb/USB_HID2_DESIGN.md) (boot を名乗らない HID の選び方・ホイール・一般のパッド)・[USB_EHCI_DESIGN](decisions/usb/USB_EHCI_DESIGN.md) (USB 2.0)。

| 部品 (番号) | 中身 |
|---|---|
| `/boot/usb.mod` (14) | 芯: 列挙・転送・ハブ・HID の解析 |
| `/boot/ohci.mod` (21) | ホスト側の装置 OHCI |
| `/boot/ehci.mod` (22) | ホスト側の装置 EHCI (USB 2.0) |
| `/boot/usbkbd.mod` (23) | 鍵盤 |
| `/boot/usbmouse.mod` (24) | マウス |
| `/boot/xgip.mod` (25) | Xbox の GIP のパッド |
| `/boot/usbstor.mod` (26) | [大容量記憶装置](decisions/usb/USB_STORAGE_DESIGN.md) (USB メモリ・MO・CD/DVD の読み書き) |
| `/boot/hidpad.mod` (28) | 一般の HID のパッド (対応表に無ければ既定の割り当て) |

- **読む条件**: `pc98_usb_boot` ([usb_load.c](../sys/platform/pc98/usb_load.c)) が OHCI を探し、在る時だけ読む。無ければ `[usb] no OHCI candidate` の 1 行で、USB の部品は載らない。
- **読む順**: `usb_parts_load` ([usb_parts.c](../sys/dev/usb/usb_parts.c)) が usb・ohci・xgip・usbkbd・usbstor・usbmouse・hidpad の順に読み、1 本ごとに `[<部品>] module rc=… pair=…` を出す。
  usb か ohci が読めなければ USB なしで起動を続け、機器の種類の部品が読めなければその機器だけ動かない。読んだ部品は降ろさない。
- **USB 2.0**: EHCI がある機械は ehci.mod を読み、OHCI が 1 台でも動いた後に始める。高速で bulk の端点だけの機器が EHCI に残り、低速・全速・ハブ・割込みの端点がある機器は USB 1.1 (OHCI) に渡す。
- **割り込み**: `ohci_isr` ([ohci_body.c](../sys/dev/usb/ohci_body.c)) は要因を `isr_pending` に置くだけ。完了・列挙・入力は 100 Hz の `usb_service` が進める。IRQ が取れない HC は見回りだけで動く。
- **常駐側**の [usb_shell.c](../sys/dev/usb/usb_shell.c) が HC の開始・tick・ログを、[usb_load.c](../sys/dev/usb/usb_load.c) が DMA と IRQ を、[usb_input.c](../sys/hal/input/usb_input.c) が入力を受け持つ。機種の口は [usb_platform.h](../sys/include/usb_platform.h)、部品との契約は [usb_driver_contract.h](../sys/include/usb_driver_contract.h)。
- **媒体**: PC-98 の 8 本は NORMAL と HDD の `/boot` に入る。起動 FD と MINIMAL には入れない。
- **PowerMac**: 対応表の登録後、USB の根がある時に usb・ohci・xgip・usbkbd・usbstor・usbmouse・hidpad の順に読み込みを試みる。救済 FD と CD の root には usb・ohci・usbkbd の 3 本だけを収める。試験像の usbstor は fatx.mod を収める root に入れ、C-GUI 試験像は usbstor と hidpad を省く。xgip は HDD だけに入れ、試験像と導入用の root には載せない。全 OHCI を静めてから 1 台ずつ IRQ を登録して開始する。

---
