#include "sys/dev/usb/xgip_pad.c"

/* Independent wire examples from MS-GIPUSB and espp (see xgip_pad.c). */
static int same(const u8 *a, const u8 *b, int n)
{
    for (int i = 0; i < n; ++i)
        if (a[i] != b[i])
            return 0;
    return 1;
}

int probe(void)
{
    static const u8 power[] = {5, 0x20, 1, 1, 0};
    static const u8 led[] = {10, 0x20, 2, 3, 0, 1, 0x14};
    static const u8 guide[] = {7, 0x30, 0x5a, 2, 1, 0x5b};
    static const u8 ack[] = {1, 0x20, 0x5a, 9, 0, 7, 0x20, 2, 0, 0, 0, 0, 0};
    static const u8 input_ack[] = {1, 0x20, 0x11, 9, 0, 0x20, 0, 0x20, 0, 0, 0, 0, 0};
    static const u8 start[] = {9, 0, 3, 9, 0, 15, 0, 0, 50, 100, 255, 0, 235};
    static const u8 weak[] = {9, 0, 4, 9, 0, 15, 0, 0, 0, 0, 255, 0, 235};
    static const u8 stop[] = {9, 0, 5, 9, 0, 15, 0, 0, 0, 0, 0, 0, 0};
    u8 out[13];
    if (xgip_power(out, 1) != 5 || !same(out, power, 5))
        return 1;
    if (xgip_led(out, 2) != 7 || !same(out, led, 7))
        return 2;
    if (xgip_ack(out, guide) != 13 || !same(out, ack, 13))
        return 3;
    if (xgip_vibration(out, 3, 32767, 65535) != 13 || !same(out, start, 13))
        return 4;
    if (xgip_vibration(out, 4, 0, 1) != 13 || !same(out, weak, 13))
        return 5;
    if (xgip_vibration(out, 5, 0, 0) != 13 || !same(out, stop, 13))
        return 6;

    u8 p[36] = {0x20, 0, 0x11, 0x0e, 0, 0, 0xff, 1, 0, 2,
                0x34, 0x12, 0xfe, 0xff, 1, 0x80, 0xff, 0x7f};
    IN2_Gamepad g;
    if (!xgip_input(p, 18, &g) || g.buttons || g.lt != 127 || g.rt != 128 ||
        g.lx != 4660 || g.ly != -2 || g.rx != -32767 || g.ry != 32767)
        return 7;

    static const u16 expected[] = {
        0, 0, 0x10, 0x20, 0x1000, 0x2000, 0x4000, 0x8000,
        1, 2, 4, 8, 0x100, 0x200, 0x40, 0x80
    };
    for (int i = 0; i < 16; ++i) {
        p[4] = (u8)(1u << i);
        p[5] = (1u << i) >> 8;
        if (!xgip_input(p, 18, &g) || g.buttons != expected[i])
            return 10 + i;
    }
    p[4] = p[5] = 0xff;
    p[6] = p[7] = 0;
    p[8] = 0xff;
    p[9] = 3;
    p[10] = p[12] = p[13] = 0;
    p[11] = 0x80;
    p[1] = 0x10;
    p[3] = 0x20;
    p[18] = p[35] = 0xff;
    if (!xgip_input(p, 36, &g) || g.buttons != 0xf3ff || g.lt || g.rt != 255 ||
        g.lx != -32768 || g.ly || g.rx != -32767 || g.ry != 32767)
        return 30;
    if (xgip_ack(out, p) != 13 || !same(out, input_ack, 13))
        return 8;
    if (xgip_input(p, 35, &g))
        return 31;
    p[3] = 0x0e;
    if (xgip_input(p, 17, &g) || xgip_input(p, 3, &g))
        return 32;
    p[3] = 0x0f;
    if (xgip_input(p, 36, &g))
        return 33;
    p[3] = 0x0e;
    for (int opt = 0; opt < 256; ++opt) {
        p[1] = opt;
        if (xgip_input(p, 36, &g) != (opt == 0 || opt == 0x10))
            return 34;
    }
    p[1] = 0;
    p[0] = 0x7e;
    return xgip_input(p, 18, &g) ? 35 : 0;
}
