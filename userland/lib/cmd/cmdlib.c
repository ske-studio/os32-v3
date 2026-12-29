#include "os32api.h"
#include <reent.h>

extern char __shlib_data_start[], __shlib_data_pages[], __shlib_text_pages[];
const struct {
    unsigned long magic, version, nfunc;
    void *data, *dpages, *tpages;
    unsigned long protocol, zero;
} __os32_shlib_header __attribute__((section(".shlib_hdr"), used)) = {
    0x42494C53ul, 0, 0, __shlib_data_start, __shlib_data_pages, __shlib_text_pages,
    OS32_SHLIB_PROTOCOL, 0
};
OS32_KAPI_LAYOUT_STAMP();
OS32_GENERATIONS_STAMP();

KernelAPI *kapi;
int os32_crt_read_yield = 1;
extern char *os32_crt_heap_start;
extern int os32_crt_open_flags;

struct _reent *os32_cmd_init(KernelAPI *api, char *heap_start, int open_flags)
{
    kapi = api;
    os32_crt_heap_start = heap_start;
    os32_crt_open_flags = open_flags;
    return _impure_ptr;
}
