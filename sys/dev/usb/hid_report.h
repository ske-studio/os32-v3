#ifndef USB_HID_REPORT_H
#define USB_HID_REPORT_H
#include "types.h"

#define HID_IDS 16
#define HID_VARIABLE 2
#define HID_RELATIVE 4
#define HID_KEYBOARD 0x10006u
#define HID_MOUSE 0x10002u

struct hid_field {
    i32 min;
    u32 max, flags;
    u16 bit, count, first, usages;
    u8 width, slot;
};
struct hid_report {
    u32 usage[512];
    struct hid_field field[64];
    u16 bits[HID_IDS];
    u8 id[HID_IDS], ids, fields, length;
};
int hid_parse(struct hid_report *, const u8 *, u32 len, u32 app);
/* A negative result invalidates the whole report, including earlier values.
 * emit flags: bits 0..8 Input, 16..24 usage[] index, other bits zero. */
int hid_read(const struct hid_report *, const u8 *, u32 len,
             int (*emit)(void *, u32 usage, long long value, u32 flags), void *);
#endif
