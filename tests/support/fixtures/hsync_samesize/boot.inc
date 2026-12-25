/* N4 §4-3. Deliberately enumerate the kernel first. */
#if PLATFORM_HSYNC_KERNEL_VK32
#define TEST_KERNEL "vmkernel.lz4"
#define FOREIGN_FLAGS OS32X_FLAG_PPC32
#else
#define TEST_KERNEL "vmkernel.elf"
#define FOREIGN_FLAGS 0
#endif

static int interrupted;
int os32_ls(const char *p, DirCallback cb, void *ctx)
{
    if (str_cmp(p, "/host/boot")) return 0;
    DirEntry_Ext entries[] = {
        {.name = TEST_KERNEL}, {.name = PLATFORM_HSYNC_LAN_MODULE}, {.name = "sqlite.mod"}
    };
    for (int i = 0; i < 3; ++i) {
        entries[i].type = OS32_FILE_TYPE_FILE;
        cb(&entries[i], ctx);
    }
    return 0;
}

static int boot_stat(const char *p, OS32_Stat64 *st, u32 bytes)
{
    if (bytes != sizeof(OS32_Stat64)) return OS32_ERR_INVAL;
    if (!str_cmp(p, "/host/boot/" PLATFORM_HSYNC_LAN_MODULE) || !str_cmp(p, "/host/boot/sqlite.mod")) {
        if (interrupted && !str_cmp(p, "/host/boot/sqlite.mod")) return OS32_ERR_IO;
        *st = (OS32_Stat64){.size = sizeof(OS32_Stat64), .st_mode = OS_S_IFREG, .st_size_lo = 1};
        return 0;
    }
    return stat_file(p, st, bytes);
}

static int no_record(BootImageInfo *out) { return OS32_ERR_IO; }

void _start(void)
{
    char *argv[] = {"hsync", "--root", "/hd0", "--force-kapi", "-n", "sys/shell.bin"};
    source = HS_SOURCE_SHELL;
    dest = "/hd0/sys/shell.bin";
    length = OS32X_HDR_SIZE;
    le32_wr(data[0], OS32X_MAGIC);
    le32_wr(data[0]+4, OS32X_HDR_SIZE);
    le32_wr(data[0]+8, OS32X_HDR_VERSION);
    le32_wr(data[0]+12, FOREIGN_FLAGS);
    int rc = hsync_main(6, argv, &mock);
    console_printf(0, "machine rc=%d copies=%d\n", rc, g_copied);

    file_buf = buffer;
    mock.sys_stat64 = boot_stat;
    mock.boot_image_info = no_record;
    g_inventory_active = g_man_valid = g_force = 0;
    g_dry_run = g_verbose = 1;
    source = "/host" HS_KERNEL_PATH;
    dest = "/hd0" HS_KERNEL_PATH;
    length = 1;
    data[0][0] = 'A';
    for (int i = 0; i < 3; ++i) {
        console_printf(0, "boot run %d\n", i);
        interrupted = i == 1;
        data[1][0] = i ? 'A' : 'B';
        g_errors = g_copied = 0;
        sync_directory("/host/boot", "/hd0/boot", 0);
        console_printf(0, "errors=%d planned=%d\n", g_errors, g_copied);
    }
    __asm__ volatile("int $0x80" :: "a"(1), "b"(0));
}
