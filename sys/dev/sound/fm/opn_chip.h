#ifndef OS32_OPN_CHIP_H
#define OS32_OPN_CHIP_H

#include "opn_probe.h"
#include "sys/hal/sound/snd2_int.h"

/* Register only a confirmed C0 result. The platform supplies the IRQ wiring. */
struct opn_chip {
    enum opn_probe_result model;
    u8 shared_irq;
    struct fm_shared *shared;
    u16 fifo_port;
    u8 is86, adpcm_256k, supplement;
    void *state;
    u32 state_phys, ram_phys, stream;
    u8 streaming;
};

int fm_adpcm_output(void);
int fm_adpcm_open(struct opn_chip *c);
void fm_adpcm_close(struct opn_chip *c);
int fm_adpcm_prepare(struct opn_chip *c);
void fm_adpcm_quiet(struct opn_chip *c);

int opn_stop_timers(void);
int opn_initialize_board(u8 shadow);
int opn_collect_timers(void);
void opn_probe_ram(struct fm_probe_record *record);
extern const SndChipBackend opn_chip_backend;
#endif
