#ifndef OS32_KERNEL_START_H
#define OS32_KERNEL_START_H
/* カーネルの入口の骨格。機種に依らない 1 本 (sys/kern/init/kernel_start.c)。
 *
 * 各機種の入口から割り込み禁止の前景で 1 回だけ呼ぶ。戻らない。
 * PC-98 は kernel_main から入り、局面 1 で例外入口とページングを準備する。
 * PowerMac は ppc_kernel_real_start で両方を準備してから入る (IR=DR=1、EE=0)。
 *
 * kernel_start が三局面の順とサービス開始直前の割り込み許可を受け持つ。
 * 各機種がローダの情報を保持し、各局面を実装するので、ここには引数が無い。 */
void kernel_start(void) __attribute__((noreturn));

/* 局面 1: 時計と割り込み制御器を準備し、割り込みを許可できる状態で返す。
 * PC-98 は cpu_calibrate の直前に初めて許可する。PowerMac は禁止のまま返す。 */
void platform_boot_machine(void);
/* 局面 2: kernel_start の _enable() を経て割り込み有効でサービスを開始する。
 * この許可は PC-98 では再度、PowerMac では初回。 */
void platform_boot_services(void);
/* 局面 3: シェルの有無にかかわらず進む。通常は戻らず、戻れば kernel_start が停止する。 */
void platform_boot_run(void);

#endif
