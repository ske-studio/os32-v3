# PC/AT の起動
> 状態: **現行 (2026-12-25)** — 電源投入からカーネルの共通の入口 `kernel_start` までの約束と、ローダの選択肢を持つ。未確認は [未] で示す。

## 要点
- PC/AT は CPU が PC-98 と同じなので、保護モードへ入る手順と、ローダの検査・展開・ext2 の部品は使い回せる。違うのは BIOS の呼び方 (INT 1Bh → INT 13h)、起動セクタの番地 (1FC0:0000 → 0000:7C00)、A20 の口、区画表。
- 入口は 2 通りある。Multiboot 1 (QEMU の `-kernel` と、既製のローダ) と、自前の BIOS ローダ (HDD・CD・FD)。両者を同じカーネルの ELF・同じ入口に合流させられる。
- 最初の的 (QEMU の pc) には Multiboot 1 だけで届き、ディスクのローダは要らない。実機で単独で起動する段で自前か既製かを選ぶ。
- 今の `kentry` は PC-98 のローダのスタック渡しを読み、EAX・EBX を壊す。Multiboot の入口は別に書く。
- 渡された情報は、使う前にカーネルの中へ写す。PowerMac の `pm_kboot_capture` (OF から写してから手放す) と同じ考え。
- GRUB の同梱は [[L1]](../CONSTRAINTS.md) と配布の条件の論点がある。この章は事実だけを並べ、決めない。

## 3 機種の違い
| 項目 | PC-98 | PowerMac | PC/AT |
|---|---|---|---|
| ファームウェアの口 | BIOS、INT 1Bh (ディスク) | Open Firmware の client interface | BIOS、INT 13h・15h・10h |
| 最初に読まれる物 | IPL (`boot/boot_hdd.asm` は 1FC0:0000、`boot/boot_fat.asm`) | OF が ELF のローダ (`sys/platform/powermac/of_loader.c`) を読む | 512 バイトの起動セクタを 0000:7C00 へ [1] |
| 起動ドライブ | BIOS の DA/UA | OF の bootpath の文字列 | DL の番号 (00h〜、80h〜) [1] |
| 区画表 | PC-98 の表 (`pc98pt_find_os32`) | APM | MBR の 4 項目 (慣習。公式の仕様は見つからない) |
| CPU の状態 | 実モード | 32 ビット、OF の MMU | 実モード。Multiboot なら 32 ビット・ページング無し [2] |
| A20 | ポート 0xF2 (`CPU_A20_PORT`) | 無い | INT 15h AX=2401h、ポート 92h、8042 [3][4] |
| 読む像 | `/boot/vmkernel.lz4` (VK32、`boot/vk32_boot.c`) | ELF (`PRODUCT.ELF` など) | 未定 (下の比べ) |
| カーネルへ渡す物 | スタックの mem_kb・boot_drive と 0x7E00 の bootinfo (`sys/platform/pc98/bootinfo_wire.h`) | `struct pm_kboot_info` | Multiboot なら EAX・EBX と MBI [2] |
| 合流点 | `kentry` → `kernel_main` → `kernel_start` | `pm_kernel_takeover` → `kernel_start` | 新しい入口 → `kernel_start` |

## ハードウェアの事実

### BIOS の起動の約束
- BIOS は起動セクタを 0000:7C00h に置いて飛ぶ。DL は INT 13h のドライブ番号、ES:DI は PnP の導入検査の構造体を指す [1 §6.5]。FD は 00h から、HDD は 80h から。
- 起動できない時は INT 18h で BIOS に戻すと、次の起動装置へ進む [1 §6.7・付録 D]。
- 起動時の CS は 0000 と 07C0 のどちらもあり得るとして、先頭で自分のセグメントを揃えるのが無難。FreeBSD・NetBSD の起動部は自分で DS・ES・SS と SP を置き直す [5][6]。
- 起動セクタの末尾 (オフセット 1FEh) は 55h AAh。

### MBR
公式の仕様は見つからない。FreeBSD の MBR の動きを根拠に置く [5]。
- 区画表はオフセット 1BEh から 16 バイト × 4。各項目は +0 有効印 (80h)、+4 種類、+8 先頭の LBA (32 ビット)、+12 長さ。
- MBR は自分を 0000:0600 へ写してから、有効な区画の先頭セクタを 7C00 へ読み、DL を保ったまま飛ぶ。
- FreeBSD は、DL が 80h 未満か BIOS の HDD の台数 (0040:0075) を超える時に限り、表の値を使う。BIOS の DL が当てにならない機種への手当て。
- 先頭 LBA が 32 ビットなので、512 バイトのセクタで 2 TiB まで。

### INT 13h の拡張 (EDD)
| 機能 | 入力 | 出力と注意 | 出典 |
|---|---|---|---|
| AH=41h 有無 | BX=55AAh、DL | CF=0・BX=AA55h・CX bit0 (LBA の読み書き) を見る。CX bit2 は EDD の情報 | [7 §8.17 表 12] |
| AH=42h 読み | DS:SI=パケット、DL | 失敗は CF と AH。パケット +2 に読めた数が戻る | [7 §8.18] |
| AH=48h 情報 | DS:SI=結果の置き場 (+0 に大きさ) | セクタの大きさ・総数、装置の経路 | [7 §8.24] |
| AH=02h (CHS) | AL 数、CH/CL/DH/DL、ES:BX | EDD の無い時と FD | [7] |

- 42h のパケット (普通の 16 バイトの形) は +0 大きさ (1 バイト、10h)、+1 予約 (0)、+2 転送の数 (1 バイト、127 まで)、+3 予約 (0)、+4 バッファ (offset、segment の順の 4 バイト)、+8 LBA (64 ビット) [7 表 4]。
- バッファは 64 KiB の境界をまたがせない。FreeBSD は EDD の旗に、BIOS が境界を扱うかどうかの区別を持つ [8]。OS32 では常にまたがせなければ区別は要らない。
- 48h の装置の経路 (PCI の bus/dev/fn と、IDE の主・従) は、BIOS のドライブ番号を OS の側のディスク名に結ぶ材料になる。古い BIOS が返すとは限らない [未]。

### CD (El Torito)
- セクタ 17 (最後のセッションの中) に Boot Record の記述子があり、+47h に起動の目録の番地がある [9]。
- 目録は 20h バイトの項目の並び。先頭は検証の項目 (ID 01h、機種の番号 0=80x86・1=PowerPC・2=Mac、16 ビットの和が 0、末尾 55h AAh)、次が既定の項目 (88h=起動できる、媒体の種類、読むセグメント、512 バイト単位の数、先頭の番地) [9]。
- 媒体の種類は 0=エミュレーション無し、1=1.2MB、2=1.44MB、3=2.88MB の FD、4=HDD [9]。読むセグメント 0 は 7C0h の意味。
- エミュレーション無しでは、BIOS が 81h〜FFh の中からドライブ番号を付ける。INT 13h の拡張は 2048 バイトのセクタ・CD の絶対の番地で働き、AH=4Bh AL=01h で起動の情報を得る [9]。
- 「数」の通りに読まない BIOS がある、と FreeBSD の `cdboot.S` は注記し、起動部を 1 セクタに収めて残りを自分で読む [5]。
- FD のエミュレーションでは CD が 00h になり、本物の A: は 01h へずれる。HDD のエミュレーションでは 80h 台が 1 つずれる [9]。
- PowerMac の CD (HFS/APM) と x86 の目録を 1 枚に入れる事は、置き場がセクタ 0〜15 と 17 に分かれるので形の上では可能に見えるが、確かめていない [未]。

### FD 1.44MB
- 80 シリンダ × 2 面 × 18 セクタ × 512 バイト。`boot/boot_fat.asm` の `FD144` は同じ幾何を持つので、FAT12 を辿る部分は使え、読みの 1 か所を INT 13h AH=02h に替える。
- PC-98 の 2HD (1024 バイトのセクタ) の像は PC/AT の FD では使わない。

### A20
- Multiboot 1 で入った時は有効になっている [2 §3.2]。自前のローダでだけ手順が要る。
- NetBSD の順は、まず INT 15h AX=2401h (`biosmemx.S` の `biosA20`)。失敗したら、8042 が居ない (60h・64h が FFh) か、PS/2 の対応を組み込んだ版で特定の PS/2 の機種の時はポート 92h の bit1、ほかは 8042 の D1h コマンドで出力ポートを書く [3]。OpenBSD は 8042 を普段に使い、居ない時だけ 92h [4]。
- 92h の bit0 は CPU のリセット。読んで bit1 を立て、bit0 を 0 にして書く [10]。
- 開いたかは、1 MiB 離れた 2 つの番地に違う値を置いて比べて確かめる。PC-98 のローダの `BOOT_A20_COMPARE` と同じ考えで、番地だけを替える。

### 実モードから保護モードへ
順序は PC-98 と同じ。割り込みを止める → A20 → GDT を読む → CR0 の PE を立てる → 32 ビットの CS へ遠い分岐 → 残りのセグメントとスタックを置く。`boot/loader_hdd.asm` は保護モードから実モードへ戻って BIOS を呼ぶ往復 (`pm16_trampoline`・`rm_trampoline`) まで持っていて、呼ぶ割り込みの番号とレジスタだけが違う。
実モードの間に採っておく物は、E820 の地図 ([メモリ](02-memory.md))、起動ドライブと EDD の情報、VBE のモード。保護モードに入った後は BIOS を呼ばない前提にする。

### Multiboot 1
ヘッダ (ELF の中) [2 §3.1]:
- ヘッダの全体がファイルの先頭 8192 バイトに収まり、4 バイト境界から始まる。番号 1BADB002h・旗・検査値の 3 語が先頭で、3 語の和は 0。
- 旗の bit0 はモジュールを 4 KiB に揃える、bit1 はメモリの情報を求める (必須になるのは低位・高位の KB の `mem_*` だけで、地図は「在れば渡してよい」)、bit2 は画面のモードを求める、bit16 は番地の欄を使う。32 ビットの ELF なら bit16 は要らない。

入口の状態 [2 §3.2]:
| 物 | 値 |
|---|---|
| EAX | 2BADB002h |
| EBX | 情報構造体 (MBI) の物理番地 |
| CS・DS など | 0〜4 GiB の平らなセグメント |
| CR0 | PE=1、PG=0 |
| EFLAGS | IF=0、VM=0 |
| A20 | 有効 |
| ESP | 決まっていない。すぐ自分のスタックを置く |
| GDTR・IDTR | 当てにしない。自分の GDT を読むまでセグメントを読み直さない。IDT を置くまで割り込みを許さない |

MBI のうち OS32 が使う欄 [2 §3.3]: +0 旗 (各欄が有効か)、+4/+8 低位・高位の KB、+12 起動装置、+16 コマンド行、+20/+24 モジュールの数と表、+44/+48 メモリの地図の長さと番地、+88 からフレームバッファ。
- 地図は MBI の旗の bit6 が立つ時だけ読む。ヘッダの bit1 で頼んでも、地図が来る保証は無い。立っていなければ、理由を出して止める ([メモリ](02-memory.md))。
- 地図の各要素は先頭の size が自分自身を含まず、20 より大きい事がある。次の要素は size + 4 だけ先。
- MBI・文字列・地図・モジュールは、カーネルの像の外のどこにでも置かれ得る。NetBSD は、カーネルが自分を移す前の入口で、MBI・コマンド行・ローダの名前・地図・ドライブの情報を自分の BSS へ、シンボル表をカーネルの直後へ写す (`multiboot1_pre_reloc`) [6]。モジュールの本体は写さない。OS32 も、BSS を消した後・固定の番地の帯に書く前に同じ物を写す。モジュールを使うなら、本体は大きいので BSS に入れず、退避先を別に決める (使わなければ要らない)。像の外に在る固定の帯との重なりは [メモリ](02-memory.md) の衝突の点検に置く。
- 仕様書の付録の `multiboot.h` は MIT 型の許諾文を持つが、見本の `boot.S`・`kernel.c` は GPLv3 以降 [2 付録]。見本は写さず、定数は本文の表から自分で書く。

### 自前のローダと既製のローダ
| | QEMU の `-kernel` | 既製のローダ (GRUB など) | 自前の BIOS ローダ |
|---|---|---|---|
| 新しく要る物 | ヘッダと入口 | ヘッダと入口、設定ファイル | 起動セクタ、2 段目、INT 13h・15h の層 |
| 読む像 | 素の ELF | 素の ELF (ローダにより圧縮も) | VK32 (今の検査と展開をそのまま) |
| ext2 からの読み | 要らない | ローダが読む | `boot/ext2_mini.c` を使い回す |
| 実機 | 使えない | 使える | 使える |
| 導入 | 無し | ローダの導入の道具が別に要る | 今の install と同じ流れにできる |
| 配布の条件 | 同梱しない | ローダの条件が付く | OS32 のもの |

GRUB についての事実 (決定はしない):
- GRUB 2 は GPL バージョン 3 以降 [11]。
- [L1] が禁じるのは、GPL/LGPL の物を**カーネル・部品・`/sys`・KAPI/SDK に入れる事**。Multiboot で読まれるカーネルは、ローダとリンクされず、渡されるのはレジスタとメモリの構造体だけ。
- 利用者が自分で入れた GRUB から OS32 の ELF を読むだけなら、OS32 の配布物に GRUB は入らない。
- OS32 の CD・HDD の像に GRUB を入れて配るなら、GRUB の部分に GPL の条件 (許諾文とソースの提供など) が付く。[L1] は「GPL の物は別のリポジトリの利用者のアプリにする」とも書くので、起動部をその範囲に含めるかは規則の読み方の決定が要る。
- BSD の許諾の既製の道として、FreeBSD の loader にも Multiboot 1 の読み手がある (`stand/i386/libi386/multiboot.c` の `multiboot_loadfile`、32 ビットの ELF を読む) [8]。FreeBSD 以外のカーネルで単独で使えるかは [未]。

## OS32 で要る実装
| 要る物 | 今ある口 | 使い回せる物 | 新しく書く物 |
|---|---|---|---|
| Multiboot の入口 | `sys/arch/x86/kernel/kentry.asm` の `kentry` | BSS の消去、スタックの置き直し | ヘッダ、EAX・EBX の保存、GDT、MBI の写し、`kernel_start` への合流 |
| 起動の局面 | `sys/include/platform_boot.h`、`sys/kern/init/kernel_start.c` の `platform_boot_machine`・`platform_boot_services`・`platform_boot_run` | 共通の順序の全部 | pcat の 3 局面の中身 |
| 起動の情報 | `sys/include/bootinfo.h` の `boot_common_set` | 像の CRC と大きさの報告 | MBI の写しと読み手。PC-98 の `bootinfo_wire.h` は DA/CHS 用なので使わない |
| カーネルの ELF | `build/os32.ld` | 番地 0x100000 の配置 | ヘッダを先頭 8 KiB に置く節。QEMU に素の ELF を渡す組み立て |
| 像の検査と展開 | `boot/vk32_boot.c` の `vk32_boot`、`boot/lz4_mini.c` | そのまま | 無し |
| ext2 からの読み | `boot/ext2_mini.c` の `ext2m_*` | そのまま | セクタを読む関数 (INT 13h AH=42h) |
| 区画を探す | `boot/boot_main.c` の `pc98pt_find_os32` | 呼ぶ所の形 | MBR の表の読み手 |
| 起動セクタと 2 段目 | `boot/boot_hdd.asm`・`boot/loader_hdd.asm` | GDT、往復の trampoline、A20 の比べ方 | 7C00 の起動セクタ、INT 13h・15h の呼び、A20 の開け方 |
| CD・FD | `boot/boot_fat.asm` の `FD144` | FAT12 の読み | El Torito の目録 (像を作る道具)、CHS の読み |

手元の見積り (2026-11-23): 「像、Multiboot 1 の ELF、初期の COM」の段で新 180〜320 行・直し 100〜180 行。自前の BIOS ローダはこの見積りに入っていない。

範囲外: UEFI (起動の口が別で、最初の 2 つの的が BIOS)、64 ビット (カーネルが 32 ビット)、複数 CPU の起動 (OS32 はシングルタスク)。

## 確かめ方
- QEMU の pc: `-kernel` で Multiboot の入口、`-hda`・`-cdrom`・`-fda` で BIOS の 3 つの道。i440FX の機種は PC 互換機の代表で、PIIX3 の IDE・FD・8042 を持つ [12]。
- 実機だけで分かる事: DL の正しさ、EDD の 48h の経路、CD の「数」の扱い、A20 のどの口が効くか、USB メモリからの起動の見え方。

## 未確認
- [未] EDD の 48h の装置の経路を、的の実機の BIOS が返すか。
- [未] 1 枚の CD に PowerMac の起動と El Torito の目録を共存させられるか。
- [未] FreeBSD の loader を OS32 の Multiboot のカーネルに単独で使えるか。
- [未] QEMU の `-kernel` で、MBI と地図がどの番地に置かれるか (実際に入口で読んで控える)。
- [未] GRUB の許諾の版は二次の資料 [11] による。gnu.org の本文は 2026-12-25 に接続できず読めていない。

## 出典
1. BIOS Boot Specification 1.01 (Compaq・Phoenix・Intel、1996) §6.5〜6.7・付録 D — https://web.archive.org/web/2012id_/http://www.scs.stanford.edu/nyu/04fa/lab/specsbbs101.pdf
2. Multiboot Specification 0.6.96 §3.1〜3.3・付録 — https://www.gnu.org/software/grub/manual/multiboot/multiboot.html
3. NetBSD src 39e07532 `sys/arch/i386/stand/lib/gatea20.c`・`biosmemx.S` — https://github.com/NetBSD/src/tree/39e07532/sys/arch/i386/stand/lib
4. OpenBSD src cc9be489 の i386 の stand の `gateA20.c` — https://github.com/openbsd/src/tree/cc9be489/sys/arch/i386/stand/libsa
5. FreeBSD release/14.3.0 `stand/i386/mbr/mbr.S`・`stand/i386/cdboot/cdboot.S` — https://github.com/freebsd/freebsd-src/tree/release/14.3.0/stand/i386
6. NetBSD src 39e07532 `sys/arch/i386/stand/cdboot/cdboot.S`・`sys/arch/i386/i386/multiboot.c` — https://github.com/NetBSD/src/tree/39e07532/sys/arch/i386
7. T13/1572D Rev 3「BIOS Enhanced Disk Drive Services - 3 (EDD-3)」(2004-11-05、草案) §6.1 表 4・§8.17・§8.18・§8.24 — SourceForge の mbldr の写し (正式は INCITS 407-2005、有料)
8. FreeBSD release/14.3.0 `stand/i386/libi386/biosdisk.c`・`multiboot.c`・`stand/i386/common/edd.h` — 5 と同じ木
9. 「El Torito」Bootable CD-ROM Format Specification 1.0 (Phoenix・IBM、1995-01) — https://pdos.csail.mit.edu/6.828/2018/readings/boot-cdrom.pdf
10. VIA VT8235 データシート Rev 1.22 (2002-10) ポート 92h — bitsavers の公開の写し
11. 「GNU GRUB」(Wikipedia、二次の資料、2026-12-25 閲覧) — https://en.wikipedia.org/wiki/GNU_GRUB
12. QEMU の文書「i440fx PC」— https://www.qemu.org/docs/master/system/i386/pc.html
