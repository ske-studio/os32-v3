#include "media_int.h"
#include <stdio.h>
static u32 total[MT_COUNT], most[MT_COUNT], calls[MT_COUNT], over[MT_COUNT], last, begin;
static struct { int box; u32 self; } stack[16];
static int depth;
static u32 tick(void)
{
    u32 lo, hi;
    kapi->sys_time_now(&lo, &hi);
    u32 d = lo - last;
    last = lo;
    return d;
}
void mt_in(int box)
{
    u32 d = tick();
    if (!begin) begin = last, d = 0;
    if (depth) stack[depth-1].self += d;
    else total[0] += d;
    stack[depth].box = box;
    stack[depth++].self = 0;
}
void mt_out(void)
{
    u32 d = tick(), self = stack[--depth].self + d;
    int box = stack[depth].box;
    total[box] += self;
    calls[box]++;
    if (self > most[box]) most[box] = self;
    if (self > 20000) over[box]++;
}
const char *mt_line(int i)
{
    static const char *const name[] = {"other","audio","demux","read","unit","vlc","recon","copy","set","pump","idle"};
    static char t[96];
    tick();
    if (i < 0) snprintf(t, sizeof(t), "T all ms=%lu", (unsigned long)(last - begin) / 1000);
    else snprintf(t, sizeof(t), "T %s n=%lu ms=%lu max_us=%lu over20ms=%lu", name[i],
                  (unsigned long)calls[i], (unsigned long)total[i] / 1000,
                  (unsigned long)most[i], (unsigned long)over[i]);
    return t;
}
