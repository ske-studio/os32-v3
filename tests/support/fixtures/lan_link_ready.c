/* 期待の出所: SHRINK_DESIGN §3・§5 (2026-12-20) */
#include "userland/shell/rshell_lan.c"
#include "sys/net/link.h"

u32 link_platform_now(void);
i32 model_ready_open(const char *request, u32 len);
i32 model_ready_yield(void);

static void token(u8 *out) { memset(out, 0, RSH_BOOT_BYTES); }
static i32 status(i32 h, u32 *st, u32 *len) { return link_host_status(h, st, len, 1); }
static i32 close_handle(i32 h) { return link_host_close(h, 1); }
static i32 read_handle(i32 h, void *dst, u32 size)
{
    const u8 *data;
    i32 rc = link_host_read_stage(h, size, &data, 1);
    if (rc > 0) memcpy(dst, data, rc);
    return rc;
}

static KernelAPI api = { .boot_token_get = token, .get_tick = link_platform_now,
    .host_open = model_ready_open, .host_status = status, .host_read = read_handle,
    .host_close = close_handle, .sys_yield = model_ready_yield };
KernelAPI *g_api = &api;

int operator_ready(void)
{
    return send_ready() == 0 && ready && generation == 1;
}
