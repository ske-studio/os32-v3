#ifndef OS32_V86S_H
#define OS32_V86S_H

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

#endif
