# PC/AT のディスク

> 状態: **現行 (2026-12-25)** — この章は IDE・SATA・ATAPI の口、バスマスタ DMA、MBR の区画、導入に要る物を持つ。未確認は [未] で示す。

## 要点

- IDE の装置側 (コマンド・IDENTIFY・PIO) は 3 機種で同じ。違うのは口の形。PC-98 は**1 つの窓を 2 本のチャネルで切り替えて**使い、PC/AT は**チャネルごとにデータ・コマンドの基点と制御の基点を持つ**。PC/AT 用の `platform_ide_bus.h` は選んだチャネルの 2 つの基点を覚えて使う。その後ろの PIO の `ide.c` は共通のまま使える。
- 最初の段は **PIO と LBA28** だけでよい。QEMU の PIIX3 も VT8235 も BIOS が時間の設定を済ませた後の互換の口で動く。
- DMA・LBA48 は OS32 のどの機種にもまだ無い。PC/AT は SFF-8038i の標準の口があり、最初に作る場所に向いている。
- 区画は PC-98 の表でも Apple の表でもなく MBR。`platform_fdisk.h` と `platform_install_boot.h` の後ろに MBR の実装を新しく書く。
- **OS32 の区画の型の番号は未決** (下の「区画の型の番号」)。決めるのは PM とユーザー。
- SATA は、IDE の互換の口を出す制御器だけを範囲に入れる。AHCI は別の段。

## 3 機種の違い

| 項目 | PC-98 | PowerMac | PC/AT |
|---|---|---|---|
| コマンドの口 | 0x640 から 2 バイト間隔 | MMIO、16 バイト間隔 | 0x1F0〜0x1F7 と 0x170〜0x177、間隔 1 [1] |
| 制御の口 | 0x74C | MMIO の窓の中 (`PM_IDE_CTL`) | 0x3F6 と 0x376 [1] |
| 2 本目 | 同じ番地の窓を 0x432 で切り替える (`IDE_BANK1`)。一度に見えるのは 1 本 | 別の窓 | コマンドと制御の基点が別々に在り、2 本とも常に見える。割り込みの止め・リセットもチャネルごと |
| IRQ | `PC98_IRQ_IDE`。使わず見に行く | 使わず見に行く | 14 と 15 [1]。最初は使わず見に行く |
| データの並び | そのまま | 入れ替える | そのまま |
| 1 回の転送 | 1 セクタごとの REP INSW/OUTSW | 語ごと | REP INSW/OUTSW がそのまま使える |
| DMA | 無し | 作っていない (KeyLargo は DBDMA、[ata.md](../ppc/ata.md)) | SFF-8038i [2] |
| 容量制限 (HPA) を外す | 外す (`PLATFORM_IDE_HPA_LIFT` 1) | 外さない | 決める。BIOS が予約に使う機械があるので最初は外さない案 |
| 区画の表 | LBA 1 の 32 バイト × 16 (`sys/fs/pc98pt.c`) | Apple の区画表 (`apm.h`) | LBA 0 の MBR、16 バイト × 4 [3] |
| 起動用の区画の位置 | BIOS に見える先頭 約 8.4 GB の中 | 先頭寄り (`pm_partition_limit`) | LBA で読む BIOS ならBIOS の側の番地は 64 bit [14]。約 137 GB は今の OS32 の `IDE_LBA28_LIMIT` の上限 |
| 区画の中 | ext2 | ext2 | ext2 (同じ) |

## ハードウェアの事実

### IDE の口

レジスタの意味は [4] §7、番地は [1][10]。

| 番地 (1 本目) | 読み | 書き |
|---|---|---|
| 1F0h | データ (16 bit) | 同じ |
| 1F1h | 誤り | 機能 |
| 1F2h | セクタ数 | 同じ |
| 1F3h〜1F5h | LBA 下位・中位・上位 | 同じ |
| 1F6h | 装置と LBA の残り 4 bit | 同じ |
| 1F7h | 状態 | コマンド |
| 3F6h | 状態の写し (割り込みを消さない) | 制御 (bit 1 = 割り込みを止める、bit 2 = リセット) [4] |

- 2 本目は 170h〜177h と 376h。互換の番地では制御の口はコマンドの口の先頭から +206h [1][5]。PCI 本来の番地では別の BAR になるので、2 つの基点は別に持つ。
- 3F6h は FDC の番地の並び (3F0h〜3F7h) の中に在るが、IDE の物。FDC の側では触らない ([11-floppy.md](11-floppy.md))。
- 今の `ide.c` は、装置が無い口の読みを FFh (`IDE_BUS_OPEN8`) として扱う。PC/AT の空のチャネルでも同じ値が読めるかは [未]。

### PCI の IDE とバスマスタ

- 種別は 01h・01h。番組の口 (prog-IF) の bit 0・2 が 1 本目・2 本目の「PCI 本来の番地」の印、bit 1・3 が切り替えられる印、bit 7 がバスマスタの印 [1]。
- 互換の番地なら 1F0h ほかの固定の番地と IRQ 14・15。PCI 本来の番地なら BAR0〜3 と PCI の割り込み。**最初の段は互換の番地だけ**。
- BAR4 (設定空間の 20h) がバスマスタの 16 バイト。前半 8 バイトが 1 本目、後半が 2 本目 [2]。

| ずれ | 内容 [2] |
|---|---|
| +0 | 開始・停止 (bit 0)、向き (bit 3 = 1 で装置からメモリへ) |
| +2 | 状態。bit 0 = 動作中、bit 1 = 誤り、bit 2 = 割り込み (1・2 は 1 を書いて消す)、bit 5・6 = 装置 0・1 の DMA の用意ができた印 (**BIOS かドライバが書く**物で、装置の能力の検出ではない)、bit 7 = 2 本を同時に使えない |
| +4 | 転送表 (PRD) の物理番地 |

- 転送表の 1 行は 8 バイト: 偶数の物理番地、**偶数の**バイト数 (16 bit、bit 0 は 0。値 0 は 64 KB)、最後の行の印 (bit 31)。1 つの範囲は 64 KB の境界をまたげない。表も 4 バイト境界に置き、64 KB をまたがない [2]。[HW2] と同じ形の決まり。
- DMA の前に、装置の制御の口の nIEN (bit 1) を **0** にする。1 のままでは装置が割り込みの線を出さず [4]、バスマスタの割り込みの印も立たない [2]。今の `ide.c`・`atapi.c` は見に行く形なので `IDE_NIEN` を書いている。DMA の道だけ 0 に替える。IRQ 14・15 を使わないなら、線は出させて 8259 の側で止め、バスマスタの印を見に行く。
- 順序 [2]: 転送表を作る → 表の番地を書く → 向きを書き、誤りと割り込みの印を消す → 装置へ READ/WRITE DMA のコマンドを出す → 開始 → 下の条件で待つ → 状態を控える → **停止 (時間切れの時も必ず)** → バスマスタの状態 (誤りの印) を読む → 装置の状態を読む。
- 待ちを終える条件は 4 つ: 割り込みの印が 1、誤りの印が 1、**動作中が 0 に落ちた**、時間切れ。誤りの時と、転送表が短い時は割り込みが来ない事があるので、割り込みだけを待たない [2]。
  - 正常な時も、最後の転送で動作中が 0 になってから装置の割り込みが来るまでに間があり得る (印の立つ条件が別なので、そう読める)。動作中 0・割り込み 0 を見たら、すぐ失敗とせず、短い上限で割り込みの印をもう一度見てから決める。上限の値は [未]。
  - 時間切れでも開始の印を 0 に戻してから、装置の状態を読んで失敗を返す。止めないと、返した後のメモリへ書かれる恐れがある。
- **停止の前に控えた**状態の読み方 [2]: 動作中 0・割り込み 1 は正常。動作中 1・割り込み 1 は表の方が長い (正常な終わり)。動作中 0・割り込み 0 は失敗 (誤りの印が無ければ表の方が短い)。停止を書くと動作中は 0 に落ちるので、停止の後の読みではこの区別ができない。成否は、停止の後の誤りの印と装置の状態も合わせて決める。
- PCI の設定空間の「バスマスタを許す」印が前提 (PCI の章)。

### UDMA とケーブル

- 装置の能力は IDENTIFY の語 63 (MWDMA) と語 88 (UDMA)。語 88 は語 53 の bit 2 が 1 の時だけ有効 [4]。
- 速さの選択は SET FEATURES (EFh) の副機能 03h。セクタ数の欄の上位 5 bit が種類 (00001b = PIO、00100b = MWDMA、01000b = UDMA)、下位 3 bit が段 [4]。
- 装置の側と制御器の側の**両方**を同じ段に合わせる。制御器の側はチップごとに違う。
- UDMA 2 (33 MB/s) を超える段は 80 芯のケーブルが要る。ホスト側の検出と、装置の IDENTIFY の語 93 で見る [4]。

| 制御器 | 見分け方 | 上限 | 時間の設定の場所 |
|---|---|---|---|
| PIIX3 (QEMU の pc) | 8086:7010 [6]、機能 1 | MWDMA 2。UDMA は無い [7][8] | 40h〜43h (チャネルごと)、44h (装置ごと) [7] |
| PIIX4 | 8086:7111 [6] | UDMA 2 [8] | QEMU の pc は PIIX3 [9] |
| VT8235 (KM400) | 1106:0571、装置 17 の機能 1 [10] | UDMA 6 (133 MB/s) [8][10] | 48h〜4Bh (PIO・MWDMA)、50h〜53h (UDMA。装置ごとに 1 バイト、段・有効・**ケーブルの種類**) [10] |

- VT8235 のそのほか [10]: 40h の bit 1・0 が 1 本目・2 本目の有効、42h の bit 7・6 が互換と PCI 本来の番地の選択、43h が FIFO。FreeBSD の `ata-via.c` は初期化で 43h・44h・46h・60h・68h を書く [8]。
- BIOS が起動の時に PIO と DMA の段を入れているので、BIOS の設定のまま DMA を使う道と、OS32 が設定し直す道の 2 つがある。どの BIOS も DMA の段まで入れるかは [未]。

### LBA48

- 対応は IDENTIFY の語 83 の bit 10 で見る。語 86 の bit 10 も同じ「対応」の印で、別の有効化の手順は無い。総数は語 100〜103 [4]。
- セクタ数と LBA のレジスタは 2 段で、**上位の組を先に、下位の組を後に**書く。セクタ数は 16 bit [4]。

| 種類 | LBA28 | LBA48 [4] |
|---|---|---|
| 読み (PIO) | 20h | 24h |
| 書き (PIO) | 30h | 34h |
| 複数セクタの読み・書き | C4h・C5h | 29h・39h |
| DMA の読み・書き | C8h・CAh | 25h・35h |
| 吐き出し | E7h | EAh |

- OS32 は今 LBA28 まで (`IDE_LBA28_LIMIT`、約 137 GB)。LBA48 は PC/AT だけの物でなく、入れるなら `sys/dev/ata/` の共通の側。

### SATA

| 形 | 口 | 範囲 |
|---|---|---|
| 互換 (IDE) の設定の SATA | 種別 01h・01h。IDE と同じ口とバスマスタ | **入れる**。IDE のドライバがそのまま動く |
| AHCI | 種別 01h・06h・01h。BAR5 のメモリの窓、コマンドの一覧と受信の場所を RAM に置く [11] | 別の段 |
| RAID の設定 | 種別 01h・04h [11] | 範囲外。板ごとに違う |

- AHCI の制御器が IDE の口も持つかは CAP の SAM で分かる (1 なら AHCI だけ)。両方持つ物は GHC の AE で切り替える [11]。
- 線引き: BIOS の設定で IDE の互換に出来る機械は最初の段から使える。AHCI だけの機械は AHCI のドライバができるまで対象にしない。

### ATAPI

- 装置の側は IDE と同じ口。IDENTIFY PACKET DEVICE (A1h) で能力を読み、PACKET (A0h) で SCSI 型のコマンドを送る [4]。
- 送る長さは IDENTIFY PACKET DEVICE の語 0 の bit 1・0 で決まる: 00b = 12 バイト、01b = 16 バイト [4]。短いコマンドの後ろは 0 で埋める。今の `atapi.h` の `ATAPI_CDB_BYTES` は 12 の固定で、16 の装置では送りが途中で止まる。
- CD は 2048 バイトの塊。32 bit の番地の READ(10) で DVD の大きさも足りる。
- 遅い CD は語の間の待ちが要る事があり、今も `platform_atapi_bus.h` の `atapi_bus_delay` が機種の値を持つ。

### 区画 (MBR)

LBA 0 の 512 バイト [3]:

| 位置 | 中身 |
|---|---|
| 0〜445 | 起動の番組 (440〜443 をディスクの番号に使う物がある) |
| 446〜509 | 区画 4 つ × 16 バイト |
| 510・511 | 55h・AAh |

- 1 つの区画: 起動の印 (80h)、開始の CHS (3 バイト)、型の番号、終わりの CHS (3 バイト)、開始の LBA (4 バイト)、セクタ数 (4 バイト) [3]。LBA は 32 bit なので 512 バイトのセクタで 2 TB まで表せる。
- BIOS は LBA 0 を 7C00h に読み、DL にディスクの番号を入れて始める。NetBSD の起動の番組 (普通の構成) は、AH=08h の幾何で区画の CHS を LBA に直し、表の LBA と合えば CHS で読む。合わなければ AH=41h で拡張を確かめて AH=42h で読み、拡張が無ければ誤りで止まる [12]。
- 拡張区画は型 05h・0Fh。中に同じ形の表 (EBR) が鎖で並び、1 つ目の欄はその EBR からの相対、2 つ目は**拡張区画の先頭から**の相対で次の EBR を指す [13]。
- よく見る型の番号 [3]: 06h・0Eh = FAT16、0Bh・0Ch = FAT32、07h = NTFS ほか、82h = Linux の swap、83h = Linux、A5h・A6h・A9h = BSD、EEh = GPT の保護、EFh = EFI。

### BIOS の幾何

- INT 13h の AH=08h は BIOS の見せる論理の CHS を返す。ディスクの本当の形ではない。AH=48h は総セクタ数を返す [14]。
- LBA で読む限り幾何は要らない。区画の CHS の欄は、他の OS の道具のために AH=08h の値で埋め、表せない所は上限の値にする。
- カーネルは BIOS を呼べないので、幾何が要るのはローダが AH=08h の値を起動の情報に写す場合だけ。

## OS32 で要る実装

| 要る物 | 今ある口 | 使い回せる物 | 新しく書く物 |
|---|---|---|---|
| IDE の口 | `sys/include/ide_bus.h` (`ide_bus_select`・`ide_bus_in`・`ide_bus_data_read` ほか)、実装は機種の `platform_ide_bus.h` | `sys/dev/ata/ide.c` と `ide_*.inc` の全部 | チャネルごとのコマンドの基点と制御の基点の表を持つ `platform_ide_bus.h`。`ide_bus_select` は基点の組を選ぶだけで、ポートには書かない |
| ATAPI | `platform_atapi_bus.h`、`sys/dev/ata/atapi.c` | 本体のほぼ全部 | 口の値。PC-98 の物は番地を直に書いているので写さず、選んだチャネルの基点を使う。共通の側では、コマンドの長さを語 0 から決める (`atapi_pio_send_cdb` にも長さが要る) |
| PCI の IDE の発見 | PCI の列挙 (PCI の章)、`platform_pci_bind_info_get` | 列挙 | 互換の番地かの確かめ、BAR4 の採取。DMA の段まで要らない |
| バスマスタ DMA | 無し | `dma_contract.h` の境界の検査 | 転送表・開始・完了の共通の部品 (`sys/dev/ata/`)、nIEN の切り替え、チップごとの時間の設定 |
| LBA48 | `ide_addr.c`・`ide_request.inc`、`ide_hpa.inc` は LBA48 の番地の書き方を一部持つ | 要求の分割 | 24h・34h ほかの道 (共通の側) |
| 区画の名前 | `platform_part_resolve`・`platform_ext2_resolve`・`ext2_medium_register` | ext2 の本体、`hd0p2` の名前の決まり | MBR (と EBR) を読む部品 1 つ |
| FAT の区画 | `sys/fs/fat/fatfs_vfs.c` は PC-98 の表を先に試し、見つからない時だけ MBR の 4 つの区画を読む | MBR の欄の読み | PC/AT では **MBR を先に (PC-98 の表は試さない)** にする分岐。LBA 1 の中身が PC-98 の表に見えると誤る。拡張区画の中は上の部品に寄せる |
| fdisk | `sys/include/platform_fdisk.h` (`platform_fdisk_open`・`_add`・`_delete`・`_write`)、機種の `fdisk_backend.c` | 画面と操作は共通。PC-98 の側は MBR を**読んで見せる**所まで持つ (`pc98pt_disk_kind` の `PC98PT_IBM`) | MBR の作成・削除・書き込み。最初は基本区画 4 つだけ |
| 導入 | `sys/include/platform_install_boot.h` (`platform_hdprep_*`・`platform_install_*`・`platform_boot_paths`)、`platform_install_layout.h` | 導入の画面・複写・確かめ | MBR の起動の番組と 2 段目の置き場、`HdprepGeom`・`HdprepPlan`、CD の中の置き場の名前 |
| ext2 の置き場 | `struct ext2_medium_ops` (`ext2_medium_contract.h`) | 区画の先頭からの読み書き、4 KiB の塊、fsck | 結びだけ |

MBR を読む部品は 1 つにし、fdisk・ext2・FAT・導入が同じ物を使う。PC-98 が IBM の表を見せる所も後で同じ部品に寄せられる。

### ローダの置き場の論点

- MBR (446 バイト) だけでは ext2 を読めない。2 段目を置く場所は、(a) MBR の後ろから最初の区画までの空き、(b) OS32 の区画の先頭の予約、の 2 つ。
- PC-98 は (b) に近い形 (起動用の予約 `HDPREP_BOOT_RESERVE_LBA`) を持つ。ほかの OS の道具は (a) に自分のローダを書く事があるので、(b) の方が同居しやすい。決めるのは起動の章。

### 区画の型の番号

| 案 | 良い所 | 困る所 |
|---|---|---|
| 83h (Linux) を使う | 中身が ext2 なので、ほかの OS がそのまま読める。道具が名前を出す | ほかの Linux の区画と区別が付かない。導入・起動で相手の区画を OS32 と見誤らないよう、別の印 (ext2 の名前、`/sys` の中のファイル、起動の印) が要る |
| 使われていない番号を自分の物にする | 表だけで OS32 と分かる。PC-98 の `PC98PT_SID_OS32` と同じ考え方で、導入と fdisk の判断が単純 | ほかの OS が自動で付けない。道具では「不明」と出る。公の登録の仕組みは確かめられていない [未] |

- PowerMac は、一般の名前 (`Apple_UNIX_SVR2`) に別の印を足す形で、83h の案に近い。
- 空いている番号の候補は、NetBSD の一覧 [3] に載っていない物から選び、FreeBSD の一覧とも照らす。例えば 6Ch は NetBSD に無いが FreeBSD では DragonFly の物。
- 決めるまでの間、読む側は「型の番号 + ext2 の印」の両方を見る形で書けば、どちらの案でも直しが小さい。

### v4 の候補とのつながり

- v4 の候補の DVD の再生は、UDMA66 以上と SATA、または USB 2.0 の DVD ドライブを条件にしている (ユーザー 2026-12-23)。
- DVD の映像の速さ自体は PIO でも足りるが、PIO は読む間 CPU を取る。DMA は CPU を空けるための物。
- PC-98 は拡張カードが要るのに対し、VT8235 は UDMA133 の標準の口を板に持つ。**SFF-8038i の共通の部品を PC/AT で先に作り、PC-98 の PCI の IDE のカードへ持ち込む**順が無駄が少ない。違うのはチップごとの時間の設定だけになる。
- QEMU の pc は PIIX3 なので、確かめられるのは MWDMA と転送表の扱いまで。UDMA とケーブルは実機。
- KM400 の板の SATA は別のチップになる (VT8235 は SATA を持たない [10])。SATA の段は、どの板を使うかが決まってから。
- 装置の状態の一覧は [DEVICE_STATES](../decisions/realhw/DEVICE_STATES.md)。

### 範囲外

- GPT: 的は BIOS 起動で、OS32 のセクタの番地は 32 bit、IDE は LBA28 まで。MBR で表せる範囲の方が広い。GPT のディスクは EEh で見分けて「扱わない」と出し、書かない。
- NVMe・SCSI・RAID: 的の世代の板に要らない。
- 4096 バイトのセクタだけのディスク: 今の IDE の口が 512 バイト固定。

## 確かめ方

| 内容 | QEMU の pc | 実機 |
|---|---|---|
| 互換の番地の PIO、2 本 × 2 台、ATAPI | 確かめられる | 古いドライブ・CD の待ち |
| MBR の作成と、ほかの道具からの見え方 | 像をホストの道具で見る | BIOS が起動してくれるか |
| バスマスタの転送表・状態 | 確かめられる (MWDMA まで) | UDMA、ケーブルの検出、速さ |
| LBA48 | 大きい像で確かめられる | 137 GB を超えるディスク |
| VT8235 の設定 | 確かめられない | 実機だけ |
| AHCI | QEMU の別の機械 (q35) か、足した AHCI の装置で確かめられる見込み [未] | 後の段 |

## 未確認

1. [未] BIOS が DMA の時間の設定まで入れるか (KM400 の板)。
2. [未] KM400 の実機で IDE が互換の番地で出るか。
3. [未] OS32 の区画の型の番号 (決定待ち)。公の登録の仕組みの有無。
4. [未] QEMU の pc に AHCI の装置を足した時の形。
5. [未] MBR の一次資料。IBM の技術資料は手に入らず、BSD のソースから取った。
6. [未] HPA を BIOS が予約に使う板かどうか。
7. [未] 装置の無いチャネルの読みの値 (QEMU・実機)。
8. [未] バスマスタの動作中が 0 になってから割り込みの印が立つまでの間の長さ。

資料の食い違い: VT8235 の資料は、45h の初期値が一覧の表 (10h) と説明 (20h) で、IDE の Command の初期値も表 (0080h) と説明 (0000h) で違う [10]。どちらも初期値に頼らず読んで使う。

## 出典

1. NetBSD `sys/dev/pci/pciidereg.h` (39e07532) <https://github.com/NetBSD/src/blob/39e07532/sys/dev/pci/pciidereg.h>。番地と IRQ は `sys/arch/i386/conf/GENERIC` (39e07532) の `wdc0`・`wdc1` <https://github.com/NetBSD/src/blob/39e07532/sys/arch/i386/conf/GENERIC> と [10] p. 93
2. SFF-8038i「Bus Master Programming Interface for IDE ATA Controllers」Rev 1.0 <https://pdos.csail.mit.edu/6.828/2018/readings/hardware/IDE-BusMaster.pdf>
3. NetBSD `sys/sys/bootblock.h` (39e07532) <https://github.com/NetBSD/src/blob/39e07532/sys/sys/bootblock.h>、FreeBSD `sys/sys/disk/mbr.h` (release/14.3.0) <https://github.com/freebsd/freebsd-src/blob/release/14.3.0/sys/sys/disk/mbr.h>
4. T13 1410D「ATA/ATAPI-6」Rev 3a (草案)。§5.2.9 INTRQ、§6.7 ケーブル、§6.20 LBA48、§8.15・8.16 IDENTIFY、§8.23 PACKET、§7 レジスタ、§8.46 SET FEATURES、§9.7・9.8 手順 <https://pdos.csail.mit.edu/6.828/2018/readings/hardware/ATA-d1410r3a.pdf>
5. FreeBSD `sys/dev/ata/ata-all.h` (release/14.3.0) <https://github.com/freebsd/freebsd-src/blob/release/14.3.0/sys/dev/ata/ata-all.h>
6. PCI ID Repository `pci.ids` <https://pci-ids.ucw.cz/>
7. Intel「82371FB (PIIX) and 82371SB (PIIX3) PCI ISA IDE Xcelerator」290550-001 (1996-05)、§2.3・§2.7 <https://bitsavers.mirrorservice.org/components/intel/pci/290550-001_82371FB_82371SB_PCI_ISA_IDE_Xcelerator_199605.pdf>
8. FreeBSD `sys/dev/ata/chipsets/ata-intel.c`・`ata-via.c` (release/14.3.0) <https://github.com/freebsd/freebsd-src/tree/release/14.3.0/sys/dev/ata/chipsets>
9. QEMU「i440fx PC」 <https://www.qemu.org/docs/master/system/i386/pc.html>
10. VIA「VT8235 V-Link Client South Bridge」Rev 1.22 (2002-10)、IDE の節 (pp. 93〜97)。bitsavers の写し <https://bitsavers.mirrorservice.org/components/viaTechnologies/>
11. Intel「Serial ATA AHCI Specification」1.3.1、§2.1・§3.1.1・§3.1.2 <https://courses.cs.washington.edu/courses/cse451/21sp/readings/ahci.pdf>
12. NetBSD `sys/arch/i386/stand/mbr/mbr.S` (39e07532) <https://github.com/NetBSD/src/blob/39e07532/sys/arch/i386/stand/mbr/mbr.S>
13. FreeBSD `sys/geom/part/g_part_ebr.c` (release/14.3.0) <https://github.com/freebsd/freebsd-src/blob/release/14.3.0/sys/geom/part/g_part_ebr.c>
14. T13 1572D「BIOS Enhanced Disk Drive Services 3」Rev 3 (草案、2004-11)、§8.6・8.17・8.18・8.24。mbldr の配布の写し <https://sourceforge.net/projects/mbldr/>
