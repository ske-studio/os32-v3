static void test_kbd_inject(void)
{
    check(kst_kbd_inject() == 0, "kbd_inject boot has no fullscreen owner and refuses without reader");
}
