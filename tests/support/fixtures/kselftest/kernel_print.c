#include "console.h"
#include "kprintf.h"
#include "../fm_control/check.h"

static char output[16];
static u32 used;

void console_write(const char *buf, u32 len, u8 attr)
{
    check(len <= sizeof(output) - used, "formatter output overflow");
    for (u32 i = 0; i < len; i++) output[used++] = buf[i];
}

void shell_print(const char *s, u8 attr)
{
    while (*s) console_write(s++, 1, attr);
}

void shell_print_utf8(const char *s, u8 attr)
{
    shell_print(s, attr);
}

static void test_kprintf(void)
{
    kprintf(KLOG_ATTR, "%0");
    kprintf(KLOG_ATTR, "%-04l");
    check(used == 0, "kprintf incomplete modifiers return at NUL");
    kprintf(KLOG_ATTR, "");
    kprintf(KLOG_ATTR, "%");             /* 末尾 % — 旧実装はここで無限ループ */
    kprintf(KLOG_ATTR, "%%");
    kprintf(KLOG_ATTR, "%z", 1);         /* 未知指定子 (vararg を消費する) */
    kprintf(KLOG_ATTR, "\n");
    check(used == 4 && output[0] == '%' && output[1] == '%' &&
          output[2] == 'z' && output[3] == '\n', "formatter output");
}
static void test_kprintf_attr(void)
{
    /* PC/AT 流の値 → PC-98 の色 + 表示。反転も点滅も付けない。 */
    check(kprintf_attr_to_pc98(0x07) == 0xE1, "kprintf attr 07 -> E1 (white)");
    check(kprintf_attr_to_pc98(0x0A) == 0x81, "kprintf attr 0A -> 81 (green)");
    check(kprintf_attr_to_pc98(0x0C) == 0x41, "kprintf attr 0C -> 41 (red)");
    check(kprintf_attr_to_pc98(0x0E) == 0xC1, "kprintf attr 0E -> C1 (yellow)");
    check(kprintf_attr_to_pc98(0x02) == 0x81, "kprintf attr 02 -> 81 (green)");
    check(kprintf_attr_to_pc98(0x04) == 0x41, "kprintf attr 04 -> 41 (red)");
    check(kprintf_attr_to_pc98(0x0B) == 0xA1, "kprintf attr 0B -> A1 (cyan)");
    /* 色を持たない値は黒 = 不可視になるので白へ倒す。 */
    check(kprintf_attr_to_pc98(0x00) == 0xE1, "kprintf attr 00 -> E1 (black->white)");
    /* 既に PC-98 流の値はそのまま。bit0 が落ちていれば立てるだけ。 */
    check(kprintf_attr_to_pc98(0xC1) == 0xC1, "kprintf attr C1 kept");
    check(kprintf_attr_to_pc98(0xE0) == 0xE1, "kprintf attr E0 -> E1 (visible)");
    /* 全部の入力。出所: console_attr.c の冒頭の規則 1〜3 (PC-98 の色ビットがあれば表示だけを
     * 立て、無ければ CGA の青・緑・赤を読み替え、黒は白にする)。 */
    static const u8 cga[8] = {0xE1, 0x21, 0x81, 0xA1, 0x41, 0x61, 0xC1, 0xE1};
    for (u32 a = 0; a < 256; a++)
        check(kprintf_attr_to_pc98((u8)a) == (a & 0xE0 ? a | 1 : cga[a & 7]), "kprintf attr all inputs");
}

int main(void)
{
    test_kprintf();
    test_kprintf_attr();
    return 0;
}
