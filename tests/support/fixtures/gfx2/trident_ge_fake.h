#ifndef TRIDENT_GE_FAKE_H
#define TRIDENT_GE_FAKE_H
#include "trident_device_fake.h"

int ge_fake_write(void *, enum trident_space, u32, u8);
int ge_fake_read(void *, enum trident_space, u32, u32 *);
extern enum ge_rule { GE_NORMAL, GE_ADD_FIRST, GE_TIE } ge_rule;
extern u32 ge_fills, ge_copies, ge_scan, ge_solid, ge_reads, ge_offsets[16];
#endif
