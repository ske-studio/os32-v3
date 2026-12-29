# USB の土台 (PCI の USB カード NEC uPD720101)

> 状態: **実装中 (2026-11-24)** — 設計は確定 ([USB_DESIGN](../../decisions/usb/USB_DESIGN.md))。段 1 の共通の部品と PowerMac の殻は os32powerpc (PowerPC の in2 の段 D まで main)。PC-98 の段 1E の (a)〜(g) は main。**PC-98 の段 1E は受入済み (ユーザー決定 2026-11-24「とりあえず、これで受け入れして」)**。実機 Ra266 (main 2b705d0) で USB のマウス (I-O DATA 1394US2G-PCI の一番上のポート = 0:13.1 port 1、低速) の移動・左クリック (Start のメニュー) を確かめた (2026-11-24 11:32、カメラ)、左ボタンを押したまま抜いて挿し直しても正常に戻る (ユーザーの目視 2026-11-24「正常に戻っているようです」)**。そこまでに直した物: ポートごとの給電 (RhDescriptorA の PSM=1)・BSD に揃えた初期化・tick の予算で見送った見回りの idle への繰り越し・起動の記録と ver の USB の数。観測は HW-BASIC の台本 userland/tests/hw/ohci_probe.hwb・ohci_sched_probe.hwb。受入の外に残した物: (h) 両機種の診断像 `kernel-usb-stat-diag` と対の kdebug 部品で測る `usbstat` (U36、PC-98 の受入は USB-STAT-1)、台帳の USB-TICK-BUDGET-1 と V3_PLAN §9 の USB-IDLE-LATENCY-1 (実機の IRQ0 の最大・入力の遅れの測り)。

音・MIDI・大容量・EHCI など HID のほかの種類の計画は [TASK_USB_CLASSES](TASK_USB_CLASSES.md)。

## HID を広げる段 (2026-12-23)

設計は [USB_HID2_DESIGN](../../decisions/usb/USB_HID2_DESIGN.md)。順は H1 (選び方) → H2 (ホイールと 4・5 番目のボタン) と H4 (hid_pad.c、ホストまで) を並列 → H5 (hidpad.mod、PC-98) → H6 (F310 の D 形を表へ) → H7 (PowerMac、部品化 P2 の後)。main へ入れるのは、USB の service が kmalloc の途中に入る不具合の直しの後。

| 段 | 状態 |
|---|---|
| H1・H2・H4・H5 | main (250cc5d2f)。Ra266 276af37 でマウス・ホイール・キーボード・F310 の D 形の操作と抜き挿しが動いた (2026-12-24、割り当てのずれは H6、[RA266](../../decisions/realhw/RA266.md))。4・5 番目のボタンは未確認 |
| H6 | 未着手。F310 の D 形は既定の割り当てで動くが、A・B・X が 1 つずつずれる (同じ回)。F310 をノートに挿して bcdDevice と報告記述子を採ってから、表の行を足す |
| H7 | main (5b34996ac)。G4 の実機は台帳 PPC-USB-RH |

画面 (GUI) のスクロールは今回に入れず、次の段とする (ユーザー 2026-12-23「1.2.OK 3.ない」)。段 W0〜W3 は main、NP21/W で合格 (req435)。残りは Ra266 のホイールと PowerMac の GUI: [GUI_SCROLL_DESIGN](../../decisions/gui/GUI_SCROLL_DESIGN.md) §1 (表示だけを送る、ユーザー 2026-12-24)。boot を名乗らない鍵盤・マウスの実物は無いので、ホストの検査で閉じる。

## XUSB の実機の確かめ

Xbox 360 形 (interface の FF/5D/01) の受けは xgip.mod に在る。ホストの台 `xgip_host` が見ていない「挿した後」を Ra266 で 1 回見る。F310 の裏のスイッチを使う。

1. X 側にして挿す → 起動の記録に `[usb] pad … iface=0 rc=0`。`hidpad` の行は出ない。
2. `in2_test` → `slot=0`、`Xbox XUSB vid=046D pid=C21D`、能力の行に `buttons=F3FF lt=255 rt=255 lx=32767`。
3. A・B・X・Y → `PADBTN buttons=1000`・`2000`・`4000`・`8000`。十字の上・下・左・右 → `0001`・`0002`・`0004`・`0008`。START・BACK・L3・R3・LB・RB → `0010`・`0020`・`0040`・`0080`・`0100`・`0200`。離すと `0000`。
4. 左右のスティックは右と上いっぱいで `32767`、左と下いっぱいで `-32768`。LT・RT はいっぱいで `255`、離して `0`。
5. A を押したまま抜く → 離しの行と NOTFOUND。挿し直す → 同じ slot 0。
6. D 側にして挿し直す → `[usb] hidpad … rc=0`。

3 と 4 の値が違えば記録して止める。

## 0. ユーザー決定 (原文)
- 2026-11-13 「USB の段 1 を os32powerpc に任せてよいですか？」→「任せる (推奨)」(本線のユーザー)、PowerPC の側でも「受けて良い」 — 段 1 の共通の部品 (drivers/usb/) は PowerPC の PM が QEMU mac99 の内蔵 OHCI で先に通し、PC-98 の結線と Ra266 の実機の受入は本線。
- カード: 「uPD720101これのはず」 (EHCI 1 + OHCI 2、PCI 信号は 5V 耐性 — Renesas のデータシート S16265EJ5V0DS)。
- 2026-11-09 「たまたまですが、quicksliverに同じチップのPCI USBカードが刺さってました。」 — PowerMac G4 QuickSilver にも uPD720101 の PCI カードがある。同じチップを Ra266 (little-endian) と G4 (big-endian) の両方の実機で確かめられる (G4 側は PowerPC が起動して LAN のログが取れる段の後)。
- U2 (Ra266 の PCI の空き): 「その段で入れ替える」 — 段 1 の実機の受入の前に、HighPoint を抜いて USB カードに入れ替える (物理操作はユーザー)。一度「GeForce を外しても良い」となったが「いや、highpointを抜きましょう。別にこれは後回しでいいので」で HighPoint に戻した (2026-11-09)。USB の実装と実機の受入は後回し。
- 設計の往復: 「私が納得するまでラリーは進行してください。ただし、毎ラリー毎に私が論点チェックします」、「USBはBSDの手本を参考に出して良いです」、「シングルタスクの前提を忘れずに。」、「基本的に重くなければシングルタスクの前提で進めてください。重いものは判断します。」、確定版に「OK」。

## 1. 要約
- 手本は FreeBSD の USB (ohci.c・usb_hub.c・usb_device.c・usb_transfer.c・ukbd.c・ums.c)。手順の順を file:line で写し、スレッド・ロック・sleep は持ち込まず、続きは tick と前景の service の周で進める。手本から変えた所は確定設計の D1〜D10。
- HC の故障は 1 本の入口で、止める → DMA と通常のメモリを再起動まで隔離 → 配下は一括で「無い」 → 再起動まで使わない。
- 段: 1 = OHCI・列挙・ハブ・HID (boot のキーボード・マウス) を入力へ、2 = EHCI と companion、3 = 大容量 (読みを先に受入)。ゲームパッド (XInput) はサウンド・入力の HAL の段で、USB の段の後。

- [PowerMac の USB HID と共通 in2 の接続](../../decisions/ppc/PPC_USB_IN2_DESIGN.md)

## 2. 段の状態
| 段 | 状態 |
|---|---|
| 段 1: 1A (型と契約)・1B (OHCI)・1C (中核)・1D の HID の class・1P (PowerMac の殻と QEMU の受入) | os32powerpc、1A から着手 (2026-11-13)。共通の場所に入れる前に本線へ知らせる。memmap.h・sys/kern/irq/tick.h は触らない |
| 段 1: 1D の drivers/input/ の PC-98 の側・1E (常駐の部品・platform/pc98 の殻・pci_mmio・memmap.h・tick の枠・診断像の `usbstat` (USB-STAT-1)・Ra266 の実機) | 本線、PowerPC の 1A〜1D の後 |
| 段 2・3 | EHCI と大容量について、HAL 中心期による保留は 2026-12-17 に解除。着手の順は PM が決める。再開時は EHCI 対応を両機種で揃える ([決定一覧](../restructure/DECISIONS.md) U36)。 |

## 3. 実機の列挙 (Ra266、2026-11-09〜10、事実だけ)
- カードは 3 機能: fn0・fn1 = 1033:0035 (OHCI)、fn2 = 1033:00e0 (EHCI)。BAR0 だけを使い、OHCI は 4KB・EHCI は 256B (どちらも mem32・非 prefetch)、BAR1〜5 は 0 (11-09 に HW-BASIC で全部 1 を書いて測った)。
- ある起動では BIOS が fn1 に番地を割り当てず、BAR0 = 0xFFFFF000 (測った値のまま)・interrupt line 0 で渡した。別の起動では番地と irq を持つ。
- スロット 0:12 と 0:13 のどちらでも列挙された。各機能の IRQ と共有は票 TASK_PCI_IRQ_ROUTE §2。ドライバが無いので列挙だけ。
