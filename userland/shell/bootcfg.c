#include "bootcfg.h"
#include "msg/os32_msg.h"
#include "msg_common.h"
#include "platform_bootgfx.h"

const char *bootcfg_gfx_option(unsigned i)
{
    return i < sizeof(bootgfx_options) / sizeof(*bootgfx_options) ? bootgfx_options[i].value : 0;
}

const char *bootcfg_gfx_note(unsigned i)
{
    if (!bootcfg_gfx_option(i) || !bootgfx_options[i].note) return 0;
    return os32_msg(bootgfx_options[i].note_id, bootgfx_options[i].note);
}

const char *bootcfg_gfx_reason(void)
{
    return os32_msg(BOOTGFX_REASON);
}

/* KAPI returns validated decimal digits, at most eight for GSERIAL_TIMEOUT. */
static int read_number(const KernelAPI *api, const char *key, int *out)
{
    char digits[9];
    int rc = api->bootcfg_get(key, digits, sizeof(digits));
    *out = 0;
    if (rc == 1)
        for (const char *p = digits; *p; ++p)
            *out = *out * 10 + (*p - '0');
    return rc;
}

int bootcfg_read_kdebug(const KernelAPI *api, int *out)
{
    return read_number(api, "KDEBUG", out);
}

int bootcfg_read_timeout(const KernelAPI *api, int *out)
{
    return read_number(api, "GSERIAL_TIMEOUT", out);
}

int bootcfg_read_gfx(const KernelAPI *api, char *out, unsigned cap)
{
    return api->bootcfg_get("GFX", out, cap);
}

int bootcfg_save(const KernelAPI *api, const char *key, const char *val, int only_existing)
{
    return api->bootcfg_update(key, val, only_existing);
}
