#include "os32api.h"
#include "libos32host.h"
#include <stdio.h>

struct Output {
    KernelAPI *api;
    const char *path;
    int fd;
    int failed;
};

static int save_image(void *ud, const u8 *buf, u32 n);

int main(int argc, char **argv, KernelAPI *api)
{
    if (argc != 3) {
        printf("usage: imgconv src file\n");
        return 3;
    }
    struct Output out = { api, argv[2], -1, 0 };
    u32 bytes = 0, status = 0;
    int rc = os32_host_conv_image("osri", argv[1], save_image, &out, &bytes, &status);
    if (out.fd >= 0) api->sys_close(out.fd);
    if (out.failed) {
        if (out.fd < 0) printf("imgconv: cannot create %s\n", out.path);
        else printf("imgconv: write error\n");
        return 4;
    }
    if (rc == HOST_EINVAL) {
        printf("imgconv: source too long\n");
        return 3;
    }
    if (rc == HOST_ESERVICE) {
        if (status == 403 || status == 404) printf("imgconv: source not found\n");
        else if (status == 422) printf("imgconv: not an image\n");
        else printf("imgconv: host error %u\n", (unsigned)status);
        return 1;
    }
    if (rc) {
        if (rc == HOST_ELINK) printf("imgconv: host link down\n");
        else if (rc == HOST_ENODEV) printf("imgconv: no host link (no NIC)\n");
        else if (rc == HOST_ETIMEOUT) printf("imgconv: host timeout\n");
        else printf("imgconv: host error\n");
        return 2;
    }
    printf("imgconv: saved %s (%u bytes)\n", out.path, (unsigned)bytes);
    return 0;
}

static int save_image(void *ud, const u8 *buf, u32 n)
{
    struct Output *out = ud;
    if (out->fd < 0) {
        out->fd = out->api->sys_open(out->path, KAPI_O_WRONLY | KAPI_O_CREAT | KAPI_O_TRUNC);
        if (out->fd < 0) {
            out->failed = 1;
            return 1;
        }
    }
    while (n) {
        int written = out->api->sys_write(out->fd, buf, n);
        if (written <= 0) {
            out->failed = 1;
            return 1;
        }
        buf += written;
        n -= written;
    }
    return 0;
}
