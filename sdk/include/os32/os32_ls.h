/* Value enumeration packet, KAPI v70; names are NUL-terminated. */
#ifndef OS32_PUBLIC_LS_H
#define OS32_PUBLIC_LS_H
#define OS32_LS_BATCH 14
#define OS32_LS_NAME_SIZE 256
typedef struct {
    char name[OS32_LS_NAME_SIZE];
    unsigned long size;
    unsigned char type;
    unsigned char size_hi[3];
} OS32_LsEntry;
#define OS32_LS_SIZE_HI(e) ((unsigned long)(e).size_hi[0] | \
    ((unsigned long)(e).size_hi[1] << 8) | ((unsigned long)(e).size_hi[2] << 16))
typedef struct {
    unsigned long count;
    int result;
    unsigned long done;
    OS32_LsEntry entries[OS32_LS_BATCH];
} OS32_LsPacket;
#endif
