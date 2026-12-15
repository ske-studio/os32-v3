#ifndef USB_PAD2_MAP_H
#define USB_PAD2_MAP_H

#include "types.h"
#include "os32_in2.h"

typedef struct Pad2Map {
    u16 vid, pid, ver, flags;
    u8 btn_src[16], axis_src[6], rsv[34];
} Pad2Map;

typedef struct Pad2Raw {
    u32 nbtn, naxis, nhat, btn;
    i16 axis[8];
    u8 hat[2];
    u16 rsv;
} Pad2Raw;

int pad2_map_lookup(u16 vid, u16 pid, u16 ver, Pad2Map *out);
int pad2_map_apply(const Pad2Map *map, const Pad2Raw *raw, u8 axis_seen, IN2_Gamepad *out);

#endif
