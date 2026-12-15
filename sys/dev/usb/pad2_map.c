#include "pad2_map.h"
#include "endian_le.h"

extern const u8 pad2_table[];

int pad2_map_lookup(u16 vid, u16 pid, u16 ver, Pad2Map *out)
{
    const u8 *p = pad2_table + 12;
    for (u32 n = le32_rd(pad2_table + 8); n; n--, p += 64) {
        if (le16_rd(p) != vid || le16_rd(p + 2) != pid || le16_rd(p + 4) != ver)
            continue;
        out->vid = vid;
        out->pid = pid;
        out->ver = ver;
        out->flags = le16_rd(p + 6);
        for (int i = 0; i < 16; i++)
            out->btn_src[i] = p[8 + i];
        for (int i = 0; i < 6; i++)
            out->axis_src[i] = p[24 + i];
        for (int i = 0; i < 34; i++)
            out->rsv[i] = p[30 + i];
        return 1;
    }
    return 0;
}

enum output_kind { STICK_X, STICK_Y, PRESSURE };

/* Buttons use the high bit of the same 0..255 value as triggers. */
static int convert(const Pad2Raw *raw, u8 seen, u8 src, enum output_kind kind)
{
    if (!src)
        return 0;
    if (src < 0x40) {
        unsigned bit = src - 0x20;
        return bit < raw->nbtn && (raw->btn & (1u << bit)) ? 255 : 0;
    }
    if (src < 0x60) {
        unsigned hat = (src >> 4) & 1;
        return hat < raw->nhat && (raw->hat[hat] & src & 15) ? 255 : 0;
    }

    unsigned axis = src & 7;
    if (axis >= raw->naxis || !(seen & (1u << axis)))
        return 0;
    int x = raw->axis[axis];
    int invert = (src & 0x80) != 0;
    if (kind != PRESSURE) {
        if (invert == (kind == STICK_Y))
            return x;
        return x == -32768 ? 32767 : -x;
    }

    /* Reject the opposite half before inversion. Both halves include zero. */
    int v = x;
    if (src & 0x08) {
        if (x < 0)
            return 0;
        v = x == 32767 ? 32767 : 2 * x - 32768;
    } else if (src & 0x10) {
        if (x > 0)
            return 0;
        v = x == -32768 ? 32767 : -2 * x - 32768;
    }
    if (invert)
        v = -1 - v;
    return (v + 32768) >> 8;
}

int pad2_map_apply(const Pad2Map *map, const Pad2Raw *raw, u8 axis_seen, IN2_Gamepad *out)
{
    if (raw->nbtn > 32 || raw->naxis > 8 || raw->nhat > 2)
        return -1;

    const u8 *src = map->axis_src;
    out->buttons = 0;
    for (int i = 0; i < 16; i++)
        if (convert(raw, axis_seen, map->btn_src[i], PRESSURE) >= 128)
            out->buttons |= 1u << i;
    out->lx = convert(raw, axis_seen, src[0], STICK_X);
    out->ly = convert(raw, axis_seen, src[1], STICK_Y);
    out->rx = convert(raw, axis_seen, src[2], STICK_X);
    out->ry = convert(raw, axis_seen, src[3], STICK_Y);
    out->lt = convert(raw, axis_seen, src[4], PRESSURE);
    out->rt = convert(raw, axis_seen, src[5], PRESSURE);
    return 0;
}
