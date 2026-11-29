#ifndef V86_FM_TIMER_H
#define V86_FM_TIMER_H
#include "snd2_fmq.h"

struct v86_fm_timer {
    SND2_FmQ events;
    unsigned long long due[2], position, previous_lag;
    u32 growing_windows;
    int overloaded;
    u8 index[2], ssg[16], setting[3], mode, flags, enable;
};
void v86_fm_step(struct v86_fm_timer *t, unsigned long long now);
int v86_fm_out(struct v86_fm_timer *t, u16 port, u8 value,
               unsigned long long now, u32 event_us);
u8 v86_fm_in(const struct v86_fm_timer *t, u16 port);
static inline u8 v86_fm_sources(const struct v86_fm_timer *t)
{
    return t->flags & t->enable;
}
void v86_fm_pump_window(struct v86_fm_timer *t, unsigned long long now);
#endif
