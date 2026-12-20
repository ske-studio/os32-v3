#ifndef OS32_OPN_PROBE_H
#define OS32_OPN_PROBE_H
#include "types.h"

#define OPNA_BANK1_ADDR  0x018C
#define OPNA_BANK1_DATA  0x018E
#define OPNA_ID_PORT     0xA460
#define OPN_CLOCK_HZ     3993600UL
#define OPNA_CLOCK_HZ    7987200UL

enum opn_probe_result {
    OPN_PROBE_UNKNOWN, OPN_PROBE_ABSENT, OPN_PROBE_OPN, OPN_PROBE_OPNA,
    OPN_PROBE_PRESENT /* Timer transition, chip family unresolved. */
};

struct fm_probe_bank {
    enum opn_probe_result model;
    unsigned short base, chip_id_port;
    unsigned char chip_id;
};

/* A zero port denotes unconfirmed metadata. The resident owns this record
 * for the entire boot, including detach and module load failures. */
struct fm_probe_record {
    struct fm_probe_bank bank[2];
    enum opn_probe_result native_model;
    unsigned short feature_port, fifo_port;
    unsigned char feature_id, complete, contained, adpcm_256k, irq12;
};
STATIC_ASSERT(sizeof(struct fm_probe_record) == 40, fm_probe_size);
STATIC_ASSERT(__builtin_offsetof(struct fm_probe_record, bank) == 0, fm_probe_bank);
STATIC_ASSERT(__builtin_offsetof(struct fm_probe_record, native_model) == 24, fm_probe_native_model);
STATIC_ASSERT(__builtin_offsetof(struct fm_probe_record, feature_port) == 28, fm_probe_feature_port);
STATIC_ASSERT(__builtin_offsetof(struct fm_probe_record, fifo_port) == 30, fm_probe_fifo_port);
STATIC_ASSERT(__builtin_offsetof(struct fm_probe_record, feature_id) == 32, fm_probe_feature_id);
STATIC_ASSERT(__builtin_offsetof(struct fm_probe_record, complete) == 33, fm_probe_complete);
STATIC_ASSERT(__builtin_offsetof(struct fm_probe_record, contained) == 34, fm_probe_contained);
STATIC_ASSERT(__builtin_offsetof(struct fm_probe_record, adpcm_256k) == 35, fm_probe_adpcm_256k);

void opn_probe_once(struct fm_probe_record *record, int busy, unsigned char irq_shadow,
                    int (*now_us)(u32 *, u32 *));
#endif
