#include "os32api.h"
#include "cmd_imports.h"

volatile OS32Import os32_cmd_library __attribute__((section(".os32_imports"), aligned(4))) =
    {"libos32cmd", OS32_CMD_VERSION, 0};
struct _reent *_impure_ptr = 0;
int os32_crt_open_flags __attribute__((weak)) = 0;
extern KernelAPI *kapi;
extern char _end[];

void _init(void)
{
    typedef struct _reent *(*init_fn)(KernelAPI *, char *, int);
    init_fn init = *(init_fn *)(os32_cmd_library.base + OS32_SHLIB_ENTRY_OFF);
    _impure_ptr = init(kapi, _end, os32_crt_open_flags);
}

#ifdef __PPC__
#define JUMP(pos) "lis 12,os32_cmd_library+28@ha\n" \
                  "lwz 12,os32_cmd_library+28@l(12)\n" \
                  "lwz 12," #pos "(12)\nmtctr 12\nbctr\n"
#else
#define JUMP(pos) "movl os32_cmd_library+28,%eax\njmp *" #pos "(%eax)\n"
#endif
#define ENTRY(pos, name) __asm__(".pushsection .text.imp." #name ",\"ax\",@progbits\n" \
                                 ".weak " #name "\n.type " #name ",@function\n" \
                                 #name ":\n" JUMP(pos) ".popsection\n");
OS32_CMD_ENTRIES(ENTRY)
