/* One foreground call per requested range. */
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

static int bulk_call(const struct link_xs_req *q)
{
    u32 done = 0, until = link_platform_now() + 100;
    i32 h, rc;
    if (!_irq_enabled() || kctx_irq_depth) return OS32_ERR_IO;
    for (;;) {
        (void)progress_fg(0);
        h = link_xs_begin(q);
        if (h != OS32_ERR_AGAIN) break;
        if ((i32)(link_platform_now() - until) >= 0) return OS32_ERR_HOSTDOWN;
        idle_wait_step();
    }
    if (h < 0) return h;
    for (;;) {
        (void)progress_fg(0);
        rc = link_xs_poll(&done, 0);
        if (rc != OS32_ERR_AGAIN) break;
        /* A polling NIC can report IO_MORE even when its FIFO is empty. */
        if (!net_link_backlog()) idle_wait_step();
    }
    link_xs_end();
    return rc ? rc : (int)done;
}

static int sfs_stream_read(const char *path, void *buf, u32 size, u32 offset, int reopen)
{
    struct link_xs_req q = { XS_FILE_R, 0, reopen, kstrlen(path), path, offset, buf, size };
    return bulk_call(&q);
}

static int sfs_bulk_write(const char *path, const void *buf, u32 size, u32 offset, unsigned flags)
{
    struct link_xs_req q = { XS_FILE_W, (flags & SFS_WF_TRUNC) ? XS_TRUNC : 0,
                             0, kstrlen(path), path, offset, (u8 *)buf, size };
    return bulk_call(&q);
}

const struct SfsBulkOps sfs_bulk_ops = { sfs_stream_read, sfs_bulk_write, link_xs_drop };
