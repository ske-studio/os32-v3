#include "bootinfo_native.h"
#include "bootlog.h"
#include "kstring.h"
#include "../fm_control/check.h"

unsigned int bootlog_lock(void) { return 0; }
void bootlog_unlock(unsigned int flags) {}

static void test_bootinfo(void)
{
    u8 raw[BOOTINFO_WIRE_SIZE] = {0};
    struct bootinfo bi;
    u8 *d0 = raw + BI_OFF_DRIVE0;
    raw[BI_OFF_VERSION] = (u8)BOOTINFO_VERSION;
    raw[BI_OFF_SOURCE] = (u8)BOOTINFO_SRC_FD;
    raw[BI_OFF_NDRIVES] = (u8)BOOTINFO_NDRIVES;
    d0[BI_DRV_DA] = 0x80; d0[BI_DRV_VALID] = 1; d0[BI_DRV_QUERIED] = 1;
    d0[BI_DRV_BX] = 0x00; d0[BI_DRV_BX + 1] = 0x02;       /* 512 */
    d0[BI_DRV_CX] = 0x10; d0[BI_DRV_CX + 1] = 0x01;       /* 272 */
    d0[BI_DRV_DH] = 8; d0[BI_DRV_DL] = 17;
    bootinfo_seal(raw);
    check(bootinfo_parse(raw, sizeof(raw), &bi) == BOOTINFO_OK &&
          bi.drive[0].valid == 1 && bi.drive[0].cyl == 272, "bootinfo:good");
    bootinfo_seal_image(raw, 0x12345678UL, 447337UL);
    check(bootinfo_parse(raw, sizeof(raw), &bi) == BOOTINFO_OK &&
          bi.img_valid == 1 && bi.img_crc == 0x12345678UL && bi.img_size == 447337UL,
          "bootinfo:image good");
    raw[BI_OFF_IMG_CRC] ^= 1;
    check(bootinfo_parse(raw, sizeof(raw), &bi) == BOOTINFO_OK && bi.img_valid == 0,
          "bootinfo:image bad check");
    raw[BI_OFF_SUM] ^= 1;
    check(bootinfo_parse(raw, sizeof(raw), &bi) == BOOTINFO_ERR_SUM,
          "bootinfo:drive checksum");
    raw[BI_OFF_SUM] ^= 1;
    raw[BI_OFF_CHECK] ^= 1;
    check(bootinfo_parse(raw, sizeof(raw), &bi) == BOOTINFO_ERR_CHECK,
          "bootinfo:bad check");
}

static void test_bootlog(void)
{
    char hdr[BOOTLOG_HDR_MAX];
    BootlogHeaderInfo hi = {.build = "b", .commit = "c"};
    static const char text[] = "boot\n";
    static const char suffix[] = "boot\n# end  kept 5 bytes  dropped 0 bytes\n";
    bootlog_push(text, sizeof(text) - 1);
    u32 hl = bootlog_format_header(hdr, sizeof(hdr), &hi);
    check(hl > 16 && hl < sizeof(hdr) && kstrncmp(hdr, "# OS32 boot log ", 16) == 0 &&
          hdr[hl - 1] == '\n', "bootlog header line");
    u32 n;
    const char *out = bootlog_compose(hdr, &n);
    check(n == hl + sizeof(suffix) - 1 && memcmp(out, hdr, hl) == 0 &&
          memcmp(out + hl, suffix, sizeof(suffix) - 1) == 0, "bootlog compose");
}

int main(void)
{
    test_bootinfo();
    test_bootlog();
    return 0;
}
