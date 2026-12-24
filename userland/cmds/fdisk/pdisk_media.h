#ifndef PDISK_MEDIA_H
#define PDISK_MEDIA_H
#include "platform_fdisk.h"
#include <stdint.h>
#include <sys/queue.h>
#include "partition_map.h"

enum { MAX_PARTS = 63 };
extern int pdisk_error, pdisk_blank, pdisk_ibm;
struct partition_map *pdisk_open(KernelAPI *api, int unit, unsigned sectors);
int pdisk_driver(unsigned start, unsigned length);
struct entry *create_entry(struct partition_map *, long, const char *, const char *,
                           uint32_t, uint32_t);
void renumber_disk_addresses(struct partition_map *);
#endif
