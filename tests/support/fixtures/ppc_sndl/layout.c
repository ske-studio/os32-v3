#include "os32x_hdr.h"
#include "os32_kapi_slots.h"

int main(void)
{
    const u32 app = OS32X_FLAG_PPC32 | OS32X_FLAG_RING3;
    OS32Header h = {
        .magic = OS32X_MAGIC, .version = OS32X_HDR_VERSION, .header_size = OS32X_HDR_SIZE,
        .kapi_abi_generation = OS32_KAPI_ABI_GENERATION,
        .memory_layout_generation = OS32_MEMORY_LAYOUT_GENERATION,
        .flags = app | OS32X_FLAG_SND, .shlib_protocol = OS32_SHLIB_PROTOCOL,
        .load_addr = 0x80100000, .text_size = 4096, .code_size = 4096,
        .kapi_data_off = KAPI_DATA_FIELDS_OFF, .min_api_ver = KAPI_VERSION
    };
#define CHECK(expected, id) if (os32x_layout_check(&h, sizeof(h), KAPI_DATA_FIELDS_OFF) != (expected)) return id
    CHECK(OS32X_LAYOUT_OK, 1);
    h.flags |= OS32X_FLAG_WITH_GUI;
    CHECK(OS32X_LAYOUT_PROTOCOL, 2);
    h.flags = OS32X_FLAG_PPC32 | OS32X_FLAG_SND;
    CHECK(OS32X_LAYOUT_PROTOCOL, 3);
    h.flags = app | OS32X_FLAG_SND;
    h.shlib_protocol = 0;
    CHECK(OS32X_LAYOUT_PROTOCOL, 4);
    h.flags = app;
    h.shlib_protocol = OS32_SHLIB_PROTOCOL + 1;
    CHECK(OS32X_LAYOUT_PROTOCOL, 5);
    return 0;
}

void _start(void)
{
    __asm__ volatile("int $0x80" : : "a"(1), "b"(main()));
}
