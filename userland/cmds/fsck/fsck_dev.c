#include "os32api.h"
#include "msg/os32_msg.h"
#include "msg_fsck.h"
#include "compat.h"

static KernelAPI *api;
static OS32_FsInfo target;
static char saved_cwd[OS32_MAX_PATH];
static int repair, progress, detached, changed;
static uint64_t position[2], bytes;
static u32 sectors;

static void remount(void)
{
    if (!detached) return;
    detached = 0;
    int rc = api->sys_mount(target.prefix, target.dev, "ext2");
    if (rc)
        os32_msg_printf(M_REMOUNT_FAILED, target.prefix, rc, target.prefix, target.dev);
    else {
        api->sys_chdir(saved_cwd);
        printf(os32_msg(M_REMOUNT), target.prefix);
    }
}

static size_t prefix_length(const char *path)
{
    size_t len = strlen(path);
    while (len > 1 && path[len - 1] == '/') len--;
    return len;
}

static int find_mount(const char *name)
{
    size_t len = prefix_length(name);
    for (u32 i = 0; !api->sys_fs_info(NULL, i, &target, sizeof target); i++) {
        if (name[0] == '/') {
            if (len == prefix_length(target.prefix) && !strncmp(name, target.prefix, len))
                return 1;
        } else if (!strcmp(name, target.dev) &&
                   api->ext2_raw_open(target.prefix, 0, &sectors) == 1) {
            return 1;
        }
    }
    return 0;
}

int fsck_prepare(KernelAPI *kernel, const char *name, const char *mode)
{
    api = kernel;
    repair = !mode || strcmp(mode, "-n");
    if (api->sys_isatty(1)) {
        os32_msg_bind("app:fsck", api->mem_alloc, MSG_FSCK_BUF_BYTES);
        progress = mode && !strcmp(mode, "-p");
    }
    int state = api->ext2_raw_open(name, repair, &sectors);
    if (state == OS32_EXT2_NOT_EXT2)
        printf(os32_msg(M_NOT_EXT2), name);
    else if (state == OS32_ERR_BUSY)
        printf(os32_msg(M_BUSY), name);
    else if (state == OS32_ERR_NOSYS)
        printf("%s", os32_msg(M_CONSOLE));
    else if (state < 0 || (repair && state == 1 && !find_mount(name)))
        printf(os32_msg(M_UNSUPPORTED), name);
    else
        return state;
    return -1;
}

int fsck_schedule(const char *name, const char *mode, const char *backup)
{
    if (backup) {
        printf(os32_msg(M_ROOT_BACKUP), backup);
        return 1;
    }
    int yes = mode && !strcmp(mode, "-y");
    if (api->ext2_check_request(name, yes ? 2 : 1)) {
        printf("%s", os32_msg(M_REQUEST_FAILED));
        return 8;
    }
    printf(os32_msg(M_SCHEDULED), yes ? "-y" : "-p");
    return 4;
}

int fsck_detach(int state)
{
    if (!repair || state != 1) return 0;
    os32_msg_printf(M_CHECKING, target.dev, target.prefix, target.prefix, target.dev);
    fflush(stdout);
    snprintf(saved_cwd, sizeof saved_cwd, "%s", api->sys_getcwd());
    if (atexit(remount) || api->sys_umount_checked(target.prefix)) {
        printf(os32_msg(M_BUSY), target.prefix);
        return -1;
    }
    detached = 1;
    if (api->ext2_raw_open(target.dev, 1, &sectors) != 0) {
        printf(os32_msg(M_UNSUPPORTED), target.dev);
        return -1;
    }
    return 0;
}

void fsck_done(const char *name)
{
    if (progress && bytes >= (1u << 23)) putchar('\n');
    if (changed) printf(os32_msg(M_REPAIRED), name);
    else printf(os32_msg(M_CLEAN), name);
}

int os32_dev_open(const char *path, int flags)
{
    (void)path;
    int write = flags != O_RDONLY;
    if (write && !repair) return -1;
    position[write] = 0;
    return 3 + write;
}

int os32_dev_close(int fd)
{
    (void)fd;
    return 0;
}

int64_t os32_dev_seek(int fd, int64_t pos, int whence)
{
    if (whence != SEEK_SET || pos < 0 || pos % 512 || pos / 512 >= sectors) return -1;
    position[fd - 3] = pos;
    return pos;
}

static int transfer(int write, void *buf, size_t n)
{
    uint64_t sector = position[write] / 512;
    if (sector >= sectors || n % 512 || n > INT_MAX ||
        api->ext2_raw_io(write, sector, n / 512, buf)) return -1;
    position[write] += n;
    return n;
}

int os32_dev_read(int fd, void *buf, size_t n)
{
    if (fd != 3 || transfer(0, buf, n) < 0) return -1;
    if (progress && (bytes >> 23) != ((bytes + n) >> 23)) {
        printf("\r  read %u MiB", (unsigned)((bytes + n) >> 20));
        fflush(stdout);
    }
    bytes += n;
    return n;
}

int os32_dev_write(int fd, const void *buf, size_t n)
{
    if (fd != 4 || !repair || transfer(1, (void *)buf, n) < 0) return -1;
    changed = 1;
    return n;
}
