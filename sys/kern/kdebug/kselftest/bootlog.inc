static void test_bootlog(void)
{
    check(bootlog_is_active(), "bootlog still collecting before the shell");
    check(bootlog_len() > 0, "bootlog has the boot messages");
}
