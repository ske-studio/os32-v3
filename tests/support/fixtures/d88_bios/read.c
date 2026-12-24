#include "types.h"
#include "tests/support/fixtures/fm_control/check.h"
#define IO_H
static unsigned enabled;
static unsigned irq_save(void) { unsigned old = enabled; enabled = 0; return old; }
static void _enable(void) { enabled = 1; }
static void irq_restore(unsigned old) { enabled = old; }

#include "sys/dev/block/loop_dev.c"
#include "sys/platform/pc98/legacy/v86_bios.c"

static u8 image[8192];
static u32 cursor, reads, expected_if, device;
static void put32(unsigned off, u32 value)
{
    for (unsigned i = 0; i < 4; ++i) image[off + i] = value >> (8 * i);
}

void kprintf(u8 attr, const char *fmt, ...) {}
int vfs_open(const char *path, int mode) { return 3; }
void vfs_close(int fd) {}
int vfs_fd_set_protect(int fd, int on) { return VFS_OK; }
int vfs_fd_set_pinned(int fd, int on) { return VFS_OK; }
int vfs_dev_mount_count(int drive) { return 0; }
int vfs_get_size64(int fd, u64 *out) { *out = sizeof image; return 0; }
u32 vfs_path_dev(const char *path) { return VFS_MOUNT_DEV_ENCODE(device, 0) + 1; }
static u8 destination[4096] __attribute__((section(".guest")));

int vfs_seek64(int fd, i64 offset, int whence, u64 *out)
{
    cursor = offset;
    *out = offset;
    return 0;
}

int vfs_seek(int fd, int offset, int whence)
{
    u64 out;
    return vfs_seek64(fd, offset, whence, &out) ? -1 : (int)out;
}

int vfs_read_fd(int fd, void *buf, u32 size)
{
    if (enabled != expected_if || cursor > sizeof image || size > sizeof image - cursor)
        return -1;
    ++reads;
    for (u32 i = 0; i < size; ++i) ((u8 *)buf)[i] = image[cursor++];
    return size;
}

int vfs_write_fd(int fd, const void *buf, u32 size) { return -1; }

void _start(void)
{
    put32(D88_OFF_SIZE, sizeof image);
    put32(D88_OFF_TRACKS, D88_HDR_SIZE);
    unsigned track = D88_HDR_SIZE + D88_SECT_HDR_SIZE + 256;
    put32(D88_OFF_TRACKS + 2 * D88_TRACK_ENTRY_BYTES, track);
    image[D88_HDR_SIZE + D88_SH_SPT_OFF] = 1;
    image[D88_HDR_SIZE + D88_SH_N_OFF] = 1;
    image[D88_HDR_SIZE + D88_SH_DATA_LEN_OFF + 1] = 1;
    u8 order[] = {2, 3, 1, 1, 4};
    for (unsigned i = 0; i < sizeof order; ++i) {
        u8 *hdr = image + track + i * (1024 + D88_SECT_HDR_SIZE);
        hdr[1] = 1;
        hdr[2] = order[i];
        hdr[3] = 3;
        hdr[4] = sizeof order;
        hdr[15] = 4;
        for (unsigned j = 0; j < 1024; ++j) hdr[D88_SECT_HDR_SIZE + j] = i + 1;
    }
    const unsigned devices[] = {VFS_DEV_SERIAL, VFS_DEV_HOSTDRV, VFS_DEV_HD};
    for (unsigned medium = 0; medium < sizeof devices / sizeof devices[0]; ++medium) {
        device = devices[medium];
        enabled = expected_if = 1;
        check(v86_bios_attach_disk("/host/Ys.D88") == 0, "D88 attach");
        enabled = 0;
        expected_if = device == VFS_DEV_SERIAL;
        reads = 0;
        u32 f[32] = {0};
        f[V86F_EAX] = (V86_DISK_SEEK << 8) | V86_DAUA_FDD;
        f[V86F_ECX] = 1;
        v86_bios_dispatch(f, BIOS_INT_DISK);
        f[V86F_EAX] = (V86_DISK_READ << 8) | V86_DAUA_FDD | 4;
        f[V86F_ECX] = 3 << 8;
        f[V86F_EDX] = 0x101;
        f[V86F_EBX] = 2049;
        f[V86F_ES] = (u32)destination >> 4;
        destination[2049] = 99;
        v86_bios_dispatch(f, BIOS_INT_DISK);
        check(!(f[V86F_EFLAGS] & 1) && !enabled, "IRQ-backed BIOS read");
        check(destination[0] == 3 && destination[1023] == 3 &&
              destination[1024] == 1 && destination[2047] == 1 &&
              destination[2048] == 2 && destination[2049] == 99, "shifted IDs and partial transfer");
        check(reads <= 5, "one header pass and two data runs");
        f[V86F_EAX] = (V86_DISK_READID << 8) | V86_DAUA_FDD | 4;
        v86_bios_dispatch(f, BIOS_INT_DISK);
        check(!(f[V86F_EFLAGS] & 1) && !enabled && f[V86F_EDX] == 0x102 &&
              f[V86F_ECX] == 0x300, "physical READ ID");
        f[V86F_EAX] = (V86_DISK_VERIFY << 8) | V86_DAUA_FDD | 4;
        f[V86F_EDX] = 0x101;
        destination[0] = 99;
        v86_bios_dispatch(f, BIOS_INT_DISK);
        check(!(f[V86F_EFLAGS] & 1) && destination[0] == 99 && !enabled,
              "VERIFY without transfer");
        /* First duplicate wins even if its actual length mismatches N. */
        f[V86F_EAX] = (V86_DISK_READ << 8) | V86_DAUA_FDD | 4;
        f[V86F_ECX] = 2 << 8;
        v86_bios_dispatch(f, BIOS_INT_DISK);
        check((f[V86F_EFLAGS] & 1) && destination[0] == 99 && !enabled,
              "actual length mismatch");
        v86_bios_detach_disk();
    }
    passed();
}
