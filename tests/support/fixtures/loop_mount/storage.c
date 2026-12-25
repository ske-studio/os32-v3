#include "../fail.h"
#include "sys/dev/usb/umass_bbb.h"
#include "fat/fatx_module.h"
#include "loop_contract.h"
#include "dev.h"
#include "wall_time.h"
#include "kstring.h"

extern const u8 medium[];
static u8 pool[4][64], dma[16384], output[33 * 512];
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
    u8 *p = pending->buf.va;
    u8 op = p[15];
    u32 tag = le32_rd(p + 4), lba = (u32)p[19] << 8 | p[20];
    int failed = !op && sense;
    if (!op) tur++;
    complete();
    if (op) {
        p = pending->buf.va;
        if (op == 0x28) {
            if (cancel) {
                cls->detach(pending->dev, pending->owner);
                FAIL_IF(!dev_find("ud0"), "detach_during_mount_keeps");
                FAIL_IF(done(ctx), "detach_wait_ends_at_cancel_done");
                pending->error = USB_X_CANCELLED;
                complete();
                FAIL_IF(!done(ctx), "cancel_done");
                return;
            }
            FAIL_IF(pending->len > sizeof(dma) || lba + pending->len / 512 > 2880, "read_chunks_16k");
            kmemcpy(p, medium + lba * 512, pending->len);
            reads++;
        } else {
            kmemset(p, 0, pending->len);
            if (op == 0x25) {
                p[2] = 11;
                p[3] = 63;
                p[6] = 2;
            } else if (op == 3) {
                p[2] = sense == 0x28 ? 6 : 2;
                p[12] = sense;
                sense = 0;
            } else if (op != 0x12) FAIL("opcode");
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

static void plug(struct usb_iface *f)
{
    *f = (struct usb_iface){.class_code=8, .subclass=6, .protocol=80};
    FAIL_IF(!cls->match(&d, f) || cls->attach(&d, f) != -USB_E_BUSY, "attach");
    usb_wait(bbb_idle, pending->ctx);
    FAIL_IF(cls->attach(&d, f), "inquiry");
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
            memcmp(output, medium, sizeof(output)), "read_chunks_16k");
    FAIL_IF(!dev_blk_read_lba(disk, 2879, 2, output) || reads != 2, "read_out_of_range");
    cancel = 1;
    FAIL_IF(!vfs_mount("/u", "ud0", "fat") || dev_find("ud0"), "failed_mount_release");
    cls->release(&d, &a);
    cancel = 0;
    plug(&a);
    FAIL_IF(vfs_mount("/u", "ud0", "fat"), "outer_mount");
    FAIL_IF(loop_dev_attach("/u/A.IMG", 0), "attach_loop");
    FAIL_IF(vfs_mount("/i", "lo0", "fat"), "inner_mount");
    cls->detach(&d, &a);
    FAIL_IF(!dev_find("ud0"), "detach_mounted_keeps");
    cls->release(&d, &a);
    plug(&b);
    FAIL_IF(!dev_find("ud1") || dev_find("ud0") == dev_find("ud1"), "replug_does_not_reuse_registered");
    OS32_Stat st;
    FAIL_IF(vfs_stat("/i/missing", &st) != VFS_ERR_STALE, "inner_first_stale");
    FAIL_IF(vfs_umount_checked("/i"), "inner_umount");
    loop_dev_detach(0);
    FAIL_IF(vfs_umount_checked("/u") || dev_find("ud0"), "umount_unregisters_gone");
    cls->detach(&d, &b);
    cls->release(&d, &b);
    FAIL_IF(slots || allocated, "dma_release");
    return 0;
}
