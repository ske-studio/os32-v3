/* **`noinline` はカーネルの予算のため** (票 TASK_HAL_WIRING、A+B 合流後に
 * 残り 1.2KB まで詰まった)。-O2 はこの 6 行を呼び出し 194 か所すべてに
 * 展開していて、それだけで 6KB を食っていた。自己診断は起動時に 1 回しか
 * 走らないので速度は要らない。判定そのものは 1 バイトも変わらない。
 * (同じ理由の先例: sys/platform/pc98/time/cpu_calibrate.c の nop_loop) */
void __attribute__((noinline)) check(int cond, const char *name)
{
    if (cond) {
        kdi_kselftest_count(1);
    } else {
        kdi_kselftest_count(0);
        kprintf(0xC1, "[selftest] FAIL: %s\n", name);
    }
}

#include "kselftest/con_sink_render_gate.inc"
#include "kselftest/kbd_inject.inc"
#include "kselftest/gfx_owner.inc"
#include "kselftest/bootlog.inc"
#include "kselftest/fd_redirect_access_guard.inc"

#ifdef KST_HAS_CALIBRATION_AND_USER_MEMORY
#include "cpu_calibrate_math.h"
#include "kselftest/cpu_calibrate.inc"
#include "kselftest/ring3_wm_guard.inc"
#endif
#include "kselftest/time_now.inc"
#include "io.h"
#include "kselftest/pool_model.inc"
#include "kselftest/appmem.inc"
#include "kselftest/unicode.inc"

int kselftest_run(void)
{
    kdi_kselftest_reset();
    platform_selftest();
    test_con_sink_render_gate();
    test_kbd_inject();
    test_gfx_owner();
    test_bootlog();
#ifdef KST_HAS_CALIBRATION_AND_USER_MEMORY
    test_cpu_calibrate();
    test_ring3_wm_guard();
#endif
    test_time_now();
    test_fd_redirect_access_guard();

    if (ksel_fail == 0) {
        kprintf(0xA1, "[selftest] %d/%d passed\n", ksel_pass, ksel_pass);
    } else {
        kprintf(0xC1, "[selftest] %d FAILED (%d passed)\n",
                ksel_fail, ksel_pass);
    }
    return ksel_fail;
}

int kselftest_run_post_exec(void)
{
    u32 before = ksel_fail;
    kaudit_boot_pages();
    int rc = kaudit_run("post-exec");
    if (rc >= 0) check(rc == 0, "post-exec: lifecycle audit");
    platform_selftest_post_exec(rc < 0);
    if (rc >= 0) {
        test_pool_model();
        test_appmem();
    }
    test_unicode_file();
    if (ksel_fail != before)
        kprintf(0xC1, "[selftest] %d FAILED after exec_init\n", ksel_fail - before);
    return ksel_fail - before;
}

int kselftest_run_post_probe(void)
{
    u32 before = ksel_fail;
    check(kaudit_run("post-probe") <= 0, "post-probe: lifecycle audit");
    check(gfx_selected_selfcheck(), "post-probe: selected sources/bind/BB");
    return ksel_fail - before;
}
