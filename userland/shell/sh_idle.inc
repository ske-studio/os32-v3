/* ========================================================================
 *  sh_idle.inc — 待ちが続いたら再起動する (docs/07_shell.md §7-7)
 *
 *  ui.c が #include する。常駐シェルの手元のプロンプトで、最後の実行か
 *  打鍵から /etc/system.cfg の SHELL_IDLE_REBOOT (分) が過ぎたら再起動する。
 *  数えるのは行編集の空読みの周 (prompt_wait) だけ。コマンドの実行中と
 *  rshell が開いている間はここを通らない。sh.bin は sh_idle_init を
 *  呼ばないので sh_idle_min が 0 (切) のまま。
 * ======================================================================== */

#define SH_IDLE_KEY           "SHELL_IDLE_REBOOT"
#define SH_IDLE_TICKS_PER_MIN (60u * OS32_TICK_HZ)

static u32 sh_idle_min;             /* 0 = 切 */
static u32 sh_idle_start;           /* 数え始めの tick */

/* 常駐シェルの開始時に 1 回。欠落・型違い・文書を使えない時は切。
 * sh.bin は呼ばない (unused は sh.bin の未使用の警告を止めるため)。 */
static void __attribute__((unused)) sh_idle_init(void)
{
    char digits[9];                 /* KAPI は検査済みの十進、最大 8 桁 */
    u32 v = 0;
    if (g_api->bootcfg_get(SH_IDLE_KEY, digits, sizeof(digits)) == 1)
        for (const char *p = digits; *p; ++p) v = v * 10u + (u32)(*p - '0');
    sh_idle_min = v;
}

/* プロンプトを出す直前と、プロンプトがキーを受けた時 */
static void sh_idle_mark(void)
{
    if (sh_idle_min) sh_idle_start = g_api->get_tick();
}

/* 空読みの周ごと */
static void sh_idle_poll(void)
{
    if (!sh_idle_min) return;
    if ((u32)(g_api->get_tick() - sh_idle_start) / SH_IDLE_TICKS_PER_MIN < sh_idle_min) return;
    g_api->kprintf(ATTR_YELLOW, "sh: idle %u min, rebooting\n", sh_idle_min);
    g_api->sys_reboot();
}
