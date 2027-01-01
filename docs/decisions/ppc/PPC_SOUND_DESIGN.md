# PowerMac の音の出口の設計 (AV_HAL の段 5)

> 出所: fable 起草 (2 版)、Opus・sol のレビュー、Opus の採否と確認 (2026-12-23 確定)。往復の版は PM の作業置き場にあり、この文書が正。
>
> 状態: **現行 (2026-12-23)** — LAN_BULK の実装の後に S1 から着手 (ユーザー 2026-12-23「PPCがLANの実装が終わったら音の出口に。」)。S1 は装置 0 のまま KAPI と診断を接続。起動確認待ち。S2 は awacs 本体・host 模型・kmemset を実装。S3 は OF 捕捉・非キャッシュ写像・awacs.mod の同梱と登録を実装。S5・M2・S6 で整数専用核を opna.mod に組み、ソフト OPNA と mucom を接続。S4 (PCM) は G4 の実機で合格 (2027-01-01)。S6 の実機の余裕は台帳 PPC-OPNA-S6。段の状態は票 TASK_AV_HAL が持つ。
>
> 部品の組み方の注 (2026-12-23): 本文の ppc-awacs-module.mk は無くなり、部品は sys/conf/modules.mk の行と共通の規則 build/module.mk で組む ([MODULE_BUILD_DESIGN](../build/MODULE_BUILD_DESIGN.md))。

2026-12-23、基点 main b97b327e0。設計だけ (リポジトリ不変・ビルドなし)。前提: シングルタスク・協調切替、整数演算だけ。
手本の版 (docs/ppc/README.md): N = NetBSD 36eddebc、O = OpenBSD b907757a、F = FreeBSD 6eae951c。N・O の短い名は `sys/arch/macppc/dev/`、F の音は `sys/dev/sound/macio/`、F の dbdma.c は `sys/powerpc/powermac/`。
対象 (ユーザー 2026-12-23): Screamer (PowerMac3,3・7400) だけで完結。ほかのチップ (QuickSilver の Tumbler など) は機械が直った時の別の段。

## 1. 実物の確認
依頼の前提との食い違い (r1 の K1〜K10、直した所だけ書く):
- K1・K2: 実機は PowerMac3,3 (7400)、音は davbus + Screamer。7450・7455 の実機は故障中で無い → 対象外に確定。
- K3: DBDMA は内蔵 HDD の読み書き (sys/platform/powermac/ide_dma.c) も使うが、形が違うので音は部品の中に持つ。
- K4 (2027-01-01 直し): この設計を書いた時は、PowerMac は装置の IRQ を配っていなかった。今は `irq_register` と `pm_mpic_line_add` で PCI の装置に配っている (USB の OHCI、Rage 128)。awacs は見回りのまま変えない。
- K5 (直し): 100 Hz の枠のほかに tick_pcm_set がある (sys/hal/time/tick.c)。今の持ち主は PC-98 の cs4231 だけ (sys/dev/sound/cs4231/pcm_module.c) で、PowerMac では空き。PowerMac でも 1 kHz の DEC から tick_clock_step (sys/arch/ppc/kernel_dec.c) → notify_step (tick.c) で、jiffy でない回だけ呼ばれる。EE=0・IRQ の深さ 1 以上 (tick_clock.h)。
- K6 (直し): snd2・pcm の KAPI 27 本は PowerMac で「不在」(sdk/kapi_target_ppc.py)。HAL のソースは列に在るが、今は使い手が無く gc で落ちている。S1 で HAL の増分も測る。
- K7: ソフト OPNA と Rust の核は PC-98 専用の結線 (S5・S6 で足す)。
- K8: 上の層は S16LE を明示、Screamer は BE (N:awacs.c:179-190)。BYTE_SWAP に 0 以外を書く手本は無い。
- K9: PowerMac の .mod の mk は ppc-fep-module.mk の形で新規。 K10: QEMU に同じ装置は無い。

採否で名指しされた確かめ (実コード):

| 確かめ | 結果 |
|---|---|
| snd2_stg_read がリングへの唯一の写しか | はい。リングに書くのは append の snd2_stg_read (snd2_seg.c) と clear_segment の 0 埋め (同 18) だけ。prime・resync・refill・v1 の口は全部 append を通る。0 は入れ替え不要 |
| ステージングの書き手 | snd2_stg_write のほかに render の口が直に書く (snd2_seg.c)。使い手は PC-98 の fm_adpcm だけ (sys/dev/sound/fm/fm_adpcm.c) で PowerMac には無い |
| hw_pos は EE=0 だけか | はい。4 か所とも stream_lock の中 (snd2_stream.c) |
| hw_stop(0) が 1 を返した時 | stop_pending を立てて戻り (snd2_stream.c)、次の snd2_advance が resync_hw を呼び直す (同 449-452)。だから再同期の間は見回りを残す |
| 0x7E0000 からの 5 頁 | 空き。この 128 KiB は起動で予約済み (pgalloc.c)、PowerMac で使うのは上の 64 KiB の USB だけ (platform_ppc_memmap.h、usb_boot.h)。dma_pool.c は PowerMac の像に入っていない (common.mk) |
| VA 0xFE3C9000・0xFE3CA000 | 空き。VIA が 0xFE3C4000〜6FFF (via_window.h)、IDE が 0xFE3C7000〜8FFF (ide_boot.h、kernel_boot.c)、USB は 0xFE3D0000 から (kernel_boot.h) |

統合の判断 (POLICY_DEV §1): 同じ役目は PC-98 の pcm.mod (cs4231、HAL のリングを DMA で直に回す) — 同じ形にする。上の層は共通の 1 実装で、足すのは stg_read の入れ替え 1 か所だけ。計画は TASK_AV_HAL.md の段 5、PPC_KAPI_FILL_DESIGN.md と合う。

## 2. 装置の特定
| 項目 | 値 | 確かさ |
|---|---|---|
| 機体 | PowerMac3,3 (7400 400 MHz) | 記録で確定 (PART1-summary.md) |
| 節 | mac-io@7 (Keylargo、基底 0x80000000、長さ 0x80000) / davbus@14000 / sound | 記録で確定 (実機ノートの 2026-11-29 の記録 PART3) |
| チップ | compatible "screamer","awacs"、model 343S0184、device-id 5 | 記録で確定 |
| 制御の窓 | 0x80014000 (0x1000) | 記録で確定 (reg の 1 組目) |
| 出力の DBDMA | 0x80008800 (0x100)。入力は 0x80008900 (使わない) | 記録で確定 (reg の 2・3 組目) |
| 速さ | 22050・44100 Hz (sample-rates 2 個) | 記録で確定 |
| IRQ | 制御 0x18、出力 0x09、入力 0x0a | 記録で確定。使わない |
| バイト順 | 制御の窓も DBDMA も LE32 | 手本に明記 (O:awacs.c:405,413 の in32rb・out32rb、N:dbdma.c:43-65) |
| ヘッドホンの検出 | CODEC_STATUS の bit 0x04 | 手本 2 つが一致: N の表に PowerMac3,3 (N:awacs.c:272-275,452)、F は device-id 5 で `status & 0x4` (F:davbus.c:438-441)。記録の sound-objects には検出の bit-mask が 2 と 4 の 2 つ以上あり (#-detects 3)、4 の行は途中で切れていて、どちらがヘッドホンかは記録だけでは決まらない → S4 の最初の手順で実機を読む |

登録の条件 (起動の時に OF から): davbus の reg が 24 バイト以上、子 sound の compatible に screamer、device-id が 5。揃わない機体 (QEMU の mac99、7450・7455 の像) では Screamer を登録せず、ログも出さない。PCI の ES1370 は別に登録する ([ES1370_DESIGN](../sound/ES1370_DESIGN.md))。

## 3. 部品の境目
| 持ち主 | 持つ物 |
|---|---|
| HAL (sys/hal/sound) | 流れの状態・リングの中身・位置・所有者・回収・v1 の口。足すのは snd2_stg_read の入れ替えだけ |
| 部品 awacs.mod (新規、sys/dev/sound/awacs/) | Screamer のレジスタ、DBDMA の表、音量、出力の選択。再生中の状態は `next` だけ。ほかに codec 1 の今の値 |
| 常駐 (sys/platform/powermac/snd_tree.c・snd_boot.c、新規) | OF の捕捉、窓、DMA の 5 頁、部品の読み込み、snd2_register |

```c
/* sys/dev/sound/awacs/awacs.h */
enum { AW_BLOCK = 256, AW_SLOTS = 16, AW_RING = 4096 };   /* frame。1 block = 1024 B */
struct awacs_context {                 /* 常駐が埋めて snd2_register の ctx に渡す */
    u32 dev;
    volatile u8 *reg, *odma;           /* 0xFE3C9000 (制御)・0xFE3CA800 (出力 DBDMA) */
    u8 *cmd, *ring; u32 cmd_pa;        /* 0x7E0000 (表)・0x7E1000〜 (リング 16 KiB) */
};
extern const SndBackend awacs_backend; /* SND_HAL2_ABI (snd2_int.h)。hw_timer_arm・dsp_* は NULL */
/* awacs_body.c: const struct { u32 version; const SndBackend *(*init)(void); } awacs_module_ops; (版 1) */
/* sys/platform/powermac/snd_boot.h */
struct pm_snd_boot { u32 reg_pa, odma_pa; u8 found; };    /* pm_kboot_info に 1 個 */
void pm_snd_capture(int root, struct pm_snd_boot *out);   /* OF が生きている間 */
void pm_snd_boot(void);                /* found なら 窓 → 5 頁 → 読み込み → 登録。失敗はログ 1 行 */
/* sys/hal/sound/snd2_stg.c — snd2_stg_read の 2 つの kmemcpy を置き換える */
/* LE の CPU では #define stg_copy(s, d, p, n) kmemcpy(d, p, n) だけにし、関数を作らない (x86 の像は不変)。 */
static void stg_copy(const Snd2Stream *s, u8 *dst, const u8 *src, u32 bytes)   /* BE の CPU だけ */
{
    if (s->fmt.bits != 16 || s->fmt.channels != 2) { kmemcpy(dst, src, bytes); return; }
    for (u32 i = 0; i < bytes / 4; i++) {          /* 1 frame = u32 を 1 回。リングは非キャッシュ */
        u32 v = ((const u32 *)src)[i];
        ((u32 *)dst)[i] = ((v & 0x00ff00ffu) << 8) | ((v >> 8) & 0x00ff00ffu);
    }
}
```

- 入れ替えの鍵は CPU のバイト順 (採否のとおり)。PowerMac の PCM の装置が Screamer だけの間は装置のバイト順と同じ。LE の装置を足す時は鍵を装置の側へ移す。render の口でステージングに書く使い手を PowerMac に足す時は LE で書く約束にする (今は無い)。
- 部品の import (tools/prototypes/awacs_imports.def) は 2 本: `snd2_advance` (irq: true)、`tick_pcm_set`。MMIO は mmio_rd32_le・mmio_wr32_le (sys/arch/ppc/arch_endian_dma.h、sync・eieio を含む)。層の検査で通らなければ os32-arch-sep に従い置き場を決める。
- 読み込みは pcm86_module.c の形 (module_load → module_start → snd2_register)。`.name = "Screamer", .driver = "awacs"`、番号 `MODULE_ID_AWACS 16`、道 `/boot/awacs.mod`。番号の上限 MODULE_RECORD_CAP を 15→16 (module_schema.h、tools/module_schema.py)。番号を足す段 (S3) の PC-98 の変化は、module_schema.h を使う物だけ (部品の表 1 行、上限の即値、BSS 1 件と番地のずれ)。取り消しの順序は作らない (読み込み → 登録だけ)。
- OF の捕捉は via_tree.c の translate・resolve (80-171) を「reg の何組目・最小の長さ」の引数つきにして使う。PCI の Command の確かめはしない。
- 窓は kernel_boot.c の表に 2 行 (0xFE3C9000・0xFE3CA000、各 1 頁) を足す。DMA の 5 頁は USB と同じ手順で非キャッシュに (dcbf → sync → `paging_map_phys(pa, pa, 5, PAGE_RW | PTE_PCD)`、usb_platform.c)。定数は platform_ppc_memmap.h ([C4])。
- 起動の呼び出しは pm_usb_boot の並び (ppc_kernel.c の辺り)。PC-98 の kernel.c と同じ順。

## 4. 再生の手順
### 4-1 書く値 (全部 LE32)
| 場面 | 書く物 | 値 | 手本 |
|---|---|---|---|
| hw_open | DBDMA control (+0x00) | 0xFC000000、status (+0x04) の RUN (0x8000) が落ちるまで待つ | N:dbdma.c:87-99 |
| hw_open | SOUND_CTRL (+0x00) | 44100 = 0x11、22050 = 0x211 | N:awacs.c:407-409,1206-1244。外れ: INTR_PORTCHG は立てない (IRQ を取らない) |
| hw_open | BYTE_SWAP (+0x40) | 0 | N:awacs.c:650、O:awacs.c:594 |
| hw_open | codec 0 | 0x02BB | N:awacs.c:419-420、F:davbus.c:344-345 |
| hw_open | CODEC_STATUS (+0x20) を読む | bit 0x04 が 1 ならヘッドホン | N:awacs.c:1246-1253、F:davbus.c:438-441 |
| hw_open・hw_volume | codec 1 | スピーカー 0x1E00、ヘッドホン 0x1C80、消音 0x1E80 | N:awacs.c:461-465,1035-1067、F:davbus.c:395-429。外れ: N の LOOP_THROUGH は立てない (F に合わせる。CD 入力の回り込みを避ける) |
| hw_open | codec 6、codec 5、codec 1、codec 7 | 0x6000、0x53CF、上の値、0x7000 | N:awacs.c:482-488,1191-1202 |
| hw_open・hw_volume | codec 2 (ヘッドホン)・codec 4 (スピーカー) | 0x2000 \| 減衰、0x4000 \| 減衰 | N:awacs.c:1069-1150、式は F:davbus.c:460-480 |
| hw_start | 表 (下) → intselect (+0x10) = 0xFF000000 → cmdptrhi (+0x08) = 0 → cmdptrlo (+0x0C) = cmd_pa → sync → control = 0xD8008000 | | N:dbdma.c:43-65、F:dbdma.c:155-164 |
| hw_stop | control = 0xA0002000 (RUN を落とし FLUSH を立てる) | | O:dbdma.c:66-74、N:dbdma.c:69-76。再生中に止める手本は N・O の側 (F は先に STOP へ分岐させて待つ) |

- codec の書き方: CODEC_CTRL (+0x10) に書き、BUSY (0x01000000) が落ちるのを待つ (O:awacs.c:417-421)。hw_volume は EE=0 で呼ばれる (snd2_stream.c)。codec 1 は値が変わる時だけ書く。
- 表 (hw_start で毎回作り直す、`next = 0`): 0〜15 本目 = 長さ 1024、命令 OUT_MORE + INT_ALWAYS、番地 = リングの pa + i × 1024、残りと status は 0。16 本目 = 長さ 0、命令 NOP + 常に分岐、cmddep = cmd_pa (N:awacs.c:989-1009、F:aoa.c:79-95)。INT_ALWAYS は手本どおり残す (N・F とも INT_ALWAYS の行の status だけを読む)。MPIC の source 0x09 は MASK のままなので CPU には届かない。
- 表は 32 bit 語で書く (arch_endian_dma.h に 16 bit の LE の口は無い): +0 = 0x00300400 (16 本目は 0x600C0000)、+4 = 番地、+8 = cmddep、+12 = 0。status は `mmio_rd32_le(cmd + 12) >> 16`、消すのは +12 に 0。
- 順序: sync が要るのは RUN の前の 1 回だけ。リングへの写しごとの sync は書かない。
- 待ちに上限は付けない (手本どおり)。
- 外れ: N が codec の書き込みごとに置く delay(100) と、codec 6 の前・5 の後の delay は置かない (O は BUSY をすぐ読み、F は 5・6 も待たない)。S4 で無音なら最初に疑う。
- 手本に無い所: IRQ を使わず見回りで status を読む事 (読む中身は F:aoa.c:326-333 と同じ)。

### 4-2 リング・位置・見回り
- hw_open: 確保はしない (固定の頁) ので失敗しない。`*ring = ctx->ring` を返す。
- caps: 44100・22050、16 bit、2 ch、S16LE の 2 形式。period_min 256、period_max 2048、ring_frames 4096、volume_steps 100。
- hw_pos (EE=0):
  ```c
  while (rd16le(cmd[next].status)) { wr16le(cmd[next].status, 0); next = (next + 1) % AW_SLOTS; }
  *frame = next * AW_BLOCK;      /* 今鳴っている block の先頭。粒度 256 frame は pcm86 と同じ */
  ```
- HAL の約束: lead + 1 period だけ先に埋め、hw_pos が越えた period を鳴り終えたとして 0 で消し、次を埋める (snd2_seg.c)。直接回すので hw_pos は真の位置で、早すぎる退役は起きない。
- 見回り: hw_start で `tick_pcm_set(awacs_tick)`、awacs_tick は `snd2_advance(ctx->dev)` だけ。間隔は最大 2 ms (jiffy の回は呼ばれない)。余裕は lead 1・22.05 kHz で約 9.6 ms、lead 7 で約 81 ms、v1 の 44.1 kHz (period 2048) で約 46 ms。NAP は 1 kHz の DEC で起きる。tick_fast_set は snd_wake_tick の枠として空けておく。
- 1 周 (16 block) 以上遅れた時は HAL が時刻で見つけて再同期する (snd2_seg.c)。部品に検出を足さない。欠けは HAL の underruns・epoch に出る (pcm_status)。計数・kdebug は足さない。

### 4-3 停止と解放
hw_stop は待たない: control に 0xA0002000 を書く。再同期 (closing = 0) で呼び直された時は、RUN が立っていなければ書かずに status を読むだけ (手本も停止は 1 回。書き直すと FLUSH が立ち直る)。closing = 1 なら `tick_pcm_set(0)` して 0。closing = 0 なら status の ACTIVE か FLUSH (0x2400) が立っていれば 1、両方落ちていれば 0。hw_release は両方が落ちるのを待つだけ (譲らない)。hw_ack は 0。

| 道 | HAL の呼び方 | 部品 |
|---|---|---|
| 未開始で close | stop(1) → release (snd2_stream.c) | すぐ戻る |
| ステージングの確保の失敗 | 部品を呼ばない (同 168) | なし |
| 通常の終わり | played == written の後に stop(1) → release | 最後の block は鳴り終えている。無音の追い流しは不要 |
| 中断・Ctrl+C・回収 | 同じ (exec_finish.inc) | 残りを捨てて止まる |
| 再同期 | stop(0) が 0 になるまで (同 295-300,449-452) → prime → start | 表を作り直す。見回りは残す |

## 5. 標本の速さ・音量・出力の切替
- 速さ: 22.05 kHz をチップがそのまま出す (記録で確定)。換算なし。
- 音量: 0〜100。減衰 a = (100 − v) × 15 / 100、値 = (左 a << 6) | 右 a。左右とも 0 の時だけ codec 1 を消音にし、0 以外に戻ったら出力の値に戻す。
- 出力: 再生の開始 (hw_open) の時に 1 回だけ判定し、使わない側を消音する。再生中の抜き差しでは切り替わらない (次の再生から)。PC-98 との差として docs/ppc/audio.md に 1 行書く。
- 命令・文言: PowerMac だけの命令・設定は足さない。pcm_test・pcm_play・mucom は PC-98 と同じ命令・同じ文言。

## 6. 合成の負荷と遅れ
- ソフト OPNA の負荷は PowerPC で未測定。PC-98 では Ra266 (Pentium II 266 MHz) の 22.05 kHz・lead 7 が合格 (TASK_AV_HAL.md)。7400 400 MHz で足りるというのは推測で、S6 の実機で underruns を数える。核は整数だけで、浮動小数点は要らない (S5 で FP 命令が無い事を検査する)。
- 部品の負荷: 2 ms ごとに status を 1〜2 語読むだけ。入れ替えは毎秒 88 KiB (22.05 kHz)。
- 遅れ: HAL の先行だけ (lead 7 で 81 ms)。装置の側の上乗せは無い (r1 の +35〜46 ms は消えた)。
- 効果音: S4 が済めば PCM の効果音は使える (pcm_* と snd2_stream_*)。FM の効果音は S6 の後 (snd2_chip_*)。流れは 1 本なので曲と効果音は同じ仮想 OPNA の中で鳴らす (PC-98 と同じ)。

## 7. 大きさ
基準は 12-17 の CD 像の実測: 常駐 2,056 / 上限 2,516 KiB (残り約 460 KiB)、root 844 / 1,024 KiB (残り約 180 KiB)。

| 物 | 見積もり | 測る段 |
|---|---|---|
| HAL (今は gc で落ちている snd2_*・kapi_snd2*) | 数 KiB (推測) | S1 |
| awacs.mod (root) | 約 4 KiB (pcm86.mod 5,268 B より小さい見込み) | S2・S3 |
| 常駐: snd_tree.c・snd_boot.c | 約 1 KiB | S3 |
| 常駐: Rust の核 + soft_opna 3 本 | 核は opna.mod (213,403 B) | 常駐には登録と呼び出しを残す |
| 固定のメモリ | DMA 5 頁 = 20 KiB (予約済みの帯の中、増えない) | — |
| root | 製品と診断の収録は §9 | S1・S3・S6 |

## 8. ファイルごとの変更一覧
| ファイル | 中身 | 行 |
|---|---|---|
| sys/dev/sound/awacs/awacs.h (新) | 契約・レジスタと値の定数 | 55 |
| sys/dev/sound/awacs/awacs_hw.c (新) | SndBackend の 7 口、表、awacs_tick | 150 |
| sys/dev/sound/awacs/awacs_codec.c (新) | codec の書き込み・初期の列・音量・出力 | 70 |
| sys/dev/sound/awacs/awacs_body.c (新) | awacs_module_ops | 12 |
| sys/platform/powermac/snd_tree.c・snd_boot.c・snd_boot.h (新) | OF の捕捉・窓・5 頁・読み込み・登録 | 150 |
| tools/prototypes/awacs_imports.def・build/ppc-awacs-module.mk (新) | import 2 本、fep.mod の形の mk | 65 |
| tests/sound/ の模型と試験 (新) | §9-1 | 320 |
| sys/hal/sound/snd2_stg.c | stg_copy (§3) | +14 |
| sys/kern/kstring_c.c | kmemset を 4 バイト書きに (非キャッシュのリングの 0 埋めが EE=0 で走るため。x86 の像は kstring_asm を使うので不変) | +8 |
| sys/platform/powermac/via_tree.c | resolve・translate に引数 2 個 | +15 |
| sys/arch/ppc/kernel_boot.c・kboot_info.h・kboot_capture.c・ppc_kernel.c・platform_ppc_memmap.h | 窓 2 行、捕捉、呼び出し、5 頁の定数と assert | +25 |
| module_schema.h・tools/module_schema.py・config.h | 番号 16、上限 16、道 | +5 |
| sdk/kapi_target_ppc.py | sound 群から snd2_* 22 本、pcm 群 5 本と pcm_contract.h を外す。旧 FM/SSG 6 本と fm_contract.h・snd_engine.h は残す | −28 |
| userland/diag の pcm_test・snd2_test、build/ppc-user.mk・ppc-powermac.mk | 標本を LE で書く (snd2_test も生の short で書いていて、口が開くと PowerMac では雑音になる)、`pcm_test tone <22050\|44100> <left\|right>` を両機種共通で足す、PPC の組みと root へ | +60 |
| S5: build/powerpc-os32-kernel.json、tools/kernel_rustc.py、tools/gen_opna_layout.py、build/opna.mk (KB_ELF) | 核の PPC 版 | +90 |
| S6: build/sources/*.mk、sys/platform/powermac/machcfg.c、ppc_kernel.c、build/mucom.mk、root の manifest | soft_opna 3 本・既定・登録・mucom | +45 |
| docs/ppc/audio.md・TASK_AV_HAL.md・ARCH_COMPAT_CONTRACT §9・DEFERRED_TESTS.md | 機体の訂正、差の 1 行、実機待ちの行 | +40 |

合計 約 1,100 行。KAPI の表 (kapi.json) と版は変えない。追従の表 (ROLES §4-3): ソース一覧、KAPI の指紋、PPC のリンク、変異の目印。

## 9. 受入

音は導入した HDD から鳴らす (ユーザー 2026-12-24「CDRは１枚で行ける段取りで。HDDインストール」)。製品 CD の root は枠 1 MiB に余りが無く、`/sbin/fsck.bin` を残すため、音の物は HDD の荷物へ直に入れる。

| 像 | opna.mod・mucom・rhythm.pak・libos32snd | 曲 | pcm_test・pcm_play |
|---|---|---|---|
| HDD | 有 | 有 | 有 |
| 製品 CD の root | 無 | 有 | 無 |
| link-sh (試験の像) | opna.mod だけ | 無 | 無 |
| 救済 FD・物理 CD の導入用 | 無 | 無 (ユーザー決定 2026-12-23「必要ない。」) | 無 |
| C-GUI | 無 | 無 | 無 |

ppc_opna は部品の FP・AltiVec 命令を検査し、両機種の書庫で sampl1 の冒頭 10 秒の PCM16 LE をバイト比較する。
### 9-1 host の模型 (期待の出所: この設計 §4 と HAL の今の約束)
実 HAL の snd2_seg.c・snd2_stg.c・snd2_stream.c と awacs の本体を、偽の窓と「時刻を進めると表の status を立てる」DBDMA の模型に組む。BE の入れ替えは模型の側のマクロで有効にして見る。

| 場面 | 見る物 |
|---|---|
| lead 1 と lead 7 の連続再生 (22.05 kHz) | 模型が読んだバイト列 = 書いた標本の BE、underruns 0、epoch 0 |
| 短い DRAIN | 最後の標本まで読まれてから stop、追い流しなし |
| ABORT | すぐ stop(1) → release、見回りが外れる |
| 未開始の close | start なしで stop(1) → release が戻る |
| pause → resume | 位置が戻らない、再開後のバイト列が続く |
| 1 周の遅れ | HAL が再同期 (epoch +1)、stop(0) の 1 → 0、表の作り直し |

| 変異 (1 行) | 落ちる場面 |
|---|---|
| stg_copy の入れ替えを外す | 連続再生のバイト列 |
| SOUND_CTRL の 0x211 を 0x11 に | 書き込みの列 |
| NOP の cmddep を表の 2 本目に | 連続再生 (1 周目の後) |
| hw_pos で status を消さない | 位置 (1 周で止まる) |
| hw_stop(0) が常に 0 を返す | 1 周の遅れ (ACTIVE の間に表を触る) |
| closing = 1 で tick_pcm_set(0) をしない | ABORT |
| 音量 0・0 で消音にしない | 音量の列 |
| ヘッドホンの bit を 0x08 に | 出力の列 |

### 9-2 QEMU (7400・7450・7455 の像とも)
- 像は今までどおり組めて起動する (ppc_media_build・ppc_boot・ppc_boot_74xx・全 6 構成)。音源を付けない QEMU では音の装置が無いので PCM は登録しない。
- S1 の後: PCM の装置 0・FM 0、pcm_open は NOSYS、`pcm_test nodev` が通る。S6 の後: FM 1 (無条件に登録)、open は NOSYS、mucom は PC-98 の PCM 無しと同じ文言。
- S3・M2 の awacs.mod・opna.mod は試験の像だけ、found = 0 でも module_load → module_start まで行い rc = 0 をログで見る (init は表の番地を返すだけで装置に触らない)。製品の像にはこの試験呼び出しを入れない。
- 音は QEMU では確かめられない。

### 9-3 実機 (PowerMac3,3)。像を渡す前に同じ操作を QEMU で通す
| 手順 | 確かめ | 合格 |
|---|---|---|
| S4-0 (像を入れる前、OF の telnet で読むだけ) | `80014020 rl@` をヘッドホン有り・無しで 1 回ずつ | bit 0x04 (LE で見て) が抜き差しで変わる。違えば定数 1 個を直してから先へ |
| S4-1 | 導入した HDD で `pcm_test tone` を 4 通り (22050・44100 × left・right) | 鳴る、左右と高さが合う、underruns = 0・epoch = 0 |
| S4-2 | 同じ CD で pcm_play で 60 秒 | 途切れなし、終わりが切れない |
| S4-3 | 音量 100 → 50 → 0 → 100、ヘッドホンを差して開き直す | 小さくなる・消える・戻る、スピーカーが黙る |
| S4-4 | 再生中に Ctrl+C | 止まり、次の再生が鳴る |
| S6 | mucom で sampl1 を 60 秒 | underruns = 0、途切れなし。初回 open の待ちを 1 回測る |

### 9-4 段 (1 枠・直列、各 半日〜1 日)
| 段 | 中身 | 検査 |
|---|---|---|
| S1 | KAPI 27 本と pcm_contract.h、stg_copy、pcm_test・pcm_play を PPC へ、増分の実測 | ppc_media_build、ppc_boot、ppc_boot_74xx、sndl_pcm_le、PC-98 は pcm_test と snd2_test の像以外は不変 (build_compare) |
| S2 | awacs の本体と模型 | 新しい検査 1 本 (変異 8 行)、PC-98 は不変 |
| S3 | OF の捕捉・窓・番号 16・mk・root・全 6 構成、試験の像での部品の読み込み | ppc_media_build、ppc_boot、ppc_boot_74xx、PC-98 は module_schema.h を使う物だけ変わる |
| S4 | 実機: S4-0〜S4-4 (ここで PCM の効果音が使える) | 持越し台帳の行を閉じる |
| S5 | Rust の核の PPC 版 (target、kernel_rustc.py、gen_opna_layout.py、KB_ELF、`synth_panic` の PowerMac 版 (ppc_kernel.c)、FP 命令の検査、大きさ) | ppc_media_build、mucom88_reference、PC-98 は不変 |
| S6 | soft_opna・既定・登録・mucom、実機で mucom | ppc_boot、mucom88_player、mucom88_pcm |

## 10. ユーザーへの依頼
S4 と S6 の日に、PowerMac3,3 の前でヘッドホンとスピーカーの音を 10 分ほど聴いていただく時間を 2 回ください。
