#ifndef FIXTURE_LANBENCH_OS32API_H
#define FIXTURE_LANBENCH_OS32API_H
#include <stdint.h>
#include <fcntl.h>
typedef uint32_t u32;
typedef uint8_t u8;
typedef struct {
    int (*sys_time_now)(u32 *, u32 *);
    int (*kdebug_call)(unsigned, void *, unsigned);
    int (*sys_yield)(void);
    int (*sys_open)(const char *, int);
    int (*sys_read)(int, void *, unsigned);
    int (*sys_write)(int, const void *, unsigned);
    void (*sys_close)(int);
} KernelAPI;
#define KAPI_O_RDONLY O_RDONLY
#define KAPI_O_WRONLY O_WRONLY
#define KAPI_O_CREAT O_CREAT
#define KAPI_O_TRUNC O_TRUNC

#define LANBENCH_START 22U
#define LANBENCH_STOP 23U
#define LANBENCH_READ 24U
#endif
