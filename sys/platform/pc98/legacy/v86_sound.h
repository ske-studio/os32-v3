#ifndef V86_SOUND_H
#define V86_SOUND_H
#include "av_contract.h"

enum { FM_FRAMES = 256 };
struct boot_fm {
    u32 state_phys, ram_phys, stream, stride, phase, filled, sent;
    unsigned irq_level;
    u8 *pcm;
    void *state;
    u8 index[2], psg[16];
    int opened, started;
    volatile int stop;
};

int v86_sound_open(struct boot_fm *fm);
void v86_sound_release(struct boot_fm *fm);
int v86_sound_io(struct boot_fm *fm, u16 port, int writing, u8 data, u32 *value);
int v86_sound_render(struct boot_fm *fm, u8 *pcm, u32 room, u32 *samples, u32 *frames);
int v86_sound_supply(struct boot_fm *fm);
int v86_sound_room(struct boot_fm *fm);
int v86_sound_finish(struct boot_fm *fm, int normal);
int v86_sound_candidate(void);
int v86_sound_boot(const char *path, const char *second);
int v86_sound_stop(void);
struct boot_fm *v86_sound_current(void);
#endif
