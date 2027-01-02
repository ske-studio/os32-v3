#include "endian_be.h"
#include "umass_bbb.h"
#include "os32_kapi_shared.h"
#include "dev.h"
#include "kprintf.h"
#include "kstring.h"

#define USBSTOR_UNITS 4
#define CD_SECTOR 2048u

struct stor_unit {
    struct bbb b;
    Device dev;
    u8 attached, registered, mounts, stale, need_probe;
    u8 ro, dirty, no_sync, cd;
    volatile u8 gone;
    u32 gen, win_lba, win_n;
    char id[26];
};

static struct stor_unit units[USBSTOR_UNITS];
static u8 *win[USBSTOR_UNITS];
static u32 pages[USB_SG_PAGES]; /* 前景の命令は一度に 1 つ。先読みは ahead が持つ。 */
static u32 generation;

static struct { struct stor_unit *u; u32 pages[USB_SG_PAGES]; } ahead;
/* 投げた読みを待って片付ける。1 = 全部入った、0 = 無い・失敗 (呼び手が読み直す)、負 = 媒体が替わった・抜けた */
static int settle(struct stor_unit *u)
{
    if (ahead.u != u) return 0;
    ahead.u = 0;
    usb_wait(bbb_idle, &u->b);
    int full = u->b.actual == u->b.cmd.len, rc = scsi_result(&u->b);
    return !rc ? full : rc == SCSI_E_CHANGED || rc == SCSI_E_NOMEDIA || rc == SCSI_E_GONE ? rc : 0;
}

static int read_start(struct stor_unit *u, const struct dev_read_ahead *r)
{
    struct bbb_cmd c;
    u32 len = r->count * u->dev.sect_size;
    if (u->gone || u->stale || u->need_probe || len > USB_BULK_MAX ||
        r->lba > u->dev.total_sects || r->count > u->dev.total_sects - r->lba ||
        usbp_dma_pages(r->dst, len, 1, ahead.pages) < 0) return -1;
    struct usb_dma buf = {.bus = (uptr)r->dst & 4095u, .size = len, .pages = ahead.pages};
    if (scsi_command(&c, 0x28, &buf, r->lba, r->count, len)) return -1;
    u32 flags = usbp_irq_save();
    int rc = bbb_start(&u->b, &c);
    usbp_irq_restore(flags);
    if (!rc) ahead.u = u;
    return rc;
}

static int command(struct stor_unit *u, u8 op, struct usb_dma *buf, u32 lba, u16 count)
{
    struct bbb_cmd c;
    u32 actual;
    int rc = settle(u);
    if (rc < 0) return rc;
    if (scsi_command(&c, op, buf, lba, count, count * u->dev.sect_size)) return SCSI_E_IO;
    rc = scsi_run(&u->b, c.cdb, c.cdb_len, c.dir, buf, c.len, c.timeout_ms, &actual);
    if (rc) return rc;
    return actual == c.len ? SCSI_OK : SCSI_E_IO;
}

static int elapsed(void *arg)
{
    return usbp_ms() - *(u32 *)arg >= 100;
}

static int media(Device *d, u32 *gen)
{
    struct stor_unit *u = d->priv;
    if (u->gone) return OS32_ERR_IO;
    if (u->stale) return OS32_ERR_STALE;
    if (u->need_probe) {
        u->win_n = 0;
        u8 **slot = &win[u - units];
        if (!*slot) {
            *slot = usbp_win_alloc(USB_BULK_MAX);
            if (!*slot) {
                usbp_log("[usb] storage: no memory");
                return OS32_ERR_IO;
            }
        }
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
            if (u->cd && rc == SCSI_E_NOMEDIA) return OS32_ERR_NOMEDIUM;
            console_printf(7, "%s: %s\n", d->name, rc == SCSI_E_NOMEDIA ? "no medium" : "not ready");
            return OS32_ERR_IO;
        }
        const u8 *p = small->va;
        u32 last = be32(p), size = be32(p + 4);
        if (last == U32_MAX || (size != CD_SECTOR && (u->cd || size != 512))) {
            if (last == U32_MAX) console_printf(7, "%s: unsupported capacity\n", d->name);
            else console_printf(7, "%s: unsupported sector size %u\n", d->name, size);
            return OS32_ERR_IO;
        }
        int mode = u->cd ? 0 : command(u, 0x5a, small, 0, 0);
        if (u->gone || mode == SCSI_E_CHANGED || mode == SCSI_E_NOMEDIA)
            return OS32_ERR_IO;
        u->ro = u->cd || (!mode && (p[3] & 0x80));
        d->sect_size = size;
        d->total_sects = last + 1;
        u->gen = ++generation;
        u->need_probe = 0;
    }
    *gen = u->gen;
    return 0;
}

static int transfer_result(struct stor_unit *u, int rc)
{
    if (u->gone) return OS32_ERR_IO;
    if (u->cd && rc == SCSI_E_BECOMING) u->need_probe = 1;
    if (rc == SCSI_E_CHANGED || rc == SCSI_E_NOMEDIA) {
        u->gen = ++generation;
        u->need_probe = 1;
        if (u->mounts && !u->cd) {
            u->stale = 1;
            console_printf(7, "%s: medium changed, umount first\n", u->dev.name);
        } else u->dirty = 0;
        return OS32_ERR_STALE;
    }
    return rc ? OS32_ERR_IO : 0;
}

static int flush(struct stor_unit *u)
{
    if (!u->dirty) return 0;
    /* 抜去は command を飛ばし、転送中の抜去と同じ transfer_result で扱う。 */
    if (!u->gone && u->stale) return OS32_ERR_STALE;
    int rc = u->gone || u->no_sync ? 0 : command(u, 0x35, 0, 0, 0);
    if (rc == SCSI_E_ILLEGAL) {
        u->no_sync = 1;
        rc = 0;
    }
    rc = transfer_result(u, rc);
    if (!rc) u->dirty = 0;
    else if (rc == OS32_ERR_IO) console_printf(7, "%s: sync failed\n", u->dev.name);
    return rc;
}

enum { NO_PAGES = 1 };

static int carry(struct stor_unit *u, int write, u32 lba, u32 n, const void *mem)
{
    u32 len = n * u->dev.sect_size;
    if (usbp_dma_pages(mem, len, !write, pages) < 0) return NO_PAGES;
    struct usb_dma buf = {.bus = (uptr)mem & 4095u, .size = len, .pages = pages};
    return command(u, write ? 0x2a : 0x28, &buf, lba, n);
}

static int blocks(Device *d, u32 lba, int count, u8 *dst, const u8 *src, int write)
{
    struct stor_unit *u = d->priv;
    u32 gen;
    int size = d->sect_size;
    int rc = media(d, &gen);
    if (rc) return rc;
    if (size != d->sect_size) return OS32_ERR_STALE;
    if (write && u->ro) return DEV_BLOCK_WRITE_PROTECTED;
    if (count < 0 || (count && !dst && !src) || lba > d->total_sects ||
        (u32)count > d->total_sects - lba) return OS32_ERR_IO;
    u32 limit = USB_BULK_MAX / size;
    u8 *window = win[u - units];
    while (count) {
        if (u->gone) return OS32_ERR_IO;
        u32 n = (u32)count > limit ? limit : (u32)count;
        if (write) {
            rc = carry(u, 1, lba, n, src);
            if (rc == NO_PAGES) {
                u->win_n = 0;
                kmemcpy(window, src, n * size);
                rc = carry(u, 1, lba, n, window);
            } else {
                u32 from = lba > u->win_lba ? lba : u->win_lba;
                u32 end = u->win_lba + u->win_n;
                if (end > lba + n) end = lba + n;
                if (from < end)
                    kmemcpy(window + (from - u->win_lba) * size,
                            src + (from - lba) * size, (end - from) * size);
            }
            if (rc) u->win_n = 0;
            if (!u->gone && rc == SCSI_E_PROTECT) {
                u->ro = 1;
                return DEV_BLOCK_WRITE_PROTECTED;
            }
            rc = transfer_result(u, rc);
            if (rc) return rc;
            u->dirty = 1;
            src += n * size;
        } else {
            u32 offset = lba - u->win_lba;
            if (offset < u->win_n) {
                if (n > u->win_n - offset) n = u->win_n - offset;
                kmemcpy(dst, window + offset * size, n * size);
            } else {
                rc = n >= limit ? carry(u, 0, lba, n, dst) : NO_PAGES;
                if (rc == NO_PAGES) {
                    u32 base = lba - lba % limit;
                    n = d->total_sects - base;
                    if (n > limit) n = limit;
                    u->win_n = 0;
                    rc = transfer_result(u, carry(u, 0, base, n, window));
                    if (rc) return rc;
                    u->win_lba = base;
                    u->win_n = n;
                    continue;
                }
                rc = transfer_result(u, rc);
                if (rc) return rc;
            }
            dst += n * size;
        }
        lba += n;
        count -= n;
    }
    return 0;
}

static int read_blocks(Device *d, u32 lba, int count, void *buf)
{
    return blocks(d, lba, count, buf, 0, 0);
}

static int write_blocks(Device *d, u32 lba, int count, const void *buf)
{
    return blocks(d, lba, count, 0, buf, 1);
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
    struct stor_unit *u = d->priv;
    if (cmd == DEV_BLOCK_CD_READY && u->cd) {
        if (u->gone) return OS32_ERR_IO;
        if (u->need_probe) return 0; /* media() already owes TUR and READ CAPACITY */
        int status = command(u, 0, 0, 0, 0);
        int result = transfer_result(u, status);
        return u->need_probe ? 0 : result;
    }
    if (cmd == DEV_BLOCK_READ_START) return read_start(u, arg);
    if (cmd == DEV_BLOCK_READ_END) {
        int rc = settle(u);
        return rc < 0 ? transfer_result(u, rc) : rc;
    }
    if (cmd == DEV_BLOCK_FLUSH) return flush(u);
    if (cmd == DEV_BLOCK_BACKING_STALE) return u->gone || u->stale ? 2 : 0;
    u32 flags = usbp_irq_save();
    int rc = 0;
    if (cmd == DEV_BLOCK_MOUNTED) u->mounts++;
    else if (cmd == DEV_BLOCK_UNMOUNTED && u->mounts) {
        if (!--u->mounts) {
            u->stale = u->dirty = 0;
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
        struct bbb_cmd c;
        if (scsi_command(&c, 0x12, &u->b.small[0], 0, 0, 0) || bbb_start(&u->b, &c))
            goto fail;
        return -USB_E_BUSY;
    }
    if (!bbb_idle(&u->b)) return -USB_E_BUSY;
    if (u->b.result != BBB_OK || u->b.actual < 36) goto fail;
    const u8 *p = u->b.small[0].va;
    unsigned type = p[0] & 31;
    u->cd = type == 5;
    if (!u->cd && type != 0 && type != 7) goto fail;
    kmemcpy(u->id, p + 8, 8);
    u->id[8] = ' ';
    kmemcpy(u->id + 9, p + 16, 16);
    for (int i = 24; i >= 0 && u->id[i] == ' '; i--) u->id[i] = 0;
    u->dev.type = DEV_BLOCK;
    u->dev.bus_type = DEV_BUS_USB;
    u->dev.priv = u;
    u->dev.media_check = media;
    u->dev.blk_read_u32 = read_blocks;
    u->dev.ioctl = ioctl;
    if (u->cd) {
        if (dev_register_cd(&u->dev, -1)) goto no_cd;
        if (u->dev.name[3] || u->dev.name[2] > '3') {
            dev_unregister(&u->dev);
            goto no_cd;
        }
    } else {
        unsigned i;
        for (i = 0; i < 2 && dev_find(names[i]); i++) {}
        if (i == 2) {
            usbp_log("[usb] storage: no free ud");
            goto fail;
        }
        u->dev.name = names[i];
        u->dev.bus_id = i;
        u->dev.blk_write_u32 = write_blocks;
        if (dev_register(&u->dev)) goto fail;
    }
    u->registered = 1;
    usbp_log("[usb] %s: %s type=%02x speed=%s", u->dev.name, u->id, type,
             d->speed == USB_SPEED_HIGH ? "high" : "full");
    return 0;
no_cd:
    usbp_log("[usb] storage: no free cd");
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
}

const struct usb_class usb_stor_class = {
    .log = "[usb] storage %u:%u.%u addr=%u iface=%u rc=%d",
    .match = match, .attach = attach, .detach = detach, .gone = gone, .release = release
};
