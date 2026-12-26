/* CUI ロード失敗時の FDD 代替と致命時の案内。 */
static void kernel_shell_fdd_fallback(int layout_bad)
{
    int rc = exec_run_shell(SYS_SHELL_BIN_FDD, 1);
    if (rc < 0 && rc != EXEC_ERR_FAULT) {
        layout_bad |= exec_layout_rejected();
        if (layout_bad & EXEC_REJECT_MIN_API) {
            tvram_print(0, 0, "FATAL: shell.bin requires a newer kernel", TATTR_RED);
            for (;;) _halt();
        }
        if (layout_bad) {
            /* 世代または配置が異なる常駐シェルは起動できない。 */
            kprintf(ATTR_YELLOW, "[boot] FATAL: shell.bin: ABI or layout mismatch; rebuild required\n");
            tvram_print(0, 0, "FATAL: shell.bin: ABI or layout mismatch; rebuild required",
                        TATTR_RED);
            tvram_print(0, 1, "  rebuild /sys (make clean && make all) and deploy it",
                        TATTR_RED);
            tvram_print(0, 2, "  (NHD: whole set while stopped / real HW: boot the new FD)",
                        TATTR_RED);
            for (;;) _halt();
        }
        /* シェルバイナリのロード自体が失敗 — 致命的エラー */
        tvram_print(0, 0, "FATAL: shell.bin load failed", TATTR_RED);
        for (;;) _halt();
    }
}
