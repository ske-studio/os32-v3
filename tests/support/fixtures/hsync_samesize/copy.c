/* Drive the production replacement path with three one-byte files. */
#define main hsync_main
#include "userland/system/hsync.c"
#undef main
#include "../fail.h"

static int yields, publishing;
void os32_yield_tick(void)
{
    FAIL_IF(publishing, "yield during publish");
    yields++;
}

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

static const char *source = "/host/bin/gshell.bin";
static const char *dest = "/bin/gshell.bin";
static const char *temp = "/bin/.hs~gshell.bin";
static const char manifest_text[] =
    "format=2\nbuild=B\ngenerated=t\ncount=0\nkapi=1\nkapi_version=1\n---\n";
static u8 data[3][sizeof(manifest_text)];
static const char descriptor_path[] = "/host/.deploy/.os32-manifest/new";
static const char tree_path[] = "/host/.deploy/.os32-manifest/data/00000000000000000000000000000000";
static u8 descriptor[HSI_DESC_SIZE] = {'H','M','D','1',1,0,1,[24]=HSI_HEADER_SIZE};
static u32 tree_bytes = HSI_HEADER_SIZE;
static u8 inventory_data[HSI_HEADER_SIZE + HSI_RECORD_SIZE + 1] = {'H','M','T','1',1,0,HSI_HEADER_SIZE,0,HSI_HEADER_SIZE};
static int length = 1, pos[3], fault, nosys, sets;
static u32 times[3];
static int temp_exists, wrote_temp, write_error, suspends, attempts;
static u32 rear_available, rear_block = 1024;
static u32 available = 10000;

static int capacity(const char *path, u32 index, OS32_FsInfo *fs, u32 size)
{
    if (!*path) return -1; /* the current directory, on another volume */
    fs->total_blocks = 10000;
    fs->free_blocks = !str_cmp(path, "/usr") ? rear_available : available;
    fs->block_size = !str_cmp(path, "/usr") ? rear_block : 1024;
    fs->dev[0] = 0;
    return 0;
}

static int suspend_dict(int on) { suspends++; return 0; }

static u32 dest_hi;

static int stat_file(const char *path, OS32_Stat64 *st, u32 bytes)
{
    if (bytes != sizeof(OS32_Stat64)) return OS32_ERR_INVAL;
    if (temp_exists && !str_cmp(path, source)) publishing = 1;
    if (!str_cmp(path, tree_path)) {
        *st = (OS32_Stat64){.size = sizeof(OS32_Stat64), .st_mode = OS_S_IFREG, .st_size_lo = tree_bytes};
        return 0;
    }
    if (!str_cmp(path, "/host/.deploy") || !str_cmp(path, "/hd0/.deploy")) {
        *st = (OS32_Stat64){.size = sizeof(OS32_Stat64), .st_mode = OS_S_IFDIR};
        return 0;
    }
    if (!str_cmp(path, "/hd0") || !str_cmp(path, "/")) {
        *st = (OS32_Stat64){.size = sizeof(OS32_Stat64), .st_mode = OS_S_IFDIR, .st_ino = 2, .st_dev = !str_cmp(path, "/hd0")};
        return 0;
    }
    if (str_cmp(path, source) && str_cmp(path, dest) &&
        (str_cmp(path, temp) || !temp_exists)) return OS32_ERR_NOTFOUND;
    *st = (OS32_Stat64){.size = sizeof(OS32_Stat64), .st_mode = OS_S_IFREG, .st_size_lo = length,
        .st_size_hi = !str_cmp(path, dest) ? dest_hi : 0, .st_mtime = times[!str_cmp(path, source) ? 0 : !str_cmp(path, dest) ? 1 : 2], .st_nlink = 1};
    return 0;
}

static int open_file(const char *path, int flags)
{
    if (flags == KAPI_O_RDONLY) {
        if (!str_cmp(path, descriptor_path)) return 3;
        if (!str_cmp(path, tree_path)) return 4;
        int fd = !str_cmp(path, source) ? 0 : !str_cmp(path, dest) ? 1 : 2;
        if (fd == 2 && (!temp_exists || str_cmp(path, temp))) return OS32_ERR_NOTFOUND;
        pos[fd] = 0;
        return fd;
    }
    if (!str_cmp(path, temp) && !temp_exists &&
        flags == (KAPI_O_WRONLY | KAPI_O_CREAT | KAPI_O_EXCL)) {
        temp_exists = 1;
        return 2;
    }
    return OS32_ERR_IO;
}

static int read_file(int fd, void *buf, u32 size)
{
    if (fd == 3 || fd == 4) {
        const u8 *bytes = fd == 3 ? descriptor : inventory_data;
        u32 len = fd == 3 ? sizeof(descriptor) : tree_bytes;
        if (size != len) return OS32_ERR_IO;
        for (u32 i = 0; i < len; i++) ((u8 *)buf)[i] = bytes[i];
        return len;
    }
    if (fd == 0 && pos[fd] == 1 && fault) return fault == 1 ? 0 : OS32_ERR_IO;
    int n = 0, chunk = fd + 1;
    while (n < (int)size && n < chunk && pos[fd] < length)
        ((u8 *)buf)[n++] = data[fd][pos[fd]++];
    return n;
}

static int write_file(int fd, const void *buf, u32 size)
{
    attempts++;
    if (write_error) return write_error;
    if (fd != 2 || size != (u32)length) return OS32_ERR_IO;
    for (u32 i = 0; i < size; i++) data[fd][i] = ((const u8 *)buf)[i];
    wrote_temp++;
    return size;
}

static void close_file(int fd) { (void)fd; }
static int sync_ok(void) { return 0; }
static u32 tick(void) { return 0; }
static int set_time(const char *path, u32 t) {
    sets++;
    if (nosys) return OS32_ERR_NOSYS;
    times[!str_cmp(path, dest) ? 1 : 2] = t;
    return 0;
}
static int rename_file(const char *from, const char *to) {
    if (str_cmp(from, temp) || str_cmp(to, dest) || !temp_exists) return OS32_ERR_IO;
    for (int i = 0; i < length; i++) data[1][i] = data[2][i];
    times[1] = times[2];
    publishing = temp_exists = 0;
    return 0;
}
static u8 buffer[FILE_BUF_SIZE];
static FileList lists[MAX_DEPTH + 1];
static int list_count;

static void *alloc_buf(u32 n)
{
    static u32 offsets[HSI_MAX_ENTRIES];
    static u8 tree[sizeof(inventory_data)];
    if (n == sizeof(FileList) && list_count <= MAX_DEPTH) return &lists[list_count++];
    if (n == sizeof(offsets)) return offsets;
    if (n == tree_bytes) return tree;
    return n == sizeof(buffer) ? buffer : NULL;
}
static void free_buf(void *ptr)
{
    if (list_count && ptr == &lists[list_count - 1]) list_count--;
}
static const char *devname(const char *p) { return !str_cmp(p, "/hd0") ? "hd0" : ""; }
static int mounted(const char *p) { return !str_cmp(p, "/host"); }
#ifndef BOOT_PROBE
int os32_ls(const char *p, DirCallback cb, void *ctx) { return OS32_ERR_NOTFOUND; }
#endif

static int unlink_file(const char *path)
{
    if (str_cmp(path, temp) || !temp_exists) return OS32_ERR_NOTFOUND;
    publishing = temp_exists = 0;
    return 0;
}

static KernelAPI mock = {
    .kprintf = console_printf, .sys_open = open_file, .sys_stat64 = stat_file,
    .sys_read = read_file, .sys_write = write_file, .sys_close = close_file,
    .sys_unlink = unlink_file, .vfs_sync = sync_ok, .get_tick = tick,
    .sys_set_mtime = set_time, .sys_rename = rename_file, .version = KAPI_VERSION,
    .sys_fs_info = capacity, .ime_dict_suspend = suspend_dict,
    .vfs_devname = devname, .mem_alloc = alloc_buf, .mem_free = free_buf, .sys_is_mounted = mounted,
};

#ifdef BOOT_PROBE
#include "boot.inc"
#elif defined(SPACE_PROBE)
#include "space.inc"
#else
static void run_case(int num, u8 actual, u32 expected_crc, u32 expected_size,
                     u32 inventory_crc)
{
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
    data[0][0] = actual;
    data[1][0] = 'Z';
    temp_exists = wrote_temp = g_copied = g_errors = 0;
    console_printf(0, "case %d\n", num);
    sync_file(source, dest, inventory_entry(source));
    console_printf(0, "errors=%d copied=%d old=%c temp=%d writes=%d\n",
                   g_errors, g_copied, data[1][0], temp_exists, wrote_temp);
}

static void compare_case(const char *name, int dry, int verify, int inventory)
{
    char *argv[] = {"hsync", "--root", "/hd0", "--force-kapi", "-v", (char *)(source + 6),
                    NULL, NULL};
    int argc = 6, rc;
    if (dry) argv[argc++] = "-n";
    if (verify) argv[argc++] = "--verify";
    sets = wrote_temp = 0;
    console_printf(0, "compare-case %s\n", name);
    if (!inventory) rc = hsync_main(argc, argv, &mock);
    else {
        u8 entry[HSI_RECORD_SIZE] = {1, 0, 0, 0, 4};
        u32 crc = crc32_core_final(crc32_core_update(CRC32_INIT, data[0], length));
        for (int i = 0; i < 4; i++) entry[12+i] = crc >> (8*i);
        entry[8] = times[0];
        g_copied = g_unchanged = g_metadata_updated = g_errors = g_dry_run = 0;
        sync_file(source, dest, entry);
        rc = g_errors ? 1 : 0;
    }
    console_printf(0, "result %d %d %d %d %d writes=%d sets=%d byte=%c time=%u\n",
                   rc, g_copied, g_unchanged, g_metadata_updated, g_errors,
                   wrote_temp, sets, data[1][3], times[1]);
}

static int read_pair(int fd, void *buf, u32 size)
{
    return pos[fd]++ < 2 ? (int)size : 0;
}

static int write_pair(int fd, const void *buf, u32 size)
{
    return size;
}

static void check_yield(void)
{
    u32 crc, total;
    const char *reason;
    KernelAPI pair = mock;
    pair.sys_read = read_pair;
    pair.sys_write = write_pair;
    api = &pair;
    file_buf = buffer;
    for (int mode = 0; mode < 3; mode++) {
        g_fep_off = mode == 1;
        g_direct = mode == 2;
        yields = 0;
        FAIL_IF(copy_body(source, 2, &crc, &total, &reason) ||
                total != 2 * FILE_BUF_SIZE, "two chunk copy");
        FAIL_IF(!mode && !yields, "no yield in copy");
        FAIL_IF(mode && yields, "yield during suspended or direct copy");
    }
    g_direct = 0;
    api = &mock;
}

void _start(void)
{
    check_yield();
    const u32 crc_a = 0xd3d99e8b, crc_b = 0x4ad0cf31;
    run_case(1, 'B', crc_a, 1, crc_b);
    run_case(2, 'A', crc_b, 1, crc_a);
    run_case(3, 'B', crc_b, 2, crc_b);
    run_case(4, 'A', crc_a, 1, crc_b);
    length = 4;
    dest = "/hd0/bin/gshell.bin";
    temp = "/hd0/bin/.hs~gshell.bin";
    times[0] = times[1] = 5;
    data[0][0] = data[1][0] = 'A';
    data[0][3] = 'B';
    data[1][3] = 'A';
    compare_case("dry-copy", 1, 0, 0);
    compare_case("copy", 0, 0, 0);
    dest_hi = 1;
    compare_case("large", 0, 0, 0);
    FAIL_IF(!g_errors || g_unchanged, "large destination treated as same");
    dest_hi = 0;
    compare_case("same", 0, 0, 0);
    compare_case("dry-same", 1, 0, 0);
    data[1][3] = 'A';
    compare_case("verify", 0, 1, 0);
    times[0] = 6;
    compare_case("dry-time", 1, 0, 0);
    compare_case("time", 0, 0, 0);
    times[0] = 0;
    compare_case("dry-unknown", 1, 0, 0);
    compare_case("unknown", 0, 0, 0);
    times[0] = 7;
    nosys = 1;
    compare_case("nosys", 0, 0, 0);
    nosys = 0;
    times[0] = times[1];
    for (fault = 1; fault <= 2; fault++) {
        compare_case("read-error", 0, 0, 0);
        compare_case("dry-error", 1, 0, 0);
    }
    fault = 0;
    data[1][3] = 'A';
    compare_case("crc-copy", 0, 0, 1);
    compare_case("crc-same", 0, 0, 1);
    times[0]++;
    compare_case("crc-time", 0, 0, 1);
    g_man_valid = g_man_count = 1;
    g_man[0].size = length;
    compare_case("stale-crc", 0, 0, 1);
    times[0]++;
    compare_case("stale-time", 0, 0, 1);
    g_man[0].crc = crc32_core_final(crc32_core_update(CRC32_INIT, data[0], length));
    g_man[0].size++;
    compare_case("stale-size", 0, 0, 1);
    source = HS_MANIFEST_PATH;
    dest = "/hd0/" HS_MANIFEST_REL;
    temp = "/hd0/.deploy/.hs~manifest.txt";
    data[1][3] = 'A';
    compare_case("manifest-crc", 0, 0, 1);
    length = sizeof(manifest_text) - 1;
    str_ncpy((char *)data[0], manifest_text, sizeof(data[0]));
    str_ncpy((char *)data[1], manifest_text, sizeof(data[1]));
    int build_byte = str_len("format=2\nbuild=");
    data[1][build_byte] = 'A';
    times[1] = times[0];
    char *argv[] = {"hsync", "--root", "/hd0", "--force-kapi", ".deploy"};
    console_printf(0, "compare-case manifest-unlisted\n");
    int rc = hsync_main(5, argv, &mock);
    console_printf(0, "manifest result=%d copied=%d build=%c\n", rc, g_copied, data[1][build_byte]);
    __asm__ volatile("int $0x80" :: "a"(1), "b"(0));
}
#endif
