# PC/AT の PCI の IRQ の割り当て
> 状態: **現行 (2026-12-25)** — PCI の INTA〜D がどの IRQ に出るかを知る・決める方法と、OS32 での割り振りの規則を持つ。未確認は [未] で示す。

## 要点
- PCI の装置の線は、板の配線 (装置の pin → PIRQ) と、南橋のレジスタ (PIRQ → IRQ) の 2 段で決まる。ドライバが見る設定空間 3Ch の番号は、普通は BIOS が書いた控えで、経路そのものは南橋のレジスタを読まないと分からない。
- BIOS の「PnP OS」の設定が有効だと、起動に要らない装置に番号が付かない事がある。3Ch が 0 か FFh の装置に OS が番号を付ける段は、PC-98・PowerMac に無く、PC/AT で足す。
- 板の配線は $PIR 表か PCI BIOS で取れる。PC-98 で要る「機種ごとの配線の手持ちの表」が、PC/AT では要らない。
- 既に有効な経路は動かさないのを基本にする (NetBSD・FreeBSD とも同じ)。する事は、経路が在る link の装置の 3Ch を経路の番号に合わせる事と、経路も空の link に線を選ぶ事の 2 つ。重なった線の振り直しはしない。
- 機種に依らず共通にできるのは、候補の線どうしの比較だけ。配線・使ってよい線・ELCR・書きと戻し・振り直しの可否は機種の側に置く。
- QEMU の pc で BIOS が全部の装置に番号を付けるかは [未]。読むだけの段で確かめてから、書く段を作るかを決める。

## 3 機種の違い
| 項目 | PC-98 | PowerMac | PC/AT |
|---|---|---|---|
| 線の番号の出所 | BIOS が書いた 3Ch | OF の `interrupt-map` (`sys/platform/powermac/pci_capture.inc` の `pci_irq`)。今は OHCI (クラス 0C0310h) の分だけを採る | BIOS が書いた 3Ch。無ければ OS が決める |
| 番号の引き方 | `struct pci_dev` の `irq_line` | `pm_irq_pci` (`sys/platform/powermac/irq_boot.c`)。無ければ FFh | `irq_line` |
| ルータ | NEC 1033:002c の 60h〜63h | 無い。MPIC へ固定の配線 | PIIX3 の 60h〜63h、VT8235 の 55h〜57h |
| 配線の表 | 無い。1033:002c の下の配線は実機の記録からの推定 | OF が持つ | $PIR、PCI BIOS、ACPI の _PRT |
| OS の立場 | 今は読むだけ。振り直しの小さい設計が在る (未実装) | 読むだけ | 読む。要る時に付ける |
| 使える線 | 少ない (設計が候補に挙げたのは 3・5・6) | 128 本 | 9・10・11 が主、空いていれば 5・7・3・4 など |
| edge/level | 板が決める | 線ごとに level | ELCR を OS が合わせる ([割り込み](03-interrupts.md)) |
| 線の共有 | `irq_register` の共有 | 同じ | 同じ |

PC-98 の振り直しの設計 (2026-12-24) は、実機 Ra266 の記録に在る 5 つの構成のどれでも書く物が無く、今は作らない。

## ハードウェアの事実

### 設定空間
| 番地 | 名前 | 中身 |
|---|---|---|
| 3Ch | Interrupt Line | PC/AT では 8259 の IRQ の番号。普通は読み書きでき、経路には効かない控え。VIA の内蔵の装置は違う (下の表) |
| 3Dh | Interrupt Pin | 読むだけ。0=使わない、1〜4=INTA〜D |

- NetBSD は、0 と FFh を「BIOS が決めていない」、16 以上を不正、2 を 9 の読み替えとする (`pci_intr_map`) [1]。
- PCI-PCI 橋の先の装置は、pin を `(pin - 1 + 装置の番号) mod 4` で橋の pin (0〜3) に回し [12]、$PIR に載る bus まで辿る。拡張カードの上の橋の先は $PIR に載らない [2]。

### $PIR 表 [2]
| 番地 | 中身 |
|---|---|
| 探す範囲 | F0000h〜FFFFFh、16 バイト境界、"$PIR" |
| +4 | 版 (0100h) |
| +6 | 大きさ (32 を超える 16 の倍数) |
| +8・+9 | ルータの bus・devfn |
| +10 | PCI 専用の IRQ のビットの集まり |
| +12 | 互換のルータの vendor・device |
| +16 | miniport のデータ |
| +31 | 検査値 (全体の和が 0) |
| +32〜 | 16 バイトの項目の並び |

- 項目: bus、装置の番号 (上位 5 ビット)、INTA〜D ごとに link (1 バイト) と使える IRQ のビットの集まり (2 バイト)、スロットの番号。
- link が 0 の pin は繋がっていない。link が同じ pin は同じ線に出る。0 以外の値の意味はチップの作者が決める。
- **資料の食い違い**: 互換のルータの欄は、表では +12〜15、本文では「10〜13 バイト目」。FreeBSD・NetBSD の構造体は +12 の側 [3][4]。
- **資料と実物の食い違い**: 仕様は "$PIR" だけだが、FreeBSD・NetBSD とも "_PIR" の印も探す [3][4]。

### PCI BIOS [5]
INT 1Ah、AH=B1h。
| AL | 働き | 入出力 |
|---|---|---|
| 01h | 有無 | EDX="PCI " |
| 0Eh | 配線の表を得る | BX=0。構造体 (+0 バッファの大きさ 2 バイト、+2 バッファへの遠いポインタ) を、16 ビットの口では ES:DI、BIOS32 からの 32 ビットの口では ES:EDI で指す [5 §4.2.2]。小さければ要る大きさが +0 に戻る。項目は $PIR と同じ形。BX に PCI 専用の IRQ |
| 0Fh | IRQ を決める | BH=bus、BL=devfn、CL=0Ah〜0Dh (INTA〜D)、CH=IRQ |

- 0Fh を呼ぶ側の責任: ほかの装置との衝突の検査、線を level にする事、同じ link の全装置の 3Ch の更新 [5 §4.2.3]。決めた値は次の起動に残らない。
- 保護モードからの口は BIOS32 [5 §3.3・3.4]。E0000h〜FFFF0h を 16 バイトごとに見て "_32_" を探し、長さ (+9、16 バイト単位) の和が 0 である事を確かめる。呼び出しは 2 段で、どちらも FAR CALL。
  - 1 段目 (サービスを探す): +4 の物理の入口へ、EAX="$PCI"・EBX=0。CS と DS は同じ土台で、入口の在るページと次のページを覆う。戻りの AL が 00h の時だけ、EBX=サービスの土台の物理番地、ECX=長さ、EDX=土台からの入口の相対位置。80h はサービスが無い、81h は知らない働きで、3 つの値は使わない。
  - 2 段目 (PCI BIOS): CS と DS を同じ土台で EBX から ECX の範囲を覆うように作り直し、相対位置 EDX を呼ぶ。
  - どちらもスタックは 1 KiB 以上、I/O を許す。ページングの後は、覆う範囲を写しておく。
- 実モードの間に 0Eh の表を採る事はできる。Multiboot の入口では実モードを通らないので、$PIR を直に読む方が道が 1 つで済む。

### ACPI の _PRT
root bridge の下の装置と pin から、割り込みの装置 (link device) か固定の番号を返す。link device は _PRS (候補)・_CRS (今)・_SRS (決める) を持つ [6 §6.2.8]。読むには AML の解釈器が要る。FreeBSD は ACPI が有効なら $PIR でなくこちらを使い、考え方は同じ重み付け [7]。
OS32 は AML の解釈器を持たないので**範囲外**とする。$PIR が無く _PRT だけの板 (新しい板に多い) は、BIOS が付けた 3Ch だけに頼る。

### PIIX3 の PIRQ (Fn0、8086:7000) [8]
| 番地 | bit | 意味 |
|---|---|---|
| 60h〜63h | 7 | 1=繋がない (リセットの値 80h) |
| (PIRQA〜D) | 3〜0 | IRQ。3・4・5・6・7・9・10・11・12・14・15 |

- 繋いだ IRQ は ELCR で level にする。繋いだ番号の ISA の線は届かなくなる。4 本を同じ IRQ に出せる。
- $PIR の link の値は 1〜4 と 60h〜63h の両方の流儀がある。NetBSD の `piix_getclink` は両方を読む [9]。

### VT8235 の PIRQ (Dev17 Fn0、1106:3177) [10]
| 番地 | bit | 意味 |
|---|---|---|
| 54h | 3〜0 | INTA〜D の極性。0=そのまま (level) |
| 55h | 7〜4 | INTA → IRQ |
| 56h | 7〜4 / 3〜0 | INTC → IRQ / INTB → IRQ |
| 57h | 7〜4 | INTD → IRQ |
| 5Bh | 1 | INTE〜H のピンを使う (既定 0) |

- 値は IRQ の番号、0 は繋がない。2・8・13 は予約。INTB と INTC の置き場が 56h の中で並びの順でない。
- INTE〜H のピンは在るが、その行き先を決めるレジスタはデータシートに見つからない [未]。
- **44h〜47h は VT8235 では予約** [10「Device 17 Function 0」の一覧]。NetBSD は VT8235 を VT8237 と同じに扱い、E〜H の link で 44h からの DWORD を書くが、これは VT8237 のレジスタで、VT8235 には使わない。しかも `via8231_set_intr` の E〜H の側はずらしの量が読みと違う (4 倍していない) [11]。VT8235 の口は INTA〜D だけを受け、E〜H の link は「知らない link」として触らない。
- NetBSD の link の読みは「値 − 1」[11]。

内蔵の機能の 3Ch は、機能ごとに意味が違う [10]。

| 機能 | 3Ch | 扱い |
|---|---|---|
| USB (Dev16)・AC97 と MC97 (Dev17 Fn5・6)・LAN (Dev18) | 下位 4 ビットが経路の選択。0 と 15 は「繋がない」、上位 4 ビットは 0 | 控えではないので、FFh を「空」の印に使えず、上の PIRQ の番号の写しでもない。手順の「3Ch を合わせる」から外し、別に扱う (手順 4) ([USB](12-pci-usb-lan.md)) |
| IDE (Dev17 Fn1) | 読むだけ。native の時の経路 (0Eh)。互換の時は IRQ14・15 | 書かない。書いて読み戻すと必ず失敗する |

### BSD の選び方
| | NetBSD `pci_intr_fixup` [4] | FreeBSD `pci_pir.c` [3] |
|---|---|---|
| ルータを探す | $PIR の番地 → 互換の ID。$PIR のルータの欄が空か表が無ければ bus 0 の走査。南橋ごとの部品が直に書く | 触らない。PCI BIOS の 0Fh に任せる |
| 表が無い時 | PCI BIOS の 0Eh | 使わない |
| 今の経路 | ルータのレジスタを読む | 装置の 3Ch から推す。レジスタは読まない |
| 既に経路の在る link | 変えない | 変えない。0Fh も level の設定も飛ばす |
| 空の link: 第 1 | 許可マスクが 1 本だけならそれ。その線を「PCI が使う線」に足す | 許可マスクが 1 本だけならそれ |
| 第 2 | 許可マスク ∩ PCI が使う線、の最小の番号 | 許可マスク ∩ $PIR の PCI 専用の線 |
| 第 3 | 許可マスク ∩ `PCIBIOS_IRQS_HINT`、の最小の番号。組み立ての時に指定した時だけ | 許可マスク ∩ BIOS が PCI に使った線 |
| 第 4 | 無し (繋がないまま) | 許可マスク ∩ 既定の DEF8h (3〜7・9〜12・14・15) |
| 同じ段の中の選び | 番号の小さい方 | 重みの最も小さい線。重みは、起動時にその線に居た link の $PIR の項目の数 |
| 許可マスク | 同じ link の項目のマスクの共通部分 | 同じ |
| 3Ch | 0・FFh の装置に link の線を書く。食い違えば 3Ch を残す (`PCI_INTR_FIXUP_FORCE` で逆) | 決めた値を使う |
| level | 新しく書いた線を level に。最後に、既に経路の在った線も含む PCI の線と BIOS が level にした線を level、残りを edge に揃える (`pciintr_irq_release`) | 新しく書いた線だけ |
| 触らない物 | 3Ch が 14・15 の装置 | 利用者の指定 (`hw.pci.link.*.irq`) が勝つ |

線を偏らせない考えは FreeBSD だけで、NetBSD は使う線の種類を増やさない方を取る。どちらも、重なった線を分けるための振り直しはしない。

## 割り振りの規則

### 共通にできる物: 候補の比較
I/O の無い関数 1 つ。入力は、許可された線の集まり (16 ビット)、優先の集まりの並び、線ごとの重み。出力は選んだ線か「無し」。
1. 許可が 1 本ならそれ。
2. 優先の並びを前から見て、許可との共通部分が空でない最初の集まりを取る。
3. その中で重みの合計の最も小さい線。同点は番号の小さい方。
4. どれも空なら「無し」。許可の外の線は決して返さない。

重みは、OS32 では link を使う機能の重みの合計にする (PC-98 の設計の値: 表示 4、USB の OHCI 3、LAN 2、ほか 0)。link を順に埋める時は合計の大きい link からにし、選ぶたびにその線の重みへ足す。

### 機種の側で決める物
| 物 | PC/AT | PC-98 (設計だけ) |
|---|---|---|
| 振り直しの可否 | しない。経路の在る link は動かさない | 重なった時だけ動かす設計だった |
| 配線 | $PIR | 実機の記録からの推定の表 |
| 許可の集まり | $PIR のマスク ∩ ルータが選べる線 ∩ 機種の許可 | 3・5・6 (設計の候補) |
| 優先の並び | $PIR の PCI 専用の線 → 既に PCI が使う線 → 残り | 空いた線だけ |
| edge/level | ELCR | 無し |
| 書きと戻し | ルータ・ELCR・3Ch・列挙の表 | ルータ・3Ch・列挙の表 |

### PC/AT の手順
1. $PIR を探して検査し、ルータの実物の ID を見る。表が無い、和が合わない、知らないルータ、のどれかなら何も書かず、3Ch をそのまま使う。
2. $PIR の link ごとに、全部の機能 (橋の先は pin を回して辿る) をまとめる。許可マスクは項目の共通部分、重みは合計。
3. link の今の経路をルータから読む。
   - **経路が在る**: 経路は動かさない。その link の普通の機能の 3Ch と列挙の表を、経路の番号に合わせる。3Ch が 0・FFh の時も、別の番号の時も同じで、別の番号だった時は前後の値を記録する。
   - **経路が空**: 下の 5 へ。
4. 3Ch が控えでない機能は、2 と 3 の対象に入れない。
   - 読むだけの物 (VT8235 の IDE) と、互換の IRQ14・15 を使う IDE: 書かない。
   - 経路を選ぶ物 (VT8235 の USB・AC97・MC97・LAN): 今の値が線の番号ならそのまま使い、その線を「既に PCI が使う線」に数える。0・15 (繋がない) なら、最初は書かずに記録し、その装置の bind を断る。書いて選ぶのは、効き方を実機で確かめてから [未]。
5. 許可の集まりを作る。機種の許可は、1・2・8・13 と、OS32 が使う ISA の装置の線 (COM1 の 4、FDC の 6、PS/2 マウスの 12、IDE の 14・15) と、既に登録者の居る線を除いた物。PIIX3 では、PIRQ を繋いだ番号の ISA の線が届かなくなる [8] ので、使う線を必ず除く。
6. 共通の関数で選ぶ。「無し」なら繋がないまま記録し、その装置の bind を断る。
7. 書く順は ルータ → ELCR (level) → link の普通の機能の全部の 3Ch → 列挙の表。経路が在った link では、3Ch と列挙の表だけ。
8. どこかで読み戻しが違えば、書いた物を逆の順に全部戻す。ルータ・ELCR だけでなく、書き終えた 3Ch と列挙の表も戻す。同じ link の一部だけが新しい番号になるのを避けるため。
9. 起動の記録に、link ごとに 1 行。維持・合わせた・選んだ・やめた理由を出す。維持だけの時も 1 行は出す。

3Ch の食い違いを記録だけで済ませられないのは、ドライバが 3Ch か列挙の表の番号に登録するため (`sys/dev/video/geforce/irq.c` の `gf_irq_attach` は 3Ch を直に読む)。残すと、割り込みの来ない線に登録する。NetBSD の既定は 3Ch を残す方で、ここは変える (`PCI_INTR_FIXUP_FORCE` を指定した時の形)。戻しで 3Ch が元の食い違いに戻った機能は、bind を断る。

時期は、PCI の列挙の後・ドライバの bind の前・その線の割り込みを開ける前に 1 回。

経路の在る link の ELCR が edge だった時に直すかは決めていない。NetBSD は level に揃え、FreeBSD は触らない。まず記録に出す。

## OS32 で要る実装
| 要る物 | 今ある口 | 使い回せる物 | 新しく書く物 |
|---|---|---|---|
| 設定空間の読み書き | `sys/platform/pc98/pci_config.c` (CF8h/CFCh の方式 1) | PC/AT も同じ方式。機種の置き場の外へ移して共に使う | 無し |
| 列挙と 3Ch・3Dh の記録 | `sys/dev/pci/pci.c` の `pci_init`・`pci_record`・`pci_get` | そのまま | 列挙の表の `irq_line` を替える口 (PC-98 の設計の `pci_irq_line_set`、約 16 行) |
| 呼ぶ所 | PC-98 の `sys/platform/pc98/boot.c` の `pc98_boot_pci_enum` | 列挙の直後という順 | pcat の起動の局面の同じ所 |
| 候補の比較 | 無し (設計だけ) | — | `sys/dev/pci/` に I/O の無い関数 1 つ |
| 3Ch の合わせと書き・戻し | 無し | 上の手順 | pcat の側に 1 つ。link のまとめ、許可の集まり、書く順、戻し |
| 配線の読み手 | PowerMac の `pci_irq` は OF 用で、採るのは OHCI だけ | — | $PIR を探して検査し、項目を読む |
| ルータの口 | 無し | — | 「link を読み替える・経路を読む・書く・選べる IRQ」の組を PIIX3 と VT8235 に。VT8235 は内蔵の機能の 3Ch の扱いも持つ |
| ELCR | 無し | — | 読む・level にする・戻す ([割り込み](03-interrupts.md) の部品) |
| 線の登録 | `sys/kern/irq/irq.c` の `irq_register` | 共有の線 | 無し |
| ドライバ | `sys/dev/pci/pci_bind.c`、`sys/dev/video/geforce/irq.c` など | `irq_line` を見るだけなので変えない | 無し |

手元の見積りは PC-98 用の小さい形 (2026-12-24、約 110 行) だけで、規則も違うので PC/AT には当てられない。`pci.c` の口の約 16 行だけがそのまま使える。

作る順の案:
1. 読むだけ。$PIR・ルータ・ELCR・3Ch を起動の記録に並べる。
2. 経路が在る link の普通の装置の 3Ch を合わせる (書くのは 3Ch と列挙の表だけ)。
3. 経路も空の link に線を選ぶ (ルータと ELCR も書く)。

1 だけで動くのは、使う装置の全部で、3Ch が入り、ルータの経路が同じ番号に繋がり、ELCR が level の時。3Ch が入っているだけでは残りの 2 つは分からないので、QEMU の pc でも実機でも 1 の記録で確かめる [未]。

範囲外: ACPI の _PRT (AML の解釈器が要る)、IOAPIC の線と MSI (8259 で足りる)、UEFI 専用機 ($PIR を持たない)、64 ビット・複数 CPU (最初の 2 つの的に要らない)。

## 確かめ方
- ホストの試験: 候補の比較は、1 本だけ・優先の順・重みの同点・許可が空、の 4 つ。手順は偽の設定空間で、経路が在り 3Ch が空・経路も空・3Ch の食い違いを経路に合わせる・重なっていても動かさない・読むだけと経路を選ぶ 3Ch には書かない・途中の読み戻しの失敗で全部戻る、の 6 つ。
- QEMU の pc: NIC・USB・音を足して 3Ch・60h〜63h・ELCR・$PIR を読み、配線の表と合うかを見る。番号の無い装置は、列挙の前に試験用に 3Ch を 0、60h〜63h を 80h に書いて作れる。
- 実機だけで分かる事: 「PnP OS」の設定で何が空くか、VIA の link の値の流儀、内蔵の USB・音・LAN の 3Ch と経路の関係、ELCR の向き、$PIR の正しさ。

## 未確認
- [未] QEMU の pc の BIOS が全部の PCI の装置に番号を付けるか、その値、$PIR の有無 (文書に無く、起動して読む)。
- [未] VT8235 の INTE〜H の行き先を決めるレジスタ。
- [未] VT8235 の内蔵の機能の 3Ch への書きが、データシートの表の通り実機で経路に効くか。INTA〜D の PIRQ とどう関わるか。
- [未] 的の実機の BIOS の「PnP OS」の設定の有無と効き方。
- [未] VT8235 の 54h と ELCR の両方が要るか。NetBSD は 54h だけ、FreeBSD は ELCR だけを書く。
- [未] QEMU の pc で、3Ch・ルータの経路・ELCR の 3 つが揃っているか。
- [未] 経路の在る link の ELCR が edge の時に、OS が直すべきか。

## 出典
1. NetBSD src 39e07532 `sys/arch/x86/pci/pci_intr_machdep.c` — https://raw.githubusercontent.com/NetBSD/src/39e07532/sys/arch/x86/pci/pci_intr_machdep.c
2. Microsoft「PCI IRQ Routing Table Specification」1.0 (1996-02-27) — https://web.archive.org/web/2005id_/http://www.microsoft.com/whdc/archive/pciirq.mspx
3. FreeBSD release/14.3.0 `sys/i386/pci/pci_pir.c`・`sys/i386/include/pc/bios.h` — https://raw.githubusercontent.com/freebsd/freebsd-src/release/14.3.0/sys/i386/pci/pci_pir.c
4. NetBSD src 39e07532 `sys/arch/i386/pci/pci_intr_fixup.c` (1.52)・`pcibios.c` — https://github.com/NetBSD/src/tree/39e07532/sys/arch/i386/pci
5. PCI BIOS Specification 2.1 (PCI SIG、1994-08-26) §3.3・3.4・4.2.2・4.2.3 — https://web.archive.org/web/2008id_/http://www.o3one.org/hwdocs/bios_doc/pci_bios_21.pdf
6. ACPI Specification 2.0 (2000-07-27) §6.2.8 — https://uefi.org/ (直は拒否、Wayback の写しで読んだ)
7. FreeBSD release/14.3.0 `sys/dev/acpica/acpi_pci_link.c` — https://raw.githubusercontent.com/freebsd/freebsd-src/release/14.3.0/sys/dev/acpica/acpi_pci_link.c
8. Intel 82371FB/82371SB (PIIX/PIIX3) データシート 290550-002 (1997-04)、PIRQRC[A:D] — https://web.archive.org/web/2012id_/http://download.intel.com/design/intarch/datashts/29055002.pdf
9. NetBSD src 39e07532 `sys/arch/i386/pci/piix.c`・`piixreg.h` — 4 と同じ木
10. VIA VT8235 データシート Rev 1.22 (2002-10)、Dev17 Fn0 54h〜57h・5Bh、Dev16 3Ch — bitsavers の公開の写し
11. NetBSD src 39e07532 `sys/arch/i386/pci/via8231.c` (1.5)・`via8231reg.h` — 4 と同じ木
12. FreeBSD release/14.3.0 `sys/dev/pci/pci_pci.c` の `pcib_route_interrupt` — https://raw.githubusercontent.com/freebsd/freebsd-src/release/14.3.0/sys/dev/pci/pci_pci.c
