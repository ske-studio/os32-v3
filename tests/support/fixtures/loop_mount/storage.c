#include "os32_kapi_shared.h"
#include "../fail.h"
#include "ext2.h"
#include "ext2_medium_contract.h"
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
static int kind, pvds, empty_tray;
static u8 replacement[2880 * 512];
static u8 *inserted = medium;
static u32 capacity = sizeof(replacement);
static int format_writes;

static int writes, syncs, wp, detach_after, fail_flush;
static u8 pool[4][64], output[33 * 2048];
static u8 window[USB_BULK_MAX] __attribute__((aligned(4096)));
static u8 *last_data;
static int unmapped;
static int slots, allocated, fail_alloc, cancel, sense, reads, tur;
static struct usb_xfer *pending;
static const struct usb_class *cls = &usb_stor_class;
static struct usb_iface a, b;

/* The host provides a sparse, writable image on stdin for the large disk. */
static void image_io(u32 offset, void *buf, int len, int writing)
{
    int rc;
    __asm__ volatile("int $0x80" : "=a"(rc) : "a"(19), "b"(0), "c"(offset), "d"(0) : "memory");
    FAIL_IF(rc != offset, "USB image seek");
    __asm__ volatile("int $0x80" : "=a"(rc) : "a"(writing ? 4 : 3), "b"(0), "c"(buf), "d"(len) : "memory");
    FAIL_IF(rc != len, "USB image transfer");
}

void wall_time_date(ClockDate *t) { *t = (ClockDate){.year=2026, .month=1, .day=1}; }
u32 usbp_ms(void) { static u32 ms; return ++ms; }
u32 usbp_irq_save(void) { return 0; }
void usbp_irq_restore(u32 f) {}
void usbp_log(const char *fmt, ...) {}
void *usbp_win_alloc(u32 n)
{
    FAIL_IF(n != sizeof(window) || allocated, "window_reuse");
    if (fail_alloc) return NULL;
    allocated++;
    return window;
}
int usbp_dma_pages(const void *va, u32 len, int to_mem, u32 *pages)
{
    FAIL_IF(sector == 2048 && len > USB_BULK_MAX, "sector_2048_chunks");
    FAIL_IF(to_mem && len > USB_BULK_MAX, "read_chunks_64k");
    FAIL_IF(!to_mem && len > USB_BULK_MAX, "write_chunks");
    if (unmapped && va == output) return -1;
    u32 addr = (uptr)va;
    for (u32 page = addr & ~4095u; page < addr + len; page += 4096)
        *pages++ = page;
    return 0;
}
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
    u32 tag = le32_rd(p + 4), lba = (u32)p[17] << 24 | (u32)p[18] << 16 | (u32)p[19] << 8 | p[20];
    if (op == 0x28 || op == 0x2a) {
        u32 n = (u32)p[22] << 8 | p[23];
        FAIL_IF(sector == 2048 && le32_rd(p + 8) != n * sector, "sector_2048_chunks");
        FAIL_IF(kind == 5 && op == 0x2a, "cd_write");
        if (kind == 5 && !sense && lba <= ISO_PVD_LBA && lba + n > ISO_PVD_LBA) pvds++;
    }
    if (op == 0x35 && fail_flush) sense = 0x3a;
    int failed = op != 3 && sense;
    if (op == 0x35) syncs++;
    if (!op) tur++;
    complete();
    if (op && op != 0x35) {
        p = pending->buf.va;
        if (op == 0x28 || op == 0x2a) {
            struct usb_dma *data = &pending->buf;
            FAIL_IF(p || !data->pages || data->bus >= 4096, "page_list");
            last_data = p = (u8 *)(uptr)(data->pages[0] + data->bus);
        }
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
            FAIL_IF(lba + pending->len / sector > capacity / sector, "write_chunks");
            writes++;
            if (detach_after && writes == detach_after) cancel = 1;
            if (!failed) {
                if (inserted) kmemcpy(inserted + lba * sector, p, pending->len);
                else image_io(lba * sector, p, pending->len, 1);
            }
        } else if (op == 0x28) {
            FAIL_IF(lba + pending->len / sector > capacity / sector, "read_chunks_64k");
            if (inserted) kmemcpy(p, inserted + lba * sector, pending->len);
            else image_io(lba * sector, p, pending->len, 0);
            reads++;
        } else {
            kmemset(p, 0, pending->len);
            if (op == 0x5a) p[3] = wp;
            else if (op == 0x25) {
                u32 last = capacity / sector - 1;
                p[0] = last >> 24;
                p[1] = last >> 16;
                p[2] = last >> 8;
                p[3] = last;
                p[6] = sector >> 8;
            } else if (op == 3) {
                p[2] = sense == 0x28 ? 6 : sense == 0x27 ? 7 : sense == 0x20 ? 5 : 2;
                p[12] = sense;
                if (sense == 4) p[13] = 1;
                if (!empty_tray) sense = 0;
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
    FAIL_IF(dev_blk_write_lba(disk, 0, 129, output) || writes != w + 2, "write_chunks");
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
void fd_redirect_flush_all(void) { }
void _halt(void) { FAIL("halt"); }

void platform_reset(void)
{
    send_bytes(counts, sizeof(counts));
    send_bytes(medium, 2880 * 512);
    send_bytes(mo, sizeof(replacement));
    send_bytes(replacement, sizeof(replacement));
    send_bytes(&format_writes, sizeof(format_writes));
    __asm__ volatile("int $0x80" :: "a"(1), "b"(0));
    FAIL("reset");
}

extern KernelAPI *g_api;
extern int shell_copy_stream(const char *, const char *, const char *, u8 *, u32, unsigned long long *);

extern int shell_sync_retry(void);
extern int shell_dd_sector_size(void);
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
    FAIL_IF(dev_blk_read_lba(disk, 0, 33, output) || reads != r + 2 ||
            memcmp(output, mo, sizeof(output)) ||
            dev_blk_write_lba(disk, 0, 33, output) || writes != w + 2, "sector_2048_chunks");
    FAIL_IF(vfs_mount("/u", "ud0", "fat") || vfs_write("/u/MO.TXT", "hello", 5) != 5 ||
            vfs_umount_checked("/u"), "mo_fat");
    cls->detach(&d, &a);
    cls->release(&d, &a);

    static Device occupied[4];
    FAIL_IF(dev_register_cd(occupied, 0) || vfs_register_fs(&iso9660_ops), "cd_setup");
    kind = 5;
    inserted = replacement;
    disc(31, 'a'); /* File data starts in the next window, so READ sees the swap. */
    plug(&a);
    Device *cd = dev_find("cd1");
    FAIL_IF(!cd || dev_find("ud0") || cd->blk_write || cd->blk_write_u32 ||
            cd->capacity_unverified, "cd_registers_cdN");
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
    FAIL_IF(fd < 0, "cd_first");
    disc(40, 'b');
    sense = 0x28;
    FAIL_IF(vfs_read_fd(fd, output, 1) != OS32_ERR_STALE ||
            vfs_read("/cd1/A", output, 1) != 1 || output[0] != 'b' || pvds != 2,
            "cd_swap_rereads_pvd");
    FAIL_IF(vfs_read_fd(fd, output, 1) != VFS_ERR_STALE, "cd_old_fd");
    vfs_close(fd);
    sense = 0x3a;
    FAIL_IF(dev_blk_read_lba(cd, 64, 1, output) != OS32_ERR_STALE ||
            vfs_read("/cd1/A", output, 1) != 1 || pvds != 3, "cd_reinsert");
    disc(44, 'c');
    sense = 0x28;
    fd = vfs_open("/cd1/A", O_RDONLY);
    FAIL_IF(fd < 0 || vfs_read_fd(fd, output, 1) != 1 || output[0] != 'c', "usb_cd_open");
    vfs_close(fd);
    empty_tray = 1;
    sense = 0x3a;
    FAIL_IF(vfs_open("/cd1/A", O_RDONLY) != OS32_ERR_NOMEDIUM, "usb_empty_tray");
    empty_tray = sense = 0;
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

static void usb_ext2(void)
{
    int drv = OS32_DRV_USB(0), w = writes, s = syncs;
    FAIL_IF(ext2_init() || ext2_medium_register(EXT2_MEDIUM_USB, &ext2_medium_usb_ops),
            "usb_ext2_init");
    FAIL_IF(!ext2_format(drv, 0), "absent_usb");
    kmemset(replacement, 0, sizeof(replacement));
    inserted = replacement;
    plug(&a);
    sense = 0x3a;
    FAIL_IF(!ext2_format(drv, 0), "usb_no_medium");
    sector = 2048;
    FAIL_IF(!ext2_format(drv, 0) || !vfs_mount("/u", "ud0", "ext2"), "usb_rejects_2048");
    sector = 512;
    wp = 128;
    FAIL_IF(!ext2_format(drv, 0) || writes != w, "usb_protected");
    wp = 0;
    inserted = medium;
    FAIL_IF(dev_blk_read_lba(dev_find("ud0"), 0, 0, NULL), "usb_confirm");
    inserted = replacement;
    kmemset(replacement, 0xa5, sizeof(replacement));
    sense = 0x28;
    FAIL_IF(dev_blk_read_lba(dev_find("ud0"), 0, 0, NULL) || !ext2_format(drv, 0) ||
            writes != w + 1 || sense, "format_medium_changed_on_first_write");
    for (u32 i = 0; i < sizeof(replacement); i++)
        FAIL_IF(replacement[i] != 0xa5, "format_changed_new_medium");
    kmemset(replacement, 0, sizeof(replacement));
    w = writes;
    inserted = output;
    detach_after = w + 1;
    FAIL_IF(!ext2_format(drv, 0) || dev_find("ud0") || writes != w + 1, "format_detach");
    detach_after = 0;
    inserted = replacement;
    cls->release(&d, &a);
    cancel = 0;
    plug(&a);
    for (u32 i = 0; i < sizeof(replacement); i++)
        FAIL_IF(replacement[i], "format_replacement_changed");
    fail_flush = 1;
    FAIL_IF(!ext2_format(drv, 0) || syncs != s + 1, "usb_format_flush_error");
    fail_flush = 0;
    FAIL_IF(ext2_format(drv, 0) || syncs != s + 2, "usb_format_flush");
    FAIL_IF(vfs_mount("/u", "ud0", "ext2"), "usb_ext2_mount");
    w = writes;
    FAIL_IF(ext2_format(drv, 0) != EXT2_ERR_BUSY || writes != w, "format_mounted_ud_busy");
    int fd = vfs_open("/u/probe", O_CREAT | O_WRONLY);
    s = syncs;
    FAIL_IF(fd < 0 || vfs_write_fd(fd, "hello", 5) != 5 || vfs_sync_fd(fd) ||
            syncs != s + 1, "usb_ext2_fsync");
    vfs_close(fd);
    FAIL_IF(vfs_umount_checked("/u") || vfs_mount("/u", "ud0", "ext2"), "usb_ext2_remount");
    /* Allocate the indirect table at the tail first so blocks 12..75 stay contiguous. */
    enum { start = 12 * 1024, chunk = 64 * 1024, tail = start + chunk, end = 80 * 1024 };
    fd = vfs_open("/u/ahead", O_CREAT | O_RDWR);
    FAIL_IF(fd < 0 || vfs_seek(fd, tail, SEEK_SET) != tail ||
            vfs_write_fd(fd, medium + tail, end - tail) != end - tail ||
            vfs_seek(fd, 0, SEEK_SET) || vfs_write_fd(fd, medium, tail) != tail ||
            vfs_seek(fd, start, SEEK_SET) != start ||
            vfs_read_fd(fd, output, chunk) != chunk ||
            vfs_seek(fd, start, SEEK_SET) != start, "read_ahead_once");
    kmemset(output, 0, chunk);
    FAIL_IF(vfs_read_ahead(fd, output, chunk), "read_ahead_once");
    int r = reads;
    FAIL_IF(!pending || vfs_read_fd(fd, output, chunk) != chunk ||
            reads != r + 1 || memcmp(output, medium + start, chunk) || pending, "read_ahead_once");
    FAIL_IF(vfs_seek(fd, start, SEEK_SET) != start || vfs_read_ahead(fd, output, chunk) ||
            !pending || vfs_seek(fd, 0, SEEK_END) != end ||
            vfs_read_fd(fd, output, chunk) || pending, "read_ahead_once");
    vfs_close(fd);
    FAIL_IF(vfs_write("/u/a.iso", output, 512) < 0 || loop_dev_attach("/u/a.iso", 0),
            "usb_ext2_loop");
    Device *loop = dev_find("lo0");
    FAIL_IF(dev_block_ioctl(loop, DEV_BLOCK_BACKING_STALE, NULL), "usb_ext2_live");
    FAIL_IF(vfs_sync(), "usb_ext2_sync");
    cls->detach(&d, &a);
    FAIL_IF(dev_block_ioctl(loop, DEV_BLOCK_BACKING_STALE, NULL) != 1, "usb_ext2_stale");
    loop_dev_detach(0);
    FAIL_IF(vfs_umount_checked("/u"), "usb_ext2_umount");
    cls->release(&d, &a);
}

int probe_storage(void)
{
    FatxModuleApi api;
    fatx_module_init(&api);
    FAIL_IF(vfs_register_fs(api.ops), "register");
    fail_alloc = 1;
    plug(&a);
    Device *disk = dev_find("ud0");
    u32 gen;
    FAIL_IF(!disk || disk->total_sects || allocated, "attach_registers_ud0");
    FAIL_IF(dev_media_check(disk, &gen) != OS32_ERR_IO || tur, "window_failure");
    fail_alloc = 0;
    plug(&b);
    FAIL_IF(!dev_find("ud1"), "second_gets_ud1");
    cls->detach(&d, &b);
    cls->release(&d, &b);
    FAIL_IF(dev_find("ud1") || allocated, "detach_unmounted_unregisters");
    sense = 0x3a;
    FAIL_IF(!dev_media_check(disk, &gen) || tur != 1, "probe_no_medium");
    sense = 0x28;
    FAIL_IF(dev_media_check(disk, &gen) || tur != 3 || disk->total_sects != 2880, "probe_ua_retry");
    FAIL_IF(dev_blk_read_lba(disk, 0, 1, output) || reads != 1 || last_data != window ||
            dev_blk_read_lba(disk, 7, 3, output) || reads != 1 ||
            memcmp(output, medium + 7 * 512, 3 * 512), "window_hit");
    FAIL_IF(dev_blk_read_lba(disk, 128, 129, output) || reads != 3 ||
            memcmp(output, medium + 128 * 512, 129 * 512), "read_chunks_64k");
    unmapped = 1;
    FAIL_IF(dev_blk_read_lba(disk, 0, 128, output) || reads != 4 || last_data != window ||
            memcmp(output, medium, USB_BULK_MAX) ||
            dev_blk_write_lba(disk, 0, 1, output) || last_data != window, "window_fallback");
    unmapped = 0;
    FAIL_IF(dev_blk_read_lba(disk, 0, 129, output) || reads != 6 ||
            memcmp(output, medium, 129 * 512), "read_chunks_64k");
    FAIL_IF(dev_blk_read_lba(disk, 0, 128, output) || reads != 7 || last_data != output ||
            dev_blk_write_lba(disk, 0, 1, output) || last_data != output ||
            dev_blk_read_lba(disk, 128, 1, output + 65536) || reads != 7 ||
            dev_blk_write_lba(disk, 127, 2, output) ||
            dev_blk_read_lba(disk, 128, 1, output + 130 * 512) || reads != 7 ||
            memcmp(output + 130 * 512, output + 512, 512) ||
            dev_blk_write_lba(disk, 127, 2, output + 127 * 512), "window_overlap");
    FAIL_IF(!dev_blk_read_lba(disk, 2879, 2, output) || reads != 7, "read_out_of_range");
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
    FAIL_IF(!shell_dd_sector_size(), "dd_sector_size");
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
    FAIL_IF(slots || allocated != 1, "window_retained");
    FAIL_IF(writes != w || usb_discard_messages != 2, "replug_no_write");
    for (u32 i = 0; i < sizeof(replacement); i++)
        FAIL_IF(replacement[i], "replacement_changed");
    large_media();
    usb_ext2();
    inserted = NULL;
    capacity = LARGE_BYTES;
    plug(&a);
    int start = writes;
    FAIL_IF(ext2_format(OS32_DRV_USB(0), 0), "large_usb_format");
    format_writes = writes - start;
    FAIL_IF(vfs_mount("/u", "ud0", "ext2") || vfs_write("/u/probe", "hello", 5) < 0 ||
            vfs_umount_checked("/u"), "large_usb_mount_write_umount");
    cls->detach(&d, &a);
    cls->release(&d, &a);
    capacity = sizeof(replacement);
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
