#ifndef OS32_BOOT_MARK_H
#define OS32_BOOT_MARK_H

/* ext2 s_last_mounted, first four bytes (RSCU). */
#define BOOT_MARK_OFFSET 136
#define BOOT_MARK_VALUE 0x55435352UL

void boot_mark_set(void);
void boot_settled(void);

#endif
