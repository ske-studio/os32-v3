# PC/AT の PCI・USB・LAN

> 状態: **現行 (2026-12-25)** — PC/AT の PCI 設定空間、USB のホスト制御器、LAN のカードの事実と、OS32 の今の口への載せ方を持つ。未確認は [未] で示す。

## 要点

- PCI の設定空間は PC-98 と同じ mechanism #1 (CF8h/CFCh)。`sys/platform/pc98/pci_config.c` の手順がそのまま使え、列挙・BAR・bind は共通の `sys/dev/pci/` を使う。
- USB は PC/AT では UHCI が主役になる。QEMU の pc の内蔵 (PIIX3) も VT8235 も UHCI で、OS32 には UHCI の駆動が無い。QEMU では OHCI のカードを足せば今の `ohci.mod` で先に進める。
- UHCI は I/O ポートの装置で、今の `usbp_*` の口は MMIO の BAR だけを写す。I/O の BAR の道と、`usb_service.c` に残る OHCI のレジスタの直読みを `usb_hc_ops` の後ろへ移す仕事が先に要る。
- LAN は 82557 (`e82557.mod`) が QEMU の i82557b (8086:1229) に結び付く。IRQ の登録が要る。NE2000 の中心 (`ne2000.c`) も番地を引数で受けるので使えるが、リセットの手順が LGY-98 用なので直し、ISA・PCI の入口を足す。
- KM400 + VT8235 の内蔵 LAN は VT6102 (Rhine II) で、新しい駆動が要る。最初の実機に 82557 のカードを挿せば後回しにできる。

## 3 機種の違い

|項目|PC-98|PowerMac|PC/AT|
|---|---|---|---|
|設定空間|mechanism #1。`pci_config_probe` が CF8h の読み戻しで確かめる|Uni-North の複数の根。`sys/platform/powermac/pci_config.c`・`pci_backend.c`|mechanism #1。根はバス 0 の 1 つから橋をたどる|
|BAR の割り当て|BIOS の値を取り込む (`pci_resources.c`)|Open Firmware の値を取り込む|BIOS の値を取り込む|
|割り込みの線|設定空間 3Ch の値を 8259 の番号として使う|装置木から引く|設定空間 3Ch。配線は南橋の PIRQ の設定|
|USB の制御器|OHCI (`pc98_usb_is_ohci` は 1033:0035 だけ)、EHCI は起動時に止めるだけ|OHCI|UHCI が主。カードなら OHCI・EHCI|
|USB の引き取り|OHCI の SMM と EHCI の legacy の両方を扱う|Open Firmware から引き取る|UHCI の LEGSUP、OHCI の SMM、EHCI の EECP|
|LAN|82557 (`e82557.mod`)、LGY-98 (`lgy98.mod`)|GEM (`gem.mod`)|82557、NE2000 (ISA・PCI)、後で RTL8139・VT6102|

## ハードウェアの事実

### PCI の設定空間

1. CF8h に 32 bit で「bit31 = 有効、23:16 = バス、15:11 = 装置、10:8 = 機能、7:2 = レジスタ」を書き、CFCh を読み書きする。1・2 バイトの幅は CFCh にレジスタの下位 2 bit を足す [1]。
2. CF8h は必ず 32 bit で書く。バイトの書き込みは設定のアドレスの書き込みとして扱われない [3]。
3. 検出は、CF8h に有効の値を書いて読み戻せる事を見て元へ戻す。FreeBSD はその後、バス 0 の装置に正しい class と header の物が在る事まで見る [1]。`pci_config_probe` は 2 つの値の読み戻しで判断している。
4. CF8h に最後に 0 を書いて閉じる事はしない。橋の種類によって後のアクセスが落ちるとの注記がある [1]。
5. Interrupt Line が 0 か 128 以上の時は、FreeBSD は「割り当て無し」として扱う [1]。OS32 の `PCI_IRQ_UNASSIGNED` は FFh なので、PC/AT の取り込みで 0 を同じ意味に寄せる。
6. mechanism #2 と PCI Express の MMIO の設定空間は**範囲外** (的の i440FX と KM400 は mechanism #1 で足りる)。

### BIOS の割り当てを信じる範囲

|物|扱い|
|---|---|
|BAR の番地|信じる。`pci_bar_get` が成功しても `unassigned` が立っている BAR は使わない (OS32 で割り当て直さない)|
|BAR の長さ|BIOS の値ではなく OS32 が測る。列挙の時にその種類のデコードを止め、全部 1 を書いて読み戻し、元へ戻す (`sys/dev/pci/pci_barsize.c` の `measure_locked`)|
|橋のバス番号と窓|信じる。`PCI_MAX_DEPTH` は 2|
|Command の I/O・Memory・Bus Master|立っているとは限らない。駆動が要る bit を自分で立てる (USB は `usbp_cfg_cmd`)|
|Interrupt Line|信じる。0 と FFh は無し|
|PIRQ の配線|番号の在る装置では触らない。番号の無い装置への割り振りは [04-pci-irq](04-pci-irq.md)。作るまでは、その装置を使わない。今の `e82557.c` は `nic_host_irq_register` が失敗すると結び付けを止め、tick だけで動く道を持たない|
|USB・IDE の動作の状態|信じない。BIOS が使っていた後として止めてから初期化する|

PIRQ の設定のレジスタは次の場所に在る (採取と診断だけに使う)。

- Intel ICH: LPC の橋の 60h〜63h が PIRQA〜D。bit7 = 1 で 8259 へ送らない、bit3:0 = IRQ 番号 (3〜7、9〜12、14、15) [4]。PIIX3 も同じ番地と形で、[04-pci-irq](04-pci-irq.md) が持つ。
- VT8235: Dev17 Fn0 の 55h[7:4] = INTA、56h[3:0] = INTB、56h[7:4] = INTC、57h[7:4] = INTD。54h が線ごとの極性とエッジ・レベル [5]。
- VT8235 の内蔵 UHCI は、各機能の 3Ch の bit3:0 が見かけの値でなく実際の配線先を決める (0 = 割り込みを出さない) [5]。書き換えない。

PCI の割り込みはレベルで、共有される。8259 の側の ELCR と完了の順は、[04-pci-irq](04-pci-irq.md) が持つ。

### USB の制御器の見分け

|種類|class/sub/progif|レジスタ|速度|
|---|---|---|---|
|UHCI|0C/03/00|I/O、BAR4 (設定空間 20h)、32 バイト [6][5]|low・full|
|OHCI|0C/03/10|MMIO、BAR0|low・full|
|EHCI|0C/03/20|MMIO、BAR0|high。ルートのポートに直に付いた low・full は companion へ渡し、high speed のハブの先の low・full はハブの TT を使う split 転送で EHCI が扱う [7]|

|機体|制御器|
|---|---|
|QEMU pc|PIIX3 の UHCI (`-usb`)。`-device` で `pci-ohci`、`usb-ehci`、`qemu-xhci` を足せる [8]|
|KM400 + VT8235|Dev16 Fn0〜2 が UHCI 1106:3038 (2 ポートずつ)、Fn3 が EHCI 1106:3104 (6 ポート) [5]|
|OHCI が内蔵の PC/AT|SiS・ALi・AMD・NVIDIA などの南橋。OS32 の的に入っていないので個別に確かめていない [未]|

xHCI は**範囲外** (KM400 の世代に無く、QEMU でも UHCI・OHCI を選べる)。

### UHCI

出典は設計の手引き [6]、手順は FreeBSD の実装 [9]。

|番地|幅|名前|要る bit|
|---|---|---|---|
|00h|16|USBCMD|0 = 走行、1 = 制御器のリセット、2 = 全体のリセット、6 = 設定済み、7 = 最大 64 バイト|
|02h|16|USBSTS|0 = 完了、1 = エラー、2 = 再開、3 = PCI のエラー、4 = 処理のエラー。この 0〜4 は 1 を書いて消す。5 = 停止中の状態|
|04h|16|USBINTR|0 = 時間切れ・CRC、1 = 再開、2 = IOC の付いた TD の完了、3 = 短い転送|
|06h|16|FRNUM|フレーム番号。停止中だけ、16 bit で書く|
|08h|32|FLBASEADD|フレームの表の物理番地。4 KiB 境界、1,024 項目|
|0Ch|8|SOFMOD|既定 40h|
|10h・12h|16|PORTSC1・2|0 = 接続、1 = 接続の変化、2 = 有効、3 = 有効の変化、6 = 再開、7 = 常に 1、8 = low speed、9 = リセット、12 = 停止|

- 転送の記述子 (TD) と待ち行列 (QH) は 16 バイト境界。次を指す語の bit0 = 終わり、bit1 = QH。
- **接続の変化では割り込みが出ない**。ルートのポートは時間ごとに読む。FreeBSD も時計で見ている。
- 初期化の順: 割り込みを 0 → 全体のリセットを 10 ms 以上 → 制御器のリセットが消えるのを待つ → 停止中を確かめる → FRNUM = 0、SOFMOD = 40h、表の番地 → 割り込みを選ぶ → 走行と最大 64 バイトを立てる。
- 制御器のリセットの後、ポートは無効。ポートごとにリセットと有効を行い、変化の bit は 1 を書いて消す。
- 1 フレーム (1 ms) に 1 項目を読む。制御・bulk の QH を最後に置き、割り込み転送は間隔ごとの QH を表に張る。

### BIOS からの引き取り

|種類|手順|
|---|---|
|UHCI|設定空間 C0h の LEGSUP に 2000h を書く。SMI の許可を消し、PIRQ への割り込みを許す [6][9]|
|OHCI|HcControl の IR が 1 なら所有の変更を求め、消えるのを待つ。`sys/platform/pc98/usb_platform.c` の `takeover` に在り、起動の早い所で 1 回行う。`pc98_usb_ohci_quiet` はその結果を渡すだけ|
|EHCI|HCCPARAMS の EECP から legacy の項目をたどり、OS の印を書いて BIOS の印が消えるのを待つ [7]。`sys/dev/usb/ehci_handoff.c` に在る|

USB のキーボードを 8042 に見せる BIOS の働きは、引き取りの後は当てにしない。止まるかどうかと時機は BIOS で違う [未]。引き取りの後の入力は PS/2 か OS32 の USB の駆動とする。

### VIA の癖

- VT8235 の UHCI の LEGSUP は、同じデータシートの中で一覧が読み書き可、詳細が「読み出し専用で常に 2000h」と**食い違う** [5]。2000h を書く手順なら、どちらでも結果は同じ。
- VT8235 の EHCI の legacy の項目 (68h) は 00000001h を返す読み出し専用で、BIOS の印は常に 0 [5]。待ちは無いが、共通の手順のまま使える。
- 1106:3104 の rev 6xh は、設定空間 4Bh の bit5 を立てて予定表の休みを 10 µs にする (FreeBSD `ehci_pci_via_quirk`) [9]。
- FreeBSD と NetBSD は、VIA の EHCI に割り込みの取りこぼしの手当てを入れている [9][10]。OS32 の EHCI の設計は割り込みを使わず tick で見るので影響しない。
- VT8235 の内蔵の機能は Dev17 Fn0 の 50h で切られている事がある (bit5・4・2 = UHCI、bit1 = EHCI) [5]。BIOS の設定に従い、OS32 からは有効にしない。

### LAN: 82557

`e82557_module.c` の `e82557_boot` は 8086:1229 で Ethernet の class の物に結び付く。FreeBSD の表では、1229h の rev 01h〜03h が 82557、04h・05h が 82558、06h〜08h が 82559、09h が 82559ER、0Ch〜0Eh が 82550、0Fh・10h が 82551。1209h も 82559ER [11]。
QEMU 10.2.1 の `info pci` では、i82557a〜c・i82558a・b・i82559a〜c が 8086:1229、i82550・i82551・i82559er が 8086:1209 [17]。今の結び付けの条件に合うのは前の 8 種。`e82557.mod` が QEMU で最後まで動くかは試していない [未]。

EEPROM は I/O の BAR1 から、DMA は共通の池から取っていて、PC-98 に固有なのは tick の枠 (`PC98_TICK_E82557`) と設定の読み方だけ。

### LAN: NE2000

|項目|PC-98 の LGY-98 (`lgy98.c`)|PC/AT の ISA NE2000 [12]|PCI の NE2000 (RTL8029、10ECh:8029h) [13]|
|---|---|---|---|
|基点|00D0h + n×1000h (既定 10D0h)|例 300h。20h の境界|BAR0|
|8390 のレジスタ|+0〜+Fh|+0〜+Fh|+0〜+Fh|
|データ|+200h|+10h|+10h|
|リセット|+18h を読む|+1Fh を読み、10 ms 待ち、読んだ値を書き戻し、5 ms 待つ|左と同じ|
|カードの RAM|ページ 40h から 32 KiB|ページ 40h から 16 KiB (16 bit)|ページ 40h から 16 KiB [未]|
|IRQ|3・5・6|カードの設定。エッジ|設定空間 3Ch。レベル|

- `struct ne2k_config` は `reg_base`・`data_port`・`reset_port`・`irq`・`ram_page_first`・`ram_pages_max` を受けるので、番地の違いは入口で渡せる。
- リセットは違う。`ne2000.c` の `hw_reset` は `reset_port` を読むだけで、書き戻しをしない。NetBSD の手順 [12] に合わせ、書き戻しの有無を `flags` で選ぶ形にする。LGY-98 の動きは変えない。
- QEMU の `ne2k_isa` の既定は 300h・IRQ 9 (10.2.1 の `-device ne2k_isa,help` [17])。
- ISA のカードは自分で名乗らない。番地と IRQ は PC-98 の `CONFIG_LGY98_BASE`・`CONFIG_LGY98_IRQ` と同じ形で設定に書く。
- NP21/W 用の `NE2K_CFG_RX_COUNT_NO_FCS` を QEMU の NE2000 で立てるかは未確認 [未]。

### LAN: RTL8139 (10ECh:8139h)

出典は FreeBSD と NetBSD の駆動 [14]。Realtek のデータシートは入手していない。

|番地|物|
|---|---|
|00h〜05h|MAC アドレス|
|10h〜1Fh|送信の状態 4 本。長さを書くと送る|
|20h〜2Fh|送信の番地 4 本。4 バイト境界の連続 1 枚|
|30h|受信の環の番地。連続の 1 枚 (8・16・32・64 KiB)|
|37h|コマンド (リセット、受信・送信の許可、環が空)|
|38h・3Ah|受信の読み位置 (実際の位置 − 16)・書き位置|
|3Ch・3Eh|割り込みの選択・状態 (1 を書いて消す)|
|40h・44h|送信・受信の設定|

記述子の環が無く、受信は写して取り出す。8 KiB の環を選べば [HW2] の池に収めやすい。

### LAN: VT6102 Rhine II (1106:3065)

|番地|物 [5][15]|
|---|---|
|00h〜05h|MAC アドレス|
|06h・07h|受信・送信の設定|
|08h (16 bit)|コマンド: bit0 初期化、1 開始、2 停止、3 受信、4 送信、5 送信の要求、6 受信の要求、10 全二重、11 自動の見回りを切る、15 リセット|
|0Ch・0Eh (16 bit)|割り込みの状態・選択|
|18h・1Ch|受信・送信の記述子の番地|
|6Ch〜73h|PHY の番地・状態・コマンド・データ|
|74h|EEPROM。bit5 で MAC アドレスを読み直す|
|81h|bit6 = 強いリセット|

- 記述子は 4 語 (状態、制御、データの番地、次の番地)。状態の bit31 が 1 の間はカードの物 [15]。
- リセットは 08h の bit15 を立てて消えるのを待つ。消えない時は 81h の bit6 を使い、その後 1 ms 待つ (OpenBSD `vr_reset`) [16]。
- OpenBSD は 3065h (`RHINEII_2`) に送信の番地を揃える手当て (`VR_Q_NEEDALIGN`) を付けず、3043h (`RHINE`) と 6100h (`RHINEII`) には付ける [16]。
- FreeBSD の vr(4) は広告の条項の付いた BSD (4 条項) [16]。写すなら NetBSD・OpenBSD も含めて頭の条項を見て、手順だけを読む。
- VT8235 の内蔵 LAN は Dev18 Fn0。Dev17 Fn0 の 51h の bit4 が有効で、既定は切 [5]。

## OS32 で要る実装

|要る物|今ある口|使い回せる物|新しく書く物|
|---|---|---|---|
|設定空間|`pci_config_contract.h` の `pci_config_probe`・`read32`・`write32`・`write16`|`sys/platform/pc98/pci_config.c` の手順の全部。2 機種で同じなので `sys/arch/x86` か共通の装置の置き場へ移す案|3Ch の 0 を割り当て無しに寄せる所|
|列挙・BAR・bind|`pci_init`、`pci_bar_get`、`pci_bind_all`|`sys/dev/pci/` の全部|なし|
|資源の台帳|`ledger_resource_import_pci`、`pci_mmio.c`|PC-98 の形|予約の範囲の値 (E820、VGA の窓、BIOS ROM)|
|USB の機種の口|`sys/include/usb_platform.h` の `usbp_*`|`usb_platform.c`・`usb_config.c`・`usb_resident.c` の形|I/O の BAR を渡す口。候補の選び方を class で見る|
|OHCI|`ohci.mod`、`struct usb_hc_ops`|そのまま|`pc98_usb_is_ohci` に当たる条件の広げ。QEMU の `pci-ohci` は 106B:003F [17]|
|UHCI|`struct usb_hc_ops` の 12 の関数|usb・usbkbd・usbmouse・hidpad・usbstor の部品|`uhci` の部品 1 本。部品の番号を `tools/module_schema.py` に足す|
|サービスの共通化|`usb_service.c`|EHCI の設計の段 E0 と同じ仕事|OHCI の `OHCI_INTR_*` の直読みを ops へ移す|
|EHCI|[USB_EHCI_DESIGN](../decisions/usb/USB_EHCI_DESIGN.md) (実装は未着手)|`ehci_handoff.c`・`ehci_quiesce.c`|companion が UHCI の時の案内。設計は OHCI の companion だけを扱う|
|82557|`struct NicDriver`、`nic_host_irq_register`|`e82557.mod` の本体|tick の枠の名前を機種の側へ出す。有効な IRQ を必須にする|
|NE2000|`struct ne2k_config`|`ne2000.c`・`ne2000_io.asm`|`hw_reset` の書き戻しと、`lgy98.c` に当たる ISA・PCI の入口|
|RTL8139・VT6102|`struct NicDriver`|`nic_module.c`、DMA の池|駆動 1 本ずつ|

部品の形は [NIC_MODULES_DESIGN](../decisions/network/NIC_MODULES_DESIGN.md) と [USB_PARTS_DESIGN](../decisions/usb/USB_PARTS_DESIGN.md) に合わせる: 1 つの装置に 1 本の `.mod`、常駐の側は結び付けの条件と読み込みだけを持つ。

順の案は 82557 → OHCI のカード (QEMU) → UHCI → 実機の LAN。手元の見積り (2026-11-23) は PCI と LAN で 180〜350 行、OHCI の USB 入力で 160〜320 行。UHCI・VT6102・RTL8139 の見積りは無い。大きさの目安として FreeBSD 14.3 の `uhci.c` は 3,159 行。

## 確かめ方

|場所|確かめられる事|
|---|---|
|QEMU pc|mechanism #1、BIOS の割り当て、82557・NE2000・RTL8139 の送受信、`pci-ohci` と PIIX3 の UHCI での打鍵とマウス、`usb-ehci` の引き渡し|
|実機だけ|PIRQ の配線と共有、BIOS の SMM からの引き取り、VIA の癖、USB の電気的なリセットの時間、VT6102 と PHY の接続|

QEMU の起動の引数は [15-machines](15-machines.md) に在る。

## 未確認

1. `e82557.mod` が QEMU の i82557b でそのまま動くか。
2. BIOS の USB の見せかけが引き取りで止まる時機。
3. RTL8029 のカードの RAM の大きさ。
4. QEMU の NE2000 の受信の長さに FCS が入るか。
5. OHCI を内蔵する PC/AT の南橋の一覧。
6. KM400 の実機で BIOS が UHCI・EHCI・LAN をどの状態で渡すか。

## 出典

1. FreeBSD `sys/i386/pci/pci_cfgreg.c` (release/14.3.0): `pcireg_cfgopen`・`pci_cfgenable`・`pci_cfgdisable`・`pci_i386_map_intline`。<https://raw.githubusercontent.com/freebsd/freebsd-src/release/14.3.0/sys/i386/pci/pci_cfgreg.c>
2. pci.ids 2026.11.27。<https://pci-ids.ucw.cz/>
3. UNDOCUMENTED 9801/9821 の `io_pci` (PC-98 の資料。手元だけ)。`sys/platform/pc98/pci_config.c` の `pci_config_probe` の根拠。PCI-SIG の仕様は会員向けで入手していない。
4. Intel 82801AA/82801AB I/O Controller Hub Datasheet、290655-003 (1999-06)、§8.1.16。<https://web.archive.org/web/2006/http://www.intel.com/design/chipsets/datashts/29065503.pdf>
5. VIA VT8235 V-Link Client South Bridge、Rev 1.22 (2002-10-24)、Register Overview と Dev16・Dev17・Dev18 の節。<https://bitsavers.org/components/viaTechnologies/VT8235_V-Link_Client_South_Bridge_200210.pdf>
6. Intel Universal Host Controller Interface Design Guide、Rev 1.1 (1996-03)、§2 と §5。<https://ftp.netbsd.org/pub/NetBSD/misc/blymn/uhci11d.pdf>
7. Intel EHCI Specification 1.0 (2002-03-12)、§2.1.7・§2.2・§4.2・§5.1。intel.com (写しは Wayback)。
8. QEMU の文書 "USB emulation" (master)。<https://www.qemu.org/docs/master/system/devices/usb.html>
9. FreeBSD `sys/dev/usb/controller/` の `uhci.c`・`uhcireg.h`・`uhci_pci.c`・`ehci_pci.c` (release/14.3.0)。
10. NetBSD `sys/dev/pci/ehci_pci.c` 1.80 (39e07532)。
11. FreeBSD `sys/dev/fxp/if_fxp.c` (release/14.3.0) の `fxp_ident_table`。
12. NetBSD `sys/dev/ic/ne2000reg.h`・`ne2000.c`、`sys/dev/isa/if_ne_isa.c` (39e07532)。
13. NetBSD `sys/dev/pci/if_ne_pci.c` (39e07532)。
14. FreeBSD `sys/dev/rl/if_rl.c`・`if_rlreg.h` (release/14.3.0)、NetBSD `sys/dev/ic/rtl81x9.c`。
15. VIA VT6102 PCI Fast Ethernet Controller、予備版 (1999-08)。<https://bitsavers.org/components/viaTechnologies/VT6102_PCI_Fast_Ethernet_with_ACPI_Function_199908.pdf>
16. OpenBSD `sys/dev/pci/if_vr.c` 1.162・`if_vrreg.h`・`pcidevs` (cc9be489)、FreeBSD `sys/dev/vr/` (release/14.3.0)。
17. QEMU 10.2.1 (Debian `qemu-system-ppc`) の `-device <型>,help` と、`g3beige` に挿してゲストを動かさずに見た `info pci` (2026-12-25)。i386 版では見ていない。
