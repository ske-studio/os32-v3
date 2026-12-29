/* Boot C runs with its normal window, staging, and output addresses. Redirect
 * the bootinfo page (below the Linux minimum mapping) to an ordinary array. */
#include "boot/boot_defs.h"
static u32 info[64];
u32 handoff_free_pages(void);
#undef BOOTINFO_BASE
#define BOOTINFO_BASE ((u32)info)
#include "boot/boot_main.c"
#undef KIB
#include "platform_memory.h"

static u8 window[65536] __attribute__((section(".window")));
static u8 high[LAYOUT_MEM_BOOT_STAGING_SIZE + 1] __attribute__((section(".high")));
static u8 output[VK32_LOAD_END - VK32_LOAD_MIN] __attribute__((section(".output")));
static u8 disk[2 * 1024 * 1024];
static struct {
    u32 disk_bytes, size, crc, close_at, copy_bytes, expected_rc, limit, message;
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
    /* disk_image places file data at partition block 16. */
    if (scenario.message == 1 && sector >= 2 + 16 * 2) stop(15);
    if (sector >= scenario.disk_bytes / 512) stop(11);
    for (int i = 0; i < 512; ++i) dst[i] = disk[sector * 512 + i];
}

int boot_a20_ready(void)
{
    u8 *peer = ++probes == scenario.close_at ? window : output + LOAD_BUF;
    u8 *probe = window;
    u8 saved = *window;
    int ready;
    __asm__ volatile ("call boot_a20_compare" : "=a"(ready), "+c"(probe), "+d"(peer)
                      : : "memory", "cc");
    if (*window != saved || output[LOAD_BUF] != 0) stop(12);
    return ready;
}
static unsigned diagnostic;
void boot_print_asm(u32 row, const char *s)
{
    static const char *const names[] = {"size", "A20", "File read FAIL!",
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

/* Same image as the HDD run. Exercise the actual
 * FD chain check, PM window copy and VK32 decoder for each sector size. */
extern int pm_entry32(void);
u32 var_size, var_copied, vk32_img_crc;
const u8 *vk32_input;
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
    for (int broken = 0; broken <= (sectors > 1); ++broken) {
        if (broken) fat[3] = fat[4] = 0xff;
        __asm__ volatile ("call fat_chain_check"
                          : "=a"(result), "=c"(count)
                          : "a"(2), "d"(size), "S"(fat)
                          : "memory", "cc");
        if (size > MAX_IMAGE_SIZE) {
            if (result != 1) stop(20);
            return;
        }
        if (result != (broken ? 2u : 0u) || count != sectors) stop(21);
    }
    if (scenario.close_at || scenario.expected_rc == (u32)-3) return;
    u8 *image = disk + 2 * 512 + 16 * 1024;
    var_size = size;
    int rc;
    for (u32 pos = 0; pos < size; ) {
        u32 n = size - pos;
        if (n > sizeof(window)) n = sizeof(window);
        for (u32 i = 0; i < sizeof(window); ++i) window[i] = i < n ? image[pos+i] : 0;
        rc = pm_entry32();
        pos += n;
        if (vk32_input && vk32_input != high) stop(25);
        if (var_copied != pos || high[pos] != UNWRITTEN) stop(22);
        if (pos < size && (rc != 1 || vk32_input)) stop(24);
    }
    if (vk32_input != high) stop(25);
    for (u32 i = 0; i < size; ++i) if (high[i] != image[i]) stop(23);
    int expected = scenario.message == 4 ? VK32_ERR_FILE_CRC :
                   scenario.message == 5 ? VK32_ERR_DST :
                   scenario.message == 6 ? VK32_ERR_ENTRY_CRC : 0;
    if (rc != expected || (!rc && vk32_img_crc != scenario.crc)) stop(24);
}

/* The RAM gate mutation reads the BIOS byte through this host substitute. */
static int ram_checked;
u8 bios_read_401(void)
{
    ram_checked = 1;
    return 0x78;
}

/* A rejected kernel makes boot_main go on to /boot/rescue.img, which this disk
 * lacks. Look at the rejection itself. */
static int kernel_only(void)
{
    u32 part;
    if (find_partition(&part) || ext2m_init(part)) stop(16);
    return load_kernel("/boot/vmkernel.lz4", 0);
}

void _start(void)
{
    read_exact(&scenario, sizeof(scenario));
    if (scenario.disk_bytes > sizeof(disk)) stop(13);
    read_exact(disk, scenario.disk_bytes);
    for (u32 i = 0; i < sizeof(window); i++) window[i] = UNWRITTEN;
    for (u32 i = 0; i < sizeof(high); i++) high[i] = UNWRITTEN;
    int rc = scenario.expected_rc ? kernel_only() : boot_main();
    if (!scenario.expected_rc && ram_checked && rc == BOOT_ERR_READ) stop(26);
    if (rc != (int)scenario.expected_rc || diagnostic != scenario.message) stop(1);
    if (scenario.limit && (error_length != scenario.size || error_limit != scenario.limit)) stop(2);
    if (platform_boot_staging_in_use()) stop(3);
    for (u32 i = scenario.copy_bytes; i < sizeof(high); i++)
        if (high[i] != UNWRITTEN) stop(4);
    for (u32 i = 0; i < sizeof(window); i++)
        if (window[i] != UNWRITTEN) stop(4);
    for (u32 i = 0; i < scenario.copy_bytes; i++)
        if (high[i] != disk[2 * 512 + 16 * 1024 + i]) stop(5);
    if (rc) {
        /* The entry CRC is checked after decode. All other tested errors
         * precede the first write to the output window. */
        u32 written = diagnostic == 6 ? *(u32 *)(high + VK32_COMMON_SIZE + VK32_ENTRY_OFF_RAW_SIZE) : 0;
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
