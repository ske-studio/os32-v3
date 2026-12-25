#include "umass_bbb.h"
#include "dev.h"
#include "kprintf.h"
#include "kstring.h"

#define USBSTOR_UNITS 4
#define SECTOR 512u

struct stor_unit {
    struct bbb b;
    Device dev;
    u8 attached, registered, mounts, stale, need_probe;
    volatile u8 gone;
    u32 gen;
    char id[26];
};

static struct stor_unit units[USBSTOR_UNITS];
static struct usb_dma data;
static u32 generation;

static int command(struct stor_unit *u, u8 op, struct usb_dma *buf, u32 lba, u16 count)
{
    struct bbb_cmd c;
    u32 actual;
    if (scsi_command(&c, op, buf, lba, count, count * SECTOR)) return SCSI_E_IO;
    int rc = scsi_run(&u->b, c.cdb, c.cdb_len, c.dir, buf, c.len, c.timeout_ms, &actual);
    if (rc) return rc;
    return actual == c.len ? SCSI_OK : SCSI_E_IO;
}

static int elapsed(void *arg)
{
    return usbp_ms() - *(u32 *)arg >= 100;
}

static u32 be32(const u8 *p)
{
    return (u32)p[0] << 24 | (u32)p[1] << 16 | (u32)p[2] << 8 | p[3];
}

static int media(Device *d, u32 *gen)
{
    struct stor_unit *u = d->priv;
    if (u->gone) return OS32_ERR_IO;
    if (u->stale) return OS32_ERR_STALE;
    if (u->need_probe) {
        u32 start = usbp_ms();
        int changes = 0;
        struct usb_dma *small = &u->b.small[0];
        for (;;) {
            int rc = command(u, 0, 0, 0, 0);
            if (!rc) rc = command(u, 0x25, small, 0, 0);
            if (u->gone) return OS32_ERR_IO;
            if (!rc) break;
            if (rc == SCSI_E_CHANGED && changes++ < 3) continue;
            u32 now = usbp_ms();
            if (rc == SCSI_E_BECOMING && now - start < 10000) {
                usb_wait(elapsed, &now);
                continue;
            }
            kprintf(7, "%s: %s\n", d->name, rc == SCSI_E_NOMEDIA ? "no medium" : "not ready");
            return OS32_ERR_IO;
        }
        const u8 *p = small->va;
        u32 last = be32(p), size = be32(p + 4);
        if (last == U32_MAX || size != SECTOR) {
            if (last == U32_MAX) kprintf(7, "%s: unsupported capacity\n", d->name);
            else kprintf(7, "%s: unsupported sector size %u\n", d->name, size);
            return OS32_ERR_IO;
        }
        d->sect_size = size;
        d->total_sects = last + 1;
        u->gen = ++generation;
        u->need_probe = 0;
    }
    *gen = u->gen;
    return 0;
}

static int read_blocks(Device *d, u32 lba, int count, void *buf)
{
    struct stor_unit *u = d->priv;
    u32 gen;
    int rc = media(d, &gen);
    if (rc) return rc;
    if (count < 0 || (count && !buf) || lba > d->total_sects ||
        (u32)count > d->total_sects - lba) return OS32_ERR_IO;
    u8 *dst = buf;
    while (count) {
        u32 n = (u32)count > USB_BULK_MAX / SECTOR ? USB_BULK_MAX / SECTOR : (u32)count;
        rc = command(u, 0x28, &data, lba, n);
        if (u->gone) return OS32_ERR_IO;
        if (rc == SCSI_E_CHANGED || rc == SCSI_E_NOMEDIA) {
            u->need_probe = 1;
            if (u->mounts) {
                u->stale = 1;
                kprintf(7, "%s: medium changed, umount first\n", d->name);
                return OS32_ERR_STALE;
            }
        }
        if (rc) return OS32_ERR_IO;
        kmemcpy(dst, data.va, n * SECTOR);
        dst += n * SECTOR;
        lba += n;
        count -= n;
    }
    return 0;
}

static void unregister_idle(struct stor_unit *u)
{
    if (u->registered && !u->mounts && u->gone) {
        dev_unregister(&u->dev);
        u->registered = 0;
    }
}

static int ioctl(Device *d, int cmd, void *arg)
{
    (void)arg;
    struct stor_unit *u = d->priv;
    if (cmd == DEV_BLOCK_BACKING_STALE) return u->gone || u->stale ? 2 : 0;
    u32 flags = usbp_irq_save();
    int rc = 0;
    if (cmd == DEV_BLOCK_MOUNTED) u->mounts++;
    else if (cmd == DEV_BLOCK_UNMOUNTED && u->mounts) {
        if (!--u->mounts) {
            u->stale = 0;
            u->need_probe = 1;
            unregister_idle(u);
        }
    } else rc = -1;
    usbp_irq_restore(flags);
    return rc;
}

static int match(struct usb_dev *d, struct usb_iface *f)
{
    (void)d;
    return f->class_code == 8 && f->protocol == 0x50 &&
           (f->subclass == 6 || f->subclass == 2 || f->subclass == 5);
}

static int attach(struct usb_dev *d, struct usb_iface *f)
{
    static const char *const names[] = {"ud0", "ud1"};
    struct stor_unit *u = f->sc;
    if (!u) {
        for (int i = 0; i < USBSTOR_UNITS; i++)
            if (!units[i].attached && !units[i].registered) {
                u = &units[i];
                break;
            }
        if (!u) return -USB_E_NOMEM;
        kmemset(u, 0, sizeof(*u));
        f->sc = u;
        u->attached = u->need_probe = 1;
        if (bbb_open(&u->b, d, f)) goto fail;
        if (!data.va && usbp_dma_alloc(USB_BULK_MAX, 4096, &data)) {
            usbp_log("[usb] storage: DMA unavailable");
            goto fail;
        }
        struct bbb_cmd c;
        if (scsi_command(&c, 0x12, &u->b.small[0], 0, 0, 0) || bbb_start(&u->b, &c))
            goto fail;
        return -USB_E_BUSY;
    }
    if (!bbb_idle(&u->b)) return -USB_E_BUSY;
    if (u->b.result != BBB_OK || u->b.actual < 36) goto fail;
    const u8 *p = u->b.small[0].va;
    unsigned type = p[0] & 31;
    if (type != 0 && type != 7) goto fail;
    kmemcpy(u->id, p + 8, 8);
    u->id[8] = ' ';
    kmemcpy(u->id + 9, p + 16, 16);
    for (int i = 24; i >= 0 && u->id[i] == ' '; i--) u->id[i] = 0;
    for (unsigned i = 0; i < 2; i++) {
        if (dev_find(names[i])) continue;
        u->dev.name = names[i];
        u->dev.type = DEV_BLOCK;
        u->dev.bus_type = DEV_BUS_USB;
        u->dev.bus_id = i;
        u->dev.priv = u;
        u->dev.media_check = media;
        u->dev.blk_read_u32 = read_blocks;
        u->dev.ioctl = ioctl;
        if (dev_register(&u->dev)) goto fail;
        u->registered = 1;
        usbp_log("[usb] %s: %s type=%02x speed=%s", names[i], u->id, type,
                 d->speed == USB_SPEED_HIGH ? "high" : "full");
        return 0;
    }
    usbp_log("[usb] storage: no free ud");
fail:
    bbb_close(&u->b);
    return -USB_E_INVAL;
}

static void detach(struct usb_dev *d, struct usb_iface *f)
{
    (void)d;
    struct stor_unit *u = f->sc;
    u->gone = 1;
    bbb_close(&u->b);
    usbp_log("[usb] %s removed%s", u->dev.name, u->mounts ? " while mounted" : "");
    unregister_idle(u);
}

static void gone(struct usb_dev *d, struct usb_iface *f)
{
    (void)d;
    struct stor_unit *u = f->sc;
    if (!u) return;
    u->gone = u->b.gone = 1;
    unregister_idle(u);
}

static void release(struct usb_dev *d, struct usb_iface *f)
{
    (void)d;
    struct stor_unit *u = f->sc;
    if (!u) return;
    bbb_release(&u->b);
    u->attached = 0;
    for (int i = 0; i < USBSTOR_UNITS; i++)
        if (units[i].attached) return;
    if (data.va) {
        usbp_dma_free(&data);
        data.va = 0;
    }
}

const struct usb_class usb_stor_class = {
    .log = "[usb] storage %u:%u.%u addr=%u iface=%u rc=%d",
    .match = match, .attach = attach, .detach = detach, .gone = gone, .release = release
};
