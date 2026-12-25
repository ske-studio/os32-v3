#include "types.h"
#include "tests/support/fixtures/fm_control/check.h"
#define IO_H
static unsigned enabled;
static unsigned irq_save(void) { unsigned old = enabled; enabled = 0; return old; }
static void _enable(void) { enabled = 1; }
static void irq_restore(unsigned old) { enabled = old; }

#include "sys/dev/block/loop_dev.c"
#include "sys/platform/pc98/legacy/v86_bios.c"

enum { DATA = 68112 + 17, END = DATA + 256 + 256 + 128 + 1024 };
static u8 image[END + 5], original[sizeof image];
static u8 dst[2048] __attribute__((section(".guest")));
static int cursor, size = sizeof image, bad_seek = -1, short_at = -1;
static int pins, closes, opens, opened_mode, writes;

void kprintf(u8 attr, const char *fmt, ...) {}
int dev_register(Device *d) { return 0; }
int vfs_open(const char *path, int mode) { ++opens; opened_mode = mode; return 3; }
void vfs_close(int fd) { ++closes; }
int vfs_fd_set_protect(int fd, int on) { return VFS_OK; }
int vfs_fd_set_pinned(int fd, int on) { pins += on ? 1 : -1; return VFS_OK; }
int vfs_fd_backing_stale(int fd) { return 0; }
int vfs_dev_mount_count(int drive) { return 0; }
int vfs_get_size64(int fd, u64 *out) { *out = size; return 0; }
u32 vfs_path_dev(const char *p) { return VFS_MOUNT_DEV_ENCODE(VFS_DEV_SERIAL, 0) + 1; }
int vfs_seek64(int fd, i64 offset, int whence, u64 *out)
{
    if (offset == bad_seek) return -1;
    cursor = offset;
    *out = offset;
    return 0;
}
int vfs_seek(int fd, int offset, int whence)
{
    u64 out;
    return vfs_seek64(fd, offset, whence, &out) ? -1 : (int)out;
}

int vfs_read_fd(int fd, void *buf, u32 n)
{
    if (!enabled || cursor < 0 || cursor > size || n > (unsigned)(size - cursor))
        return -1;
    if (cursor == short_at && n) --n;
    memcpy(buf, image + cursor, n);
    cursor += n;
    return n;
}
int vfs_write_fd(int fd, const void *buf, u32 n)
{
    ++writes;
    memcpy(image + cursor, buf, n);
    return n;
}

static u8 *id(int track, int slot)
{
    return image + 0x120 + (track * 26 + slot) * 16;
}
static void sector(int t, int slot, int c, int h, int r, int n)
{
    u8 fields[] = {c, h, r, n, 1, 0, 0, h << 2, 0, 0, 0x90};
    memcpy(id(t, slot), fields, sizeof fields);
}
static void head_size(unsigned v)
{
    for (unsigned i = 0; i < 4; ++i) image[0x110 + i] = v >> (8*i);
}
static void rejected(int error)
{
    check(loop_dev_attach_fd(3, 0, LOOP_FMT_NFD) == error, "attach failure");
    check(!pins && !loop_dev_status(0, 0, 0), "failed attach releases pin");
}
static void invalid(u8 *field, u8 value)
{
    u8 old = *field;
    *field = value;
    rejected(LOOP_ERR_FORMAT);
    *field = old;
}
static u32 frame[32];
static int bios(unsigned cmd, unsigned cn, unsigned hr, unsigned count)
{
    frame[V86F_EAX] = (cmd << 8) | V86_DAUA_FDD;
    frame[V86F_ECX] = cn;
    frame[V86F_EDX] = hr;
    frame[V86F_EBX] = count;
    frame[V86F_ES] = (u32)dst >> 4;
    v86_bios_dispatch(frame, BIOS_INT_DISK);
    return frame[V86F_EFLAGS] & 1;
}
void _start(void)
{
    loop_dev_init();
    enabled = 1;
    memcpy(image, "T98FDDIMAGE.R0", 15);
    head_size(DATA);
    image[0x115] = 2;
    for (int t = 0; t < 163; ++t)
        for (int i = 0; i < 26; ++i) id(t, i)[0] = 0xff;
    sector(0, 1, 0, 0, 2, 1);
    sector(0, 25, 0, 0, 1, 1);
    sector(1, 2, 0, 1, 1, 0);
    sector(2, 4, 1, 0, 1, 3);
    for (unsigned i = DATA; i < END; ++i)
        image[i] = i < DATA+256 ? 22 : i < DATA+512 ? 11 : i < DATA+640 ? 33 : 44;
    invalid(image, 0);
    invalid(image+13, '1');
    invalid(image+14, 1);
    invalid(image+0x115, 1);
    invalid(image+0x115, 3);
    invalid(id(0,1)+2, 0);
    invalid(id(0,1)+2, 3);
    invalid(id(0,1)+2, 1);
    invalid(id(0,1)+3, 255);
    invalid(id(0,1)+4, 0);
    invalid(id(0,1)+4, 2);
    invalid(id(0,25), 1);
    for (int i = 5; i <= 10; ++i) invalid(id(0,1)+i, 0x80);
    head_size(68111);
    rejected(LOOP_ERR_FORMAT);
    head_size(sizeof image+1);
    rejected(LOOP_ERR_FORMAT);
    head_size(DATA);
    size = END-1;
    rejected(LOOP_ERR_FORMAT);
    size = 68111;
    rejected(LOOP_ERR_FORMAT);
    size = 100;
    rejected(LOOP_ERR_FORMAT);
    size = sizeof image;
    for (int off = 0; off <= 0x120; off += 0x120) {
        bad_seek = off;
        rejected(LOOP_ERR_IO);
        bad_seek = -1;
        short_at = off;
        rejected(LOOP_ERR_IO);
        short_at = -1;
    }
    memcpy(original, image, sizeof image);
    check(!v86_bios_attach_disk("/host/fixture.NfD") && pins == 1 &&
          opens == 1 && opened_mode == KAPI_O_LARGEFILE, "readonly path attach");
    Device *d = &loop_slots[0].dev;
    check(d->total_sects == 8 && d->sect_size == 256 && d->blk_read &&
          !d->blk_write && !d->blk_write_chs, "device geometry");
    check(!loop_dev_read_chs(0,0,0,1,dst) && !memcmp(dst,image+DATA+256,256),
          "IPL bytes");
    check(!d->blk_read(d,2,1,dst) && dst[127]==33 && !dst[128] && !dst[255],
          "zero padding");
    check(!d->blk_read(d,4,1,dst) && dst[255]==44 && !dst[256], "truncation");
    check(d->blk_read(d,3,1,dst)<0 && loop_dev_read_chs(0,256,0,1,dst)<0 &&
          loop_dev_read_chs(0,0,2,1,dst)<0, "CHS bounds");
    check(loop_dev_read_lba(0,0,1,dst)==LOOP_ERR_UNSUPPORTED, "direct LBA");
    for (int i = 0; i < 2; ++i) {
        int off = i ? DATA+256 : 0x120;
        bad_seek = off;
        check(loop_dev_read_chs(0,0,0,1,dst)<0, "CHS seek");
        bad_seek = -1;
        short_at = off;
        check(loop_dev_read_chs(0,0,0,1,dst)<0, "CHS short read");
        short_at = -1;
    }
    enabled = 0;
    check(!bios(V86_DISK_SEEK,1,0,0) &&
          !bios(V86_DISK_READ,(3<<8)|1,1,1024) &&
          !memcmp(dst,image+DATA+640,1024), "last sector bytes");
    check(!bios(V86_DISK_SEEK,0,0,0), "seek to IPL");
    for (int i = 0; i < 3; ++i)
        check(!bios(V86_DISK_READID,0,0,0) && frame[V86F_EDX]==(u32)(2-i%2) &&
              frame[V86F_ECX]==256 && !enabled, "READ ID order and wrap");
    dst[257] = 77;
    check(!bios(V86_DISK_READ,256,1,257) && dst[0]==11 && dst[255]==11 &&
          dst[256]==22 && dst[257]==77, "reverse READ and partial transfer");
    dst[0] = 77;
    check(!bios(V86_DISK_VERIFY,256,1,257) && dst[0]==77, "VERIFY");
    check(bios(V86_DISK_READ,5<<8,1,1) && dst[0]==77 &&
          bios(V86_DISK_VERIFY,5<<8,1,1), "invalid request N");
    check(bios(V86_DISK_READ,2<<8,1,1) && dst[0]==77, "length mismatch");
    for (int i = 0; i < 2; ++i) {
        int off = i ? DATA+256 : 0x120;
        bad_seek = off;
        check(bios(V86_DISK_READ,256,1,1) && dst[0]==77, "BIOS seek failure");
        bad_seek = -1;
        short_at = off;
        check(bios(V86_DISK_READ,256,1,1) && dst[0]==77, "BIOS short read");
        short_at = -1;
    }
    check(bios(V86_DISK_WRITE,256,1,1) &&
          ((frame[V86F_EAX]>>8)&255)==V86_DISK_ST_WRITE_PROTECT, "BIOS write");
    v86_bios_detach_disk();
    enabled = 1;
    check(!pins && closes==1, "owned fd released");
    check(!memcmp(image,original,sizeof image), "image unchanged");
    image[0x115] = 1;
    id(1,2)[0] = 0xff;
    id(2,4)[0] = 7;
    for (int protect = 0; protect < 2; ++protect) {
        image[0x114] = protect;
        check(!loop_dev_attach_fd(3,0,LOOP_FMT_NFD) && pins==1, "borrowed fd");
        check(loop_dev_seek_d88(0,1,0,7,0,1,0,0)==DATA+512 &&
              !loop_dev_seek_d88(0,0,1,7,0,1,0,0), "single-sided physical track");
        check(!loop_dev_is_writable(0) &&
              loop_dev_write_chs(0,0,0,1,dst)==LOOP_ERR_WRITE_PROTECTED &&
              loop_dev_write_lba(0,0,1,dst)==LOOP_ERR_WRITE_PROTECTED, "readonly fd");
        loop_dev_detach(0);
        check(!pins && closes==1 && !writes, "borrowed fd released");
    }
    passed();
}
