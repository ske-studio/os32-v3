static void test_bootinfo(void)
{
    u16 c = 0, sec = 0;
    u8 h = 0, s = 0;

    /* kernel_main の最初で写している (NONE のままなら呼び忘れ)。 */
    check(bootinfo_get()->status != BOOTINFO_ERR_NONE, "bootinfo:captured");
    /* 写した後は低位の magic を消している (次の起動で残りを読まない)。 */
    check(*(volatile u32 *)P2V_IO(MEM_BOOTINFO_BASE) != BOOTINFO_MAGIC,
          "bootinfo:low magic cleared");
    /* 有効な域なら、使えると言ったドライブの幾何が取れる。 */
    if (bootinfo_get()->status == BOOTINFO_OK &&
        bootinfo_get()->drive[0].valid) {
        check(bootinfo_hdd_geom(bootinfo_get()->drive[0].da, &c, &h, &s, &sec) == 0
              && sec == 512 && h != 0 && s != 0, "bootinfo:geom");
    }
    /* v2 のローダ (FD / HDD) は vmkernel.lz4 を検査し終えてから、起動した
     * イメージの CRC をイメージ欄に残す (票 TASK_SERIAL_HOSTFS A-4)。
     * 主部が有効なのに記録が無ければ、ローダが古いか書き忘れ。 */
    if (bootinfo_get()->status == BOOTINFO_OK) {
        check(bootinfo_get()->img_valid == 1 && bootinfo_get()->img_size != 0,
              "bootinfo:image crc recorded");
    }
}
