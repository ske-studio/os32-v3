# kernel/time/ — 設計
> 状態: **現行 (2026-10-31)** — 出所: DEP_DIR_B_DESIGN・DEP_DIR_D2_DESIGN・VER_INFO_DESIGN (D1 で移した)
ソース: `kernel/time/`

### ktime と PC98 clock source

`sys/hal/time/clock_source.h` は tick 周波数と counter 入力周波数を別々に公開する。
共通 `sys/kern/time/ktime.c` は irq_save → platform_clock_read_us → 成功時 clamp → irq_restore → 成功時だけ user 出力の順。
失敗時は出力を触らず、呼出元の IF=0/1 を復元する。`time_clamp` と単調性の保存域・計数は共通側に残る。
`sys/hal/time/tick.c` が tick_count を所有し、x86 ISR の更新順は変えない。

|所有者／文脈|契約|
|---|---|
|sys/platform/pc98/clock_source.c、IF=0、出力は kernel 局所変数|PIT valid/mode/reload 検査、最大3回の sample → tick → decide → us_from。未設定 NOSYS、上限 AGAIN|
|platform/pc98/pit_time.c/.h|time_decide/time_us_from64、退役した time_branch_hits/reset の互換保存域。判定は計数を更新しない|
|sys/platform/pc98/pit.c・pit_math.c/.h|PIT 設定と純粋整数演算。100Hz: reload 19968/24576、period_us=10000|

退役した time_test_feed の保存域と clear は共通側で保持するが、時計の読取りには使わない。
実呼出元・provider の試験は `test_clock_caller.py (旧版 3affd3901cf4)`。保護した出力頁で IF 復元前の書込みも検出する。

### clock_service

時計のnullは0時刻。

### wall_time と time_sync

起動時の RTC と tick_count を基点にローカル時刻を算出する。設定時は暦を検証し、基点と RTC を更新する。time_sync_poll は idle_work で旧 TIME を非同期に問い、成功後 5 分、失敗後 10 秒で再問い合わせする。

### cpu_calibrate

CPU の行の「実測か既定か」は値からは見分けない (正しい実測値が既定の 10000 と同じになりうる)。
「既定の値に落ちたか」(ticks=0 か、計算値が最小より小さくて CALIBRATE_FALLBACK_LPT を使った) を static に記録し、それを返す口 (例 `int cpu_calibrate_used_fallback(void)`)

### 物理 1 kHz と論理 100 Hz

> 出所: TICK_1KHZ・TICK_1KHZ_NEXT・TICK_T123 の確定設計を今のソースと照らして要約 (2026-12-23)。口の形は `docs/decisions/time/TICK_ARCH_DESIGN.md`。

- タイマーの割り込みは物理 1000 Hz (`PIT_IRQ_HZ`、PowerPC は `PM_DEC_HZ`)、公開の tick (`tick_count`・`PIT_HZ`・KAPI) は論理 100 Hz のまま。10 ms を数える所は `tick_count`、1 ms を数える所は `tick_clock_ms` を読む。
- 両者をつなぐのは `tick_clock_step` だけ。周期を num/den 秒で受け、ジフィとミリ秒の端数を持ち越すので、1 ms に割り切れない PIT でもずれない。`tick_count` をほかで進めない。
- 毎 1 ms の口は 2 つだけ: 音の期限の照合 (`tick_fast_set`、持ち主 1 つ) と、ジフィでない周の PCM の補充 (`tick_pcm_set`)。ほかの仕事は 100 Hz の枠 (`tick_register`) に置く。
- **IRQ0 の予算** (`tick_budget.c`): 1 周 120 µs。受信は半分、送信は全部までで、偶数の周は受信、奇数の周は送信に、予算を過ぎても最初の 1 単位を許す。残りは前景に回す。実機の門は IRQ0 の最大 200 µs、IF=0 の最大 800 µs。
- µs 時計 (PC-98) は起動の較正が済むと TSC、済まなければ PIT。約 200 ms の窓を 5 つ採り、端点の費用が 32 µs を超える窓・割り込みを落とした窓を捨て、ばらつきが 0.05 % を超えれば捨てる。2 秒で決まらなければ PIT のまま。切り替わっても値は戻らない。PowerPC は time base を読む。
- 起動ロゴの間は割り込みを止めるので、1 kHz の約束の外。
- 待ちを `get_tick` で空回りしない。Sleep(1) の目標は約 2 ms (Windows と同じ)。winmm 風のタイマは `userland/lib/mmtime` が µs 時計と協調の待ちだけで作り、KAPI を足さない。配るのは配り点 (`mmt_deliver`) だけで、割り込みから callback を呼ばない。

## 索引

- [sys/platform/pc98/pit.c](pit.md)
- [cpu_calibrate](cpu_calibrate.md)
