#ifndef OS32_OPNA_SNAPSHOT_H
#define OS32_OPNA_SNAPSHOT_H

/* State changed by synthesis that the stopped-clock guest can observe. */
typedef struct {
    unsigned int address, fifo_count;
    unsigned char flags, status, pending, playing, cpu_stream, irq;
    unsigned char reserved[2];
} OS32_OpnaSnapshot;

#endif
