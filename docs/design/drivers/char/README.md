# drivers/char/README — 設計
> 状態: **現行 (2026-10-31)** — 出所: DEP_DIR_D2_DESIGN (D1 で移した)
ソース: `drivers/char/README`

### rtc

- `sys/dev/char/rtc.c` の 154 行 の公開関数 `rtc_read_date` は `rtc_read` を 1 回呼び、2 桁年を補正して `ClockDate` に変換する。BCD・ビット送受信もドライバ内に置く。旧 ABI の 7 バイトの読み出しには `rtc_read` を使う。
- PC-98 の `sys/platform/pc98/d2_bind.c` の 14 行 は `rtc_read_date`・`rtc_read` と、保存済み CPU 校正結果を返す `pc98_cpu_measured` を `ClockOps` にまとめて登録する (`sys/platform/pc98/d2_bind.c` の 84 行)。
- 共通の `ver_collect` は `clock_cpu_measured` を使う (`sys/kern/ver_collect.c` の 16 行)。時計提供者が計測コールバックを持たない場合は 0 を返す (`sys/hal/time/clock_service.c` の 20 行)。PC-98 は校正値に応じて measured / default を表示し、PowerMac はコールバックを提供しない。

- [serial_plan](serial_plan.md)
