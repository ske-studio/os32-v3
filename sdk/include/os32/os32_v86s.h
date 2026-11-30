#ifndef OS32_V86S_H
#define OS32_V86S_H

#include "os32_opna_snapshot.h"

#define V86S_FM_SOFT 1UL
#define V86S_SLICE 1UL
#define V86S_IO    2UL
#define V86S_END   4UL
#define V86S_FAULT 5UL

typedef struct { unsigned long size; char path[64]; char second[64]; unsigned long flags; } V86_Begin;
/* Resume one real-time slice. Reply exactly once to a V86S_IO exit.
 * irq_edge reports a rising OPNA output since the previous guest turn. */
typedef struct { unsigned long size, reply_valid, value, irq_edge; } V86_RunIn;
typedef struct { unsigned long size, reason, port, write, value, code; } V86_Exit;

/* All writes in a turn refer to the same internal sample. */
#define V86S_BATCH_MAX 128
#define V86S_BATCH_FULL 6UL
/* Batch input flags in refill. On KEEP_CHIP the monitor already has the
 * stopped-clock bus state from the preceding turn. */
#define V86S_REFILL 1UL
#define V86S_KEEP_CHIP 2UL
typedef struct { V86_RunIn run; OS32_OpnaSnapshot chip; unsigned long refill; } V86_BatchIn;
#define V86S_PORT_READ 0x80U
typedef struct { unsigned char port, value; } V86_PortWrite;
typedef struct {
    V86_Exit exit;
    unsigned long count;
    V86_PortWrite writes[V86S_BATCH_MAX];
} V86_Batch;

#endif
