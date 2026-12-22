# OS32_TIME_DESIGN — os32.time (ホストからの定期の時計合わせ・RTC への書き込み・手動の時刻合わせ)

> 出所: ~/os32-tmp/run/os32-time/DESIGN.final.md (2026-12-21、fable 起草 r1→r2、Opus と sol のレビュー、採否 ADJUDICATION.md、[HW3] の照合 HW3.md、末尾の「確定」節まで) の写し。基点 main 5cb392e。写しと final がずれたら写しを正とする。
> 状態: **受入完了・実機確認待ち (2026-12-22)** — 起動時に RTC を基点にし (PC-98 は起動ロゴの後に読み直す)、ホストの時刻に 5 分ごとに合わせて RTC へ書く。切断中は基点と tick で進む。両機種で同じ `date`、`date -s` で手動設定 (KAPI `sys_time_set`、v106)。ゲストの受入 P0〜P5 は pc98emu 依頼 400・402、実機 Ra266 の R1〜R3・R5 は main 5891106 で合格 (A〜E の差 ±2 秒以内)。R4 は 2026-12-22 に main 1a950e2 で電源を切って入れ直し (ユーザーの操作、切った長さは未計測)、年月日が続き最初の `date` はノートと約 −2 秒。残り: PowerMac 実機の P6 (持越し台帳 OS32-TIME-PPC-P6)。段の状態は票 TASK_NET_HOSTSVC が持つ。

## 1. 範囲と決定

カーネルが「基点の時刻 + tick」で時刻を持つ (`sys/kern/time/wall_time.c`)。起動時に RTC を読んで基点にし、ホストの `TIME` に 5 分ごとに合わせて RTC へ書く (`sys/kern/time/time_sync.c`)。`date -s` は KAPI 1 本 `sys_time_set` で同じ設定の口に入る。PC-98 の RTC (µPD4990A) は読みも書きも直列の命令にする。設定キーは足さない。

| 決定 | 中身 |
|---|---|
| ユーザー決定 | KAPI `sys_time_set` を末尾に 1 本足して v106。周期で RTC へ書く (合うたびに書く)。RTC の電池は「残らない事を前提で運用」(電源断の後の値は合否にしない) |
| PM 決定 | `sys_time` はローカル時刻。時刻の持ち主は基点 + tick で、tick の取りこぼしは補正しない |
| PM 決定 | ホストが届く間の `date -s` は、次の周期 (最長 5 分) でホストの時刻に戻る。問い合わせの途中に合わせた時はその返事ですぐ戻る事もある。止める仕掛けは足さない |
| PM 決定 | PC-98 の読みも直列にする。並列の読みで年が取れないのは前からのカーネルの不具合なので、この段で直す |
| PM 決定 | RTC の書き込みは実機で受け入れる (NP21/W は書き込みを捨てる)。Ra266 の再起動の後に月日時分は続くのに年だけ続かなかった時は、合格のまま持越し台帳に 1 行 (今も年は 2000 と出ていて今より悪くならず、ホストが届けば起動から約 10 秒で直る) |

この設計で変わる物:

| # | 前の姿 | この設計 |
|---|---|---|
| K1 | PowerMac のシェルに `date` が無い (`userland/ppc/sh/profile.h` の `SH_BASE_MINIMAL` が外していた) | `userland/shell/cmd_base.c` の `wday_names`・`cmd_date`・表の行を `#ifndef SH_BASE_MINIMAL` の外へ出す |
| K2 | 時刻を持つ変数が無く、読むたびに RTC を読む | `wall_time.c` を新設し、読み手 3 か所 (`sys_time`・KAPI `rtc_read`・`get_fattime`) を付け替える |
| K3 | RTC に書く口がどこにも無い | `ClockOps.write_date`、`rtc_write_date`、`via_write_rtc` を新設 |
| K4 | ホストの時刻の口は旧い `TIME` の行 | カーネルの定期合わせは `TIME` の行を使う (`hdate` と同じ)。同じ段で `os32.time` の名前をホストの一覧に載せ、`os32.time GET` を `TIME` と同じ経路に読み替えた (ホストの道具の側。今の形は [host_services](../../design/tools/host_services.md) が持つ) |
| K5 | PC-98 の読みは並列の命令。資料では並列は 40 bit で年が無効 | 読みも書きも直列 (§3-4) |
| K6 | `date` は年を `20xx` の形で出し、KAPI `rtc_read` は 2 桁年 | 設定できる年を 2000〜2039 に限り、表示はそのまま |
| K7 | `idle_work` の枠 (`IDLE_WORK_LIMIT`) は 4 | 見回りを 1 本足して PowerMac は 4/4、PC-98 は 2/4。枠は広げない |
| K8 | `userland/cmds/hdate.c` の注記が「RTC は設定できない」のまま | 注記を直す。`hdate` 自体は残す |

捨てた物: slew と PPM の補正 / UTC と offset (時刻はローカルだけ) / 時刻の設定キー (`/etc/system.cfg` に足さない) / 時刻が合うまで他のサービスを止める gate / KAPI を 3 本足す旧い案 (足すのは 1 本) / ALIVE の知らせを契機にする合わせ直し / 往復の遅れの補正 / 合わせた履歴・状態の表示 / カーネルの合わせのための `TIME` の返事の形の変更。

## 2. 振る舞い (利用者から見える物。両機種で同じ)

| 場面 | 両機種の振る舞い | 下の層の違い |
|---|---|---|
| `date` | `2026-12-21 16:11:36 (Mon)`。曜日は年月日から計算した物 | — |
| `date -s 2026-12-21 16:11:36`、`date -s "2026-12-21 16:11:36"` | 時刻を合わせて RTC へ書き、合わせた後の時刻を `date` と同じ 1 行で出す。終了 0 | PC-98 µPD4990A / PowerMac PMU・Cuda |
| 書式・範囲の誤り (19 文字でない、数字や区切りが違う、暦に無い月日時分秒、年が 2000〜2039 の外) | 赤字 `date: invalid date (YYYY-MM-DD HH:MM:SS, 2000-2039)`。時刻は変えない。終了 2 (`SH_STATUS_USAGE`) | — |
| `-s` 以外の引数、`-s` の後が 0 個か 3 個以上 | 赤字 `Usage: date [-s "YYYY-MM-DD HH:MM:SS"]`。終了 2 | — |
| 起動時とホスト合わせ | 起動時に RTC を読んで基点にする。起動直後から 10 秒ごとに `TIME` を問い、合ったら次は 5 分後。合うたびに RTC へ書く。画面には何も出さない | 経路は PC-98 LGY-98・82557 / PowerMac GEM (どちらも link) |
| ホストに届かない時 | 基点 + tick で進み続け、10 秒ごとに問い直す (届かない open はその場で戻る)。表示・待ちは無い | link を持たない構成 (`sys/platform/powermac/host_unavailable.c`) は open が `NOSYS` で同じ扱い |
| 再起動の後 | 最後に書いた RTC から年を含めて続く | NP21/W は書き込みを捨てるのでホストの時計に戻る。QEMU は未確認 |

- 年の範囲の理由: 表示が `20xx` 固定で、PowerMac の RTC は 1904 起点の u32 秒 (2040-02-06 まで)。両機種で同じ範囲にする。GUI の時計 (`userland/gshell/src/taskbar.rs` の `sys_time`)・FAT の時刻印・`cal`・sqlite は読み手の付け替えで同じ時刻になる (個別の変更は無い)。
- 曜日: µPD4990A の曜日は年月日と別に 0〜6 を数える桁で、石は暦から曜日を出さない。両機種とも `wall_time_date` が年月日から計算する。RTC の曜日の桁は書くだけで、読んだ値は表示に使わない (手本も読んだ曜日を捨てる)。
- Ra266 の更新前の観測 (main 189ce3a、並列の読み): `date` は `2000-01-02 23:56:03 (Fri)`、その時のノートは 2026-12-21 17:12:48。秒は進む。年のほかに時分も約 6 時間 43 分ずれていた。並列の読みでも秒〜月は取れるので、石の中身そのものがずれている。読み方は 2 つあり、どちらも同じくらい当てはまる: (a) 石は「26 年 1 月 2 日 (金)」で揃っていて年だけ読めていない (2026-01-02 は金曜。月日がなぜ 1 月 2 日かは不明)、(b) 電池切れなどで石が 2000-01-01 に戻り、そこから数えた。(b) なら直列で読んでも 2000 年と出る。直列にした後の最初の `date` (R1) で見る。

## 3. 部品の境目

流れ: 「`date` (KAPI `rtc_read` の読み・`sys_time_set`)」「ホストの `TIME` (`time_sync.c`、idle_work)」「`sys_time`・`get_fattime`」→ `wall_time.c` (基点 + tick) → clock_service (`read_date`・`write_date`) → `sys/dev/char/rtc.c` / `sys/dev/macintosh/via.c`。

- 時刻の持ち主は `wall_time.c` だけ。clock_service は装置の読み書きのままで値を持たない。
- RTC を読むのは起動時。PC-98 は起動前半とスプラッシュ後の 2 回、PowerMac は 1 回 (ほかに `sys/platform/pc98/boot_token_pc98.c` が起動の印の種に `rtc_read` を使う)。書くのは時刻を設定した時だけ。
- 設定の入口は `wall_time_set_text` の 1 つ。ホストの返事と `date -s` が同じ 19 文字の書式なので、解析と範囲の確かめは 1 本。
- 使う既存の口: `tick_count` (`sys/hal/time/tick.c`) と `OS32_TICK_HZ` 100 (`sys/include/kernel_tick.h`、両機種共通)、`idle_work_register` (`sys/kern/idle_work.c`。割り込み許可・IRQ の外で 1 巡ごとに呼ばれる)、`datetime_to_epoch` (`lib/os_time.c`)、`sys/include/platform_host.h` の `platform_host_open`・`_status`・`_read_stage`・`_close` (実体 `sys/net/link_host_api.inc`、カーネルの中からは owner 0)。
- 仕様の要約は [kernel/time](../../design/kernel/time/README.md)・[clock_service](../../design/include/clock_service.md)・[05_drivers](../../05_drivers.md) §5-8、KAPI の表は [KAPI_SPEC](../../KAPI_SPEC.md)。

### 3-1 wall_time (`sys/kern/time/wall_time.h`・`wall_time.c`)

| 名前 | 中身 |
|---|---|
| `WALL_YEAR_MIN` 2000・`WALL_YEAR_MAX` 2039 | 設定できる年の範囲 |
| `wall_base`・`wall_tick` (static) | 基点の時刻 (ローカル、1970 起点の秒) と、基点を取った時の `tick_count`。`rebase` が 2 つを一緒に替える |
| `void wall_time_start(void)` | 起動時に 1 回。`clock_read_date` → `datetime_to_epoch` を基点にし、`idle_work_register(time_sync_poll)` |
| `void wall_time_rebase_rtc(void)` | RTC の日時と現在の tick を基点にする。PC-98 の起動後半でも呼ぶ。RTC へは書かず、見回りの登録もしない |
| `os_time_t wall_time_now(void)` | `wall_base + (tick_count - wall_tick) / OS32_TICK_HZ` |
| `void wall_time_date(ClockDate *)` | 秒から年月日時分秒へ逆算。曜日は `(日数 + 4) % 7` (1970-01-01 は木曜、0 = 日曜) |
| `void wall_time_legacy(RTC_Time *)` | KAPI `rtc_read` の 7 バイト (年は下 2 桁) |
| `int wall_time_set_text(const char *)` | `YYYY-MM-DD HH:MM:SS`。長さ `OS32_TIME_TEXT_LEN` (19)・区切り 5 か所・数字・年の範囲・月 1〜12・日 1〜`month_days`・時分秒の範囲を確かめ、外れたら `OS32_ERR_INVAL` で何も変えない。通れば `rebase` し、`wall_time_date` で曜日つきに直して `clock_write_date`。戻り 0 |

- 読み手の付け替え 3 か所: `sys/kern/sys.c` の `sys_time` は `wall_time_now()` を返す。`sdk/kapi.json` の `rtc_read` の body は `wall_time_legacy` (`rtc_read` の 7 バイトの ABI は変えない)。`sys/fs/fat/fatfs_vfs.c` の `get_fattime` は `wall_time_date`。
- 起動の呼び出し 2 か所: PC-98 は `sys/platform/pc98/boot.c` の `pc98_boot_clock` で `rtc_init()` の次 (時計の登録 `d2_bind.c` はこれより前)。PowerMac は `sys/platform/powermac/ppc_kernel.c` の `platform_boot_services` で、link の見回りの登録の前に `#if KBOOT_SH` の中で呼ぶ。これより前に時刻を読む者は居ない (読み手はアプリの KAPI・FAT の書き込み・sqlite)。PC-98 は `kernel.c` の `platform_boot_services` でスプラッシュと共有ライブラリの初期化を終えた後、`wall_time_rebase_rtc` で再採取する。スプラッシュの IF=0 区間で失う PIT tick ([TICK_1KHZ_DESIGN](TICK_1KHZ_DESIGN.md) D8) を壁時計に持ち越さない。

### 3-2 time_sync (`sys/kern/time/time_sync.c`)

`time_sync_poll` は待たない。1 巡で進めるのは 1 歩で、届かない時の費用は毎巡の比較 1 回と 10 秒に 1 回のその場で戻る open。

| 状態 | 1 巡の動き |
|---|---|
| 問い合わせ無し (`handle < 0`) | `tick_count` が `due` (次に問う tick) に達していなければ戻る。達していれば `platform_host_open("TIME", 4, 0)`。負なら `due` を `TIME_SYNC_RETRY_TICKS` (10 秒) 先へ、成功ならハンドルを持つ |
| 問い合わせ中 | `platform_host_status`。status が 200 でない・長さが 19 でない時は断り。`platform_host_read_stage` で残りを `text` に溜め、19 文字そろったら `wall_time_set_text`。0 なら次は `TIME_SYNC_PERIOD_TICKS` (300 秒) 後、それ以外は 10 秒後。どちらも `finish` が close する |
| 返事待ち (`OS32_ERR_AGAIN`) | そのまま戻る。独自の期限は持たない。来ない返事は link の無音 100 tick の HOSTDOWN で畳まれ、次の行に入る |
| そのほかの負値 (HOSTDOWN・断り) | `finish(TIME_SYNC_RETRY_TICKS)` |

ホストの `TIME` の本文は `tools/host_agent.py` の `strftime("%Y-%m-%d %H:%M:%S")` = ローカル時刻の 19 文字、status 200。

### 3-3 RTC の HAL の口 (`sys/hal/time/clock_service.h`・`.c`)

- `ClockOps` は `{ read_date, cpu_measured, write_date }`。`void clock_write_date(const ClockDate *date)` を足し、登録が無い時の代役は何もしない `clock_empty_write`。
- `ClockOps.read_legacy`・`clock_read_legacy`・`clock_empty_legacy`・PowerMac の `pm_rtc_legacy` は消した (唯一の呼び手だった KAPI `rtc_read` が `wall_time_legacy` に替わる)。`RTC_Time` の型と PC-98 の `rtc_read` は残す。
- 登録: PC-98 は `sys/platform/pc98/d2_bind.c` の `pc98_clock` に `.write_date = rtc_write_date`、PowerMac は `sys/platform/powermac/system.c` の `pm_rtc_clock` に `.write_date = pm_rtc_write`。

### 3-4 PC-98 の直列の読み書き (`sys/dev/char/rtc.h`・`rtc.c`)

命令は直列だけ: C2C1C0 = 111 (`RTC_MODE_SERIAL` 0x07) のまま 4 bit を DI/CLK で送り STB で確定する (52 bit、年が有効)。並列の命令は 40 bit で年が無いので出さない (`rtc_set_mode`・`RTC_MODE_MASK` は消した)。`RTC_MODE_HOLD` 0・`SHIFT` 1・`TIMESET` 2・`TIMEREAD` 3 の値は直列の 4 bit の命令としてそのまま使う。読み: 3 → 1 → 20 µs → 48 bit → 0。書き: 1 → 48 bit → 2 → 0。

| OS32 (`rtc.c`) | 手本 S1 pcrtc.c | ポート 0x20 (`RTC_SET`) に出す値・順・待ち (待ち 1 = `rtc_wait` 約 1.2 µs、手本は DELAY(1)) |
|---|---|---|
| `rtc_serial_bit` | :54-63 `rtc_serialcombit` | 0x07 に DI (bit5) を載せて出す → 待ち 1 → CLK (0x10) を上げる → 待ち 1 → CLK を戻す → 待ち 1 |
| `rtc_serial_cmd` | :65-78 `rtc_serialcom` | 命令の bit0・1・2・3 の順に上を 4 回 → 0x07 → 待ち 1 → 0x0f (STB) → 待ち 1 → 0x07 → 待ち 1 |
| `rtc_serial_byte` | :80-94 `rtc_outb` | bit0 から 8 回。形の差 D1: OS32 は 1 bit に出力 3 回、手本は 2 回。どちらも資料の 1 µs を満たす |
| `rtc_read_48bits` | :96-110 `rtc_inb` を 6 回 | 48 回: 0x33 の bit0 を読む → 0x17 → 待ち 1 → 0x07 → 待ち 2。入れ物は 12 ニブルのまま (手本は 6 バイト) |
| `rtc_read` | :195-221 `pcrtc_gettime` (命令と待ち :201-203、6 バイト :206-213、年 :213-215) | 命令 0x3 (時刻読み) → 0x1 (シフト) → 20 µs → 48 bit。OS32 は続けて 0x0 (保持) を送る。形の差 D5: 保持は計時に触らない (M1 p.7) |
| `rtc_write_date` | :172-193 `pcrtc_settime` | 0x1 → 秒・分・時・日・「月を上 4 bit、曜日を下 4 bit」・年 % 100 (BCD、月は 2 進) → 0x2 (時刻設定) → 0x0 (保持で計時を再開)。形の差 D2: 資料の流れ図は先頭に保持を送るが、手本と同じく送らない (実機 R3 で見る) |
| `rtc_init` | 無い (手本は起動時に命令を出さない) | 0x0 を直列で 1 回 (起動時に石を直列の命令の側へ入れる) |

- 直列と並列を混ぜない: 並列の命令で入れた間、石は年を数えず 2 月を 28 日にする (M1 p.8)。OS32 がポート 0x20 に出す値は全部 C2C1C0 = 111 で、並列の命令を出す関数は残らない。OS32 の外 (起動時の BIOS、0x20 を通している V86 の ROM = `sys/platform/pc98/legacy/v86_io.c`) が並列の命令を出すか、出した時に年の値が残るかは資料に無い。手当ては足さず、実機 R3 で見る。
- 20 µs: 手本と同じくシフトの命令の後に置く (`RTC_TIMEREAD_WAITS` 20 回の `rtc_wait` = 約 24 µs)。時刻読みの確定から最初の読みまでは、シフトの命令の出力 15 回の時間 + 約 24 µs で、資料 (M2 §2.1.3) の 20 µs を超える。`io_wait_n`・`cpu_delay_us` は使わない (後者は校正前に 0 で返る。前者は hal_contracts の io.h の止め具に無い)。
- 年の 2 桁: 書くのは `year % 100` (2000〜2039 → 00〜39)。読みは `rtc_read_date` の `RTC_YEAR_PIVOT` 80 のまま (00〜79 → 2000 年代、80〜99 → 1900 年代) で、OS32 が書いた値は必ず同じ年に戻る。手本の境 (1995、S1 :213-215) には替えない (形の差 D6: どちらも 00〜39 を 2000 年代に読む)。石のうるう年は 2 桁の年が 4 の倍数の年で、2000〜2039 では暦と一致する。
- 割り込みは止めずに書く (手本にも無い。資料は CLK を DC〜500 kHz とし、途中で間が空いてよい)。

### 3-5 PowerMac の書き込み (`sys/dev/macintosh/via.h`・`via.c`、`sys/platform/powermac/system.c`)

- `int via_write_rtc(struct via_controller *v, u32 seconds)`: Cuda は `{CUDA_PSEUDO (1), CUDA_SET_TIME (9), 秒 4 バイト}` の 6 バイト、PMU は `{PMU_SET_RTC (0x30), 秒 4 バイト}` の 5 バイト (長さのバイト無し・返事無し)。秒は上位バイトから。ほかの種類は `VIA_INVALID`。Cuda は返事の 1 フレームを読み捨てる (形の差 D3: 手本は 3 バイト目が 9 の返事を待つ。OS32 は中身を見ず、読み残しは次の `cuda_send` が捨てる)。
- `via_command` の PMU の条件は「1 バイトで RESET_CPU か READ_RTC」または「1 + `RTC_BYTES` バイトで `PMU_SET_RTC`」。`pmu_command` は命令 `out[0]` の後に残りを `pmu_transfer` で 1 バイトずつ送り、返事は `PMU_READ_RTC` の時だけ 4 バイト。割り込みは `PMU_RESET_CPU` 以外で戻す。
- `pm_rtc_write`: `via_write_rtc(&controller, datetime_to_epoch(…) + MAC_RTC_UNIX_OFFSET)`。`MAC_RTC_UNIX_OFFSET` は 1904 → 1970 の差 2082844800。手本 (NetBSD) は UTC の秒を書くが、OS32 はローカル時刻の秒を書く (§1 の決定。装置の手順の差ではない)。2039 年末 + 差は 32 bit に収まる。

### 3-6 KAPI 1 本とシェル

- 足す理由: `date -s` はユーザーランドのシェルにあり、時刻を設定できる既存の口が無い (書ける装置の名前の類も無い)。持ち主の変数と RTC の HAL がカーネルにあるので常駐に置く。
- `sdk/kapi.json` の `api` の末尾に `sys_time_set` (`int(const char *text)`、target `wall_time_set_text`)。版 105 → 106。`sdk/include/os32/os32_kapi_shared.h` に `OS32_TIME_TEXT_LEN` 19。`sys/kapi/kapi_strings.c` の `inputs` に `[KAPI_SLOT_SYS_TIME_SET] = {1, 0, OS32_TIME_TEXT_LEN + 1}` (USER の呼び手の文字列はカーネルへ写してから実体を呼ぶ)。`tools/hwdev_layout.json` の KernelAPI の欄に `sys_time_set`。手順は KAPI_SPEC §3-1 とスキル os32-kapi-add のとおり (生成・版・clean ビルド・指紋の追従)。`build/app.conf` のシェルの min_api は上げない。
- `cmd_date` (`userland/shell/cmd_base.c`): 引数が無ければ表示だけ。`argv[1]` が `-s` でない、または `-s` の後が 1 語・2 語以外なら Usage。2 語の時は間に空白 1 つを入れて繋ぐ。長さが 19 でなければ口を呼ばずに断り、19 なら `g_api->sys_time_set(text)`。0 でなければ断り。通れば続けて今の表示の 1 行を出す。表の行は `{ "date", cmd_date, "[-s DATE]", "Show or set date/time" }`。

## 4. [HW3] 資料と手本

GPL の物 (Linux・QEMU・FDKERNEL) は読んでいない。書き込みの命令の値・送る順・バイトの並びは、PC-98・PMU・Cuda とも手本と違い 0 件。形の差は D1〜D3・D5・D6 (§3-4・§3-5、どれもコードを手本に合わせ直さない)。

| # | 物 | 版・所在 | 許諾 |
|---|---|---|---|
| M1 | NEC µPD4990A DATA SHEET「SERIAL I/O CALENDAR & CLOCK CMOS LSI」 | Document No. IC-1755 (1st edition)、1997-03。p.6 の命令の表、p.7・p.8、図 1・図 2・図 4 | メーカー資料 (要点だけ引く) |
| M2 | NEC µPD4990A User's Manual | IEU-1210、1997-03。§2.1.1〜§2.1.3、§3.1・§3.2 の手順の図 | 同上 |
| M3 | PC9800Bible (docs/hw/ のミラー) | 2-4「カレンダ時計」、4-3「I/O マップ」 | 著作権物 (本文は写さない) |
| M4 | UNDOCUMENTED 9801/9821 Vol.2 (docs/hw/ のミラー) | io_cal、io_syste | 同上 |
| S1 | FreeBSD sys/pc98/cbus/pcrtc.c | stable/11、このファイルの最後の commit 56436510eb3b74961d4e85d9651c18c7cfe2bdcc (2008-04-19) | :2 `Copyright (c) 2008 TAKAHASHI Yoshihiro`、:5-12 BSD 2 条項、:14-24 免責 |
| S2 | FreeBSD sys/pc98/cbus/cbus.h | 同じ枝。:51 `IO_RTC 0x020` (定数 1 個の確認だけ) | :2 `Copyright (c) 1990 The Regents of the University of California.` |
| S3 | NetBSD sys/arch/macppc/dev/pmu.c | trunk、rev 1.47 (commit 502ea808690959ec5e83e98dd5e766e34b70ac5d)。表 :160-193 (:167)・:196-229 (:203)、`pmu_send_byte` :474-489、`pmu_send` :508-565、差の定数 :714、`pmu_todr_set` :746-757 | :4 `Copyright (c) 2006 Michael Lorenz`、:7-14 BSD 2 条項、:16-26 免責 |
| S4 | NetBSD 同 pmuvar.h | rev 1.11 (commit fda4b185f04510830e86f019840063e9a24ff0fe)。:40-41 `PMU_SET_RTC 0x30`・`PMU_READ_RTC 0x38` | :2-25 S3 と同じ見出し (BSD 2 条項) |
| S5 | NetBSD 同 cuda.c | rev 1.35 (commit 9a7837e43ccf1bd8ac183b8dd7b51317930ee0c0)。`cuda_todr_handler` :773-803、差の定数 :805、`cuda_todr_set` :846-867 | :4 `Copyright (c) 2006 Michael Lorenz`、:7-14 BSD 2 条項、:16-26 免責 |
| S6 | NetBSD 同 cudavar.h | rev 1.5 (commit fda4b185f04510830e86f019840063e9a24ff0fe)。:35・:47 (`CUDA_PSEUDO` 1 と `CMD_WRITE_RTC` 9 の定義) | :2 `Copyright (c) 2006 Michael Lorenz`、:5-12 BSD 2 条項 |
| N1 | NP21/W io/upd4990.c (試験の場の振る舞い。手本ではない) | ~/np21w-src 80cc58c、src/io/upd4990.c :11-92。並列と直列を分けずに 48 bit を返し (:40-47)、時刻設定は捨てる (:36-38) | NP2 developer team (BSD 形) |

資料 (M1〜M4) から取った要点:

- I/O 0x20 の出力は bit5 DI・bit4 CLK・bit3 STB (0 → 1 で確定)・bit2-0 C2〜C0。読みは 0x33 の bit0。
- 並列の命令 (C2C1C0) は 000 保持・001 シフト・010 時刻設定・011 時刻読みで、シフトレジスタは 40 bit、年は無効 (うるう年・年の繰り上がりも無い)。111 で直列の命令に切り替わる。
- 直列の命令は C2C1C0 = 111 のまま 4 bit (0000 保持・0001 シフト・0010 時刻設定・0011 時刻読み) を下位から CLK の立ち上がりで入れ、STB で確定する。命令 4 + データ 48 の 52 bit で、年が有効。
- データは下位から 1 秒・10 秒・1 分・10 分・1 時・10 時・1 日・10 日・曜日 (0〜6)・月 (16 進 1〜C)・1 年・10 年。月のほかは BCD。
- 時刻設定で止まった計時は、保持・シフト・時刻読みの命令で再開する。時刻読みの後は 20 µs 待ってから移す。DATA IN の前後・STB の幅・保持は各 1 µs 以上、CLK は 500 kHz まで。
- 9821 の後期の機種は µPD4993A (4990 互換のモード) で、Ra266 は資料の表に無い。

資料と手本で確かめられなかった物 (実機 R1〜R5 の結果で代える): µPD4993A の資料 (互換のモードでの 40/52 bit と年の扱い)、Ra266 の石の型番、並列の命令を出した時に年の値が残るか、PC-98 の BIOS が並列・直列のどちらで読むか。PMU・Cuda はメーカー資料が公開されておらず、根拠は NetBSD の実装だけ。

## 5. 大きさとビルド

- 実測 (2026-12-21、実装の前後): PC-98 の kernel.bin +1,984 B (vmkernel.lz4 +1,308 B、起動 FD の空きは 1 KB 減)、PowerMac の PPCKERN.ELF +440 B。PC-98 の sh.bin は変わらない。上限 (vmkernel.lz4 の公開上限、PC-98 の起動 FD の空き 64 KiB 以上、PowerMac の配信ローダ 128 KiB) には触れない見込み。
- KAPI を足すので PC-98 は `make clean` → `make all`、PowerMac は `build/out/ppc-powermac` を消してから `make ARCH=ppc PLATFORM=powermac all`。
- 新しいソース 2 本の登録は `build/sources/common.mk` と `build/sources/order.mk` (`sys/kern/time/time_math.c` の次)。

## 6. 触った既存の検査と固定

| 検査・固定 | 触り方 |
|---|---|
| `hal_contracts` の登録の見張り (`tests/infra/hal_contracts.py`) | `ClockOps` の関数の欄 (`cpu_measured` を除く) が全部登録済みかを自動で見る。欄は `read_date`・`write_date` の 2 つになり、両機種が `write_date` を登録しないと落ちる |
| `hal_contracts` の PC-98 の RTC の期待 (`tests/support/hal_pc98.c`) | `rtc.c` を組む検査はここだけ。偽の `inp` は呼ばれるたびに次の bit を返す 48 個の列 (2026-05-17) で、直列の読みも 1 回の読みで `inp` をちょうど 48 回呼ぶので、年月日の期待 (`RTC_YEAR_PIVOT` の変換を含む) はそのまま通る。`outp`・`io_wait` は空の止め具のまま。`read_legacy` の照合だけ消した。7 バイトの写し (2 桁年) の照合は A1 (`wall_time_legacy`) へ移った |
| `hal_contracts` の PowerMac (`tests/support/hal_powermac.c`) | `legacy` の照合を消し、偽の `via_write_rtc` と A8 の照合を足した。組む物に `lib/os_time.c` |
| `kapi_sync`・`kapi_abi`、HWDEV・FEP の指紋 | 末尾追加だけなので固定の直しは無い。生成物・KAPI_SPEC の表・`tests/registry.config_sources.toml` を再生成 |
| `pc98_loop_mount` (`tests/support/fixtures/loop_mount/devices.S`) | 使わない止め具の名前を `clock_read_date` から `wall_time_date` に替えた |

## 受入と試験

段は 1 つ (分けると途中の像で `date -s` が動かず、受入が利用者の入口を通らない)。

### host の検査 (`os32_time`・`hal_contracts`)

| # | 受入 | 試験 | 変異 (old → new) |
|---|---|---|---|
| A1 | 起動時に RTC が基点になり、tick で進む。日付と曜日が合う | kernel.c: 偽の RTC を 2026-05-17 10:20:30 にして `wall_time_start` → `wall_time_now` == 1779013230、`tick_count += 250` で +2、`wall_time_date` が同じ年月日時分秒と wday 0、`wall_time_legacy` の year が 26・month 5・day 17・wday 0、`idle_work_register` に `time_sync_poll` が 1 回 | wall_time.c `(tick_count - wall_tick) / OS32_TICK_HZ` → `(tick_count - wall_tick)` |
| A1b | 再起動後、起動中の tick 欠落が壁時計に残らない | kernel.c: 初回採取の後 RTC は 8 秒、tick は 2 秒分進み、再採取で RTC と一致する。さらに 100 tick で +1 秒。書き込み無し、見回り登録は 1 回 | wall_time.c: 最初の基点だけ採取する |
| A2 | 設定すると時刻が替わり RTC へ書く | kernel.c: `wall_time_set_text("2026-12-21 16:11:36")` == 0、now == 1797869496、偽の `write_date` が 1 回で 2026/12/21 wday 1 16:11:36 | wall_time.c `clock_write_date(&d);` → `(void)d;` |
| A3 | 誤った書式・範囲は断り、時刻も RTC も変えない | kernel.c: `2026/12/21 16:11:36`・`2027-02-29 00:00:00`・`2040-01-01 00:00:00` が `OS32_ERR_INVAL` で now と書き込みの回数が不変。`2028-02-29 00:00:00` (1835395200) は通る | wall_time.c `dd > month_days(y, mo)` → `dd > 31` |
| A4 | ホストに合わせ、合ったら 5 分後、合わなければ 10 秒後に問う | kernel.c: 偽の `platform_host_*`。open が HOSTDOWN → 999 tick 後まで open 無し、1000 tick で 2 回目。open 成功 → status が AGAIN の間は待つ → 200・19 と本文 `2030-01-02 03:04:05` → now == 1893553445、close 1 回、次の open は 30000 tick 後 (29999 では無し) | time_sync.c `== 0 ? TIME_SYNC_PERIOD_TICKS` → `== 0 ? TIME_SYNC_RETRY_TICKS` |
| A6 | `date`・`date -s` の引数と断り | shell.c を `-DSH_BASE_MINIMAL=1` で 1 回組む。偽の KAPI で: `date` は `rtc_read` 1 回で終了 0。`date -s 2026-12-21 16:11:36` (2 語) と 1 語の両方で `sys_time_set` に `2026-12-21 16:11:36` が渡り終了 0。偽の口が INVAL → 断りの kprintf 1 回で終了 2。18 文字は口を呼ばずに終了 2。`date -x`・`date -s`・`date -s a b c` は Usage で終了 2 | cmd_base.c `text[n] = ' ';` → `text[n] = '_';` |
| A8 | PowerMac の RTC に 1904 起点の秒を渡す | hal_contracts (`tests/support/hal_powermac.c`): `clock_write_date` (2026-12-21 月 16:11:36) で偽の `via_write_rtc` の秒 == 3880714296 | system.c `+ MAC_RTC_UNIX_OFFSET);` → `+ 0);` (構成 powermac) |
| A9 | 利用者の入口 (ゲストと実機)。KAPI の口と PC-98 の直列の読み書きの受入はここ | 下の P0〜P6、R1〜R5 | — |

- 変異は 7 本 (`os32_time` に A1〜A4・A1b・A6 の 6 本、`hal_contracts` に A8 の 1 本)。`tests/system/os32_time.py` は失敗を `os32_time kernel failed at line N`・`os32_time shell failed at line N` で出す (fixture は `return __LINE__`)。
- kernel.c (`tests/support/fixtures/os32_time/kernel.c`) は `wall_time.c`・`time_sync.c`・`sys/hal/time/clock_service.c`・`lib/os_time.c`・`sys/kern/kstring_c.c` を実物のまま繋ぐ。fixture が持つのは `tick_count`・偽の `ClockOps`・`idle_work_register`・`platform_host_open/status/read_stage/close` だけ。shell.c (同じ置き場) は `cmd_base.c` を取り込む。
- PC-98 の直列の線の順 (`rtc.c`)・PMU と Cuda の線の順 (`via.c`) は host では見ない (I/O の包みは [POLICY_DEV](../../POLICY_DEV.md) §6 の表で試験不要)。PC-98 の RTC の書き込みは NP21/W が捨てる (N1) ので、直列の読み書きの合否は実機 Ra266。試験のためだけの公開の口・製品の経路の記録は足していない。
- 関門: `os32_time` は environment python・host local・gates push と main。`hal_contracts` は pc98 が push、ppc の構成は週次。ほかに `kapi_sync`・`kapi_abi`・`input_kbd_diag`・`pc98_loop_mount`・lint。

### ゲストの受入 (スキル os32-emu-remote で pc98emu へ。候補の CI の配布物、LGY-98 の link と host_agent.py)

保存物は各手順の画面の文字と host_agent の記録。

| # | 手順 | 期待 |
|---|---|---|
| P0 | host_agent を止めたまま起動して `date` | NP21/W の時計 (今の像の `date` と同じ。既定は動かしている機械の時刻) ±2 秒で年・月日・時分秒が合い、曜日が暦どおり。直列にしても今と同じ日時が読める事の確かめはこれだけ (NP21/W は並列と直列を分けずに 48 bit を返す、N1) |
| P1 | host_agent を起こして起動し `date` | ホストの時刻 ±2 秒、書式どおり |
| P2 | host_agent を止める → `date -s 2031-02-03 04:05:06` | 出た行が `2031-02-03 04:05:06 (Mon)`。10 秒後の `date` が 04:05:16 ±2 秒 |
| P3 | `date -s 2031-02-30 00:00:00`・`date -x` | §2 の文言。直後の `date` は P2 の続き |
| P5 | host_agent を起こす | 30 秒以内に `date` がホストの時刻 ±2 秒に戻る (10 秒ごとの問い直し) |
| P6 | host_agent を止めて `date -s 2031-02-03 04:05:06` → 再起動 → `date` | NP21/W の時計 (書き込みを捨てるので 2031 年にならないのが期待) |

- PowerMac (QEMU mac99 の Cuda と `via=pmu`、os32powerpc へ): P1〜P5 を同じ文言で。P6 は結果を記録するだけ (QEMU が書き込みを保つかは未確認。合否にしない)。
- PowerMac 実機の P6 (手で合わせる → 再起動で年を含め続きか → ホストで戻す → 再起動) は持越し台帳に 1 行。PMU・Cuda の書き込みの線は実機でしか確かめられない。

### 実機 Ra266 の受入 (スキル os32-realhw-update の後に os32-realhw-check でノートへ。実機の操作は個別承認)

保存物は各手順の `date` の行とノートの時刻。合否は R2・R3・R5。

| # | 手順 | 期待 |
|---|---|---|
| R1 | ノートの host_agent を止めて起動 → `date` を記録 | 直列の読みの最初の値 (更新の前は `2000-01-02 23:56:03 (Fri)`)。年が 2000 以外で出るか、月日が前と同じ並びで続いているかを見る。合否にしない。2000 のまま出たら §2 の (b) (石が戻った側) と読む |
| R2 | `date -s 2031-02-03 04:05:06` | 出た行が `2031-02-03 04:05:06 (Mon)` |
| R3 | host_agent を止めたまま `reboot` → `date` | 2031-02-03 04:0x の続き (年・月日・時分、曜日 Mon)。直列の書き込みと読み、BIOS を通った後の年、先頭の保持が無くても書ける事 |
| R4 | 電源を切って 1 分おいて入れる (host_agent は止めたまま) → `date` を記録 | 電池しだいなので合否にしない |
| R5 | host_agent を起こす → `date` → host_agent を止めて `reboot` → `date` → host_agent を起こして終わり (ホストで戻す) | 30 秒以内にノートの時刻 ±2 秒。再起動の後は年月日を含めてノートの時刻の続き |

- R3・R5 で月日時分は続くのに年だけ続かなかった時は、合格のまま持越し台帳に 1 行 (§1 の PM 決定)。

## 7. 前提外と残る物

- 前提外として手当てを足さない: RTC の年が 2000〜2039 の外の時の表示 (今と同じ。ホストか `date -s` で直る) / PowerMac の起動時の診断の `TIME` (残す) / 文字列 KAPI の確保の失敗 (既存の規則) / シェルの min_api (上げない) / 非 EXEC の像の `sys_time` (変わらない)。
- `os32.time` の名前をホストの一覧に載せて Rust の `os32_host_time` (`os32.time GET` を送る) を通す件は、同じ段に入れた (`tools/host_services.py`・`tools/host_agent.py`、検査 `host_agent_midi`)。カーネルの合わせは今までどおり `TIME` を使う。
- 持越し台帳に置く行: PowerMac 実機の P6。Ra266 で年だけ続かなかった時の 1 行。
