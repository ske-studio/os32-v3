# 起動の流れの 1 本化: 段 2〜5 の関数の一覧

> 状態: **確定**。全 5 段の実装済み。「今」とスタブの答えは着手時の記録。

- 元: [BOOT_FLOW_DESIGN](BOOT_FLOW_DESIGN.md) §2・§3・§7。基準は c4244714c。
- 決まり: 1 関数 = 1 段。呼び出しの行は呼び手の段が足す。スタブを置くのは「スタブの答え」に値がある行だけで、成功を返さない (int は `OS32_ERR_NOSYS`、void は何もしない)。弱い記号は使わない。宣言は初めから最後の形で置く。
- 「今」の欄: **まだ無い** = 宣言も本体も無い。**形を替える** = 同じ名前の関数があり、引数か中身が変わる。**移す** = 本体を別のファイルへ。
- 略: K = sys/platform/pc98/kernel.c、P = sys/platform/powermac/ppc_kernel.c、Q = sys/platform/powermac/pci_boot_memory.inc、KS = sys/kern/init/kernel_start.c、SL = sys/kern/init/shell_loop.c。

## 1. 機種の口 (宣言は sys/include/platform_boot.h、段 2 の頭で 6 本とも置く)

| # | 宣言 | 置くファイル | 書く段 | 呼び手 (書く段) | スタブの答え | 今 |
|---|---|---|---|---|---|---|
| 1 | `void platform_boot_reserve(void);` | P | 2 | P の platform_boot_machine (2) → KS (3) | 置かない (本体と呼び手が同じ段) | まだ無い |
| 2 | 同上 | K | 3 | KS (3) | 何もしない (段 2 で置く) | まだ無い |
| 3 | `int platform_boot_devices(void);` | P | 2 | P の platform_boot_services (2) → KS (3) | 置かない | まだ無い |
| 4 | 同上 | K | 3 | KS (3) | `OS32_ERR_NOSYS` | まだ無い |
| 5 | `void platform_boot_root_ready(void);` | P | 2 | P の platform_boot_services (2) → KS (4) | 置かない | まだ無い |
| 6 | 同上 | K | 3 | K の platform_boot_services (3) → KS (4) | 何もしない | まだ無い |
| 7 | `void platform_boot_display(void);` | P | 2 | 同上 | 置かない | まだ無い |
| 8 | 同上 | K | 3 | 同上 | 何もしない | まだ無い |
| 9 | `void platform_boot_peripherals(void);` | P | 2 | 同上 | 置かない | まだ無い |
| 10 | 同上 | K | 3 | 同上 | 何もしない | まだ無い |
| 11 | `void platform_boot_finish(void);` | P | 2 | P の platform_boot_run (2) → KS (4) | 置かない | まだ無い |
| 12 | 同上 | K | 3 | K の platform_boot_run (3) → KS (4) | 何もしない | まだ無い |
| 13 | `void platform_boot_irq_controller(void);` | P (mpic.c から移し、実証と MPIC の初期化を入れる) | 2 | P の platform_boot_machine (2) → KS (3) | — | 移す |
| 14 | `int platform_clock_init(u32 tick_hz);` | powermac/clock.c (DEC・標本・VIA を足す)、pc98/clock_source.c (戻り値) | 2 / 3 | P (2) → KS (3) | — | 形を替える |

PC-98 のスタブ 6 本 (2・4・6・8・10・12) は K の末尾に `STUB(S3)` の印を付けて並べて置き、段 3 で本体に替える。段 2 の間は誰も呼ばない。

## 2. 共通の関数

| # | 宣言 | 置くファイル | 書く段 | 呼び手 (書く段) | スタブの答え | 今 |
|---|---|---|---|---|---|---|
| 15 | `void kernel_start(u32 mem_kb);` | KS (宣言は kernel_start.h) | 3 | K の kernel_main (3)、powermac/kernel_boot.c (3) | — | 形を替える (引数なしの 3 局面) |
| 16 | `void boot_stop(const char *why) __attribute__((noreturn));` | KS (宣言は kernel_start.h) | 3 | KS (3)、SL・P・Q (5) | 置かない (戻らない関数に、成功でないスタブの答えが無い。本体を段 3 で置く) | まだ無い |
| 17 | `static void boot_heap_init(void);` | KS | 3 | KS (3) | 置かない | まだ無い |
| 18 | `static void boot_stage(const char *name);` | KS | 5 | KS (5) | 置かない | まだ無い |
| 19 | `int boot_root_start(const struct boot_root_image *image);` | sys/kern/init/boot_root.c | 2 | powermac/root_boot.c (2) | — | 形を替える (`boot_root_mount`・`boot_root_start_registered`・`mount_registered` を畳む) |
| 20 | `void usbp_udelay(u32 us);` | sys/dev/usb/usb_load.c | 2 | ohci.mod (今のまま) | — | 移す (機種ごとの 2 本を消す) |
| 21 | `static inline void services_boot(void) {}` (`OS32_HOOK_KAPI_DB` が 0 の時) | sys/kern/sqlite_engine.h | 4 | KS (4) | — | まだ無い |
| 22 | `static inline void kdebug_load(void) {}` (`PM_LOAD_KDEBUG` が 0 と決まっている時) | sys/kern/module/module.h | 4 | KS (4) | — | まだ無い |
| 23 | `extern const struct shell_loop_ops platform_shell_ops;` | sys/include/shell_loop.h (本体は K と powermac/shell_loop_ops.c) | 4 | KS (4) | — | 名前を替える |
| 24 | `static void shell_display_release(int gui);` | SL | 5 | SL (5) | 置かない | まだ無い (両機種の result の頭の 2 行) |
| 25 | `static void shell_stop(void) __attribute__((noreturn));` (§5 の 3 つの文から選んで `boot_stop`) | SL | 5 | SL (5) | 置かない | まだ無い |
| 26 | `struct shell_loop_ops` の 3 本 (`prepare(int gui, struct gui_fallback *notice)`・`loading(const char *path, int gui, const struct gui_fallback *notice)`・`result(const char *path, int rc, int gui, int streak)`) | sys/include/shell_loop.h | 5 | SL (5) | — | 形を替える (7 本) |

## 3. PowerMac の関数

| # | 宣言 | 置くファイル | 書く段 | 呼び手 (書く段) | スタブの答え | 今 |
|---|---|---|---|---|---|---|
| 27 | `void pm_boot_entry(void);` | P (宣言は sys/arch/ppc/kernel_boot.h) | 2 | P の platform_boot_machine (2) → powermac/kernel_boot.c (3) | 置かない | まだ無い |
| 28 | `static void pci_boot_quiesce(const struct pm_kboot_info *info, const struct ppc_boot_devices *dev);` | Q | 2 | pm_boot_entry (2) | 置かない | `pci_boot_memory` の前半 |
| 29 | `static void pci_boot_reserve(const struct pm_kboot_info *info);` | Q | 2 | platform_boot_reserve (2) | 置かない | `pci_boot_memory` の後半 |
| 30 | `void cpu_delay_us(u32 us);` (宣言は今ある sys/hal/time/cpu_calibrate.h) | powermac/clock.c | 2 | usbp_udelay・atapi.mod・kdebug.bin (2) | 置かない | PC-98 だけに本体 |
| 30-1 | `u32 cpu_loops_per_tick(void);` (宣言は同じ) | powermac/clock.c | 2 | sync_bind.c (今ある) | 置かない (答えは 0 = ループの校正が無い) | PC-98 だけに本体 |
| 31 | `int pm_root_boot(const struct boot_root_image *image);` | powermac/root_boot.c | 2 | P (2) | — | 形を替える (引数 2 つ) |
| 32 | `static int start_media_root(const struct pm_kboot_info *info);` (0 = 載った、ほかは番号) | P | 2 | platform_boot_devices (2) | — | 形を替える (1 = 載った、0 = 無い・失敗) |

## 4. 定数

| 名前 | 置くファイル | 段 | 値 |
|---|---|---|---|
| `PM_BOOT_MEM_KB` | powermac/platform_memory_desc.h | 2 | 16384 (`PPC_BOOT_MEM_KB` と `KBOOT_MEM_KB` を消す) |
| `TICK_IRQ_HZ` | sys/include/memmap.h | 3 | 既定 1000 (`PIT_IRQ_HZ` の改名。PowerMac の `PM_DEC_HZ` と同じ値) |
| `PLATFORM_KHEAP_ARENA_BYTES` | 両機種の platform_memory_desc.h | 3 | PC-98 は 0、PowerMac は `PM_CONSOLE_HEAP_BYTES` |
| `SHELL_RELOAD_DELAY` | sys/include/config.h | 5 | 10 (K から移す) |

## 5. 消える関数 (括弧は段)

`pm_atapi_delay` (2)、機種ごとの `usbp_udelay` 2 本 (2)、`boot_root_mount`・`boot_root_start_registered` (2)、`pci_boot_memory` (2)、`platform_boot_machine` (3)、`kernel_boot_cpu`・`kernel_boot_clock`・`kernel_boot_calibrate`・`kernel_boot_memory`・`kernel_boot_root_ready`・`pc98_boot_clock` (3)、`pm_tick_hz` (3)、`platform_boot_services`・`platform_boot_run` (4)、`boot_platform_run` と 11 点の表・`pc98_boot_bind`・`kernel_shell_loop` (4)、`kboot_stop` (5)、`kernel_shell_fdd_fallback` (5)、ops の `gui_default`・`run`・`failure`・`delay_clear` の機種の実装 8 本 (5)。宣言だけあって本体の無い `platform_boot_clock_detect`・`platform_boot_irq_start` は段 2 で消す。`platform_boot_capture` は PC-98 だけに残り、宣言を段 3 で pc98/boot.h へ移す。
