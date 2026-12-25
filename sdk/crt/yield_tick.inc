void os32_yield_tick(void)
{
    static u32 last;
    u32 now = kapi->get_tick();
    if (now == last) return;
    kapi->sys_yield();
    /* 退避中に進んだ tick で直ちに譲り直さない。 */
    last = kapi->get_tick();
}
