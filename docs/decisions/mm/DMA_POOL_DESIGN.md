# DMA の池の不足で Ra266 の PCM が開けない問題

> 状態: **受入完了 (2026-12-22)** — main dddb3e3。実機 Ra266 で 82557・OHCI 2 台・GeForce・CS4231 が同時に使え、mucom の sampl1〜3 が 45 秒ずつ正常に鳴った (ユーザー「全部正常と思えました」)。NP21/W には 82557 と USB が無く、不足そのものは再現しない。
> 基点 main 1a950e2。ユーザー決定 2026-12-22「32まで拡張できるなら拡張。」「LANは外さない。」を反映した確定設計。前景 1 本、協調切替を前提とする。

## 1. 使い手と不足の原因

| 使い手 | ページ | 取る時機と返す時機 | 根拠 | 物理上限 |
|---|---|---|---|---|
| 82557 | 8 + 2 = 10 | 起動時に確保し常駐 | `sys/include/e82557_dma_layout.h` の E82557_DMA0_PAGES・E82557_DMA1_PAGES、`sys/dev/net/e82557/e82557.c` の e82557_probe | 0xFFFFFFFF |
| OHCI | 1 枚ずつ 2 回、最大 3 台で 6 | 起動時に ohci.mod が確保し常駐 | `sys/dev/usb/usb_core.h` の USB_HC_DMA_MAX、`sys/platform/pc98/usb_resident.h` の PC98_USB_HCS | 16 MiB |
| CS4231 | 連続 4 (16 KiB) | 再生開始時に確保し close で返す | `sys/dev/sound/cs4231/pcm_cs4231.h` の PCM_RING_BYTES、同じディレクトリの `pcm_cs4231.c` の pcm_codec_open・pcm_release | 16 MiB (8237) |
| GeForce | 1 | チャネルを開く時に確保し閉じる時に返す | `sys/dev/video/geforce/command.h` の GF2_STAGING_BYTES、同じディレクトリの `command.c` の gf2_start | U32_MAX |

86 PCM・Trident・FDC はこの池を使わない。GeForce は ENOSPC の時に OK に戻して処理を続け、staging だけが無い。

LAN_BULK_DESIGN の H2 と従来の dmap は OHCI 1 台分だけを数え、GeForce を含めなかった。
H2 より前の 3ab45ed は LAN が 4 ページで、USB 2 台と PCM を合わせて 12 ページ。
H2 (8ec208f9c) を含む 189ce3a・1a950e2 では LAN が 10 ページになった。
最初適合で LAN が 0〜9、USB が 10〜13 を取り、旧 16 ページの池では残り 2 枚に PCM が入らない。

pcm_codec_open が無言で PCM_ERR_NOMEM (-4) を返すと、
`sys/hal/sound/snd2_stream.c` の snd2_stream_open、
`sys/dev/sound/soft_opna/soft_opna.c` の soft_opna_open を経て
`userland/cmds/mucom/play.c` の main が題名の直後に「mucom: playback failed」で終わる。

## 2. 実機構成

Ra266 の 2026-12-22 の起動ログで OHCI 2 台・GeForce・82557・CS4231 を確認した。
必要量は 10 + 4 + 1 + 4 = 19 ページ。LAN を有効にしたまま受け入れる。

## 3. 配置と予算

`sys/include/memmap.h` の MEM_DMA_POOL_BASE を 0x7E0000、MEM_DMA_POOL_SIZE を 128 KiB とする。
上端 MEM_DMA_POOL_END は 0x7FFFFF のまま。下の一般池から 64 KiB を移す。
同梱域の終端は 0x700000 で、`build/os32.ld` の ASSERT が重なりと寸法を照合する。
上へ広げると 8 MiB 機で池を予約できず、PowerMac の GEM の起点も動く。

`sys/kern/mm/pgalloc.c` の恒久予約と `sys/kern/mm/memory_boot.c` の登録照合は既存のマクロに従う。
上端まで RAM がある機種でのみ予約し、恒等写像の supervisor RW を全 PD で共有する。
ISA の上限 16 MiB 未満に収まる。`sys/kern/mm/dma_pool_math.c` は候補ごとに dma_range_ok を調べ、
0x7F0000 をまたぐ候補を飛ばす ([HW2])。1 回の上限 DMA_POOL_MAX_BYTES は 32 KiB を維持する。

常駐は最大 16 ページ。残り 16 に PCM 4 と GeForce 1 を置けるので PCM 用の 4 連続が残る。
Ra266 では LAN と USB の後、GeForce が 14、PCM が次のバンクの 16〜19 を取り、13 ページが空く。
`sys/platform/pc98/kernel_boot_memory.inc` の kernel_boot_memory で次の 1 本を STATIC_ASSERT する。

```c
E82557_DMA0_PAGES + E82557_DMA1_PAGES + PC98_USB_HCS * USB_HC_DMA_MAX +
PCM_RING_BYTES / MEM_PAGE_SIZE + GF2_STAGING_BYTES / MEM_PAGE_SIZE <= DMA_POOL_PAGES
```

最大 21 ページなので旧容量ならコンパイルで止まる。LAN 受信枠 23、PCM リング、USB の使い方を保つ。
LAN を一般池へ移す案は連続確保・全 PD 共有・隔離の仕組みが別に必要になる。
PCM の先取りも総量不足を解消しない。

## 4. 変更単位

1 段で予約・静的照合・診断・試験・文書を更新する。カーネル・kdebug・部品・シェルを一緒に更新する。

- `sys/kern/mm/dma_pool.h` の DMA_POOL_SPANS を DMA_POOL_PAGES に合わせる。h4 が 1 枚ずつ全数を取れるようにする。used は同じページ数に追従し、添字は u8 に収まる。
- `sys/platform/powermac/platform_ppc_memmap.h` の PM_USB_POOL_BASE は MEM_DMA_POOL_END + 1 − PM_USB_DMA_BYTES。予約上半分の 0x7F0000 に置き、`sys/platform/powermac/usb_platform.c` では予約以内を表明する。GEM は 0x800000〜0x85FFFF のまま。
- pcm_codec_open の s_ring が空なら `[pcm] DMA pool full` を 1 行出して従来のエラーを返す。mucom の文言と保留 SND86-FAIL-REASON は変えない。
- USER の VA、モジュール import、HWDEV の gf2_dma_buf は不変。memory_layout 4、KAPI 106 を維持する。

## 5. 試験・変異・受入

- dma_pool_bounds は最初の初期化直後に 32 KiB と 24 KiB を取り、次の 16 KiB が BASE + 0x10000 から出ることを調べ、再初期化する。dma_range_ok の候補除外を消す変異で検出する。
- `sys/kern/kdebug/kselftest/dma_pool.inc` の test_dma_pool は空の実池に LAN 8・2、USB 1×6、GeForce 1、PCM 4 を順に確保する。dmap_buf_ok と dmap_disjoint を調べ、途中失敗でも確保済みを全部返し、空き 32 を照合する。
- 週次専用の dma_pool_bounds・ppc_dma_pool・pcm_route などは PM が pc98emu に依頼する。ppc_dma_pool の期待番地は変えない。通常の回を取り込み条件とし、変異は後追い (U84)。
- pc98emu は KDEBUG=1 で kselftest 全 PASS (dmap、h4 の allocated=32、memmap)、`[mem] pages` の diff=0、sys の DMA pool が 007E0000-00800000、CS4231 と 86 の各構成で mucom の sampl1 が鳴ること、8 MiB 構成で起動して池があることを確認する。
- 実機 DMA-POOL-RA266 は USB 2 台と PCM の rc=0、現構成 (GFX=geforce) のまま mucom の sampl1 が最後まで鳴ること、LAN 全体の hsync が 50.6 秒前後で再送 0、USB マウスの動作、`[pcm] DMA pool full` が出ないことを確認する。

## 6. 像と常駐の予算

予約 RAM は 64 KiB 増える。PC-98 の 64 MiB 機で約 0.1%、8 MiB 機で低位の一般池は 3,008 → 2,944 KiB。
PowerMac は 0x7E0000〜0x7EFFFF を使わず予約する。カーネルの dma_pool_state は 84 → 148 B の見積もり。
静的照合に実行時処理は無い。pcm.mod は診断 1 行、kdebug は同居試験の変更分が増減する。
常駐鎖の余りは layout-manifest の SLACK で測る。`[mem] pages` の other は 16 増える。
`sys/arch/x86/kdebug/kselftest/h4_backing.inc` は不正な割当だけ明細を出し、末尾の result と allocated を残す。
