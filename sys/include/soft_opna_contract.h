#ifndef SOFT_OPNA_CONTRACT_H
#define SOFT_OPNA_CONTRACT_H
#include "av_contract.h"

enum { FM_FRAMES = 256 };
struct soft_opna {
    u32 state_phys, ram_phys, stream, stride, phase, filled, sent;
    u32 pack_phys, pack_pages;
    int pack_fd_plus_one; /* Zero also represents an unopened session. */
    unsigned irq_level;
    u8 *pcm;
    void *state;
    int opened, started;
    volatile int stop;
};

/* Pass a zero-initialized session. Release it after every open attempt. */
void soft_opna_register(void);
int soft_opna_open(struct soft_opna *fm);
void soft_opna_release(struct soft_opna *fm);
int soft_opna_render(struct soft_opna *fm, u8 *pcm, u32 room, u32 *samples, u32 *frames);
int soft_opna_supply(struct soft_opna *fm);
int soft_opna_room(struct soft_opna *fm);
int soft_opna_finish(struct soft_opna *fm, int normal);
int soft_opna_read(struct soft_opna *fm, unsigned reg, int status, unsigned *result);
int soft_opna_write(struct soft_opna *fm, unsigned reg, unsigned data);
#endif
