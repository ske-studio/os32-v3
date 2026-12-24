# PC/AT の時刻とタイマ

> 状態: **現行 (2026-12-25)** — PC/AT の 8254・CMOS RTC・TSC・ACPI PM タイマの事実と、OS32 の tick・時計の口への当てはめを持つ。未確認は [未] で示す。

## 要点

- tick は 8254 のカウンタ 0 (IRQ0) で刻む。装置の型は PC-98 と同じで、違うのは番地と入力周波数 (1.193182 MHz の 1 種だけ) である。
- 1000 Hz ちょうどにはならない (1193 分周で 1000.15 Hz)。`tick_clock_config` は周期を分数で受けるので、共通の tick 層は変えずに済む。
- PC-98 の `pit_compute` は 2 種の入力周波数と「100 で割り切れる」事を前提にしている。1,193,182 は割り切れないので、そのままは使えない。
- RTC は CMOS (0x70/0x71) の並列レジスタになる。µPD4990A のビット列の手順は使わず、`ClockOps` の実装を 1 つ新しく書く。
- 細かい時刻は PIT の読み + TSC の較正 (今の形) で足りる。ACPI PM タイマは要らない。

## 3 機種の違い

| 項目 | PC-98 | PowerMac | PC/AT |
|---|---|---|---|
| 物理 tick | 8253/8254 の ch0、1000 Hz (`sys/platform/pc98/pit.c`) | CPU の DEC、1 kHz (`sys/arch/ppc/kernel_dec.c`) | 8254 の ch0、1193 分周 |
| 入力周波数 | 1.9968 MHz か 2.4576 MHz。BIOS の作業域で判別 (`sys/platform/pc98/clock.c`) | Open Firmware の `timebase-frequency` | 1.193182 MHz 固定 (判別は要らない) |
| 番地 | ch0 0x71、ch1 0x3FDB、ch2 0x75、制御 0x77 | なし | ch0 0x40、ch1 0x41、ch2 0x42、制御 0x43 |
| ch1・ch2 の役 | ch1 = ブザー、ch2 = RS-232C のボーレート | なし | ch1 = 昔の DRAM の更新、ch2 = スピーカ |
| 細かい時刻 | PIT の読み、較正が決まれば TSC (`clock_source.c`、`tsc_clock.c`) | time base (`sys/platform/powermac/clock.c`) | PC-98 と同じ形を使える |
| 日付の時計 | µPD4990A、直列、年は 2 桁 (`sys/dev/char/rtc.c`) | PMU / Cuda、1904 年からの秒 (`system.c` の `pm_rtc_date`) | MC146818 互換、番号付きの並列レジスタ、年は 2 桁 |
| 短い待ち (`io_wait`) | 0x5F への書き、約 0.6 µs (`platform_io.h`) | なし | 専用に決める (下の「実装」) |

## ハードウェアの事実

### 8254

| 番地 | 中身 | 出典 |
|---|---|---|
| 0x40 / 0x41 / 0x42 | カウンタ 0 / 1 / 2 のデータ | [2][11] |
| 0x43 | 制御語 (書きだけ) | [2][11] |

- 入力は 14.31818 MHz の 1/12 で、1 目盛りは約 838 ns [2][11]。BSD 2 種はどちらも 1,193,182 Hz を定数に使う [3][4]。
- カウンタ 0 の出力は IRQ0、カウンタ 1 は DRAM の更新の要求、カウンタ 2 はスピーカに出る [2]。カウンタ 1 は触らない。
- カウンタ 2 のゲートと出力はポート 0x61 で扱う。詳しくは [13-power-reset](13-power-reset.md) のスピーカの節。
- 制御語 0x34 は「カウンタ 0、下位→上位、モード 2、2 進」[1]。OS32 が PC-98 で使う値と同じで、そのまま通る。
- カウンタのラッチは制御語 0x00 を書き、下位・上位の順に読む [1]。ラッチを読み切る前に別の読みを挟まない事が前提で、IF=0 で行う。
- モード 3 は 2 ずつ減るので [2]、位置の読みに使えない。BIOS がモード 3 にしている場合があるので、OS32 は起動の時に必ずモード 2 を書き直す。

**分周と誤差** (計算):

| reload | 実周波数 | 1 回の周期 | 補正なしでの 1 日のずれ |
|---:|---:|---:|---:|
| 1193 | 1000.1526 Hz | 999.847 µs | 約 13 秒進む |
| 1194 | 999.3149 Hz | 1000.686 µs | 約 59 秒遅れる |

`tick_clock_config(1193, 1193182)` のように周期を分数で渡せばこのずれは出ない。残るのは水晶の誤差だけになる。

### CMOS RTC (MC146818 互換)

0x70 に番号、0x71 で中身を読み書きする [2][5]。0x70 の bit7 は RTC の番号ではなく NMI の禁止である [2][6]。

| 番号 | 中身 | 出典 |
|---|---|---|
| 0x00 / 0x02 / 0x04 | 秒 / 分 / 時 | [5][6] |
| 0x06 | 曜日 (日曜 = 1) | [5][6] |
| 0x07 / 0x08 / 0x09 | 日 / 月 / 年 (2 桁) | [5][6] |
| 0x0A | レジスタ A: bit7 UIP、bit6〜4 分周 (010 で通常)、bit3〜0 周期割り込みの速さ | [5] |
| 0x0B | レジスタ B: bit7 SET、bit6 PIE、bit5 AIE、bit4 UIE、bit3 SQWE、bit2 DM (1 = 2 進、0 = BCD)、bit1 24/12 (1 = 24 時間)、bit0 DSE | [5] |
| 0x0C | レジスタ C: 割り込みの原因。読むと消える | [5] |
| 0x0D | レジスタ D: bit7 VRT (0 = 時刻と RAM の中身は信用できない) | [5] |

- **読む手順**: UIP が 0 なら、次の更新まで少なくとも 244 µs ある [5]。UIP=0 を待ち、IF=0 のまま日付の 7 本を続けて読む。更新にかかる時間は石で違い、MC146818A の 32.768 kHz では 1,984 µs、M48T86 では 1 µs である [5]。待ちの上限は長い方に合わせ、244 µs と足して約 2.3 ms より長く取る。
- **VRT=0 の意味**: 電池切れとは限らない。MC146818A では電源の監視の線が下がると 0 になり、レジスタ D を読むと 1 に戻る [5]。この形の石では BIOS が先に読めば 1 に戻っているので、OS32 が 1 を見ても時刻が正しい証拠にはならない。0 なら捨て、1 でも月・日・時などの範囲を確かめる。VT8235 では電池の電圧が足りる時に 1 を返す [7]。
- **形式**: レジスタ B の DM と 24/12 を読んでから解釈する。12 時間制では時の bit7 が午後を示す (BCD なら 81h〜92h) [5]。12 AM は 0 時、12 PM は 12 時として直す。
- **書く手順** (FreeBSD の順) [3]: レジスタ B に SET を立てる → 7 本を書く → B を戻す → C を 1 回読んで残りの原因を消す。形式は BIOS の設定のまま合わせて書く。変えると BIOS の側の解釈が崩れる恐れがある [未]。
- **曜日**: OS32 の `ClockDate.wday` は日曜 = 0、RTC は日曜 = 1。1 を足し引きする。

**世紀の番号は機種で違う**:

| 資料 | 番号 |
|---|---|
| FreeBSD `rtc.h` [6] | 0x32 (IBM の慣習) |
| VT8235 [7] | 0x7F。南橋の設定で 0x32 を同じバイトに割り当てられる (初期値は割り当てない) |
| ACPI の FADT の CENTURY 欄 [8] | 表に書いた番号。0 なら世紀の欄は無い |

OS32 は世紀の欄を読まず、書かない形で足りる。`sys_time_set` は 2000〜2039 年だけを受け、PC-98 の `rtc.c` も 2 桁の年を 80 を境に直しているので、同じ直し方で揃う。

**NMI のビット**: 0x70 は PIIX3・PIIX4 では書きだけ [2][11]、VT8235 では読める [7]。今の NMI の状態を読み戻せる前提を置けないので、番号を書く所を 1 か所にし、bit7 の値をそこで決める。

### TSC と ACPI PM タイマ

- TSC の周期は CPU のクロックによる。QEMU でも実機でも起動の時に PIT に対して測る必要がある。今の `tsc_clock.c` は約 200 ms の窓を 5 回取り、ばらつきが 0.05% を超えれば採らず PIT に留まる。
- TSC の進み方は CPU で違う。クロックを変えると速さも変わる物、変えても一定の物、深い待機 (C2・C3) で止まる物がある [12]。OS32 はクロックを変えず、深い待機にも入らないので、前もっての手当てはしない。候補の CPU と QEMU で待機 (`hlt`) の間も進むかは確かめる [未]。
- ACPI PM タイマは 3.579545 MHz の 24 または 32 bit の読むだけのカウンタで [8]、FADT の番地から読む。FreeBSD には読みが乱れる石のための 3 度読みと試験がある [9]。
- **OS32 では使わない**。PIT で同じ役が足り、ACPI の表を読む理由は電源断 (S5) だけに保てる。

**範囲外**: HPET とローカル APIC のタイマは、複数 CPU と新しい機種のための物で、8254 が在る最初の的では要らない。

## OS32 で要る実装

| 要る物 | 今ある口 | 使い回せる物 | 新しく書く物 |
|---|---|---|---|
| PIT の番地と読み書き | `platform_timer_program`、`platform_timer_sample`、`platform_clock_read` (`sys/include/platform_timer.h`) | 口の形、手順 (モード 2、下位→上位、ラッチ) | `sys/platform/pcat` の `timer.c`。番地と、IRQ0 の保留の読み (PIC の番地が違う) |
| 分周の計算 | `pit_compute` (`sys/platform/pc98/pit_math.c`) | 計算の考え方 | 1,193,182 Hz を受け、割り切れない周波数で周期を分数のまま持つ形に広げる。`PIT_CLOCK_DIV` の STATIC_ASSERT と `SYSCLK_*` の 2 択が障りになる |
| tick の進め | `tick_clock_config`、`tick_clock_step` (`sys/hal/time/tick.c`) | そのまま。num=1193、den=1193182 は条件に入る | なし |
| 細かい時刻 | `platform_clock_init/info/read_us` (`sys/hal/time/clock_source.h`) | `pit_time.c`、`tsc_clock.c`、`tsc_math.c` | PC-98 の置き場と名前 (`pc98_tsc_*`、`pc98_pit_read_us`) から、8254 を使う 2 機種の共有の物へ移す |
| RTC | `ClockOps{read_date, cpu_measured, write_date}`、`clock_register` (`sys/hal/time/clock_service.h`) | 登録の口、`wall_time.c` (`sys_time_set` → `wall_time_set_text` → `clock_write_date`) | CMOS の読み書き 1 本。BCD・12 時間制・UIP・VRT。`rtc_read_date` と `rtc_write_date` に当たる 2 つ |
| 起動の時の周波数の判別 | `platform_boot_clock_detect` | 口の形 | 固定の値を返すだけ |
| `io_wait` | `sys/platform/pc98/platform_io.h` | 口の形 | PC/AT の待ち。FreeBSD は RTC の読み書きの間に 0x84 を読む [3]。0x80 台は DMA のページレジスタと並ぶので、使う番号を [06-dma](06-dma.md) と合わせる |

- RTC を読むのは起動の間だけで、その後は tick で進む。PC-98 は `boot.c` の `wall_time_start` と、`kernel.c` の `wall_time_rebase_rtc` の 2 回読む。PowerMac は `wall_time_start` の 1 回。RTC の割り込み (IRQ8) は使わない。
- VRT が 0 の時は、時計が無い機種の `clock_empty_date` と同じく `*date = (ClockDate){0}` を入れて返す。`read_date` は `void` で、呼び手の `wall_time_rebase_rtc` は中身を必ず使うので、何も入れずに戻ると不定の値で時刻が決まる。PC-98 の `rtc_read_date` には失敗を返す道が無い。
- 規模の見積り: 手元の見積り (2026-11-23、推定) では、RAM・IRQ・時刻・双方向の COM をまとめて新規 220〜380 行、共通の直し 180〜320 行。RTC の小さい実装を含む。時刻だけを分けた数字は無い。

今の tick の設計は [tick の決定](../decisions/time/TICK_ARCH_DESIGN.md) と [時刻の設計](../design/kernel/time/README.md) が正典。

## 確かめ方

| 確かめる事 | QEMU の pc | 実機 |
|---|---|---|
| IRQ0 が 1193 分周で来て `tick_count` が 100 Hz で進む | できる。ホストの時計と数分比べる | 数時間のずれで水晶の誤差まで見る |
| RTC の読み | できる。`-rtc base=` で日時を与える [10] | BIOS の設定画面の日時と比べる |
| `sys_time_set` の書き | 同じ起動の中で読み戻す | 電源を切って入れ、残っている事を見る |
| 2 進・12 時間制の形式 | 純関数のホスト試験で足りる | BIOS が選ぶ形式を 1 回控える |
| TSC の較正 | 結果はホストの負荷に左右される | 要る。採否と値を見る |

## 未確認

- [未] 候補の CPU と QEMU で、TSC が待機の間も一定の速さで進むか。
- [未] BIOS の設定した RTC の形式 (BCD・24 時間) を OS が変えた時の BIOS の振る舞い。
- [未] KM400 の実機の世紀の欄の番号。使わない方針なので急がない。
- [未] PC/AT の `io_wait` に使う番地と、その 1 回の時間。

## 出典

1. Intel, *82C54 CHMOS Programmable Interval Timer* — 制御語、モード 2・3、Counter Latch Command。MIT 6.828 の配布の写し (https://pdos.csail.mit.edu/6.828/)
2. Intel, *82371AB PCI-to-ISA / IDE Xcelerator (PIIX4)*, 注文番号 290562 — Table 5 (ISA 互換レジスタ)、§8.8 Timer/Counters。http://www.intel.com/Assets/PDF/datasheet/290562.pdf (Internet Archive の写し)
3. FreeBSD release/14.3.0 `sys/x86/isa/clock.c`、`sys/x86/isa/atrtc.c` — https://github.com/freebsd/freebsd-src
4. NetBSD src 39e07532 `sys/dev/ic/i8253reg.h`、`sys/dev/ic/mc146818reg.h` — https://github.com/NetBSD/src
5. Motorola, *MC146818A Real-Time Clock Plus RAM*、および互換品 STMicroelectronics, *M48T86* — 番地の表、レジスタ A〜D、更新周期。前者は Stanford CS140 (Pintos) の配布の写し (https://web.stanford.edu/class/cs140/projects/pintos/specs/)
6. FreeBSD release/14.3.0 `sys/isa/rtc.h` — `RTC_CENTURY` ほか
7. VIA, *VT8235 V-Link Client South Bridge*, rev 1.22 (2002-10-24) — Port 70/71、Table 9 (CMOS)。手元だけ
8. *ACPI Specification* 1.0b — §4.7.3.3 (PM タイマ)、FACP の CENTURY 欄。https://uefi.org/ (Internet Archive の写し)
9. FreeBSD release/14.3.0 `sys/dev/acpica/acpi_timer.c` — `acpi_timer_test`
10. QEMU, *Invocation* の `-rtc` — https://www.qemu.org/docs/master/system/invocation.html
11. Intel, *82371FB (PIIX) and 82371SB (PIIX3)*, 290550-002 (1997-04) — ISA 互換レジスタの表、§2.5.2 (タイマ)、§2.5.5.2 (0x70)。QEMU の pc の南橋。https://web.archive.org/web/2012id_/http://download.intel.com/design/intarch/datashts/29055002.pdf
12. FreeBSD release/14.3.0 `sys/x86/x86/tsc.c` — `tsc_is_invariant`、C2・C3 の注記
