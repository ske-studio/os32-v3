#include "v86_fm_timer.h"

/* At 7.9872 MHz the exact A and B steps are 1875/104 and 30000/104 us. */
static u32 period(const struct v86_fm_timer *t, unsigned bank)
{
    if (bank) return (256u - t->setting[2]) * 30000u;
    unsigned na = (t->setting[0] << 2) | (t->setting[1] & 3);
    return (1024u - na) * 1875u;
}

void v86_fm_step(struct v86_fm_timer *t, unsigned long long now)
{
    unsigned long long target = now * 104;
    for (unsigned i = 0; i < 2; ++i) {
        unsigned bit = 1u << i;
        if (!(t->mode & bit) || target < t->due[i]) continue;
        if (t->mode & (bit << 2)) t->flags |= bit;
        u32 reload = period(t, i);
        unsigned long long late = target - t->due[i];
        t->due[i] = target + reload - (late < reload ? late : late % reload);
    }
}

int v86_fm_out(struct v86_fm_timer *t, u16 port, u8 value,
               unsigned long long now, u32 event_us)
{
    unsigned bank = (port >> 2) & 1;
    if (port & 1) return 1;
    if (!(port & 2)) {
        t->index[bank] = value;
        return 1;
    }
    u8 reg = t->index[bank];
    if (!snd2_fmq_push(&t->events, 1, bank, reg, value, event_us)) {
        if (!t->blocked) t->blocked_since = now;
        t->blocked = 1;
        return -1;
    }
    t->blocked = 0;
    if (bank) return 1;
    if (reg < 16) t->ssg[reg] = value;
    if (reg >= 0x24 && reg <= 0x26) t->setting[reg - 0x24] = value;
    if (reg == 0x29) t->enable = value & 31;
    if (reg == 0x27) {
        t->flags &= ~(value >> 4);
        for (unsigned i = 0; i < 2; ++i)
            if ((value & ~t->mode) & (1u << i))
                t->due[i] = now * 104 + period(t, i);
        t->mode = value;
    }
    return 1;
}

u8 v86_fm_in(const struct v86_fm_timer *t, u16 port)
{
    if (port & 1) return 0xff;
    if (!(port & 2)) return t->flags;
    unsigned bank = (port >> 2) & 1;
    u8 reg = t->index[bank];
    if (bank) return reg == 8 ? 0xff : reg;
    if (reg == 0xff) return 1;
    if (reg == 14) return 0xff;
    return reg < 16 ? t->ssg[reg] : reg;
}

/* While a data OUT awaits retirement its unprocessed time grows at every
 * frame. Two consecutive 768-frame windows at 44100 Hz expire at 34830 us. */
int v86_fm_overloaded(const struct v86_fm_timer *t, unsigned long long now)
{
    return t->blocked && now - t->blocked_since >= (2u * 768 * 1000000u + 44099) / 44100;
}
