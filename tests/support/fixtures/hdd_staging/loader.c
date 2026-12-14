/* Boot C runs with its normal low, staging, and output addresses. Redirect
 * the bootinfo page (below the Linux minimum mapping) to an ordinary array. */
#include "boot/boot_defs.h"
static u32 info[64];
u32 handoff_free_pages(void);
#undef BOOTINFO_BASE
#define BOOTINFO_BASE ((u32)info)
#include "boot/boot_main.c"
#undef KIB
#include "platform_memory.h"

static u8 low[LOW_IMAGE_SIZE + 1] __attribute__((section(".low")));
static u8 high[LAYOUT_MEM_BOOT_STAGING_SIZE + 1] __attribute__((section(".high")));
static u8 output[VK32_LOAD_END - VK32_LOAD_MIN] __attribute__((section(".output")));
static u8 disk[2 * 1024 * 1024];
static struct {
    u32 disk_bytes, size, crc, ram, close_at, copy_bytes, expected_rc, limit, message;
} scenario;
enum { UNWRITTEN = 0xcc };
static u32 probes, error_length, error_limit;
u8 param_da, param_heads = 1, param_spt = 1;

static void stop(int code)
{
    __asm__ volatile ("int $0x80" :: "a"(1), "b"(code));
    __builtin_unreachable();
}
static void read_exact(void *buffer, u32 n)
{
    u8 *p = buffer;
    while (n) {
        int got;
        __asm__ volatile ("int $0x80" : "=a"(got) : "0"(3), "b"(0), "c"(p), "d"(n) : "memory");
        if (got <= 0) stop(10);
        p += got;
        n -= got;
    }
}
void boot_read_sector_asm(u32 sector, u8 *dst)
{
    if (sector >= scenario.disk_bytes / 512) stop(11);
    for (int i = 0; i < 512; ++i) dst[i] = disk[sector * 512 + i];
}
unsigned __wrap_boot_ram_units(void) { return scenario.ram; }

int boot_a20_ready(void)
{
    u8 *peer = ++probes == scenario.close_at ? low : output + LOAD_BUF;
    u8 *probe = low;
    u8 saved = *low;
    int ready;
    __asm__ volatile ("call boot_a20_compare" : "=a"(ready), "+c"(probe), "+d"(peer)
                      : : "memory", "cc");
    if (*low != saved || output[LOAD_BUF] != 0) stop(12);
    return ready;
}
static unsigned diagnostic;
void boot_print_asm(u32 row, const char *s)
{
    static const char *const names[] = {"size", "RAM", "A20", "File read FAIL!",
        "VK32: image CRC mismatch", "VK32: load address out of range", "VK32: entry CRC mismatch"};
    (void)row;
    for (unsigned i = 0; i < sizeof(names)/sizeof(names[0]); i++) {
        const char *a = s, *b = names[i];
        while (*b && *b == *a) { ++a; ++b; }
        if (!*a && !*b) diagnostic = i + 1;
    }
}
void boot_size_error(u32 length, u32 limit)
{
    error_length = length;
    error_limit = limit;
}

/* Same image and RAM declaration as the HDD run. Exercise the actual
 * FD chain check, PM window copy and VK32 decoder for each sector size. */
extern int pm_vk32_boot(const u8 *, u32, u8 *, u32 *);
static u8 fat[4608];
static void check_fd(unsigned shift)
{
    u32 size = scenario.size;
    u32 sectors = (size + (1u << shift) - 1) >> shift;
    for (u32 i = 2; i < sectors + 2; i++) {
        u32 next = i == sectors + 1 ? 0xfff : i + 1;
        u32 offset = i + i / 2;
        next <<= (i & 1) * 4;
        fat[offset] |= next;
        fat[offset + 1] |= next >> 8;
    }
    u32 result, count;
    for (int broken = 0; broken <= 1; ++broken) {
        if (broken) fat[3] = fat[4] = 0xff;
        __asm__ volatile ("call fd_limit; call fat_chain_check"
                          : "=a"(result), "=c"(count)
                          : "a"(2), "b"(scenario.ram), "d"(size), "S"(fat)
                          : "memory", "cc");
        if (size > MAX_IMAGE_SIZE || scenario.message == 2) {
            if (result != 1) stop(20);
            return;
        }
        if (result != (broken ? 2u : 0u) || count != sectors) stop(21);
    }
    if (scenario.close_at || scenario.expected_rc == (u32)-3) return;
    u8 *image = disk + 2 * 512 + 16 * 1024;
    u8 *input = size > LOW_IMAGE_SIZE ? high : low;
    if (input == low) {
        for (u32 i = 0; i < size; ++i) low[i] = image[i];
    } else {
        u32 pos = 0;
        while (pos < size) {
            u32 n = size - pos;
            if (n > 65536) n = 65536;
            for (u32 i = 0; i < 65536; ++i) low[i] = i < n ? image[pos+i] : 0;
            u32 end = pos + n;
            __asm__ volatile ("call fd_copy_window" : "+a"(pos) : "d"(size)
                              : "esi", "edi", "ecx", "memory", "cc");
            if (pos != end || high[end] != UNWRITTEN) stop(22);
        }
    }
    for (u32 i = 0; i < size; ++i) if (input[i] != image[i]) stop(23);
    u32 crc = 0;
    int rc = pm_vk32_boot(input, size, output, &crc);
    int expected = scenario.message == 5 ? VK32_ERR_FILE_CRC :
                   scenario.message == 6 ? VK32_ERR_DST :
                   scenario.message == 7 ? VK32_ERR_ENTRY_CRC : 0;
    if (rc != expected || (!rc && crc != scenario.crc)) stop(24);
}

void _start(void)
{
    read_exact(&scenario, sizeof(scenario));
    if (scenario.disk_bytes > sizeof(disk)) stop(13);
    read_exact(disk, scenario.disk_bytes);
    for (u32 i = 0; i < sizeof(low); i++) low[i] = UNWRITTEN;
    for (u32 i = 0; i < sizeof(high); i++) high[i] = UNWRITTEN;
    int rc = boot_main();
    if (rc != (int)scenario.expected_rc || diagnostic != scenario.message) stop(1);
    if (scenario.limit && (error_length != scenario.size || error_limit != scenario.limit)) stop(2);
    if (platform_boot_staging_in_use()) stop(3);
    u8 *dest = scenario.size > LOW_IMAGE_SIZE ? high : low;
    u8 *other = dest == high ? low : high;
    u32 used_capacity = dest == high ? sizeof(high) : sizeof(low);
    u32 unused_capacity = dest == high ? sizeof(low) : sizeof(high);
    for (u32 i = scenario.copy_bytes; i < used_capacity; i++)
        if (dest[i] != UNWRITTEN) stop(4);
    for (u32 i = 0; i < unused_capacity; i++)
        if (other[i] != UNWRITTEN) stop(4);
    for (u32 i = 0; i < scenario.copy_bytes; i++)
        if (dest[i] != disk[2 * 512 + 16 * 1024 + i]) stop(5);
    if (rc) {
        /* The entry CRC is checked after decode. All other tested errors
         * precede the first write to the output window. */
        u32 written = diagnostic == 7 ? *(u32 *)(dest + VK32_COMMON_SIZE + VK32_ENTRY_OFF_RAW_SIZE) : 0;
        for (u32 i = written; i < sizeof(output); i++) if (output[i]) stop(6);
        if (info[BI_OFF_IMG_CHECK/4]) stop(7);
    } else if (info[BI_OFF_IMG_SIZE/4] != scenario.size ||
               info[BI_OFF_IMG_CRC/4] != scenario.crc ||
               info[BI_OFF_IMG_CHECK/4] != (scenario.size ^ scenario.crc ^ BOOTINFO_IMG_KEY))
        stop(8);
    if (!rc) {
        u32 pages = handoff_free_pages();
        if (!pages) stop(14);
        __asm__ volatile ("int $0x80" :: "a"(4), "b"(1), "c"(&pages), "d"(sizeof(pages)) : "memory");
    }
    for (u32 i = 0; i < sizeof(high); i++) high[i] = UNWRITTEN;
    for (u32 i = 0; i < sizeof(output); i++) output[i] = 0;
    check_fd(FD_SECTOR_SHIFT);
    stop(0);
}
