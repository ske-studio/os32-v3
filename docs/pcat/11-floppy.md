# PC/AT のフロッピー

> 状態: **現行 (2026-12-25)** — この章は FDC の口、1.44MB の媒体の値、今の `fdc.c` のどこが PC-98 の値か、起動 FD の像の形を持つ。未確認は [未] で示す。

## 要点

- FDC の本体は PC-98 と同じ 765 系で、コマンド・結果・SEEK の手順は今の `sys/dev/block/fdc.c` がそのまま使える。
- 違うのは周り: 口の番地、モーターとリセットの口 (DOR)、転送の速さの選択 (CCR)、IRQ 6、8237 の口の番地、既定の媒体。
- PC-98 に無い手順が 2 つ増える。**転送の速さを CCR に書く** (1.44MB は 500 kbps) と、**台を替えるたびに DOR で台とモーターを選び直す**。
- 1.44MB の幾何 (`fdc_geom_144`) と `tools/mkfat12.py` の 1.44MB の形は既に在る。
- 起動 FD は 1,474,560 バイトの素の像でよく、D88 は要らない。
- 起動は BIOS (INT 13h) で読むので、FDC のドライバは起動の後に FD を読み書きする時だけ要る。最初の版では外してよい。

## 3 機種の違い

| 項目 | PC-98 | PowerMac | PC/AT |
|---|---|---|---|
| FDC | µPD765 系 | 無し (USB の FD も作っていない) | 765 系 (82077AA の仲間が板のチップの中に在る) |
| 状態・データの口 | 0x90・0x92 (`FDC_MSR`・`FDC_FIFO`) | — | 3F4h・3F5h [1] |
| モーター・リセット | 0x94 (`FDC_CTRL`)。モーターは全台で 1 つ、準備の線を無視する印 (`CTRL_FRY`) が在る | — | 3F2h (DOR)。モーターは台ごと [1] |
| 転送の速さ | 選ばない。1.44MB に対応するドライブだけ、形式を選ぶ時に 0x4BE (`FDC_IO_3MODE`) へ 1 回書いて回転を切り替える | — | 3F7h (CCR) で選ぶ [1] |
| 媒体の交換の印 | 無し (口を使っていない) | — | 3F7h の読みの bit 7 [1] |
| IRQ | 11 | — | 6 [2] |
| DMA | 8237 の 2 番 | — | 8237 の 2 番 [2]。口の番地とページの口は別 |
| 主な媒体 | 1232 KB (77×2×8×1024、360 回転) | — | 1.44 MB (80×2×18×512、300 回転) |
| 起動の像 | D88 | — | 素の像 |

## ハードウェアの事実

### 口

| 番地 | 読み | 書き |
|---|---|---|
| 3F2h | (同じ) | DOR: bit 1・0 = 台、bit 2 = 0 でリセット、bit 3 = 1 で IRQ と DMA を通す、bit 4〜7 = 台 0〜3 のモーター [1] |
| 3F4h | MSR: 状態 | DSR: 速さとソフトのリセット。使わない [1] |
| 3F5h | データ | データ [1] |
| 3F7h | DIR: bit 7 = 媒体を替えた印 [1] | CCR: bit 1・0 = 速さ [1] |

- DOR の値: 台 0 を回して選ぶと 1Ch、台 1 は 2Dh [1]。READ・SEEK のコマンドの中の台の番号だけでは線が替わらないので、台を替える時は必ず DOR も書く。
- CCR の値: 00 = 500 kbps、01 = 300 kbps、10 = 250 kbps、11 = 1 Mbps。電源投入のリセットの後は 250 kbps [1]。**1.44MB では必ず 0 を書く**。
- 3F6h は IDE の制御の口。FDC の番地は 3F0h〜3F5h と 3F7h と考える [3]。
- 媒体を替えた印がいつ消えるか (媒体を入れてヘッドを動かした時か) は [未]。

### リセットから使えるまで

1. DOR の bit 2 と bit 3 を 0 にし、待ってから bit 2 を 1 に戻し、最後に bit 3 も戻す。FreeBSD の普通の型の道は間に 100 µs を 2 回置く。拡張型 (82077AA など) の道は DOR でなく DSR (3F4h の bit 7) でリセットし、100 µs を 1 回置く [4]。
2. IRQ 6 を待つ。続けて SENSE INTERRUPT を出し、台 0〜3 の印を消す。82077AA の資料と FreeBSD は 4 回 [1][4]。今の `fdc_drain_interrupts` は 4 回の固定ではなく、「もう無い」(ST0 = 80h) が返るまで、上限 4 回で回収する。印が 4 つ在ればどちらも 4 回になるので、そのまま使える。
3. SPECIFY を出す。リセットの後の値は決まっていないので毎回要る [1]。
4. CCR に、選んだ台の媒体の速さを書く。
5. DOR でモーターを回し、台を選ぶ。3.5 インチは回り出しに 300 ms、5.25 インチは 500 ms を見る [1]。
6. RECALIBRATE の後、SEEK・READ・WRITE。SEEK の後は 15 ms 以上の落ち着きを見る [1]。

- 82077AA は CONFIGURE で中の FIFO と、台を順に見る動きを切り替えられる。既定は FIFO 無しの昔の形 [1]。VERSION の返りが 90h なら新しい形 [1]。最初は既定のまま使い、CONFIGURE は出さない。
- SPECIFY の時間は速さで変わる。500 kbps の時、今の値 80h・0Ah は「歩み 8 ms、頭の下ろし 10 ms、DMA を使う」になり [1]、1.44MB でもそのまま使える。250 kbps では 2 倍に延びる [1]。

### 媒体の値

| 媒体 | 幾何 | 速さ | 読み書きの GAP3 | 作成の GAP3 | 出典 |
|---|---|---|---|---|---|
| 1.44 MB (3.5) | 80×2×18×512 | 500 k | 1Bh | 6Ch | [5][6] |
| 1.2 MB (5.25) | 80×2×15×512 | 500 k | 1Bh | 54h | [5][6] |
| 720 KB (3.5) | 80×2×9×512 | 250 k | 20h (FreeBSD)・2Ah (NetBSD) | 50h | [5][6] |
| PC-98 の 1232 KB | 77×2×8×1024 | 500 k・360 回転 | 74h (今の `fdc_geom_2hd`) | — | 今のコード |

- 台の種類は CMOS の 10h に入っている。上の 4 bit が台 0、下の 4 bit が台 1 で、4 = 1.44 MB、2 = 1.2 MB、3 = 720 KB、0 = 無し [7]。PC-98 には無い見分け方。
- 1.44 MB は 1 周 200 ms に 1 トラック 9216 バイトで、片面の速さは毎秒 約 46 KB。PC-98 の 1232 KB (1 周 約 167 ms に 8192 バイト) と近い。
- PC-98 の 1232 KB の媒体を PC/AT の 3.5 インチの台で読むには、360 回転に切り替わる台が要る。300 回転のままでは 1 bit の速さが 約 417 kbps になり、CCR の 4 つのどれとも合わない。台ごとの切り替え方は [未]。

### 8237

- 口の番地と、24 bit の番地の上を入れるページの口が PC-98 と違う (DMA の章)。1 回の転送が 64 KB をまたげない事 ([HW2])、16 MB より下に置く事は同じ (`DMA_PHYS_LIMIT`)。
- 1 MB を超える番地への許可 (PC-98 の 0439h、`dma_above_1mb_raw`) は PC/AT には無い。

## OS32 で要る実装

### 今の `fdc.c` のどこが機種の値か

| 物 | 場所 | PC-98 の値 | PC/AT |
|---|---|---|---|
| 状態・データの口 | `fdc.h` の `FDC_MSR`・`FDC_FIFO` | 0x90・0x92 | 3F4h・3F5h |
| 制御 | `FDC_CTRL` と `CTRL_*`。使う所は `fdc_motor_on`・`fdc_reset`・`fdc_abort_transfer` | 0x94 | DOR。bit の意味が違うので、値の置き換えでなく「台を選んで回す・止める・リセット・転送を切る」の口にする。**台の番号を引数に取る** |
| IRQ | `FDC_IRQ` | 11 | 6 |
| DMA の番号 | `FDC_DMA_CHANNEL` | 2 | 2 |
| 回転の切り替え | `FDC_IO_3MODE`・`fdc_set_media` | 0x4BE | 代わりに CCR へ速さを書く |
| 媒体の見分け | `fdc_boot_media`・`fdc_toggle_media`、`struct fdc_geom` の `daua_high` | BIOS の DA/UA と 05AEh の印。FAT で付ける時に、FDC が誤りの結果を返して読めなければ、もう 1 つの形式を試す | CMOS で分かるのは**台の種類**、BIOS の番号で分かるのは**どの台か**だけ。媒体 (1.44 MB の台に入った 720 KB など) は、利用者の指定か、速さを替えて READ ID を試す読み取りで決める [1] |
| 既定の幾何 | `s_geom` の初めの値、`fdc_geom_2hd`、`FDC_GAP3` ほか | 1232 KB | `fdc_geom_144` |
| 1 MB 超の DMA | `dma_above_1mb_raw` の確かめ | 0439h | 常に許す |
| 短い待ち | `io_wait` | 5Fh | 機種の待ちの口 (時計の章) |
| ヘッダ | `pc98.h` の取り込み | — | 機種の口のヘッダへ寄せる |

### 使い回す物と書く物

| 要る物 | 今ある口 | 使い回せる物 | 新しく書く物 |
|---|---|---|---|
| FDC の本体 | `fdc.c` と `fdc_io.inc`・`fdc_command.inc`・`fdc_transfer.inc`・`fdc_sector_transfer.inc`・`fdc_seek_reset.inc` | コマンド、結果の読み、SENSE INTERRUPT の回収、やり直し | 上の表の値を機種のヘッダへ出す。IDE の `platform_ide_bus.h` と同じ置き方 |
| 判断と先読み | `fdc_decide.c`・`fdc_track.c` | 全部 | トラックの長さが 9216 バイトになる事の確かめ |
| 装置の登録 | `fdc_device.c` の `fd0`・`fd1` | 全部 | 無し |
| 転送の速さ | 無し | `struct fdc_geom` | 速さの欄 1 つと CCR の書き込み。書くのは媒体を替えた時だけでなく、**台を替えて速さが違う時とリセットの後**も。FreeBSD は要求のたびに台を選んでから速さを書く [4] (`fd_select` の後)。OS32 も転送の前に毎回書くのが単純 |
| 台の選択とモーター | `fdc_motor_on` は台の引数が無く、回っている印 (`motor_running`) は全台で 1 つ | 回り出しの待ち | 台 0 → 台 1 の時に DOR を 1Ch → 2Dh と書き直す。媒体の交換が無くても要る。回っている印も台ごとに持ち、初めて回す台だけ待つ |
| 媒体を替えた印 | 無し (先読みは今の決まりで捨てる) | — | 任意。DIR の bit 7 は台が出す交換の線を映すだけ [1] で、線を持たない台もある (FreeBSD は `FD_NO_CHLINE` で外す [4])。消える条件も [未] なので、捨てる時の手掛かりの 1 つに留め、今の決まりは残す |
| DMA | `sys/dev/dma/dma8237.h`・`dma8237_math.c` | 算数と断る規則 | 口の表 (DMA の章) |

幾何と失敗の扱いの設計は [fdc.md](../design/drivers/block/fdc.md)。機種ごとに `fdc.c` を写さず、違いだけを口に出す。

### 起動 FD と D88

- PC-98 の製品は `tools/mkfat12.py` の素の像を `tools/mkd88.py` で D88 にする。D88 は PC-98 のエミュレータの形で、QEMU も実機への書き込みも使わない。
- `mkfat12.py` の `144` の形 (512 バイト × 2880、ルートの欄 192) がそのまま土台になる。
- `boot/boot_fat.asm` の `FD144` は 1.44MB でも **PC-98 の BIOS (INT 1Bh) と PC-98 の番地**を使うので、PC/AT では動かない。FAT12 のたどり方だけを手本に、INT 13h で書く (起動の章)。
- BIOS が起動の番組に渡す台の番号は、FD が 00h、HDD が 80h から [8]。
- 1.44MB の容量は PC-98 の 1232 KB より 約 210 KB 大きい。中身の選び方は PC-98 の FD と同じでよい。

### 範囲外

- USB の FD: 口が違い、FDC のドライバと別の物。
- 2.88 MB・1 Mbps: 台も媒体も手元に無い。
- FD の読み書きだけのための速い転送 (FIFO の調整): 今の速さで足りる。

## 確かめ方

| 内容 | QEMU の pc | 実機 |
|---|---|---|
| 起動 FD (INT 13h) | 確かめられる | 確かめる |
| 読み書き、IRQ 6、DMA 2 番 | 確かめられる | 確かめる |
| CCR の書き忘れ・回り出しの待ち不足 | 失敗しない見込みなので、通っても証拠にしない [未] | 実機だけ |
| 媒体を替えた印 | 像の差し替えで見る | 台ごとの差 |
| 1.44MB の台で 1232 KB を読む | 確かめられない | 切り替わる台が在る時だけ |

PC-98 でも、エミュレータの成功は機構の時間の証拠にならなかった ([fdc.md](../design/drivers/block/fdc.md))。

## 未確認

1. [未] QEMU の FDC が CCR の速さの違いや待ちの不足を失敗にするか。
2. [未] 候補の実機 (KM400 の板) に FD の台が付いているか。
3. [未] PC/AT の 3.5 インチの台を 360 回転に切り替える方法。
4. [未] 媒体を替えた印が消える条件。82077AA の資料は線の値を映すとだけ書く。
5. [未] 82077AA でなく板のチップに入った FDC の、CONFIGURE・FIFO の差。

資料の食い違い: 720 KB の読み書きの GAP3 は FreeBSD が 20h、NetBSD が 2Ah [5][6]。

食い違いではない物: 82077AA の表 5-8 の作成の GAP3 = 54h は、3.5 インチ・512 バイト・**9 セクタ**の例 [1]。18 セクタの 1.44 MB の値はこの表に無く、BSD の 2 つはどちらも 6Ch [5][6]。1.44 MB には 6Ch を使う。

## 出典

1. Intel「82077AA CHMOS Single-Chip Floppy Disk Controller」290166-007 (1994-05)、§2.1 (口)、§5.1.7 (表 5-8 の GAP)、§5.2 (コマンド、表 5-10 の時間)、§8 (使い方)、§9.1 (表 9-2 の PC/AT の番地) <https://mirror.cs.msu.ru/oldlinux.org/Linux.old/study/hardware/Floppy/82077AA_FloppyControllerDatasheet.pdf>
2. FreeBSD `sys/i386/conf/GENERIC.hints` (release/14.3.0) の `fdc.0` <https://github.com/freebsd/freebsd-src/blob/release/14.3.0/sys/i386/conf/GENERIC.hints>、NetBSD `sys/arch/i386/conf/GENERIC` (39e07532) の `fdc0` <https://github.com/NetBSD/src/blob/39e07532/sys/arch/i386/conf/GENERIC>
3. FreeBSD `sys/dev/fdc/fdc_isa.c` (release/14.3.0) の番地の註 <https://github.com/freebsd/freebsd-src/blob/release/14.3.0/sys/dev/fdc/fdc_isa.c>
4. FreeBSD `sys/dev/fdc/fdc.c` (release/14.3.0) <https://github.com/freebsd/freebsd-src/blob/release/14.3.0/sys/dev/fdc/fdc.c>
5. FreeBSD `sys/sys/fdcio.h` (release/14.3.0) の `FDF_*` <https://github.com/freebsd/freebsd-src/blob/release/14.3.0/sys/sys/fdcio.h>
6. NetBSD `sys/dev/isa/fd.c` (39e07532) の媒体の表 <https://github.com/NetBSD/src/blob/39e07532/sys/dev/isa/fd.c>
7. FreeBSD `sys/isa/rtc.h` (release/14.3.0) の `RTC_FDISKETTE` <https://github.com/freebsd/freebsd-src/blob/release/14.3.0/sys/isa/rtc.h>
8. T13 1572D「BIOS Enhanced Disk Drive Services 3」Rev 3 (草案、2004-11) <https://sourceforge.net/projects/mbldr/>
