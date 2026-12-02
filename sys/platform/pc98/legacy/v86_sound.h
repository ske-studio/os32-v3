#ifndef V86_SOUND_H
#define V86_SOUND_H
#include "soft_opna_contract.h"

struct boot_fm {
    struct soft_opna device;
    u8 index[2], psg[16];
};

int v86_sound_io(struct boot_fm *fm, u16 port, int writing, u8 data, u32 *value);
int v86_sound_candidate(void);
int v86_sound_boot(const char *path, const char *second);
int v86_sound_stop(void);
struct boot_fm *v86_sound_current(void);
#endif
