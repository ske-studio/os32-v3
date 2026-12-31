#ifndef MR_PES_H
#define MR_PES_H
#include "media_int.h"

typedef struct {
    u64 pos, first[2];
    s64 base, drop;
    u16 id[2];
} Ps;

typedef struct {
    u32 head;
    s64 pts;
    u8 scrambled;
} Pes;

typedef struct {
    u64 packet, pos;
    s64 pts;
} Hit;

typedef int PesScan(Media *, u64, u64, int, int, Hit *);

int pes_head(const u8 *p, u32 n, Pes *h);
s64 pes_usec(Ps *ps, s64 pts);
void pes_sound(Media *m, int i, s64 pts, u32 first);
int pes_seek(Media *m, s64 us, int back, s64 *got, PesScan *scan);
#endif
