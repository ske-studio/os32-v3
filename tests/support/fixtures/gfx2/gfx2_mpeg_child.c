#include "memmap.h"
#include "os32_kapi_shared.h"
#include "expected_red.h"

extern const u8 packaged[], packaged_end[], product_image[], product_end[];
extern int mpeg_bind(u32 base, u32 version, u32 count, u32 protocol,
                     KernelAPI *api, const u32 **entries);

static unsigned attached;
static u8 heap[1024 * 1024] __attribute__((aligned(16)));
static u32 heap_used;

static void *allocate(u32 bytes)
{
    u32 aligned = (bytes + 15) & ~15u;
    if (aligned > sizeof(heap) - heap_used) __builtin_trap();
    void *p = heap + heap_used;
    heap_used += aligned;
    return p;
}

static void screen_info(void *out)
{
    GFX_ScreenInfo *s = out;
    attached++;
    s->flags = GFX_CAP_DIRECT;
    s->reserved[0] = 1;
    s->width = s->height = 8;
    s->format = GFX_FMT_PACKED8;
}

static const u32 *load(const u8 *image, const u8 *end)
{
    const u32 *outer = (const u32 *)image;
    const u32 base = outer[10], bytes = outer[5], bss = outer[6], header = outer[1];
    if (header != 64 || header + bytes != (u32)(end - image) ||
        base != MEM_SHLIB_BASE || bytes > MEM_SHLIB_SIZE || bss > MEM_SHLIB_SIZE - bytes)
        return NULL;
    u32 args[] = {base, MEM_SHLIB_SIZE, 7, 0x32, U32_MAX, 0}, result;
    __asm__ volatile("int $0x80" : "=a"(result) : "0"(90), "b"(args) : "memory");
    if (result != base) return NULL;
    u8 *dst = (u8 *)base;
    for (u32 i = 0; i < bytes; i++) dst[i] = image[header + i];
    return (const u32 *)base;
}

static int child(void)
{
    static KernelAPI api = {.version = KAPI_VERSION, .mem_alloc = allocate,
                            .gfx_screen_info = screen_info};
    const u32 *header = load(packaged, packaged_end);
    const u32 *entries = NULL;
    if (!header || mpeg_bind(MEM_SHLIB_BASE, 4, 126, OS32_SHLIB_PROTOCOL, &api, &entries) ||
        entries != header + 8) return 1;
    u32 (*slot125)(u32, u32) = (void *)entries[125];
    if (slot125(0x1357, 0x1234) != 0x0163) return 2;

    header = load(product_image, product_end);
    entries = NULL;
    if (!header || header[1] != PRODUCT_EXPORT_VERSION || header[2] != PRODUCT_EXPORT_COUNT) return 1;
    /* Slot 37 (current_clip) is gated and reads no device state. */
    void (*current_clip)(void *) = (void *)header[8 + 37];
    u32 clip[] = {1, ~0u, ~0u, 2};
    current_clip(clip + 1);
    if (clip[0] != 1 || clip[1] != ~0u || clip[2] != ~0u || clip[3] != 2 ||
        mpeg_bind(MEM_SHLIB_BASE, PRODUCT_EXPORT_VERSION, PRODUCT_EXPORT_COUNT,
                  OS32_SHLIB_PROTOCOL, &api, &entries) || entries != header + 8 || attached != 0 || heap_used != 0)
        return 1;
    current_clip(clip + 1);
    if (clip[0] != 1 || clip[1] || clip[2] || clip[3] != 2 || attached || heap_used) return 4;
    /* 6f: the product child must bind v4/126, initialize through slot 0,
     * execute the real slot 125 after retiring the prefix and read back the
     * destination plane (93, with the untouched bytes preserving sentinels). */
    entries = NULL;
    if (mpeg_bind(MEM_SHLIB_BASE, 4, 126, OS32_SHLIB_PROTOCOL, &api, &entries) != -1 ||
        entries || attached != 0 || heap_used != 0 || header[2] > 125) return 3;
    EXPECTED_RED("6f: product slot 0 initialized but MPEG bind rejected the old product export table");
    return 0;
}

void child_start(void)
{
    __asm__ volatile("int $0x80" :: "a"(1), "b"(child()));
    __builtin_unreachable();
}
