/* Read saved device/diagnostic state only; no probing, output or yield. */
#include "ver_info.h"
#include "ver_backend_contract.h"
#include "exec_hooks.h"
#include "clock_service.h"
#include "port_service.h"
#include "gfx_hal.h"
#include "bootinfo.h"
#include "kstring.h"
#include "kapi_sysinfo.h"
#include "av_contract.h"
#include "usb_driver_contract.h"

static void ver_collect_media(VerSnapshot *s)
{
    usb_shell_tick_counts(&s->usb);
    SND2_DevInfo info;
    for (u32 i = 0; !snd2_dev_info(i, &info); ++i) {
        if (i) kstrncat(s->pcm, ", ", sizeof s->pcm);
        kstrncat(s->pcm, info.name, sizeof s->pcm);
        if (info.flags & SND2_DEV_DEFAULT) kstrncat(s->pcm, " (default)", sizeof s->pcm);
    }
}

void ver_collect(VerSnapshot *s)
{
    kmemset(s, 0, sizeof(*s));
    s->cpu_measured = clock_cpu_measured();
    s->ser_ready = port_get_status(&s->ser_mode, &s->ser_baud,
                                     &s->ser_fifo) >= 0;
    gfx_ver_state(&s->gfx, &s->gfx_kind, &s->gfx_active);
    s->api_version = KAPI_VERSION;
    s->boot_ok = boot_image_info(&s->boot) >= 0;
    s->debug_ok = kapi_mem_stat(0, &s->debug, sizeof(s->debug)) >= 0;
#if OS32_HOOK_KAPI_DB
    services_ver_state(&s->services);
#else
    kstrncpy(s->services.state, "MINIMAL", sizeof s->services.state);
#endif
    platform_ver_backend.collect(s);
    ver_collect_media(s);
    /* Build is filled by kapi_sys_build_time_copy (V9), without reports. */
}
