/* LAN_BULK_DESIGN 補い 5: one foreground request per 32 KiB range. */
#include "serialfs.h"
#include "sys/net/link.h"
#include "sys/net/nic.h"
#include "sys/net/bulk_wire.h"
#include "sys/hal/net/link_platform.h"
#include "sys/kern/idle_work.h"
#include "irq.h"
#include "io.h"
#include "kstring.h"
#include "os32_kapi_shared.h"

#define SFS_BULK_MAX 32768u

static int bulk_call(const struct link_bulk_req *q)
{
    u32 done = 0, until = link_platform_now() + 100;
    i32 h, rc;
    if (!_irq_enabled() || kctx_irq_depth) return OS32_ERR_IO;
    for (;;) {
        (void)progress_fg(0);
        h = link_bulk_start(q);
        if (h != OS32_ERR_AGAIN && h != OS32_ERR_HOSTDOWN && h != OS32_ERR_FULL) break;
        if ((i32)(link_platform_now() - until) >= 0) return OS32_ERR_HOSTDOWN;
        idle_wait_step();
    }
    if (h < 0) return h;
    for (;;) {
        (void)progress_fg(0);
        rc = link_bulk_poll(h, &done);
        if (rc != OS32_ERR_AGAIN) break;
        /* A polling NIC can report IO_MORE even when its FIFO is empty. */
        if (!net_link_backlog()) idle_wait_step();
    }
    (void)link_host_close(h, 0);
    return rc ? rc : (int)done;
}

static int sfs_bulk_read(const char *path, void *buf, u32 size, u32 offset)
{
    struct link_bulk_req q = { .path = path, .path_len = kstrlen(path) };
    u32 done = 0;
    while (done < size) {
        q.offset = offset + done;
        q.buf = (u8 *)buf + done;
        q.size = size - done > SFS_BULK_MAX ? SFS_BULK_MAX : size - done;
        int rc = bulk_call(&q);
        if (rc < 0) return rc;
        done += rc;
        if ((u32)rc < q.size) break;
    }
    return (int)done;
}

static int sfs_bulk_write(const char *path, const void *buf, u32 size, u32 offset, unsigned flags)
{
    struct link_bulk_req q = { .write = 1, .path = path, .path_len = kstrlen(path) };
    u32 done = 0;
    do {
        q.offset = offset + done;
        q.buf = size ? (u8 *)buf + done : 0;
        q.size = size - done > SFS_BULK_MAX ? SFS_BULK_MAX : size - done;
        q.flags = BULK_CREATE;
        if (!done && (flags & SFS_WF_TRUNC)) q.flags |= BULK_TRUNC;
        int rc = bulk_call(&q);
        if (rc < 0) return rc;
        if ((u32)rc != q.size) return OS32_ERR_IO;
        done += rc;
    } while (done < size);
    return (int)done;
}

const struct SfsBulkOps sfs_bulk_ops = { sfs_bulk_read, sfs_bulk_write };
