# PC/AT の割り込み
> 状態: **現行 (2026-12-25)** — 8259 の配線と初期化、ISA の IRQ の割り当て、x86 の入口との合わせ方を持つ。未確認は [未] で示す。

## 要点
- 割り込み制御器は PC-98 と同じ 8259 が 2 つ。マスク・EOI・ISR/IRR の読みの手順は同じで、番地・連結の線 (IR7 → IR2)・ICW3・ICW4 が違う。
- PC-98 の ICW4 の値 (1Dh・09h) は使えない。PC/AT は両方 01h。
- 連結の線が違うので、IRQ7 が普通の装置の線になる。偽の割り込みの検査が、主と従の両方に要る。
- x86 の入口 `isr_stub.asm` は、IRQ 2・7・12・13 を PC-98 の意味で固定している。機種の表 `platform_irq_gates.h` で選び、4・7・12・13 にも共通のスタブを用意する。
- PCI の線は level で、edge/level は ELCR (4D0h・4D1h) で線ごとに決める。PC-98 には無い口。
- IOAPIC・LAPIC は使わない。BIOS が渡す 8259 の互換の状態のまま動かす。

## 3 機種の違い
| 項目 | PC-98 | PowerMac | PC/AT |
|---|---|---|---|
| 制御器 | 8259 × 2 | MPIC (`sys/platform/powermac/mpic.c`) | 8259 × 2 |
| 番地 | 00h/02h、08h/0Ah (`platform_pic.h`) | MMIO | 20h/21h、A0h/A1h [1] |
| 連結 | 従 → 主の IR7 (`ICU_SLAVEID`) | 無し | 従 → 主の IR2 [1] |
| ICW1 | 11h | — | 11h |
| ICW3 主/従 | 80h / 07h | — | 04h / 02h [1] |
| ICW4 主/従 | 1Dh / 09h | — | 01h / 01h [1] |
| ベクタ | 20h・28h | 例外の入口は 1 つ | 20h・28h を保てる |
| edge/level | 板で決まる | 線ごと (`pm_mpic_line_add`) | ELCR 4D0h・4D1h [1] |
| 線の数・動的な線 | 16・10 (`platform_irq_limits.h`) | 128・8 | 16・下の表 |
| タイマ・キーボード | IRQ0・IRQ1 | decrementer・USB | IRQ0・IRQ1 |
| 偽の割り込み | IRQ15 だけ、完了の時に見る (`irq_eoi_plan`) | MPIC の偽のベクタ | IRQ7 と IRQ15。配る前に見る [3] |

## ハードウェアの事実

### 8259 の初期化
順序は ICW1 → ICW2 → ICW3 → ICW4 → マスク。主 (20h・21h) と従 (A0h・A1h) にそれぞれ書く [1 §2.5.3][3]。

| 語 | 主 | 従 | 中身 |
|---|---|---|---|
| ICW1 (20h / A0h) | 11h | 11h | bit4=1 は ICW1 の印、bit0=1 は ICW4 を送る。edge/level の bit は PIIX3 では効かず、ELCR が代わる |
| ICW2 (21h / A1h) | 20h | 28h | ベクタの先頭。CPU の例外 (0〜1Fh) を避ける |
| ICW3 (21h / A1h) | 04h | 02h | 主は従の居る線の bit、従は自分の番号 |
| ICW4 (21h / A1h) | 01h | 01h | 8086 の方式。自動 EOI・SFNM・バッファは使わない。PIIX3 はバッファの bit を 0 と定める |
| OCW1 (21h / A1h) | FBh | FFh | 1=止める。従を使うなら主の IR2 を開ける |

- BIOS の置いたベクタは主 08h・従 70h で (FreeBSD の BTX が実モードへ戻る時に書く値 [11])、主は CPU の例外と重なる。割り込みを許す前に必ず置き直す。
- Multiboot の仕様は、入口の IF=0 と、ローダが 8259 を BIOS の普通の値に残す事を求める [12 §3.2]。ローダが守っているかは当てにせず、4 語とマスクを全部書き直す。
- 主の IR2 を止めると、従の 8 本が全部止まる [1]。
- 初期化の書きの間の待ちは、PC-98 では `io_wait` (ポート 5Fh)。PC/AT の 5Fh は別の装置の範囲なので、機種の `io_wait` を別に持つ。NetBSD・FreeBSD とも書きの間の待ちは入れていない (`i8259.c`・`atpic.c` の初期化) [2][4]。的の 2 つは南橋の中の 8259 なので、待ちは無しで始められる。

### EOI・IRR・ISR
- EOI は OCW2=20h (順位による EOI)。従の線は、従 (A0h) と主 (20h) の両方へ送る。
- OCW3=0Ah で IRR、0Bh で ISR を選び、同じ番地 (20h・A0h) を読む。
- PC-98 の主は SFNM だが、PC/AT は普通の入れ子。同じ従の中の高い順位の線は、主の IR2 の EOI までは届かない。OS32 はハンドラの中で割り込みを許さないので差は出ない。

### 偽の割り込み
要求が、CPU の応答の前に消えると、8259 は IR7 のベクタを返す。主なら IRQ7、従なら IRQ15 に見える [3]。
- 見分け: その 8259 の ISR の bit7 を読む。0 なら偽 [3「Default IR7」]。FreeBSD は IRQ7・15 の両方で同じ読み方をするが、登録者の居ない線の時だけで、登録済みの線では調べない [2 `atpic_handle_intr`]。
- IRQ7 の偽: EOI を送らない。
- IRQ15 の偽: 従へは送らず、主へだけ送る (主は連結の IR2 を受けたと覚えている)。

今の OS32 は、IRQ15 の EOI だけをこの通りに送り分ける (`sys/platform/pc98/irq_complete.c` の `platform_irq_complete` と `irq_eoi_plan`)。検査は完了の時なので、`irq_dispatch` は偽の時も登録者を先に呼び、引き受け手が無ければ嵐の数えにも入る。IRQ7 は PC-98 では連結の線で、固定のスタブ (`irq_stub_7`) が受ける。

PC/AT では配る前に見分ける。共通の口は既に形が合っていて、`irq_dispatch` は `deliver` が 0 なら登録者を呼ばずに戻る。pcat の `platform_irq_claim` で、7 と 15 の時だけ ISR の bit7 を読む。

| 線 | ISR の bit7 | `deliver` | `needs_finish` | 送る EOI |
|---|---|---|---|---|
| 7・15 | 1 | 1 | 1 | 普通の通り |
| 7 | 0 | 0 | 0 | 無し |
| 15 | 0 | 0 | 1 | 主だけ |

### ISA の IRQ の割り当て
| IRQ | PC/AT の普通の持ち主 | PC-98 の持ち主 (今の入口) | OS32 の扱い |
|---|---|---|---|
| 0 | PIT のチャネル 0 | 同じ | 固定 |
| 1 | キーボード (8042) | キーボード | 固定 |
| 2 | 従の連結 (装置には使えない) | VSYNC | 予約 |
| 3 | COM2 | 動的 | 動的 |
| 4 | COM1 | RS-232C | 動的か固定 (COM の設計で決める) |
| 5 | 空き・LPT2・ISA の音 | 動的 | 動的 |
| 6 | FDC | 動的 | FDC |
| 7 | LPT1 | 従の連結 | 動的 (偽の検査が要る) |
| 8 | RTC | 動的 | RTC を使う時だけ |
| 9 | PCI。ACPI の SCI がここに多い | 動的 | 動的 |
| 10・11 | PCI | 動的 (11 は FDC) | 動的 |
| 12 | PS/2 マウス | 音 (V86 の反射) | マウス |
| 13 | FPU の誤り | マウス | 予約 |
| 14・15 | IDE の 1 本目・2 本目 | 動的 | IDE |

根拠は PIIX3 の線の説明と、FreeBSD・NetBSD の既定の割り当て [1][2][4]。IRQ9 は昔の IRQ2 の線の回し先で、NetBSD は「2」と書かれた PCI の装置を 9 と読む [5]。

FPU の誤りは、CR0 の NE が立っていれば例外 16 で届き、IRQ13 は要らない。`sys/arch/x86/kernel/x87.c` は FPU が在れば既に NE を立てる。

### ELCR
| 番地 | bit | 意味 |
|---|---|---|
| 4D0h | 7〜3 | IRQ7〜3。0=edge、1=level。0〜2 は edge の固定 |
| 4D1h | 7・6・4〜1 | IRQ15・14・12〜9。IRQ8・13 は edge の固定 |

- 読み書きでき、リセットで 00h [1]。ISA の装置の線は edge、PCI に渡した線は level。
- FreeBSD は起動時に読み、固定の線 (0・1・2・8・13) が 0 である事を「ELCR が在る」印に使う (`elcr_probe`) [6]。
- **資料の食い違い**: VIA の VT8235 (Rev 1.22) と VT8235M (Rev 2.03) の、Dev17 Fn0 の 40h bit2 の説明は「0=level、1=edge」で、PIIX3 と FreeBSD の逆 [7][8]。同じ bit は「4D0h・4D1h を設定できるようにする」旗でもあり、既定は 0 (できない)。BIOS の後の 40h・4D0h・4D1h を実機で読み、PCI の装置の線の bit が 1 かどうかで決める [未]。

### NMI
ポート 70h の bit7 は 1=禁止、0=許可で、リセットの値は 1 (CMOS の番号と同じポート) [1 §2.5.5.2]。PIIX3 の 70h は書き込み専用なので、読んで保つ事はできない。OS が書いた bit7 の状態を覚え、CMOS の番号を書く所を 1 か所にして毎回その値を付ける ([時刻](05-time.md))。NMI の入口は今の例外 2 のまま。

### IOAPIC・LAPIC を使わない条件
- MP の仕様は、起動時の割り込みが PC/AT の互換 (PIC モードか Virtual Wire モード) である事を求める [9 §3.6.2・付録 B.3]。何もしなければ 8259 で動く。
- IMCR (ポート 22h/23h) は、MP の表の IMCRP の bit が立つ時だけ在る。在るか分からないうちに読み書きしない [9 付録 B.3]。OS32 は触らない。
- PCI の線が 8259 の側に繋がっている事 ([PCI の IRQ](04-pci-irq.md))。VT8235 の APIC では INTA〜D が IRQ16〜19 に固定で、これは APIC を有効にした時の道。8259 の道は PIRQ のレジスタで別に決まる [7]。
- ACPI を有効にしない (SCI_EN を立てない)。立てると SCI の線を受ける義務が生じる。
- 逆に、8259 の線が BIOS で繋がれず APIC の道しか無い板では、この前提が崩れる。的の 2 つには当たらない見込み [未]。

## OS32 で要る実装
| 要る物 | 今ある口 | 使い回せる物 | 新しく書く物 |
|---|---|---|---|
| 8259 の番地と値 | `sys/platform/pc98/platform_pic.h` | マクロの名前の組 | pcat の値の 1 組 |
| 8259 の操作 | `sys/platform/pc98/pic.c` の `pic_init`・`irq_enable`・`irq_disable`・`pic_eoi` | 初期化・マスク・EOI の手順 | 写さず、値を機種のヘッダに置いて 2 機種で共に使う置き場へ移す。`irq_enable` の IRQ12 の保留 (`fm_irq12_blocked`・`platform_fm_irq12_held`、FM 音源の判定用) は PC-98 の側に残す。混ぜたままだと PS/2 マウスの線が開かない事がある |
| 線の表 | `sys/include/platform_irq.h` の `platform_irq_topology`・`platform_irq_reserved` | 口 | pcat の動的な線 (3・4・5・7・9・10・11 と、使う装置次第の 12・14・15)、予約 (0・1・2・8・13) |
| 偽の検査 | `platform_irq_claim`・`platform_irq_complete`、`platform_irq_slave_last_in_service`、`irq_eoi_plan` | `deliver=0` の道 (`irq_dispatch`)、従の ISR の読み、主だけの EOI | pcat の `platform_irq_claim` の 7・15 の分岐と、主の ISR の bit7 を読む口 |
| 入口の表 | `sys/platform/pc98/platform_irq_gates.h` の `PLATFORM_IRQ_GATES`、`sys/arch/x86/kernel/idt.c` | 表の形、IDT の作り | pcat の表 (0・1 以外は共通のスタブ) |
| 共通のスタブ | `sys/arch/x86/kernel/isr_stub.asm` の `IRQ_COMMON` | マクロ | 4・7・12・13 の分 |
| 固定のスタブの分離 | 同じファイルの `irq_stub_0`・`irq_stub_1` | タイマとキーの流れ | V86 の反射と、EOI の番地 `PIC1_CMD` を機種の値に。VSYNC・音・マウスの固定のスタブは PC-98 だけに組む |
| 初期化の局面 | `sys/platform/pc98/boot_irq.c` の `platform_boot_irq_controller`、時計の口 `platform_clock_init` | 順序 | pcat の本体 |
| ELCR | 無し | — | 読む・線を level/edge にする、の小さい部品 |
| 登録と配り | `sys/kern/irq/irq.c` の `irq_register`・`irq_dispatch`・`irq_finish` | 全部 (共有の線、嵐の止め) | 無し |

`isr_stub.asm` は PC-98 と pcat の両方が使う共通の CPU の層に在る。機種の意味 (IRQ2=VSYNC など) をそこから機種の側へ移す事は、pcat の有無に依らず層の分離として正しい向き。

手元の見積り (2026-11-23): 「RAM、IRQ、時刻、COM の双方向」の段の全部で新 220〜380 行・直し 180〜320 行。

範囲外: IOAPIC・LAPIC・MSI (単一 CPU で 8259 が使える)、複数 CPU の割り込み (シングルタスク)、UEFI 専用機 (8259 の互換の経路を当てにできない)。

## 確かめ方
- QEMU の pc: 2 つの 8259・PIT・8042・16550・IDE が在り [10]、IRQ0 の進み、IRQ1 の打鍵、IRQ4 の COM、IRQ14 の IDE、PCI の NIC の線を順に見る。監視の画面で 8259 の IMR・ISR・ELCR を読める。
- 偽の割り込みは、偽の ISR を返すホストの試験で、上の表の 4 通り (登録者を呼ぶか、送る EOI) を確かめる。
- 実機だけで分かる事: VT8235 の ELCR の向き、BIOS が残す PIC の状態、USB の旧来の互換 (SMI) が 8042 の線に出す割り込み、偽の IRQ7 の頻度。

## 未確認
- [未] VT8235 の 4D0h・4D1h の向き (0/1 のどちらが level か) と、40h bit2 の BIOS の後の値。
- [未] 的の実機で、PCI の全部の線が 8259 の側に出ているか。
- [未] QEMU の pc で、ACPI の SCI が IRQ9 に出るか。触らなければ来ない見込み。

## 出典
1. Intel 82371FB/82371SB (PIIX/PIIX3) データシート 290550-002 (1997-04) §2.5.3 (8259・ELCR)・§2.5.5.2 (NMI) — https://web.archive.org/web/2012id_/http://download.intel.com/design/intarch/datashts/29055002.pdf
2. FreeBSD release/14.3.0 `sys/x86/isa/atpic.c`・`icu.h` — https://github.com/freebsd/freebsd-src/tree/release/14.3.0/sys/x86/isa
3. Intel 8259A データシート — https://pdos.csail.mit.edu/6.828/ の講義の資料の写し
4. NetBSD src 39e07532 `sys/arch/x86/x86/i8259.c` — https://raw.githubusercontent.com/NetBSD/src/39e07532/sys/arch/x86/x86/i8259.c
5. NetBSD src 39e07532 `sys/arch/x86/pci/pci_intr_machdep.c` — https://raw.githubusercontent.com/NetBSD/src/39e07532/sys/arch/x86/pci/pci_intr_machdep.c
6. FreeBSD release/14.3.0 `sys/x86/isa/elcr.c` — https://raw.githubusercontent.com/freebsd/freebsd-src/release/14.3.0/sys/x86/isa/elcr.c
7. VIA VT8235 データシート Rev 1.22 (2002-10) Dev17 Fn0 40h・Table 10 — bitsavers の公開の写し
8. VIA VT8235M データシート Rev 2.03 (2005-03) Dev17 Fn0 40h — bitsavers の公開の写し
9. Intel MultiProcessor Specification 1.4 §3.6.2・付録 B.3 — https://pdos.csail.mit.edu/6.828/ の講義の資料の写し
10. QEMU の文書「i440fx PC」— https://www.qemu.org/docs/master/system/i386/pc.html
11. FreeBSD release/14.3.0 `stand/i386/btx/btx/btx.S` — https://raw.githubusercontent.com/freebsd/freebsd-src/release/14.3.0/stand/i386/btx/btx/btx.S
12. Multiboot Specification 0.6.96 §3.2 — https://www.gnu.org/software/grub/manual/multiboot/multiboot.html
