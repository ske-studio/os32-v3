#pragma once
#include "types.h"

#define PM_SND_REG_BYTES 0x1000U
#define PM_SND_ODMA_BYTES 0x100U

struct pm_snd_boot {
    u32 reg_pa, odma_pa;
    u8 found;
};
void pm_snd_capture(int root, struct pm_snd_boot *out);
int pm_es1370_boot(void);
void pm_snd_boot(void);
