/* Wired Xbox One (045e:02d1). Microsoft [MS-GIPUSB] 3.1.5.4,
 * 3.1.5.5.5-7, 3.1.5.6.1 and 3.1.5.6.1.1.
 * esp-cpp/espp 949952d20649cd5f0b6ee338153e7929004e5760 (MIT),
 * components/xbox_host/include/gip.hpp:48-59,69-126,138-196 and
 * components/xbox_host/src/xbox_host.cpp:73-81,417-427,578-590.
 */
#include "types.h"
#include "kstring.h"
#include "os32_in2.h"

static int xgip_power(u8 *out, u8 seq)
{
    const u8 msg[] = {0x05, 0x20, seq, 1, 0};
    kmemcpy(out, msg, sizeof(msg));
    return sizeof(msg);
}

static int xgip_led(u8 *out, u8 seq)
{
    const u8 msg[] = {0x0a, 0x20, seq, 3, 0, 1, 0x14};
    kmemcpy(out, msg, sizeof(msg));
    return sizeof(msg);
}

/* Saved four-byte header of a complete primary-device message. */
static int xgip_ack(u8 *out, const u8 *header)
{
    const u8 msg[13] = {1, 0x20, header[2], 9, 0,
                        header[0], header[1] & 0xef, header[3]};
    kmemcpy(out, msg, sizeof(msg));
    return sizeof(msg);
}

static int xgip_vibration(u8 *out, u8 seq, u16 left, u16 right)
{
    int active = left || right;
    const u8 msg[] = {
        9, 0, seq, 9, 0, 0x0f, 0, 0,
        (left * 100u + 32767) / 65535, (right * 100u + 32767) / 65535,
        active ? 0xff : 0, 0, active ? 0xeb : 0
    };
    kmemcpy(out, msg, sizeof(msg));
    return sizeof(msg);
}

static u16 xgip_le16(const u8 *p)
{
    return p[0] | (p[1] << 8);
}

/* Decode the first message only. The transfer cursor belongs to the caller. */
static int xgip_input(const u8 *p, unsigned remaining, IN2_Gamepad *g)
{
    static const u16 buttons[] = {
        0, 0, IN2_BTN_START, IN2_BTN_BACK,
        IN2_BTN_A, IN2_BTN_B, IN2_BTN_X, IN2_BTN_Y,
        IN2_BTN_DPAD_UP, IN2_BTN_DPAD_DOWN, IN2_BTN_DPAD_LEFT, IN2_BTN_DPAD_RIGHT,
        IN2_BTN_LSHOULDER, IN2_BTN_RSHOULDER, IN2_BTN_LTHUMB, IN2_BTN_RTHUMB
    };
    if (remaining < 4 || p[0] != 0x20 || (p[1] & 0xef) ||
        (p[3] != 0x0e && p[3] != 0x20) || remaining < 4u + p[3])
        return 0;

    u16 bits = xgip_le16(p + 4);
    u16 pressed = 0;
    for (int i = 2; i < 16; ++i)
        if (bits & (1u << i))
            pressed |= buttons[i];

    *g = (IN2_Gamepad){
        .buttons = pressed,
        .lt = (xgip_le16(p + 6) * 255u + 511) / 1023,
        .rt = (xgip_le16(p + 8) * 255u + 511) / 1023,
        .lx = (i16)xgip_le16(p + 10), .ly = (i16)xgip_le16(p + 12),
        .rx = (i16)xgip_le16(p + 14), .ry = (i16)xgip_le16(p + 16)
    };
    return 1;
}
