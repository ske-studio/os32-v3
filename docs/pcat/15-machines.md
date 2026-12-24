# PC/AT の的の機体

> 状態: **現行 (2026-12-25)** — 最初に動かす QEMU の pc、実機の候補、実機を選ぶ条件、機体ごとに採る記録を持つ。未確認は [未] で示す。

## 要点

- 最初の的は QEMU の `pc` (i440FX + PIIX3、SeaBIOS)。起動・割り込み・IDE・USB・LAN・音のどれも、標準の装置で確かめられる。
- 次の的は BIOS で起動する実機 1 台。候補は VIA KM400 + VT8235 (Socket A)。南橋のデータシートは在り、北橋は無い。
- PC-98 の NP21/W と違い、QEMU は画面・打鍵・シリアル・ディスクをコマンドの引数だけで組める。CI の受入は今の PowerMac の QEMU の道と同じ形にできる。
- QEMU で通っても、BIOS の版ごとの差 (E820、USB の SMM、PIRQ) と装置のタイミングは分からない。機体を替えるたびに「採る物」を先に取る。
- 開発機には今 `qemu-system-i386` も `qemu-system-x86_64` も入っていない (`qemu-system-ppc` 10.2.1 だけ)。段 1 の前に入れる。

## 3 機種の違い

|項目|PC-98|PowerMac|PC/AT|
|---|---|---|---|
|エミュレータ|NP21/W ai-debug (Windows)|QEMU `qemu-system-ppc`|QEMU `qemu-system-i386` の `pc`|
|実機|PC-9821 Ra266|PowerMac G4|候補 KM400 + VT8235|
|起動の道|IPL → 自前のローダ|Open Firmware → 自前のローダ|QEMU は `-kernel` (Multiboot 1)、実機は BIOS → ローダ|
|画面の無い時の出力|RS-232C|ESCC|COM1 (3F8h)|
|機械からの打鍵|NP21/W の制御の口|QEMU のモニタ|QEMU のモニタ (QMP) か COM1|
|更新|LAN の hsync|LAN の hsync|同じ。最初は像の作り直し|

## ハードウェアの事実

### QEMU の pc

装置の種類の出典は QEMU の文書 [1][2][3]。カードの番号は `qemu-system-ppc` 10.2.1 の `info pci` で見た値 [9]、板の内蔵の番号は pci.ids [4] から引いた値で、`pc` の上ではどちらも未確認 [未]。文書の版は master (11.2.50)。開発機に入れる版の `-machine help` と `-device help` で確かめ直す。

|役|装置|PCI の番号|OS32 の側|
|---|---|---|---|
|北橋|i440FX|8086:1237|触らない|
|南橋|PIIX3 (`x-south-bridge` で PIIX4 も)|8086:7000|8259・8254・8237・ELCR|
|IDE|PIIX3 の 2 本|8086:7010|互換の番地 (1F0h・170h)、PIO|
|USB|PIIX3 の UHCI (`-usb`)|8086:7020。`pci-ohci` は 106B:003F、`usb-ehci` は 8086:24CD|UHCI が無い間は `pci-ohci` を足す|
|ACPI の PM|PIIX4 の PM|8086:7113|再起動・電源断の候補|
|画面|`-vga std` (Bochs VBE)、`-vga cirrus` (CLGD5446)|1234:1111、1013:00B8|線形 FB|
|キーボード・マウス|PS/2|—|8042|
|シリアル|16550 互換|—|COM1 = 3F8h・IRQ4|
|FD|FD の制御器|—|最初は作らない|
|LAN|既定は e1000 [未]。`i82557b`・`ne2k_isa`・`ne2k_pci`・`rtl8139`・`pcnet` も|`i82557b` 8086:1229、`i82550`・`i82551`・`i82559er` 8086:1209、`ne2k_pci` 10EC:8029、`rtl8139` 10EC:8139|`i82557b` を使う|
|音|`AC97`・`ES1370`・`sb16`・`intel-hda`・`adlib`・`gus`・`cs4231a`|`AC97` 8086:2415、`ES1370` 1274:5000|[14-sound](14-sound.md)|

`pc` での番号と位置は、段 4 の PCI の列挙で採って表を直す。

起動の引数の例 (段ごと。ファイル名は仮):

```sh
# 段 1〜2: Multiboot 1 の像を直に起動し、COM1 を端末へ
qemu-system-i386 -machine pc -cpu pentium3 -m 64 \
  -kernel os32.elf -serial stdio -display none -no-reboot

# 段 3: IDE の像
qemu-system-i386 -machine pc -m 64 -kernel os32.elf -serial stdio \
  -drive file=hd.img,format=raw,if=ide,index=0,media=disk

# 段 4: 82557 の LAN
#   -nic user,model=i82557b
# 段 5: USB の入力。OHCI を足して、その先につなぐ
#   -device pci-ohci,id=ohci -device usb-kbd,bus=ohci.0 -device usb-mouse,bus=ohci.0
#   UHCI は -usb -device usb-kbd,bus=usb-bus.0
# 音: ファイルに落とす
#   -audiodev wav,id=a0,path=out.wav -device AC97,audiodev=a0
#   -audiodev wav,id=a0,path=out.wav -device sb16,audiodev=a0
# BIOS から起動する像
#   -drive file=hd.img,format=raw,if=ide -boot c
```

- 実行していない例で、引数の形は文書から組んだ。段 1 で実際に通した行に置き換える [未]。
- `-kernel` は Linux の像か Multiboot の像を受ける [2]。`-kernel` の時の線形 FB の渡され方は [01-boot](01-boot.md) が持つ。
- 82557 の型の名前と `pci-ohci` は、`qemu-system-ppc` 10.2.1 の `-device help` で在る事を見た。i386 版の一覧は見ていない [未]。
- 時計の遅れの試験は `-accel tcg`、速さが要る時だけ `-accel kvm`。受入の期待は遅い側で決める。

### 実機の候補: VIA KM400 + VT8235

|番地|番号 [4]|装置|資料|OS32 で使う道|
|---|---|---|---|---|
|0:0.0|1106:3205|KM400 の北橋 (VT8378)|**無し** (NDA の扱いと見られる)|触らない。BIOS の初期化を信じる|
|1:0.0 [未]|1106:7205|S3 UniChrome|KM400 の物は無し。後継の公開資料と openChrome 0.6.0 (MIT)|VBE の線形 FB|
|0:16.0〜2|1106:3038|UHCI ×3|データシート [5]、UHCI の手引き|新しい `uhci` の部品|
|0:16.3|1106:3104|EHCI|データシート [5]、EHCI 1.0|companion へ渡すだけ|
|0:17.0|1106:3177|ISA の橋・電源|データシート [5]|8259・8254・8237・RTC|
|0:17.1|1106:0571|IDE|データシート [5]|互換の番地、PIO。UDMA は後|
|0:17.5|1106:3059 (rev 50h)|AC'97|データシート [5]|[14-sound](14-sound.md)|
|0:17.6|1106:3068|モデム|—|作らない|
|0:18.0|1106:3065|VT6102 の LAN|データシート [5]、VT6102 の予備版|[12-pci-usb-lan](12-pci-usb-lan.md)|

- CPU は Athlon の世代 (Socket A)。32 bit、x87・MMX・PSE・PGE・MTRR が在る前提で、起動時に CPUID で確かめる。
- 内蔵の機能は Dev17 Fn0 の 50h・51h で切れる [5]。無い装置が在っても異常ではない。IDE は 50h の bit3 の既定が切で、BIOS が入れる。
- PS/2 と 8042 は南橋に入っていて、51h の bit0 (キーボード)・bit2 (マウス) で有効になる [5]。
- **データシートの中の食い違い** [5]: 装置の一覧 (Table 5) は EHCI を 3038h、ISA の橋を 3074h、LAN を 3043h と書き、個別の欄は 3104h・3177h・3065h と書く。pci.ids とも合う個別の欄を採る。
- VT8235M (Version CD、Rev 2.03、2005-03) のデータシートは、改訂の履歴が VT8235 の 1.21・1.22 からそのまま続き、1.42 で一覧の USB 2.0 と LAN の番号を、1.5 で Dev17 Fn0 の 50h の bit1 の名前を直している [6]。食い違う時の照合に使う。的の板に載る石の版 (CD・CE) と全部同じかは [未]。
- AC'97 の rev 50h は、データシートの一覧 [5] と FreeBSD の `via8233.c` の版の表 [10] から。番号 3059h だけでは 8233・8237 と見分けられない。
- 板の銘柄と BIOS は決まっていない。PS/2・COM のコネクタ、コーデック、PHY は板ごとに違う [未]。

### 実機を選ぶ時の条件

|項目|要る条件|あると楽|避ける|
|---|---|---|---|
|起動|BIOS の INT 13h で起動。E820 が在る|起動の順を選べる、USB から起動できる|UEFI だけの機体 (**範囲外**: INT 10h・13h・15h が無く起動の道が別)|
|CPU|i686、x87、RDTSC|MTRR か PAT|無し。64 bit の動作と 2 つ目以降の CPU は使わない (**範囲外**: OS32 は 32 bit・単一の CPU の作り)|
|メモリ|64 MB 以上|256 MB 以上|—|
|IDE|互換の番地 (1F0h・170h) の PATA|CF や SSD の変換が付く|AHCI だけの SATA|
|PCI|mechanism #1、空きの PCI スロット 1 本|2 本以上|PCI Express だけの板|
|USB|OHCI か UHCI のどちらか|OHCI (今の部品で動く)|xHCI だけの機体|
|入力|PS/2 のキーボードの口|PS/2 のマウスの口|USB だけで SMM の見せかけに頼る板|
|画面|VBE 2.0 以上で線形 FB、VGA の出口|8 bpp と 16・32 bpp の両方|VBE の無いカード|
|LAN|82557 の系統のカードが挿せる|内蔵が RTL8139 か NE2000 の互換|内蔵がギガビットだけでスロットも無い|
|シリアル|COM1 のコネクタかピンヘッダ|2 本|どちらも無い板|
|音|AC'97 の内蔵か PCI の音源|Intel の ICH|HD Audio だけの板 (音を諦めるなら可)|
|資料|南橋のデータシートが公開|北橋も公開|どちらも無い|

COM1 は最初の段の唯一の出口なので、ほかの条件より先に見る。

KM400 + VT8235 をこの表に当てると、UHCI が要る点と北橋の資料が無い点が弱い。440BX + PIIX4 や ICH の世代は、制御器が QEMU と同じ系統でやはり UHCI になる。OHCI を内蔵の板 (SiS・ALi・AMD など) か、PCI の USB カード (OHCI) を足す道なら UHCI を後に回せる。どの板にするかはユーザーが選ぶ。

### 機体ごとに採る物

OS32 を起動する前に、BSD か Linux の起動媒体で採る。OS32 の側では、段 2 以降に `dmesg` と `pci` の表示で同じ値が出る事を見る。

|採る物|使い道|
|---|---|
|BIOS の銘柄・版・日付、設定画面の写真 (USB legacy、IDE の動作、起動の順、PnP OS)|差が出た時の突き合わせ|
|E820 の表の全部、INT 15h E801h・88h の値|物理メモリと予約の範囲|
|PCI の設定空間の全機能の先頭 256 バイト|番号、BAR、3Ch、橋の窓|
|PIRQ の経路の表と南橋の配線のレジスタ|共有の割り込み|
|ELCR (4D0h・4D1h) と 8259 のマスク|レベルとエッジ|
|VBE の情報と全モードの一覧 (番地、1 行のバイト数、深さ、色の並び)、EDID|線形 FB|
|IDE の IDENTIFY 512 バイト (本ごと)、INT 13h の 08h・48h の値|容量、LBA、CHS の換算|
|COM の番地と IRQ、BDA の 400h〜|シリアル|
|USB の制御器の BIOS の引き取りの前の状態 (LEGSUP、HcControl、EECP)|引き取りの手順|
|AC'97 の 7Ch・7Eh・28h|コーデックの種類、VRA|
|LAN の MAC アドレスの置き場と PHY の番号|駆動の初期化|
|CPUID の全部、MTRR の値|キャッシュの種類|

公開のリポジトリには、番号・番地・長さだけを要約して書く。MAC アドレスとディスクの製造番号は書かない。

## OS32 で要る実装

|要る物|今ある口|使い回せる物|新しく書く物|
|---|---|---|---|
|QEMU の起動の台本|`tests/` の PowerMac の QEMU の受入|像の作り方、シリアルの照合|i386 の引数、QMP の打鍵|
|受入の項目|両機種で共通の項目|シェルのコマンドの手順はそのまま|PC/AT で飛ばす項目の印|
|機体の名前と既定値|`machcfg_contract.h` の `platform_machcfg_seed`|`sys/kern/machcfg.c`|PC/AT の既定の行|
|版と装置の表示|`ver_backend_contract.h`|`sys/kern/ver_format.c`|CPU・メモリ・画面の行|

## 確かめ方

- QEMU: 上の段ごとの引数で、COM1 の文字と終了値を見る。`-d int` や QEMU のモニタの表示は、割り込みと例外の調べに使う。
- 実機: 「採る物」を先に取り、QEMU で通った同じ像を起動する。最初の合図は COM1 の 1 行。
- QEMU で分からない物: VIA の装置の全部、BIOS の版の差、実際のディスクの待ち時間、割り込みの共有、キャッシュの種類の効き。

## 未確認

1. i386 版の QEMU の `-device help` の一覧と、既定の LAN・画面の番号。
2. 引数の例を実際に通していない事。
3. KM400 の画面のバス番号 (AGP の橋の先)。
4. 候補の板の銘柄、BIOS、コネクタ、コーデック。
5. KM400 の BIOS の VBE の版とモードの一覧。
6. i440FX のデータシート (Intel 290549) を入手できていない事。

## 出典

1. QEMU "i440fx PC" (master)。<https://www.qemu.org/docs/master/system/i386/pc.html>
2. QEMU "Invocation" (master)。`-kernel`・`-device`・`-nic`・`-audiodev`・`-serial`・`-drive`。<https://www.qemu.org/docs/master/system/invocation.html>
3. QEMU "USB emulation" (master)。<https://www.qemu.org/docs/master/system/devices/usb.html>
4. pci.ids 2026.11.27。<https://pci-ids.ucw.cz/>
5. VIA VT8235 V-Link Client South Bridge、Rev 1.22 (2002-10-24)。<https://bitsavers.org/components/viaTechnologies/VT8235_V-Link_Client_South_Bridge_200210.pdf>
6. VIA VT8235M South Bridge、Rev 2.03 (2005-03)。<https://bitsavers.org/components/viaTechnologies/VT8235M_South_Bridge_200503.pdf>
7. openChrome DDX 0.6.0 (2017-03-07、MIT)。x.org の releases。
8. FreeBSD `sys/dev/agp/agp_via.c` (release/14.3.0)。1106:3205 を KM400 の北橋と見分ける。
9. QEMU 10.2.1 (Debian `qemu-system-ppc`、`g3beige`) にカードを挿し、ゲストを動かさずに見た `info pci` (2026-12-25)。
10. FreeBSD `sys/dev/sound/pci/via8233.c` (release/14.3.0) の `VIA8233_REV_ID_*`。
