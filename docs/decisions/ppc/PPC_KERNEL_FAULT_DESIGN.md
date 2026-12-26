# PowerMac のカーネル内の例外の扱いを PC-98 に揃える

> 状態: **実装済み (2026-12-26)** — 出所: Fable 起草、Opus と sol の並列レビュー、別の Opus の採否、PM が反映。
> 決め (PM): 割り込みの中の例外は停止のまま (trap の枠が 1 つ、物理寄りの理由)。`state == RUNNING` の条件は残す。ポンプの busy が残る件は両機種の共通の不具合として台帳へ。

目的: アプリの syscall の処理中にカーネルで例外が起きた時、PC-98 と同じにアプリだけを終わらせる。止まる時・畳む時は、理由をログと画面の両方に出す (変更前の PowerMac はログだけで、直列の無い G4 では無言で止まって見える)。

## 1. 文脈ごとの扱い
| 文脈 | 扱い (両機種で同じ) |
|---|---|
| アプリの実行中、syscall の処理中 (WM の callback・部品の中も) | そのアプリだけ kill、終了値 139。画面には出さず、ログに 1 行 |
| フォントの守りの中、カーネルの SQLite の中 | 理由を出して停止 |
| syscall の外で nest > 0 (シェル自身、GUI のポンプ) | 理由 + ` >> Returning to shell...` を出し、今の ID を畳む |
| nest = 0 (起動中) | 理由 + ` System halted.` で停止 |
| 停止のまま残す (PowerMac) | 割り込みの中 (PR=0 から入った物は枠が取れず無表示)、0x200、PR=0 の 0xc00、畳んでいる最中の再例外 |

## 2. 形 (段は 1 つ。x86 のソースと像は変えない)
- `sys/arch/ppc/kernel_trap.c`: `ppc_trap_dispatch` が呼ぶ `resident_fault` の型を `(struct ppc_frame *, u32 reason)` に。PR=0・`!kctx_irq_depth` の条件に 0x800 を足す。PR=1 の 0x800 の sink の呼び出しを消す。`ppc_user_fault_kill(f)`。
- `sys/platform/powermac/exec_boot.c` の `kernel_fault(f, reason)` (addr は 0x300 = dar、0x400 = srr0、他は 0):
```c
if (exec_font_guard_active()) font_guard_fault(f->vector, f->srr0, addr);
#if OS32_HOOK_KAPI_DB
if (sqlite_engine_active) sqlite_engine_fault(f->vector, f->srr0, addr);
#endif
AppSlot *a = appslot_get(appslot_cur());
if (exec_nest_level <= 0 || !a || a->state != APP_STATE_RUNNING) return;  /* 停止は呼び手 */
if (!ring3_in_syscall) pm_trap_report(f, reason, " >> Returning to shell...", 0);
__builtin_memcpy(a->jmpbuf->opaque + PPC_JMP_BUSY_OFFSET, &f->busy, sizeof(f->busy));
ppc_trap_onfault_clear();
if (ring3_in_syscall) ppc_user_fault_kill(f);
exec_fault_recover();
```
  今の owner・depth・世代・`!as` の条件は消す (PC-98 に無く、切り替えの途中で止まり方が変わる)。
- `sys/arch/ppc/user_fault.c`: `ppc_user_fault_kill(const struct ppc_frame *f)`。kprintf だけで `[ring3] exception (PR=1 / syscall) vec= PC= addr=[ (in WM)] -> kill app`、その後は今のまま。
- `sys/platform/powermac/ppc_kernel.c`: `pm_trap_report(f, reason, status, halt)` = 今の 2 行 + status をログへ、次に (文字端末のある像だけ) `pm_console_fault("FATAL trap", vector, srr0, addr, status, halt)`。`ppc_trap_fatal_sink` = `pm_trap_report(f, reason, " System halted.", 1)`。1 行目の文言は変えない。
- `sys/platform/powermac/console_text.c`: `pm_console_fault(title, vector, pc, addr, status, halt)`。`pm_text_was_up` が 0 なら戻る。halt なら `of_fb_leave_palette()`。行 0 = title と 16 進 3 つ、行 1 = status を、`kcg_file_api.read_ank` の 8x16 で `fb_va` へ byte 書き (`PM_RH_TOP` から、幅で打ち切り、色は `pm_rh_full_colors`)。lock・確保・fbcon は使わない。ログが先、画面が後。
- `font_guard_fault` (`Font fault - system halted` + `[font] fault vector= PC= addr=`) と `sqlite_engine_fault` (`SQLite fault vector= PC= addr=`、DB 有りの時だけ) を `sys/platform/powermac/exec_boot.c` に。割り込みを止め、ログ → `pm_console_fault(…, 1)` → `arch_cpu_stop`。
- `build/sources/hooks.mk`: `HOOK_font_guard = $(FEATURE_EXEC)`。
- BSD との違い: NetBSD・OpenBSD の powerpc の trap は、カーネル内の DSI を pcb_onfault へ返し、無ければ panic する。OS32 は syscall の印でアプリを畳む (PC-98 と同じ)。

## 3. 試験
`ppc_link_session` に足す。`userland/ppc/fault.c` は引数があれば `api->exec_run("p3-kfault")`、`tests/support/fixtures/ppc_link/flow.inc` の `__wrap_exec_run` は `p3-kfault` で 0x80000 を読み (DSI、spill から trap への写し替えを通す)、`p3-font` で `exec_font_guard_run` の中の `trap`。
- `/bin/fault.bin k` → `fault_kill_count` +1 (「kernel fault killed no app」) → 直後に tick が進む (「trap slot retained」) → `echo $?` = 139、世代は同じ、その区間に `FATAL trap` が無い。
- 今の `p3-fault` に ` >> Returning to shell...` を足す。`p3-font` は late の回の最後。`ppc_boot` の neg1 は TRAP の行の後に ` System halted.` を待つ。
- 変異 2 本 (`sys/platform/powermac/exec_boot.c`): BUSY の memcpy を消す →「trap slot retained」。最後の `if (ring3_in_syscall)` を `if (0)` に →「kernel fault killed no app」。
- 追従: registry の sources に exec_boot.c、collection_contract、`tests/support/fixtures/ppc_mcheck.c` と `sys/arch/ppc/kboot_unavailable.c` の stub、`build_sources --gate weekly`、PowerMac の全構成のビルド。常駐の増えは map で測る。

## 4. 両機種で同じ受入
シェルで `faultprobe 2` → `echo $?` が 139 → `ver`。syscall の中の例外は製品では起こせないので、PC-98 は自己試験、PowerMac は §3 で見る。停止の画面は、QEMU で GUI 中に 1 回見る。
