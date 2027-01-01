# ES1370 (PCI 音源) の PCM 出力の設計

> 状態: **確定 (2027-01-01)** — 実装する (ユーザー「実装方向ではあるが、今のタスクの後。」)。始めるのは PowerMac の今の仕事の後。

## 1. 目的と前提・出典

目的: PCI 音源 ES1370 (1274:5000) のドライバで、QEMU の PowerMac (mac99、7400) に音を出す。QEMU の `-audiodev wav` が書いた中身を機械で照合する。

- 後端は今の `SndBackend` と `snd2_register` (sys/hal/sound/snd2_int.h)。別の入口・ミキサ・試しの口は作らない。出力 (DAC2) だけ。`SND_HAL2_ABI` は 3 のまま、`SndBackend` に欄を足さない。
- シングルタスク、前の版との互換なし、整数だけ。起きない事への備え (停止の証拠・先読みの上限・隔離) は入れない。
- 実物のカードで使う時は、先に HW-BASIC の台本でレジスタを読む ([POLICY_PCIDEV](../../POLICY_PCIDEV.md) §1)。この設計は QEMU までで、台本の段は持たない。

出典 (手本は BSD だけ。GPL の Linux・QEMU のソースは見ていない):

| 記号 | 物 | 使った所 |
|---|---|---|
| S | ENSONIQ CONCERT Specification Rev 2.3 (1997-01-17) §3.1・§3.3〜§3.6 | レジスタの意味と幅 |
| B | ES1370 の不具合の報告 (esbug) | DAC を 2 本同時に使った時の誤った書き込み |
| A | AK4531 の資料 (0119-E-03) 13〜16 頁 | コーデックのレジスタ、0 dB の値、リセット |
| N | NetBSD sys/dev/pci/eap.c・eapreg.h。OpenBSD の同じファイルも同じ手順である事を見た (`eap_attach`・`eap1370_write_codec`・`eap_set_format`・`eap_trigger_output`・`eap_intr`・`eap_halt_output`) | 手順の主な手本 |
| F | FreeBSD sys/dev/sound/pci/es137x.c・es137x.h (`es1370_init`・`es1370_wrcodec`・`eschan_trigger`・`eschan_getptr`・`es_intr`) | コーデックの初期化と待ち、位置の読み方 |
| Q | QEMU 8.2.2 の mac99 と OpenBIOS 1.1 を動かして読んだ値 (2027-01-01、`info pci` と OF の `.properties`。写しは /home/hight/os32-tmp/run/es1370/) | §5 の窓と割り込み |

Q の値: 装置は `/pci@f2000000/pci1274,5000@10`、class-code 040100、interrupts 1、assigned-addresses は I/O 空間・BAR 10h・ポート 1000h から 100h バイト。親の ranges は I/O 空間 0 → CPU f2000000 (長さ 800000h)。interrupt-map の装置 10h の行は source 27。`info pci` も IRQ 27・BAR0 I/O 1000h。OF の木の PCI の host は pci@f2000000 の 1 つだけ。

## 2. データの流れと速い口

| 区間 | 誰が運ぶ | 1 回の単位 | バイト順 | 直す所 |
|---|---|---|---|---|
| アプリ → ステージング | `snd2_stream_write` の `kmemcpy` | 呼び出し 1 回ぶん (8192 フレームまで) | S16LE のまま | 無し |
| ステージング → リング | `snd2_advance` の中の `snd2_stg_read` | 1 期間 (256〜2048 フレーム = 1〜8 KiB) | リングも S16LE | **写すだけ** (`kmemcpy`)。`hw_open` が 1 を返した流れは、PowerPC の 16 ビットごとの入れ替えを通らない (§6 の `ring_le`) |
| リング → 装置 | 装置のバスマスタ DMA | 8 ロングワード = 8 フレーム (B の記録) | 装置はメモリを LE で読む | 無し |
| レジスタの読み書き | `inpd`・`outpd`・`outpw` (sys/include/io.h) | 32 ビット (コーデックだけ 16 ビット)。1 回で 1 語まるごと | バスの上は LE、ドライバが持つ値は CPU の順 | PowerMac の platform_io.h (§5)。PC-98 はそのまま |
| 進みの知らせと位置 | DAC2 の割り込み → `snd2_advance` → `hw_pos` がフレームの数を 1 回読む | 1 期間に 1 回。数はロングワード = フレーム (S16・ステレオ) | CPU の順の数 | 無し |

バイト順の決め: 標本を入れ替える者はいない。アプリの S16LE がリングまでそのまま届く。描く口 (ブザー) も S16LE で書く約束で、PR #113 で別に直した。レジスタの値は I/O の口が 1 語ごとに直す。DMA の番地は `outpd` に CPU の順の数で渡す。

装置の速い口 (U210。CPU が 1 標本ずつ送る道は装置に無く、作らない):

| 口 | 使うか | 理由 |
|---|---|---|
| DAC2 のバスマスタ DMA (ループ) | 使う | 装置が自分でリングを回して読む。周波数を分周で選べる |
| DAC2 の期間の割り込み | 使う | `snd2_advance` を呼ぶ唯一のきっかけ。タイマの見回りは入れない |
| DAC2 のフレームの数 (ページ C の 3Ch の上位) | 使う | 転送済みの位置がリングと同じ単位で読める (F) |
| DAC1 の DMA | 使わない | HAL は装置 1 台に流れ 1 本。周波数が 4 つだけ。2 本同時に回した時だけ B の不具合が起きるので、DAC2 だけなら手当ては要らない |
| DAC2 の標本の数 (28h の上位) | 使わない | 期間の中の残りで、リングの位置にならない |
| 一時停止の bit (P2_PAUSE)・1 回だけの再生 (P2_LOOP_SEL=1) | 使わない | 一時停止は HAL がリングを無音にして回し続ける。リングはループ |
| ADC の DMA・MPEG の時計・CCB の割り込み・UART・ジョイスティック・AK4531 の入力 | 使わない | PCM の出力に関わらない |

## 3. 装置の事実 (要る物だけ)

番号は 2 種類あり、書き分ける。**装置の番地** = BAR0 (I/O 空間、実物は 64 バイト。QEMU は 100h バイトを割り当てる) からの位置で、`inpd(io + 番地)` の形で使う (下の表)。**コーデックの番号** = AK4531 の中のレジスタで、`es_codec(c, 番号, 値)` だけが使う (表の下の AK4531 の行)。

| 番地・幅 | 名前 | 使う所 | 根拠 |
|---|---|---|---|
| 00h・32 | 制御 | bit1 コーデックの口を有効、bit5 DAC2 を有効、bit28〜16 DAC2 の分周、bit14=0 (分周の時計)、bit11=0 | S §3.1、N `EAP_ICSC` |
| 04h・32 (読むだけ、32 ビットでしか読めない) | 状態 | bit31 割り込みのまとめ、bit1 DAC2、bit10 コーデックが忙しいか書き込み中 (bit9 と bit8 のまとめ) | S §3.1 |
| 0Ch・32 | ページ | 下位 4 ビット。DAC は Ch | S §3.3 |
| 10h・16 | コーデックへの書き込み | 上位 8 ビットがコーデックの番号、下位が値 | S §3.4 |
| 20h・32 | シリアルの制御 | bit3 16 ビット、bit2 ステレオ、bit9 DAC2 の割り込みの許可、bit21〜19 ループの終わりの足し分、bit18〜16 始まりの足し分、bit14 ループ (0)、bit12 一時停止 (0) | S §3.5 |
| 28h・32 | DAC2 の標本の数 | 下位 16 ビット = 割り込みまでのフレーム − 1 | S §3.5 |
| ページ C の 38h・3Ch・各 32 | DAC2 のリングの番地、長さと数 | 38h = PCI から見た番地。3Ch の下位 = ロングワードの数 − 1、上位 = 転送済みのロングワード | S §3.6 |

- 割り込みを消すには、20h の bit9 を 0 にしてから 1 に戻す (S §3.5、N `eap_intr`、F `es_intr`)。状態を読むだけでは消えない。止めたチャネルを再び動かすには、制御の bit5 を 0 にしてから 1 にする (S §3.1)。16 ビットの時、ループの終わりの足し分は 2 (S §3.5、N は精度 ÷ 8、F も 2)。
- 分周は 1411200 ÷ 周波数 − 2。44100 Hz は 30、22050 Hz は 62。「−2」は S に無く、N は「資料に無いが実時間と合う」と書く。N は切り捨て、F は四捨五入で、この 2 つの周波数では同じ値。48000 Hz は割り切れないので出さない。
- AK4531 のコーデックの番号 (A 13〜15 頁): 00h・01h マスタの左右 (bit7 消音、下位 5 ビットは 2 dB ずつの減衰、0 = 0 dB)。02h・03h ボイス (DAC2) の左右 (同じ形の利得、**6 = 0 dB、0 = +12 dB**)。10h・11h 出力のスイッチ (11h の bit3・bit2 がボイスの左右)。16h の bit1 電源 (1 = 通常)、bit0 リセット (1 = 通常、0 で全レジスタを初期値に戻す)。17h 時計の選択。初期値は全部消音・全スイッチ切。16h に 02h (リセット中) を書くと、その後は状態の bit10 が下りない間ほかの書き込みが通らない (A 16 頁) ので、リセットの bit は触らない (§4)。

## 4. 手順と手本の対応

起動の順 (機種の側 `pm_es1370_boot`、sys/platform/powermac/es1370_boot.c)。どこで失敗しても `module_part_log("es1370", rc)` の 1 行を出して戻り、内蔵の音源には触らない。装置が無い時は何も出さない。

| 順 | する事 | 失敗した時に戻す物 |
|---|---|---|
| 1 | 捕捉から 1274:5000 を探す。§5 の窓の番地と割り込みの線 (`pm_irq_pci` → `pm_mpic_line_add`) を決める | 無し |
| 2 | 部品を読む (`module_part_load`)。**DMA を取る前**。CD で部品が無い時はここで終わる | 無し |
| 3 | 窓を写す (§5)。PCI の命令の I/O (bit0) とバスマスタ (bit2) を立てる。リング 16 KiB を `dma_alloc` で取る | 無し (窓とリングは取ったまま。awacs と同じ) |
| 4 | `es1370_module_init(&ctx)`: 装置を止めた状態まで (下の表)。割り込みはまだ結ばない | 無し |
| 5 | `snd2_register` → `ctx.dev` | 無し |
| 6 | `irq_register(ctx.irq, ctx.isr, &ctx, IRQ_F_SHARED)` | `snd2_unregister(ctx.dev)` |

5 を 6 より先にするのは、`es_irq` が `ctx.dev` を使うから。前景 1 本で起動の中なので、5 と 6 の間に open は来ない。

| 口・時 | する事 (この順) | 手本 |
|---|---|---|
| 部品の初期化 `es1370_module_init` | 00h = コーデックの口だけ有効 (DAC2 は止まったまま)。20h = 0。コーデック: 16h = 03h (**この 1 回だけ。02h は書かない**)、17h = 0、10h = 0、11h = 0Ch、02h・03h = 6 (0 dB)。マスタの音量は `hw_open` が書く。`c->isr = es_irq`。コーデックの待ちが切れたら 0 を返す | F `es1370_init` (20h = 0、16h は 03h だけ)。A |
| コーデックへの 1 回の書き込み `es_codec(c, 番号, 値)` | 04h の bit10 が 0 になるまで待つ (`cpu_delay_us(1)` ずつ、4096 回まで。超えたら負) → 10h に `outpw(番号 << 8 \| 値)` | F `es1370_wrcodec` |
| `caps` | 44100・22050 Hz、S16LE、ステレオ。期間 256〜2048、リング 4096 フレーム、音量 32 段 | awacs・cs4231 と同じ形。22050 Hz はブザーとソフト OPNA が使う |
| `hw_open` | 止まっている事を前提に、00h の分周を入れる。期間を覚える。`es_volume(c, 32, 32)` (開くたび最大に戻す)。リングを返す。**戻りは 1** (リングは S16LE、§6) | N `eap_set_format` |
| `hw_start` (HAL がリングを埋めた後、IF=0) | 20h に形 (bit3・bit2・終わりの足し分 2) を bit9 = 0 で書き、続けて bit9 = 1 で書く。0Ch = Ch。38h = リングの番地。3Ch = 4095 (数は 0)。28h = 期間 − 1。最後に 00h の bit5 を立てる | N `eap_trigger_output`、F `eschan_trigger` |
| 割り込み `es_irq` | 04h を読む。bit31 か bit1 が 0 なら `IRQ_NONE`。20h の bit9 を 0 → 1 (落として再び許可)。`snd2_advance(c->dev)`。`IRQ_HANDLED` | N `eap_intr` |
| `hw_pos` (IF=0) | `*frame = inpd(io + 0x3c) >> 16`。戻りは 0 | F `eschan_getptr` |
| `hw_stop` (閉じる時も再同期も同じ) | 00h の bit5 を落とす。0 を返す (手本と同じく 20h は触らない。止めた後に来た割り込みは `es_irq` が確認し、HAL は止まった流れを進めない) | N `eap_halt_output` |
| `hw_release` | 何もしない (リングは起動の時に取ったまま。awacs と同じ) | — |
| `hw_volume(l, r)` | 左右別に、段 0 は 80h (消音)、段 s (1〜32) は 32 − s (31〜0) を 00h・01h に書く | A 14 頁 |

手本と違える所 (理由つき):

- コーデックの待ち: N は bit8 (書き込み中) だけを遅延なしで 5000 回、F は bit10 (忙しいか書き込み中) を 1 µs ずつ 4096 回。F を採る (前の書き込みが装置からコーデックへ出終わるのを待つため)。N は 16h に 02h → 03h と書くが、02h の後は忙しさが下りず待ちが切れるので、F と同じく 03h の 1 回だけ。
- コーデックへの書き込みの幅: N は 32 ビット、F は 16 ビット。S §3.4 が「語で読み書きする」と書くので 16 ビット。起動の時の制御: F はジョイスティックと SERR の bit も立てる。N はコーデックの口だけ。N を採る。
- ページ: F は位置を読むたびに 0Ch を書く。ほかのページを使う者 (DAC1・ADC・UART) がいないので、`hw_start` の 1 回だけにする。
- マスタの音量: N は起動の時に 6 (−12 dB) を入れる。照合で等倍にしたいので 0 dB。`mplay` の混ぜ合わせは 0 dB 等倍・44100 → 44100 は歩幅 1.0 (userland/lib/snd の mix.c) なので、入力と同じ値が届く。
- 割り込みの結び: 手本と同じく起動の時に 1 回。開くたびに結び直さない。止まっている間は装置が割り込みを出さない。
- 再同期 (HAL が位置の飛びを見た時): `hw_stop(0)` が 0 を返すので、HAL はすぐリングを作り直して `hw_start` を呼ぶ。3Ch を書き直すので数は 0 から始まり、HAL の側の位置 0 と合う。

## 5. PowerMac の I/O 空間の口

**今の形。** sys/platform/powermac/platform_io.h は、`inpw`・`outpw`・`inpd`・`outpd` を `pm_wide_io_not_available` の呼び出しにしている。この関数は宣言だけで本体が無く、呼ぶコードが残るとリンクが止まる。今これを引く .o は 0 個 (PowerMac の既定の構成の 1,215 個を `nm -u` で見た)。

**替える形。** `-DPM_PCI_IO` を付けて組んだ .o でだけ、4 本を LE の読み書きにする。付けるのは es1370 の部品だけ (`MOD_es1370_CFLAGS := -DPM_PCI_IO`)。ほかの .o は今のまま、呼べばリンクで止まる。範囲の検査・実行時の判定は無い。

```c
/* sys/platform/powermac/platform_io.h。引数は PC-98 と同じ「ドライバが持つ I/O の番地」で、PowerMac では窓の仮想番地 */
#ifdef PM_PCI_IO
#include "types.h"
#include "endian_dma.h"
static inline unsigned int inpw(unsigned int va) { return mmio_rd16_le((void *)(uptr)va); }
static inline void outpw(unsigned int va, unsigned int v) { mmio_wr16_le((void *)(uptr)va, (u16)v); }
static inline unsigned long inpd(unsigned int va) { return mmio_rd32_le((void *)(uptr)va); }
static inline void outpd(unsigned int va, unsigned long v) { mmio_wr32_le((void *)(uptr)va, (u32)v); }
#else
/* 今の 4 本 (pm_wide_io_not_available)。変えない */
#endif
```

`inp`・`outp`・`io_wait`・`io_wait_n` は変えない。待ちは `cpu_delay_us` を使う。

**窓の決まり方。**

1. OF の捕捉 (pci_capture.inc) は今も全部の橋の ranges と全部の装置の assigned-addresses を取っている。足すのは割り込みの行の条件だけ (今は OHCI と Rage 128 の時だけ `pci_irq` を呼ぶ。1274:5000 を足す)。
2. `pm_pci_window` (dac_window.c) に space の引数を足す (今の呼び手は 2 を渡す)。頁の境目に揃っている事を求めるのは space 2 の時だけ。ES1370 は space 1・BAR 10h で呼び、親の ranges をたどった CPU の番地 `pa` と長さ `bytes` を受ける。戻りの行の `hi` から bus・dev・fn を取る (rage128_boot.c と同じ)。新しい関数は作らない。
3. `(pa & 4095) + bytes <= 4096` の時だけ写す (1 頁に収まる)。`ppc_boot_alias_plan(pa & ~4095, PAGE_SIZE, PM_PCI_IO_VA, &a)` → `paging_map_phys(PM_PCI_IO_VA, a.pa, 1, PAGE_RW | PTE_PCD)`。`ctx.io = PM_PCI_IO_VA + (pa & 4095)`。
4. `PM_PCI_IO_VA` = FE3E2000h (platform_ppc_memmap.h。IDE の DMA の 2 頁の次)。kernel_boot.c の `ppc_boot_alias_plan` の窓の表に 1 行、`_Static_assert` に IDE の DMA の窓と重ならない条件を足す。

| 機種 | 決まり方 | 値 |
|---|---|---|
| mac99 (QEMU) | host は pci@f2000000 の 1 つ。I/O の ranges は 0 → f2000000 | ポート 1000h・100h バイト → CPU f2001000。`ctx.io` = FE3E2000h、irq = 27 (Q) |
| PowerMac3,3 (G4) | uni-north の host が 3 つあり、それぞれが I/O の ranges を持つ (NetBSD macppc/pci/uninorth.c)。カードが付いた host の ranges でたどるので番地は重ならない。PCI-PCI の橋の下でも同じ関数でたどれる | 実物の値は未確認。使う時に先に読む (§1) |

## 6. 境目と関数の形

```c
/* sys/dev/sound/es1370/es1370.h — 部品は機種のヘッダを引かない */
struct es1370_context {
    u32 io, irq;          /* io = inpd・outpd に渡す番地 (PC-98 は BAR0 のポート、PowerMac は窓の仮想番地) */
    u8 *ring; u32 ring_bus;       /* 4096 フレーム = 16 KiB と、装置に渡す番地 */
    int (*isr)(unsigned int irq, void *arg);   /* 部品が es_irq を入れる。機種の側が irq_register に渡す */
    u32 dev, period, ctrl, sic;   /* dev は機種の側が登録の後に入れる。ctrl・sic は 00h・20h の控え */
};
const SndBackend *es1370_module_init(struct es1370_context *c);   /* §4。失敗は 0 */
/* es1370_hw.c の中 (static)。es_caps〜es_volume は SndBackend の口と同じ形 */
static int es_codec(struct es1370_context *c, u32 number, u32 value);   /* number = コーデックの番号 */
static int es_irq(unsigned int irq, void *arg);
static int es_caps(void *, SND2_Caps *), es_open(void *, const SND2_Fmt *, u32 period, u8 **ring), es_start(void *);
static int es_pos(void *, u32 *frame), es_stop(void *, int closing), es_release(void *, int leak), es_volume(void *, u32 l, u32 r);
/* sys/platform/powermac/dac_window.h。space の引数を足す */
const struct pm_of_assignment *pm_pci_window(const struct pm_pci_capture *c, int function, unsigned reg, unsigned space, u32 *pa, u32 *bytes);
/* sys/platform/powermac/snd_boot.c・es1370_boot.c */
static void awacs_boot(void);     /* 今の pm_snd_boot の、内蔵が在る時の部分 (試験の枝 PM_SND_LOAD_TEST も) */
int pm_es1370_boot(void);         /* §4 の起動の順。戻りは登録した dev、無ければ負 */
void pm_snd_boot(void) { awacs_boot(); int dev = pm_es1370_boot(); if (output < 0 && dev >= 0) output = dev; }
```

**リングの標本の順 (共通の側、os32pm 承認済み)。** `stg_copy` (snd2_stg.c) は CPU が BE の時に S16・ステレオを 16 ビットごとに入れ替える。awacs (BE で読む装置) には合うが、ES1370 は PowerPC の上でも LE で読む。`hw_open` の正の戻りで選ぶ。

```c
/* sys/hal/sound/snd2_int.h。hw_open の注記に 1 行: 戻りは 負 = 失敗、0 = リングは CPU の順、1 = リングは S16LE */
typedef struct Snd2Stream { ... u8 ring_le; ... } Snd2Stream;
/* snd2_stream.c の snd2_open_mode、hw_open の失敗の枝の後。rc はここで使い切り、open の戻りに出さない */
    s->ring_le = rc > 0;
/* snd2_stg.c の stg_copy (BE の枝) の最初の条件 */
    if (s->ring_le || s->fmt.bits != 16 || s->fmt.channels != 2) { kmemcpy(dst, src, bytes); return; }
```

- 今の後端 (cs4231・pcm86・awacs) は 0 を返すので動きは変わらない。x86 は枝そのものが無い (`stg_copy` は `kmemcpy` のマクロ)。
- 確かめ (段 2 で 1 回、手で): x86 の snd2_stg.o の写しの機械語が前と同じ。PowerMac で awacs の道 (`ppc_sndl_host` など今ある検査) が今のまま通る。

ファイルごとの変更 (行数は見込み):

| ファイル | 新規・変更 | 行 | 中身 |
|---|---|---|---|
| sys/dev/sound/es1370/ の es1370.h・es1370_body.c・es1370_hw.c | 新規 | 40・10・150 | レジスタの名前と上の構造体、`es1370_module_ops` (awacs_body.c と同じ形)、§4 の全部 (BSD の著作権表示を残す) |
| tools/prototypes/es1370_imports.def、sys/conf/modules.mk | 新規・変更 | 12・+8 | import は `snd2_advance`・`cpu_delay_us`。`MOD_es1370_ON := pc98 powermac`、`_SHIP := powermac`、`_NEED := EXEC`、`_CFLAGS := -DPM_PCI_IO`、`_RESIDENT` (rage128 と同じ形) |
| tools/module_schema.py と生成物 module_schema.h、build/core.yaml | 変更 | +11・+4 | 部品番号 32、道 /boot/es1370.mod、`machines: [powermac]` の配る行 |
| build/sources/ownership.mk・build/platform/powermac.mk | 変更 | +3 | 置き場の持ち主、es1370_boot.c を列に足す |
| sys/platform/powermac/platform_io.h・platform_ppc_memmap.h・kernel_boot.c | 変更 | +9・+1・+3 | §5 |
| sys/platform/powermac/pci_capture.h・pci_capture.inc・dac_window.c・.h と `pm_pci_window` の呼び手 | 変更 | +12 | 1274:5000 の名前、割り込みの行を取る条件、space の引数 |
| sys/platform/powermac/es1370_boot.c、snd_boot.c・snd_boot.h | 新規・変更 | 90・+8 | §4 の起動の順、`awacs_boot` への分け |
| sys/hal/sound/snd2_int.h・snd2_stream.c・snd2_stg.c | 変更 | +4 | 上の `ring_le` |
| tests/sound/es1370_wav.py、tests/registry.toml、collection_contract の表 | 新規・変更 | 140・+16・+2 | §8 |

リングの番地: PowerMac の DMA の池は uni-north の下で CPU の番地と PCI の番地が同じ (OHCI が同じ池の `pa` をそのまま装置に渡している)。池はキャッシュなしで写っているので、書いた後の同期は要らない。

像の大きさ (見込み。awacs は部品の本文 1,864 バイト・awacs.mod 5,968 バイト、snd_boot.o 950 バイト): es1370.mod は 6〜7 KiB で HDD の荷物だけ。PowerMac のカーネルは es1370_boot.o で約 1.2 KiB 増える。CD の RAM の root は増えない。RAM はリング 16 KiB (装置が在り、部品が読めた時だけ取る)。PC-98 の像は増えない。

## 7. 配る範囲と選び方

- PowerMac: es1370.mod は HDD の荷物に入る (`_SHIP` が powermac なので `HD_MODULES` に入る)。CD の RAM の root の列 (`KB_ROOT_*`) には足さない。CD から起動して装置が在る時は、部品が読めない旨の 1 行が出て、音は内蔵だけになる。
- 選び方: 内蔵 (awacs) を先に、ES1370 を後に登録する。両方在れば両方登録する。`snd2_register` は同じ優先度なら先に登録した方を既定にし、`sndl_open` も登録の順に開くので、内蔵が先に選ばれる。es1370 の `default_priority` は 0 (awacs と同じ)。mac99 は内蔵が無いので ES1370 が既定になり、ブザー (`platform_buzzer_on`) も ES1370 で鳴る。
- PC-98: ソースは共通で、`make all` で build/out/es1370.mod が組める所まで。読む側 (機種の起動のコード) は作らない。
- 在る事と無い事 (段 1 の完了条件): PowerMac の `HD_PKG_LIST` (packages.list) と荷物に es1370.mod が在る。CD の root-manifest.json と、PC-98 の各媒体の目録 (tools/gen_deploy_set.py の出力、CD の MINIMAL の集合) を `es1370` で grep して 0 行。build/core.yaml の行は `machines: [powermac]` だけ。`package_machines`・`x86_media_build` が通る。

## 8. 確かめ方

検査は 1 本: `es1370_wav` (週次、PowerMac)。利用者の入口 `mplay` で鳴らし、QEMU が書いた WAV を読む。今ある検査 (`sndl_pcm_le` など) には足さない。

- 入力 (検査が作る): 44100 Hz・S16LE・ステレオ、N = 132300 フレーム (3 秒)。n = 0..N−1 で `L[n] = 3·(n mod 10007) − 15010`、`R[n] = 2000 + 3·(n div 10007)`。L は 3 ずつ上がり 0 にならない。R はいつも 2000 以上で、無音と区別できる。
- 試験の HDD: tests/support/ppc_sndl_root.py の `product_disk` に、/boot/es1370.mod・/test/es.wav と、mplay.bin・/sys/lib/libos32snd.shlib・mplay.bin が引くほかの共有ライブラリを足す (道は HDD の荷物の一覧 packages.list のまま)。
- 起動 (tests/system/ppc_sndl_exec.py と同じ形): `-M mac99 -cpu 7400`、`-usb -device usb-kbd`、`-audiodev wav,id=a0,path=…,out.frequency=44100,out.channels=2,out.format=s16 -device ES1370,audiodev=a0`。`-icount` は付けない。
- 操作 (鍵は `vm.keys`): (1) `mplay /test/es.wav` を終わりまで。(2) もう 1 回鳴らし、約 1 秒で空白キー、`mplay` の停止の表示 (メッセージ `M_PAUSED`) を待ち、約 1.5 秒後に空白キー、その表示が消えるのを待ち、終わりまで。鍵を送った時刻 (2 回目の開始から t1、t2) を控える。QMP で終了。
- 照合: 出力の WAV の形が PCM・44100・2・16。録音の**全体**を走査する。`R ≥ 1000` のフレームを「信号」とし、順に並べた列 S について、
  - 数・式・許す差: S の長さが 2N で、i 番目が `|S.L − L[i mod N]| ≤ 1` かつ `|S.R − R[i mod N]| ≤ 1`。左右の入れ違い・バイトの入れ違い・欠け・重なりはここで落ちる。
  - 信号でないフレーム: 全部が左右とも ±1 (無音)。雑音・半端な値はここで落ちる。
  - 途切れ: 1 回目の N フレームの間に信号でないフレームが 0。
  - 止めて再開: 2 回目の N フレームの間にある信号でない塊が 1 つだけ。始まりが信号の 0 より後・t1 + 0.5 秒まで (t1 は命令を打った時から数え、mplay の起動の分だけ音は遅れて始まるので、早い側は決めない)、長さが (t2 − t1) ± 0.5 秒。
- 変異 1 本: `es_open` の戻りの 1 を 0 にすると、式の照合で落ちる。
- 限界: WAV は QEMU の出力で、実物のカードのアナログの道・コーデックの利得・割り込みの時刻は測れない。ホストが重いとゲストの補充が遅れて「途切れ」で落ち得る (週次だけにする理由)。

動画の音ずれを測る案 (今は作らない): 絵が白く光るフレームと同じ時刻に音が 1 発鳴る動画を `mplay` で再生し、WAV の中の位置と QMP の screendump の回から差を出す。screendump の間隔より細かくは測れない。

## 9. 段の分け方

| 段 | 入れる物 | 完了条件 |
|---|---|---|
| 1 土台 | §5 の I/O の口と窓、`pm_pci_window` の引数、OF の割り込みの行、部品の枠 (modules.mk・番号・import・配る行)、`awacs_boot` への分け。`pm_es1370_boot` は §4 の順 1 と 3 の窓までを行い、番地と線を 1 行出して負を返す。§6 の関数は全部ここで置き、`es_*`・`es1370_module_init` と起動の順 2・4〜6 は `/* STUB(es1370-2): … */` の印を付けて成功を返さない | PowerMac の 6 構成と PC-98 の `make all`。mac99 に `-device ES1370` を付けた起動で `[es1370] io=fe3e2000 irq=27` の行、付けない起動と 7455 (内蔵あり) の起動が今のまま。§7 の在る事と無い事。`build_sources --gate weekly`・`link_layers --config powermac --gate weekly` |
| 2 装置 | `ring_le`、es1370_hw.c の中身、起動の順の残り、検査 `es1370_wav`。**初めに実測**: 中身を入れたら、通常の登録と再生の道 (`mplay /test/es.wav`) を 1 回通し、(a) 割り込みの間隔と `hw_pos` の 1 回の進み (一時の `kprintf`、測ったら消す)、(b) WAV の信号のフレームの数・値 (利得が等倍か)・左右と始まりの位置、(c) 終わりが欠けるか、を見る。その後に §8 の合否を固める | 検査が通り、変異で落ちる。§6 の確かめ 2 つ。`git grep "STUB(es1370"` が 0 |

実測が設計と違った時の決め (聞かずに進める): 進みが 1 期間より大きい → HAL が複数の区画をまとめて片付けるのでそのまま。値が等倍でない → 許す差は広げず、コーデックのマスタ・ボイスの値を実測で合わせる (模型が音量を掛けないなら §4 の値のまま)。終わりが欠ける → 入力の末尾に無音 0.5 秒を足し、N は信号の部分だけで数える。止めて再開の ± 0.5 秒に収まらない → 実測の遅れを足した範囲に書き直し、検査の冒頭に出所を書く。
