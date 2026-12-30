# 標準の装置の一覧

> 状態: **現行** (2026-12-29、DECISIONS U181・U182)。main cfcf7e759 のコード (sys/conf/modules.mk、build/select.mk、各ドライバ) と文書から。**この一覧に無い装置には対応しない** (画面は機種の標準の画面で動く)。「実機」は文書に動いたと書いてある物だけ ○。

## 画面 (世代を付けるのは画面だけ)

| 世代 | 約束 | ドライバ (置き場) | PC-98 | PowerMac | 実機 |
|---|---|---|---|---|---|
| 0 | 画面に出す | pc98・pegc (docs/design/drivers/video/pc98) | ○ | — | Ra266 ○ |
| 0 | 同上 | of_fb (sys/dev/video/of_fb) | — | ○ | G4 ○ |
| 1 | 塗り・写しをカードがする | cirrus (sys/dev/video/cirrus) | ○ | — | NP21/W だけ |
| 1 | 同上 | trident (sys/dev/video/trident) | ○ | — | Ra266 ○ |
| 2 | 固定機能の 3D | rage128 (sys/dev/video/rage128) | — | ○ | まだ |
| 2 | 同上 (試験用) | hal_emu (sys/platform/pc98/video) | ○ | — | NP21/W |
| 3 | シェーダー | geforce (sys/dev/video/geforce、6200) | ○ | まだ (組めない) | Ra266 ○ (256 色の絵の展開 `gfxdiag palblit` と拡大 `gfxdiag stretch8` も全画素一致。PM が実機の記録で確認) |

- 上の世代は下の世代の機能を全部持つ。足りない所はドライバか CPU が補う。
- **世代は約束。同じ世代でも細かい機能 (拡張の記録ごとの可否・形式) は `gfx2_ext_caps` で聞く。**
- 世代 1 は、塗り (FILL) と写し (COPY) の両方をカードがする物。世代 2・3 はドライバが名乗る。
- 世代をアプリに見せる口は v4 (仮想 VDP の設計の b)。今の `tier3d_hw` (3・1・1) は世代の番号ではない。
- 動画の重ね合わせは世代に入れない (trident・rage128・hal_emu が持つ)。
- 注 (Trident): カードがする写しは、元と先が同じ面 (画面の中の写し) の時だけ。別の面からの写しは CPU がする (sys/dev/video/trident/trident_draw.c)。
- 注 (GeForce): 動画の合成 (拡張の OVERLAY_SET) は、3D の四角で画面の面へ描く形で、独立した重ね面ではない (sys/dev/video/geforce/gf_v2_ops.c)。

## LAN

| 装置 | ドライバ (置き場) | PC-98 | PowerMac | 実機 |
|---|---|---|---|---|
| Intel 82557 系 (8086:1229) | e82557 (sys/dev/net/e82557) | ○ | — | Ra266 ○ |
| メルコ LGY-98 (C バス) | ne2000 (sys/dev/net/ne2000) | ○ | — | まだ |
| Apple GMAC (106b:0021) | gem (sys/dev/net/gem) | — | ○ | G4 ○ |

## USB (置き場は sys/dev/usb、部品 7 つ)

| 装置 | 部品 | PC-98 | PowerMac | 実機 |
|---|---|---|---|---|
| OHCI のホスト | ohci・usb | ○ (NEC 1033:0035 だけ) | ○ | 両方 ○ |
| EHCI のホスト (USB 2.0) | ehci | ○ (NEC uPD720101) | ○ (QEMU mac99 で合格) | Ra266 ○、G4 は未確認 |
| キーボード・マウス | usbkbd・usbmouse | ○ | ○ | 両方 ○ |
| パッド | hidpad・xgip | ○ | ○ | Ra266: F310 の D ○、X まだ |
| 記憶装置 | usbstor | ○ | ○ | 書いていない |

UHCI・USB の音と MIDI は無い。

## 音 (世代は無い。アプリは `snd2_dev_info` の `kind` を見る)

| できる事 | ドライバ (sys/dev/sound) | PC-98 | PowerMac | 実機 |
|---|---|---|---|---|
| PCM が出る | cs4231 / pcm86 / awacs | ○ / ○ / — | — / — / ○ | Ra266 ○ / まだ / G4 ○ |
| FM 音源がある (実物) | fm (OPN・OPNA) | ○ | — | Ra266 には無い |
| FM 音源がある (ソフト) | soft_opna | ○ | ○ | G4 ○ |

実機の欄の出所: docs/decisions/realhw/RA266.md、docs/tasks/ppc/G4_PROCEDURE.md、docs/decisions/ppc/RAGE128_DRV_DESIGN.md、docs/tasks/DEFERRED_TESTS.md、docs/05_drivers.md §5-13。機種の欄の出所: sys/conf/modules.mk、build/select.mk (GeForce は PC-98 のほかでは組めない)。
