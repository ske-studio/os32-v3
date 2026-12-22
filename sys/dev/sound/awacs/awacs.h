#ifndef AWACS_H
#define AWACS_H
#include "sys/hal/sound/snd2_int.h"

/* PPC_SOUND_DESIGN §3, §4-1. Offsets in the two LE32 windows. */
enum { AW_BLOCK = 256, AW_SLOTS = 16, AW_RING = AW_BLOCK * AW_SLOTS,
       AW_BYTES = AW_BLOCK * 4, AW_CMD_SIZE = 16, AW_PAGE = 4096 };
enum { SOUND_CTRL = 0, CODEC_CTRL = 0x10, CODEC_STATUS = 0x20, BYTE_SWAP = 0x40,
       CODEC_BUSY = 0x01000000, HEADPHONE = 0x04,
       SPEAKER_OUT = 0x1E00, PHONE_OUT = 0x1C80, MUTE = 0x1E80 };
enum { DMA_CONTROL = 0, DMA_STATUS = 4, CMDPTR_HI = 8, CMDPTR_LO = 12,
       INTSELECT = 16, DMA_RUN = 0x8000, ACTIVE_FLUSH = 0x2400,
       OUT_MORE = 0x00300400, NOP_BRANCH = 0x600C0000 };

struct awacs_context {
    u32 dev;
    volatile u8 *reg, *odma;
    u8 *cmd, *ring;
    u32 cmd_pa;
};

extern const SndBackend awacs_backend;
void awacs_codec_open(struct awacs_context *c, u32 rate);
int awacs_volume(void *ctx, u32 left, u32 right);
#endif
