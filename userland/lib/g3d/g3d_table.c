#include "g3d_int.h"

extern char __shlib_data_start[], __shlib_data_pages[], __shlib_text_pages[];
#define X(n) (void *)g3d_e_##n,
const struct { unsigned long magic, version, nfunc; void *data, *dpages, *tpages; unsigned long protocol, zero;
               void *entry[G3D_NFUNC]; } __os32_shlib_header __attribute__((section(".shlib_hdr"), used)) =
    { 0x42494C53ul, G3D_SHLIB_VERSION, G3D_NFUNC, __shlib_data_start, __shlib_data_pages, __shlib_text_pages,
      OS32_SHLIB_PROTOCOL, 0, { G3D_ENTRIES(X) } };
#undef X
OS32_KAPI_LAYOUT_STAMP();
unsigned long g3d_data_anchor = 1;              /* 生の像を data の頭まで届かせる (mkshlib の「invalid shlib code range」) */
OS32_GENERATIONS_STAMP();

KernelAPI *kapi;

int g3d_e_init(KernelAPI *api)
{
    kapi = api;
    return 0;
}
