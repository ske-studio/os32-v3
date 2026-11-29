/* Drive the production replacement path with three one-byte files. */
#define main hsync_main
#include "userland/system/hsync.c"
#undef main

extern void console_printf(u8 color, const char *fmt, ...);
u8 con_backend_printf_attr(u8 input) { return input; }

void console_write(const char *s, u32 size, u8 color)
{
    (void)color;
    __asm__ volatile("int $0x80" :: "a"(4), "b"(1), "c"(s), "d"(size) : "memory");
}

void shell_print(const char *s, u8 color)
{
    console_write(s, str_len(s), color);
}

void shell_print_utf8(const char *s, u8 color)
{
    shell_print(s, color);
}

static const char source[] = "/host/bin/gshell.bin";
static const char dest[] = "/bin/gshell.bin";
static const char temp[] = "/bin/.hs~gshell.bin";
static u8 data[3];
static int temp_exists, read_pos, wrote_temp;

static int stat_file(const char *path, OS32_Stat *st)
{
    if (str_cmp(path, source) && str_cmp(path, dest) &&
        (str_cmp(path, temp) || !temp_exists)) return OS32_ERR_NOTFOUND;
    *st = (OS32_Stat){.st_mode = OS_S_IFREG, .st_size = 1, .st_nlink = 1};
    return 0;
}

static int open_file(const char *path, int flags)
{
    if (!str_cmp(path, source) && flags == KAPI_O_RDONLY) {
        read_pos = 0;
        return 0;
    }
    if (!str_cmp(path, dest)) return 1;
    if (!str_cmp(path, temp) && !temp_exists &&
        flags == (KAPI_O_WRONLY | KAPI_O_CREAT | KAPI_O_EXCL)) {
        temp_exists = 1;
        return 2;
    }
    return OS32_ERR_IO;
}

static int read_file(int fd, void *buf, u32 size)
{
    if (fd != 0 || !size) return OS32_ERR_IO;
    if (read_pos++) return 0;
    *(u8 *)buf = data[fd];
    return 1;
}

static int write_file(int fd, const void *buf, u32 size)
{
    if (fd < 1 || fd > 2 || size != 1) return OS32_ERR_IO;
    data[fd] = *(const u8 *)buf;
    if (fd == 2) wrote_temp++;
    return 1;
}

static void close_file(int fd) { (void)fd; }
static int unexpected_sync(void) { return OS32_ERR_IO; }

static int unlink_file(const char *path)
{
    if (str_cmp(path, temp) || !temp_exists) return OS32_ERR_NOTFOUND;
    temp_exists = 0;
    return 0;
}

static KernelAPI mock = {
    .kprintf = console_printf, .sys_open = open_file, .sys_stat = stat_file,
    .sys_read = read_file, .sys_write = write_file, .sys_close = close_file,
    .sys_unlink = unlink_file, .vfs_sync = unexpected_sync,
};

static void run_case(int num, u8 actual, u32 expected_crc, u32 expected_size,
                     u32 inventory_crc)
{
    static u8 buffer[FILE_BUF_SIZE];
    static u32 offset;
    u8 entry[HSI_RECORD_SIZE + sizeof("gshell.bin")] = {1, 0, 10, 0, 1};
    for (unsigned i = 0; i < 4; i++) entry[12+i] = inventory_crc >> (8*i);
    str_ncpy((char *)entry + HSI_RECORD_SIZE, "gshell.bin", sizeof("gshell.bin"));
    str_ncpy(g_inventory_root, "/host/bin", sizeof(g_inventory_root));
    g_inventory = (HsInventory){.count = 1, .offsets = &offset, .data = entry};
    g_inventory_active = 1;
    g_man_valid = g_man_count = g_force = 1;
    g_man[0] = (ManEntry){.path = "bin/gshell.bin", .crc = expected_crc, .size = expected_size};
    file_buf = buffer;
    api = &mock;
    data[0] = actual;
    data[1] = 'Z';
    temp_exists = wrote_temp = g_copied = g_errors = 0;
    console_printf(0, "case %d\n", num);
    sync_file(source, dest, inventory_entry(source));
    console_printf(0, "errors=%d copied=%d old=%c temp=%d writes=%d\n",
                   g_errors, g_copied, data[1], temp_exists, wrote_temp);
}

void _start(void)
{
    const u32 crc_a = 0xd3d99e8b, crc_b = 0x4ad0cf31;
    run_case(1, 'B', crc_a, 1, crc_b);
    run_case(2, 'A', crc_b, 1, crc_a);
    run_case(3, 'B', crc_b, 2, crc_b);
    run_case(4, 'A', crc_a, 1, crc_b);
    __asm__ volatile("int $0x80" :: "a"(1), "b"(0));
}
