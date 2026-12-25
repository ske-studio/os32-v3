#include "../fail.h"
#include "sys/dev/usb/umass_bbb.h"
#include "fat/fatx_module.h"
#include "loop_contract.h"
#include "dev.h"
#include "wall_time.h"
#include "kstring.h"

#include "reboot.h"
#include "sys.h"

#include "isofs/iso9660.h"

extern u8 medium[], mo[];
static u32 sector = 512;
static int kind, pvds;
static u8 replacement[2880 * 512];
static u8 *inserted = medium;
static int writes, syncs, wp;
static u8 pool[4][64], dma[16384], output[9 * 2048];
static int slots, allocated, fail_alloc, cancel, sense, reads, tur;
static struct usb_xfer *pending;
static const struct usb_class *cls = &usb_stor_class;
static struct usb_iface a, b;

void wall_time_date(ClockDate *t) { *t = (ClockDate){.year=2026, .month=1, .day=1}; }
u32 usbp_ms(void) { static u32 ms; return ++ms; }
u32 usbp_irq_save(void) { return 0; }
void usbp_irq_restore(u32 f) {}
void usbp_log(const char *fmt, ...) {}
int usbp_dma_alloc(u32 n, u32 align, struct usb_dma *d)
{
    FAIL_IF(n != sizeof(dma) || align != 4096 || allocated, "shared_dma");
    if (fail_alloc) return -1;
    allocated++;
    *d = (struct usb_dma){.va=dma, .size=n};
    return 0;
}
int usbp_dma_free(struct usb_dma *d) { allocated--; return 0; }
static int alloc(struct usb_hc *hc, u32 n, u32 align, struct usb_dma *d)
{
    FAIL_IF(slots >= 4 || n != 64, "small_dma");
    d->va = pool[slots++];
    d->size = n;
    return 0;
}
static void release(struct usb_hc *hc, struct usb_dma *d) { slots--; }
int usb_xfer_setup_ext(struct usb_dev *d, struct usb_iface *f, const u8 *ep,
                       u32 max, struct usb_xfer *x)
{
    x->open = 1;
    x->owner = f;
    x->dev = d;
    return 0;
}
void usb_xfer_unsetup_begin(struct usb_xfer *x) { x->open = 0; }
void usb_ctrl_cancel_owner(struct usb_dev *d, struct usb_iface *f) {}
int usb_ctrl_async(struct usb_dev *d, struct usb_iface *f, const struct usb_setup *s,
                   struct usb_dma *dma, u32 off, void (*done)(struct usb_ctrl_req *), void *ctx)
{
    FAIL("unexpected_reset");
}
int usb_xfer_start(struct usb_xfer *x) { pending = x; return 0; }
static void complete(void)
{
    struct usb_xfer *x = pending;
    pending = 0;
    x->actual = x->len;
    x->done(x);
}
void usb_wait(int (*done)(void *), void *ctx)
{
    if (!pending) {
        while (!done(ctx)) {}
        return;
    }
    u8 *p = pending->buf.va;
    u8 op = p[15];
    u32 tag = le32_rd(p + 4), lba = (u32)p[19] << 8 | p[20];
    if (op == 0x28 || op == 0x2a) {
        u32 n = (u32)p[22] << 8 | p[23];
        FAIL_IF(sector == 2048 && (n > 8 || le32_rd(p + 8) != n * sector), "sector_2048_chunks");
        FAIL_IF(kind == 5 && op == 0x2a, "cd_write");
        if (kind == 5 && lba == 16) pvds++;
    }
    int failed = op != 3 && sense;
    if (op == 0x35) syncs++;
    if (!op) tur++;
    complete();
    if (op && op != 0x35) {
        p = pending->buf.va;
        if (cancel && (op == 0x28 || op == 0x2a)) {
            cls->detach(pending->dev, pending->owner);
            FAIL_IF(!dev_find("ud0"), "detach_during_mount_keeps");
            FAIL_IF(done(ctx), "detach_wait_ends_at_cancel_done");
            pending->error = USB_X_CANCELLED;
            complete();
            FAIL_IF(!done(ctx), "cancel_done");
            return;
        }
        if (op == 0x2a) {
            FAIL_IF(pending->len > sizeof(dma) || lba + pending->len / sector > sizeof(replacement) / sector, "write_chunks");
            writes++;
            if (!failed) kmemcpy(inserted + lba * sector, p, pending->len);
        } else if (op == 0x28) {
            FAIL_IF(pending->len > sizeof(dma) || lba + pending->len / sector > sizeof(replacement) / sector, "read_chunks_16k");
            kmemcpy(p, inserted + lba * sector, pending->len);
            reads++;
        } else {
            kmemset(p, 0, pending->len);
            if (op == 0x5a) p[3] = wp;
            else if (op == 0x25) {
                u32 last = sizeof(replacement) / sector - 1;
                p[2] = last >> 8;
                p[3] = last;
                p[6] = sector >> 8;
            } else if (op == 3) {
                p[2] = sense == 0x28 ? 6 : sense == 0x27 ? 7 : sense == 0x20 ? 5 : 2;
                p[12] = sense;
                if (sense == 4) p[13] = 1;
                sense = 0;
            } else if (op == 0x12) p[0] = kind;
            else FAIL("opcode");
        }
        complete();
    }
    p = pending->buf.va;
    le32_wr(p, 0x53425355);
    le32_wr(p + 4, tag);
    p[12] = failed;
    complete();
    FAIL_IF(!done(ctx), "completion");
}

static u8 cfg[] = {9,4,0,0,2,8,6,80,0, 7,5,129,2,64,0,0, 7,5,2,2,64,0,0};
static const struct usb_hc_ops ops = {.buf_alloc=alloc, .buf_free=release};
static struct usb_hc hc = {.ops=&ops};
static struct usb_dev d = {.hc=&hc, .cfg=cfg, .cfg_len=sizeof(cfg), .speed=USB_SPEED_FULL};

static int try_plug(struct usb_iface *f)
{
    *f = (struct usb_iface){.class_code=8, .subclass=6, .protocol=80};
    FAIL_IF(!cls->match(&d, f) || cls->attach(&d, f) != -USB_E_BUSY, "attach");
    usb_wait(bbb_idle, pending->ctx);
    return cls->attach(&d, f);
}

static void plug(struct usb_iface *f)
{
    FAIL_IF(try_plug(f), "inquiry");
}

static int flush_disk(Device *disk)
{
    return dev_block_ioctl(disk, DEV_BLOCK_FLUSH, 0);
}

static void block_tests(Device *disk)
{
    int w = writes;
    FAIL_IF(dev_blk_write_lba(disk, 0, 33, output) || writes != w + 2, "write_chunks");
    FAIL_IF(syncs || flush_disk(disk) || syncs != 1, "write_does_not_flush");
    FAIL_IF(flush_disk(disk) || syncs != 1, "flush_skips_clean");
    sense = 0x11;
    FAIL_IF(dev_blk_write_lba(disk, 0, 1, output) != OS32_ERR_IO || writes != w + 3,
            "write_no_resend");
    FAIL_IF(dev_blk_write_lba(disk, 0, 1, output), "write_before_illegal");
    sense = 0x20;
    FAIL_IF(flush_disk(disk) || dev_blk_write_lba(disk, 0, 1, output) ||
            flush_disk(disk) || syncs != 2, "flush_illegal_no_sync");
    sense = 0x27;
    FAIL_IF(dev_blk_write_lba(disk, 0, 1, output) != DEV_BLOCK_WRITE_PROTECTED ||
            dev_blk_write_lba(disk, 0, 1, output) != DEV_BLOCK_WRITE_PROTECTED ||
            writes != w + 6, "ro_from_sense");
}

static int counts[2], before_reset;

static void send_bytes(const void *buf, u32 size)
{
    int n;
    __asm__ volatile("int $0x80" : "=a"(n) : "a"(4), "b"(1), "c"(buf), "d"(size) : "memory");
    FAIL_IF(n != size, "export");
}

static int reboot_check(void *ctx)
{
    FAIL_IF(syncs != before_reset + 1, "reboot_syncs_first");
    return 0;
}

u16 fd_redirect_ifmt(int fd, int *out_file_fd) { FAIL("redirect"); }
void _halt(void) { FAIL("halt"); }

void platform_reset(void)
{
    send_bytes(counts, sizeof(counts));
    send_bytes(medium, 2880 * 512);
    send_bytes(mo, sizeof(replacement));
    __asm__ volatile("int $0x80" :: "a"(1), "b"(0));
    FAIL("reset");
}

extern KernelAPI *g_api;
extern int shell_copy_stream(const char *, const char *, const char *, u8 *, u32, unsigned long long *);

extern int shell_sync_retry(void);
extern int shell_dd_rejects_ud(void);
extern int usb_discard_messages, sync_failures;

static void file_tests(void)
{
    Device *disk = dev_find("ud0");
    g_api->sys_open = vfs_open;
    g_api->sys_close = vfs_close;
    g_api->sys_read = vfs_read_fd;
    g_api->sys_write = vfs_write_fd;
    g_api->sys_stat64 = vfs_stat64;
    g_api->sys_same_file = vfs_same_file;
    g_api->sys_fs_info = vfs_fs_info;
    g_api->sys_lseek64 = vfs_lseek64;
    g_api->sys_unlink_target = vfs_rm_target;
    g_api->vfs_sync = vfs_sync;
    FAIL_IF(vfs_write("/u/SRC.TXT", "abc", 3) != 3, "copy_source");
    int w = writes, s = syncs;
    for (int i = 0; i < 100; i++) {
        char path[] = "/u/F00.TXT";
        path[4] += i / 10;
        path[5] += i % 10;
        u8 buf[512];
        FAIL_IF(shell_copy_stream("cp", "/u/SRC.TXT", path, buf, sizeof(buf), 0), "copy");
        FAIL_IF(syncs != s + i + 1, "close_flushes_once");
    }
    counts[0] = writes - w;
    counts[1] = syncs - s;
    int fd = vfs_open("/u/F00.TXT", O_WRONLY);
    FAIL_IF(fd < 0 || vfs_seek(fd, 3, 0) < 0 || vfs_write_fd(fd, "def", 3) != 3, "append");
    FAIL_IF(syncs != s + 100, "write_does_not_flush");
    int before_close = sync_failures;
    sense = 0x11;
    vfs_close(fd);
    FAIL_IF(sync_failures != before_close + 1, "close_sync_warning");
    sense = 0x11;
    FAIL_IF(!shell_sync_retry(), "sync_retry");
    FAIL_IF(vfs_rename("/u/F00.TXT", "/u/KEPT.TXT") || vfs_rm("/u/F01.TXT"), "rename_rm");
    FAIL_IF(dev_blk_write_lba(disk, 0, 1, output), "dirty");
    sense = 0x11;
    FAIL_IF(vfs_umount_checked("/u") >= 0, "failed_umount");
    inserted = replacement;
    sense = 0x28;
    FAIL_IF(dev_blk_write_lba(disk, 0, 1, output) != OS32_ERR_STALE, "swap");
    w = writes;
    s = syncs;
    FAIL_IF(dev_blk_write_lba(disk, 0, 1, output) != OS32_ERR_STALE ||
            dev_blk_read_lba(disk, 0, 1, output) != OS32_ERR_STALE ||
            flush_disk(disk) != OS32_ERR_STALE || writes != w || syncs != s, "swap_latches_stale");
    FAIL_IF(vfs_umount_checked("/u") || writes != w || usb_discard_messages != 1,
            "umount_clears_stale");
    FAIL_IF(flush_disk(disk) || syncs != s, "swap_drops_dirty");
    inserted = medium;
    sense = 0x28;
    FAIL_IF(vfs_mount("/u", "ud0", "fat"), "umount_swap_mount_first_try");
}

static void disc(u32 root, u8 value)
{
    kmemset(replacement, 0, sizeof(replacement));
    u8 *p = replacement + ISO_PVD_LBA * sector;
    kmemcpy(p, "\1CD001\1", 7);
    le32_wr(p + ISO_PVD_VOLUME_SIZE, root + 2);
    le16_wr(p + ISO_PVD_BLOCK_SIZE, sector);
    p += ISO_PVD_ROOT_REC;
    p[0] = ISO_ROOT_REC_LEN;
    le32_wr(p + ISO_DR_EXTENT, root);
    le32_wr(p + ISO_DR_DATA_LEN, sector);
    p[ISO_DR_FLAGS] = ISO_FLAG_DIRECTORY;
    p = replacement + root * sector;
    p[0] = ISO_DR_NAME + 1;
    le32_wr(p + ISO_DR_EXTENT, root + 1);
    le32_wr(p + ISO_DR_DATA_LEN, 1);
    p[ISO_DR_NAME_LEN] = 1;
    p[ISO_DR_NAME] = 'A';
    p[sector] = value;
}

static void large_media(void)
{
    sector = 2048;
    kind = 7;
    inserted = mo;
    plug(&a);
    Device *disk = dev_find("ud0");
    int r = reads, w = writes;
    FAIL_IF(!disk || dev_blk_read_lba(disk, 0, 1, output) != OS32_ERR_STALE ||
            reads != r || disk->sect_size != 2048, "sector_change_before_read");
    FAIL_IF(dev_blk_read_lba(disk, 0, 9, output) || reads != r + 2 ||
            memcmp(output, mo, sizeof(output)) ||
            dev_blk_write_lba(disk, 0, 9, output) || writes != w + 2, "sector_2048_chunks");
    FAIL_IF(vfs_mount("/u", "ud0", "fat") || vfs_write("/u/MO.TXT", "hello", 5) != 5 ||
            vfs_umount_checked("/u"), "mo_fat");
    cls->detach(&d, &a);
    cls->release(&d, &a);

    static Device occupied[4];
    FAIL_IF(dev_register_cd(occupied, 0) || vfs_register_fs(&iso9660_ops), "cd_setup");
    kind = 5;
    inserted = replacement;
    disc(30, 'a');
    plug(&a);
    Device *cd = dev_find("cd1");
    FAIL_IF(!cd || dev_find("ud0") || cd->blk_write || cd->blk_write_u32 ||
            cd->cache_generation_only || cd->capacity_unverified, "cd_registers_cdN");
    u32 gen;
    sector = 512;
    FAIL_IF(!dev_media_check(cd, &gen), "cd_rejects_512");
    sector = 2048;
    u32 before;
    FAIL_IF(dev_media_check(cd, &before), "cd_ready");
    int probes = tur;
    sense = 4;
    FAIL_IF(dev_blk_read_lba(cd, 0, 1, output) != OS32_ERR_IO, "cd_becoming");
    sense = 4;
    FAIL_IF(dev_media_check(cd, &gen) || tur != probes + 2 || gen != before + 1,
            "cd_becoming_wait");
    FAIL_IF(vfs_mount("/cd1", "cd1", "iso9660"), "cd_mount");
    int fd = vfs_open("/cd1/A", O_RDONLY);
    FAIL_IF(fd < 0 || pvds != 1, "cd_first");
    disc(40, 'b');
    sense = 0x28;
    FAIL_IF(vfs_read_fd(fd, output, 1) != OS32_ERR_STALE ||
            vfs_read("/cd1/A", output, 1) != 1 || output[0] != 'b' || pvds != 2,
            "cd_swap_rereads_pvd");
    FAIL_IF(vfs_read_fd(fd, output, 1) != VFS_ERR_STALE, "cd_old_fd");
    vfs_close(fd);
    sense = 0x3a;
    FAIL_IF(dev_blk_read_lba(cd, 41, 1, output) != OS32_ERR_STALE ||
            vfs_read("/cd1/A", output, 1) != VFS_ERR_STALE ||
            vfs_read("/cd1/A", output, 1) != 1 || pvds != 3, "cd_reinsert");
    cls->detach(&d, &a);
    cls->release(&d, &a);
    FAIL_IF(dev_find("cd1") != cd || vfs_read("/cd1/A", output, 1) >= 0 ||
            vfs_umount_checked("/cd1") || dev_find("cd1"), "cd_unplug");
    for (int i = 1; i < 4; i++)
        FAIL_IF(dev_register_cd(&occupied[i], -1), "cd_fill");
    FAIL_IF(try_plug(&a) >= 0 || dev_find("cd4"), "cd_no_free_name");
    cls->release(&d, &a);
    for (int i = 0; i < 4; i++) dev_unregister(&occupied[i]);
    sector = 512;
    kind = 0;
}

int probe_storage(void)
{
    FatxModuleApi api;
    fatx_module_init(&api);
    FAIL_IF(vfs_register_fs(api.ops), "register");
    fail_alloc = 1;
    FAIL_IF(cls->attach(&d, &a) >= 0, "dma_failure");
    struct bbb *failed = a.sc;
    FAIL_IF(failed->in.open || failed->out.open, "attach_fail_closes");
    cls->release(&d, &a);
    FAIL_IF(slots, "attach_fail_releases");
    fail_alloc = 0;
    plug(&a);
    Device *disk = dev_find("ud0");
    FAIL_IF(!disk || disk->total_sects, "attach_registers_ud0");
    plug(&b);
    FAIL_IF(!dev_find("ud1"), "second_gets_ud1");
    cls->detach(&d, &b);
    cls->release(&d, &b);
    FAIL_IF(dev_find("ud1") || !allocated, "detach_unmounted_unregisters");
    u32 gen;
    sense = 0x3a;
    FAIL_IF(!dev_media_check(disk, &gen) || tur != 1, "probe_no_medium");
    sense = 0x28;
    FAIL_IF(dev_media_check(disk, &gen) || tur != 3 || disk->total_sects != 2880, "probe_ua_retry");
    FAIL_IF(dev_blk_read_lba(disk, 0, 33, output) || reads != 2 ||
            memcmp(output, medium, 33 * 512), "read_chunks_16k");
    FAIL_IF(!dev_blk_read_lba(disk, 2879, 2, output) || reads != 2, "read_out_of_range");
    block_tests(disk);
    cls->detach(&d, &a);
    cls->release(&d, &a);
    plug(&a);
    wp = 128;
    int before_probe = writes;
    disk = dev_find("ud0");
    FAIL_IF(dev_blk_write_lba(disk, 0, 1, output) != OS32_ERR_STALE || writes != before_probe,
            "sector_change_before_write");
    FAIL_IF(dev_blk_write_lba(disk, 0, 1, output) != DEV_BLOCK_WRITE_PROTECTED, "ro_from_mode_sense");
    wp = 0;
    cancel = 1;
    FAIL_IF(!vfs_mount("/u", "ud0", "fat") || dev_find("ud0"), "failed_mount_release");
    cls->release(&d, &a);
    cancel = 0;
    plug(&a);
    FAIL_IF(vfs_mount("/u", "ud0", "fat"), "outer_mount");
    file_tests();
    FAIL_IF(!shell_dd_rejects_ud(), "dd_rejects_ud");
    FAIL_IF(loop_dev_attach("/u/A.IMG", 0), "attach_loop");
    FAIL_IF(vfs_mount("/i", "lo0", "fat"), "inner_mount");
    disk = dev_find("ud0");
    FAIL_IF(dev_blk_write_lba(disk, 0, 1, output), "before_detach");
    int w = writes;
    cancel = 1;
    FAIL_IF(dev_blk_write_lba(disk, 0, 1, output) != OS32_ERR_IO, "detach_during_write");
    cancel = 0;
    inserted = replacement;
    int before_flush = sync_failures;
    FAIL_IF(flush_disk(disk) != OS32_ERR_IO || sync_failures != before_flush + 1,
            "flush_fails_when_gone_dirty");
    FAIL_IF(!dev_find("ud0"), "detach_mounted_keeps");
    cls->release(&d, &a);
    plug(&b);
    FAIL_IF(!dev_find("ud1") || dev_find("ud0") == dev_find("ud1"), "replug_does_not_reuse_registered");
    FAIL_IF(dev_blk_write_lba(disk, 0, 1, output) != OS32_ERR_IO, "old_mount_write");
    OS32_Stat st;
    FAIL_IF(vfs_stat("/i/missing", &st) != VFS_ERR_STALE, "inner_first_stale");
    FAIL_IF(vfs_umount_checked("/i"), "inner_umount");
    loop_dev_detach(0);
    int before_umount = sync_failures;
    FAIL_IF(vfs_umount_checked("/u") || dev_find("ud0"), "umount_unregisters_gone");
    FAIL_IF(sync_failures != before_umount + 1, "umount_sync_warning");
    cls->detach(&d, &b);
    cls->release(&d, &b);
    FAIL_IF(slots || allocated, "dma_release");
    FAIL_IF(writes != w || usb_discard_messages != 2, "replug_no_write");
    for (u32 i = 0; i < sizeof(replacement); i++)
        FAIL_IF(replacement[i], "replacement_changed");
    large_media();
    inserted = medium;
    plug(&a);
    FAIL_IF(vfs_mount("/u", "ud0", "fat"), "reboot_mount");
    int fd = vfs_open("/u/BOOT.TXT", O_CREAT | O_WRONLY);
    FAIL_IF(fd < 0 || vfs_write_fd(fd, "boot", 4) != 4, "reboot_write");
    before_reset = syncs;
    static struct reboot_hook hook = {.run=reboot_check};
    sys_register_reboot(&hook);
    sys_reboot();
    FAIL("reboot_return");
}
