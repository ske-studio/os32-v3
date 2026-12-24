# PC/AT のメモリの地図
> 状態: **現行 (2026-12-25)** — 物理メモリの調べ方・穴・予約と、OS32 の固定の番地との衝突の点検を持つ。未確認は [未] で示す。

## 要点
- PC-98 は作業域の値と書き込みの検査、PowerMac は OF の `/memory` で RAM を知る。PC/AT は BIOS の E820 の地図 (Multiboot なら MBI の写し) が正になる。
- 地図は飛び飛びの範囲の並びで、予約が RAM に重なる事もある。今の `memory_boot.c` は「低位 1 本 + 高位 1 本」を仮定するので、間の橋渡しが要る。
- 1〜8 MiB の固定の番地は、普通の BIOS の地図なら RAM の中に収まる。予約を全部引いた後の RAM に、固定の帯と台帳の置き場の全体が収まる事を起動時に確かめ、だめなら理由を出して止める。
- 今の `memory_boot.c` は、低位の終わりを 1 つの量で受け取り、高位が見つかるとその量を高位の終わりで上書きする。低位の終わりと途中の穴を別に渡す直しが要る。
- そのまま使えないのは、640 KiB の最上部 (EBDA) に置く起動用のスタックと、0xFE000000 からの装置の帯 (IOAPIC・LAPIC・PCI の窓と重なる)。
- 15〜16 MiB は PC-98 では恒久に外す。PC/AT では E820 が RAM と言えば使える。
- Multiboot の MBI とモジュールは、固定の帯の中に置かれ得る。固定の帯に書く前に写す。

## 3 機種の違い
| 項目 | PC-98 | PowerMac | PC/AT |
|---|---|---|---|
| 高位の RAM の検出 | `sys/platform/pc98/memory.c` の `platform_memory_probe_high` (BIOS の作業域 0594h + 書き込みの検査) | 同じ名前の関数が 0 を返す。管理する範囲は 16 MiB まで | E820。書き込みの検査はしない |
| 低位の量 | ローダの 512 KiB 刻みの探り | `pm_kboot_reserve` が OF の表で確かめる | E820 の 1 MiB からの範囲 |
| 15〜16 MiB | システム空間として恒久に除外 (`MEM_SYSTEM_SPACE_BASE`) | 除外 (`PM_MEMORY_LEGACY_END`〜`PM_MEMORY_ADMITTED_END`) | 機種と設定次第。穴の時だけ除外 |
| 画面の窓 | A0000〜BFFFF と E0000〜 (テキスト・グラフィック) | 無い | A0000〜BFFFF (VGA) |
| ROM | `MEM_BIOS_ROM_START`〜 | 1 MiB 未満は互換の予約だけ | C0000〜 (拡張 ROM)、E0000〜FFFFF (BIOS) |
| 低位の最上部 | 640 KiB まで使える | 該当しない | EBDA が在る (例: 9FC00〜9FFFF) |
| 上の装置の帯 | 0xFE000000〜0xFEFFFFFF、0xFF000000〜 | MPIC・PCI の窓は OF の表 | PCI の窓、FEC00000 (IOAPIC)、FEE00000 (LAPIC)、最上部の BIOS ROM |
| 機種の値の口 | `platform_memory_geometry`・`platform_memory_attributes` (`platform_memory_desc.h`) | 同じ | 同じ口に pcat の値を書く |

## ハードウェアの事実

### INT 15h AX=E820h [1 §15]
| | 値 |
|---|---|
| 入力 | 毎回 EAX=E820h、EDX=534D4150h ("SMAP")、ES:DI=バッファ、ECX=20 以上。EBX は初回 0、次からは前回返った値をそのまま |
| 出力 | CF=0、EAX="SMAP"、ECX=書いた長さ、EBX=次の値。EBX=0 ならこの要素が最後 |
| 検査 | CF=1 なら終わりで、ほかの出力は全部捨てる (初回なら E820 が無い)。CF=0 でも、EAX が "SMAP" でないか ECX が 20 未満なら地図として使わない |
| 要素 | base (64 ビット)、長さ (64 ビット)、種類 (32 ビット) |
| 種類 | 1=RAM、2=予約、3=ACPI の表 (読んだ後は RAM に使える)、4=ACPI の NVS。ほかは予約とみなす |

- E820 は E801・88h より優先して使う [1]。
- 地図に**載らない**物: A0000〜BFFFF、PCI の装置の窓、ISA の拡張 ROM [1]。OS の側で外す。地図に無い番地 (空白) は RAM とみなさない。
- 予約として**載る**物: 使われていないチップの穴、APIC など板の装置の窓、システムの BIOS (1 MiB 未満・16 MiB の所・4 GiB の直前) [1 §15.2]。
- 地図に RAM として**載る**物: 割り込みベクタ (0〜3FFh) と BIOS のデータ域 (400h〜) [1]。BIOS を呼び終えるまでは壊せない。
- 規格の要素は 20 バイト (ACPI 1.0b §14.1 と 2.0 §15.1 で入出力も同じ)。20 を頼んでも 24 バイトを書く BIOS があるので、NetBSD は ECX=20 のまま、バッファだけ 24 バイトを取る [2]。
- 並びは番地の順とは限らず、重なりも有り得る。FreeBSD は番地の順に入れ、重なる 2 つ目は捨て、隣り合う物は繋ぐ (`add_physmap_entry`) [3]。OS32 の `physmem_exclude` は並びに依らず予約を優先するので、足す順と引く順は問わない。ただし引き終わる前に置き場を決めてはいけない (下の「固定の番地」)。
- RAM の端がページの途中なら、始まりは切り上げ、終わりは切り捨てる。予約は逆。

### 古い口
| 口 | 返す物 | 注意 |
|---|---|---|
| INT 15h AX=E801h | CX=1〜16 MiB の KiB (最大 3C00h)、DX=16 MiB から上の 64 KiB 単位 | CX・DX が 0 なら AX・BX を使う [2]。CX が 3C00h 未満なら穴があり、上と続いていない [4] |
| INT 15h AH=88h | AX=1 MiB から上の KiB | 16 ビットなので 64 MiB で頭打ち |
| INT 12h | AX=低位の KiB | EBDA を除いた量。壊れた BIOS がある (FreeBSD の注記) [3] |
| CMOS 17h・18h | 1 MiB から上の KiB | FreeBSD は 88h の代わりに使う [3] |

FreeBSD のカーネルの順は INT 12h → E820 → E801 → CMOS [3]。NetBSD・FreeBSD とも、古い口で得た **1 MiB より上の量**が 15 MiB を超え 16 MiB 未満なら、15 MiB に切る。物理の番地では、終わりが 16〜17 MiB の間の時に 16 MiB で切る事になる。RAM 16 MiB の板が、低位の裏の 384 KiB を 16 MiB の上へ写し直す分を捨てるため [3][5]。

QEMU の pc と的の実機 (2003 年頃) は E820 を持つはずなので、最初は E820 だけを実装し、無ければ理由を出して止めるのが小さい形。Multiboot では MBI の旗 bit6 の地図がこれに当たり、bit0 の低位・高位の KB だけでは穴が分からない。

### 1 MiB 未満
| 範囲 | 中身 |
|---|---|
| 00000〜003FF | 実モードの割り込みベクタ |
| 00400〜004FF | BIOS のデータ域。040E に EBDA のセグメント [6] |
| 00500〜 | 空き。7C00〜7DFF に起動セクタ |
| 〜9FFFF | 最上部に EBDA (普通 1 KiB〜)。始まりは E820 か INT 12h か 040E で知る |
| A0000〜BFFFF | VGA。テキストは B8000 |
| C0000〜DFFFF | ビデオの BIOS と拡張 ROM |
| E0000〜FFFFF | BIOS。$PIR・ACPI・BIOS32 の印を探す範囲 ([PCI の IRQ](04-pci-irq.md)) |

### 穴と上の窓
- i440FX は設定レジスタ 68h の bit7:6 で固定の穴を 1 つ開けられる。01=512〜640 KiB、10=15〜16 MiB、00=無し [7]。
- PIIX3 は 69h (TOM) で、ISA のマスタが主記憶へ届く上端を持つ [8]。
- PCI の窓は「RAM の上端〜4 GiB」の中に BIOS が置く。FEC00000 に IOAPIC、FEE00000 に LAPIC、最上部に BIOS ROM。APIC と BIOS は E820 に予約として載るきまりで、PCI の窓は載らない [1 §15.2]。
- 内蔵の画面 (KM400 の UniChrome) が主記憶の一部を使う時、その分は E820 の RAM から減っているはず [未]。
- RAM が 4 GiB 近くまで在る機種では、窓の裏の RAM が 4 GiB の上へ回る事がある。OS32 は `MEM_PHYS_RAM_CEILING` (2 GiB) で切るので使わない。

## 固定の番地との衝突の点検
値の正典は `sys/include/memmap.h` と [02_memory](../02_memory.md)。

| OS32 の帯 | 番地 | PC/AT での判定 |
|---|---|---|
| カーネルの像〜SHM | 0x100000〜0x3DFFFF | E820 の RAM なら可。Multiboot はここへ直に置く |
| 固定の PD/PT | 0x3E1000〜0x3FAFFF | 可。ただし ELF の範囲の外なので、MBI・モジュールが居得る |
| カーネルのスタック | 0x3FC000〜0x3FFFFF | 同上 |
| シェルの帯 | 0x400000〜0x4FFFFF | 同上 |
| 集積域・同梱域 | 0x500000〜0x6FFFFF | 自前のローダなら使う。Multiboot では使わない |
| DMA の池 | 0x7E0000〜0x7FFFFF | 可。16 MiB 未満で、ISA の DMA でも届く |
| 台帳の表 | 低位の RAM の終わりのすぐ下。下限は `MEM_PHYS_WORKSPACE_FLOOR` 0xC00000 | 終わりは、予約を引いた後の低位の終わり。12 MiB 以下で切れる時は像の中の固定の置き場に替わり、高位の RAM は使えない (`memory_boot_high_fit`) |
| システム空間 | 0xF00000〜0xFFFFFF | `platform_memory_geometry` の `system_first`・`system_end` の値。当面 PC-98 と同じに外しておけば、低位と高位の 2 本の形を保てる (1 MiB の損) |
| 高位の RAM | 0x1000000〜 | E820 の、16 MiB を含む範囲の終わりまで |
| 起動用のスタック | `MEM_BOOT_STACK_TOP` 0x9FFFC | **不可**。EBDA の中。7C00 より下か、像の中に置く |
| bootinfo | 0x7E00 | 起動セクタの直後で空いているが、PC-98 の形式なので使わない |
| PC-98 の起動の番地 | `sys/platform/pc98/platform_boot_layout.h` の 0x8000・0x1FC00・0x90000 など | PC-98 専用。pcat の物を別に持つ |
| 装置の窓の帯 | 0xFE000000〜0xFEFFFFFF | **要注意**。IOAPIC・LAPIC と、BIOS が置いた PCI の窓に重なる。物理の番地と、OS32 が窓に使う仮想の番地の別を確かめて、BIOS の割り当ての番地を写す形にする |
| 最上部の窓 | 0xFF000000〜 | BIOS ROM と PCI の窓。同上 |
| アプリの帯 | 0x80000000〜0x8FFFFFFF | 仮想の番地なので、同じ値の物理の窓 (PCI の BAR) とは衝突しない。窓を恒等に写す所だけが衝突する |

起動時の順と検査。
1. MBI・地図・コマンド行を、固定の PD/PT・スタック・シェルの帯に書く前に写す。モジュールを使うなら、その範囲も先に退避する。
2. 種類 1 の範囲を足し、種類 1 以外 (2・3・4・知らない種類)・EBDA・システム空間・装置の窓を全部引く。地図の空白は、足していないので RAM にならない。
3. 引いた後の結果で、0x100000〜0x7FFFFF が全部 RAM である事を見る。1 ページでも欠ければ、範囲と種類を出して止める。
4. 1 MiB から続く RAM の終わりを低位の終わりとし、台帳の表と作業域の置き場の全体が、引いた後の RAM に入る事を見る。

3 は `struct physmem` では見られない。`physmem_bootstrap_legacy` が低位の固定の帯を最初から予約にするので、写した地図の側で調べる。

1 の別の形として、ELF の読み込みの範囲 (memsz) を 0x3FFFFF か 0x4FFFFF まで広げる道もある。Multiboot の仕様は、MBI とその先の構造体を「カーネルとモジュールの範囲を除くどこにでも」置けるとするので [9 §3.3]、範囲に入れた帯は避けられる。ただし 1〜5 MiB が全部 RAM である事が読み込みの条件になる。

### 予約の優先
強い順に、装置の窓 (MMIO) > 予約 > RAM > 不明。`sys/kern/mm/physmem.h` の種類と同じ並びで、足す順に依らない。PC/AT で足す予約は、0〜0x4FF、EBDA、A0000〜FFFFF、E820 の種類 1 以外、カーネルの固定の帯、写し終えるまでのモジュール。1 MiB 未満は今と同じく丸ごと割り当てから外しておけば、最初の 3 つは個別に数えなくてよい。

## OS32 で要る実装
| 要る物 | 今ある口 | 使い回せる物 | 新しく書く物 |
|---|---|---|---|
| 地図の取り込み | PowerMac の `struct pm_kboot_info` の `ram`・`available` が手本 | 範囲を辿る `covered` (`sys/platform/powermac/kboot_reserve.c`) の考え | MBI の地図の読み手 (可変長、64 ビット → 4 GiB で切る) |
| 高位の RAM の終わり | `sys/include/platform_memory.h` の `platform_memory_probe_high` | 口と呼ぶ順 | 地図から「16 MiB を含む範囲の終わり」を返す本体 |
| 低位の終わり | `sys/kern/mm/memory_boot.c` の `memory_boot_detect`・`memory_boot_init` | 台帳の置き場の 2 択 | 低位の終わりを高位の終わりと別に渡す引数か口。今は `memory_boot_detect` が高位を見つけると返す量を高位の終わりに替え、`memory_boot_init` がそれを 15 MiB で切るので、低位が 15 MiB より手前で切れる地図では穴まで RAM になる |
| 予約の反映 | `physmem_exclude` | 種類の優先 | `physmem_bootstrap_legacy` の直後、`physmem_legacy_end` で上端を求める前に、機種の予約を引く口。`physmem_bootstrap_legacy` は量の範囲を続いた RAM として足すので、引かないと途中の穴が残る |
| 飛び飛びの RAM | `physmem_add_trusted`・`physmem_exclude` | 模型は 64 範囲まで持てる | 最初は 2 本だけを使い、残りは捨てて量を報告する。3 本目からの対応は後 |
| 機種の値 | `platform_memory_desc.h` の `platform_memory_geometry`・`platform_memory_attributes` | 構造体 | pcat の値。`native_uc` は VGA の窓 |
| 低位の配置 | `sys/platform/pc98/platform_boot_layout.h` | 定数の 3 層の形 ([C4]) | pcat の起動の配置 |
| E820 の呼び | `boot/loader_hdd.asm` の RAM の探り | 実モードの往復 | 自前のローダを作る時だけ |

手元の見積り (2026-11-23): 「RAM、IRQ、時刻、COM の双方向」の段の全部で新 220〜380 行・直し 180〜320 行。メモリだけの分は分けていない。

範囲外: 4 GiB を超える RAM と PAE (カーネルが 32 ビットで 2 GiB で切る)、UEFI の地図 (BIOS の起動だけ)、複数 CPU の起動用の低位のページ (単一 CPU)。

## 確かめ方
- QEMU の pc: `-m 16`・`-m 32`・`-m 128`・`-m 3072` で地図の形を変え、起動の記録に E820 の全部の要素と、OS32 が採った量を出して比べる。固定の帯の検査は、わざと小さい `-m 4` で「理由を出して止まる」事を見る。
- 実機だけで分かる事: ACPI の種類 3・4 の置き場、EBDA の大きさ、内蔵の画面に取られる量、15〜16 MiB の穴の BIOS の設定、PCI の窓の位置。

## 未確認
- [未] QEMU の pc の E820 の実際の要素 (起動して控える)。
- [未] KM400 の内蔵の画面に取られる RAM が、E820 でどう見えるか。
- [未] OS32 の「装置の窓の帯」0xFE000000 を物理として直に使っている所が、pcat で共に使うソース (USB・LAN・画面) に在るか。
- [未] `-m 16` の時に、台帳の表が置き場の下限 0xC00000 と EBDA 以外の予約の間に収まるか。

## 出典
1. ACPI Specification 2.0 (2000-07-27) §15「System Address Map Interfaces」、1.0b (1999-02-02) §14.1 — https://uefi.org/ (直は拒否、Wayback の写しで読んだ)
2. NetBSD src 39e07532 `sys/arch/i386/stand/lib/biosmemx.S` — https://raw.githubusercontent.com/NetBSD/src/39e07532/sys/arch/i386/stand/lib/biosmemx.S
3. FreeBSD release/14.3.0 `sys/i386/i386/machdep.c` の `getmemsize`・`add_physmap_entry` — https://raw.githubusercontent.com/freebsd/freebsd-src/release/14.3.0/sys/i386/i386/machdep.c
4. FreeBSD release/14.3.0 `stand/i386/libi386/biosmem.c` — https://raw.githubusercontent.com/freebsd/freebsd-src/release/14.3.0/stand/i386/libi386/biosmem.c
5. NetBSD src 39e07532 `sys/arch/x86/x86/x86_machdep.c` — https://raw.githubusercontent.com/NetBSD/src/39e07532/sys/arch/x86/x86/x86_machdep.c
6. Intel MultiProcessor Specification 1.4 §4 (EBDA の番地 40:0E) — https://pdos.csail.mit.edu/6.828/ の講義の資料の写し
7. Intel 440FX PCIset 82441FX・82442FX データシート 290549-001、FDHC (68h) — https://wiki.qemu.org/images/b/bb/29054901.pdf
8. Intel 82371FB/82371SB (PIIX/PIIX3) データシート 290550-002 (1997-04)、TOM (69h) — https://web.archive.org/web/2012id_/http://download.intel.com/design/intarch/datashts/29055002.pdf
9. Multiboot Specification 0.6.96 §3.3 — https://www.gnu.org/software/grub/manual/multiboot/multiboot.html
