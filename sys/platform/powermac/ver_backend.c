#include "ver_backend_contract.h"
#include "display_provider.h"
#include "bootinfo.h"
#include "ofw.h"
#include "mpic.h"
#include "ppc_trap.h"
#include "config.h"
#include "kstring.h"

static u32 saved_pvr, pvr_valid;

void pm_ver_note_pvr(u32 pvr)
{
    saved_pvr = pvr;
    pvr_valid = 1;
}

static void pm_ver_collect(VerSnapshot *s)
{
#if PPC_FD_PROFILE
    s->boot.source = BOOTINFO_SRC_FD;
#endif
    s->pvr = saved_pvr;
    s->pvr_valid = pvr_valid;
    s->mpic_sources = pm_mpic_source_count();
}

static void pm_ver_devices(const VerSnapshot *s, OS32_VerInfo *out)
{
    const u32 kind = OS32_VER_DEVICE | OS32_VER_INDENT;
    VerLineBuilder b;
    if (s->pvr_valid) {
        b = ver_line(out, kind, "CPU");
        ver_text(&b, "PowerPC PVR=");
        ver_number(&b, s->pvr, HEX32_DIGITS);
        ver_end(&b);
    }
    if (s->mpic_sources) {
        b = ver_line(out, kind, "IRQ");
        ver_text(&b, "MPIC sources=");
        ver_number(&b, s->mpic_sources, 0);
        ver_end(&b);
    }
    b = ver_line(out, kind, "DEC");
    ver_text(&b, "tick=");
    ver_number(&b, PM_DEC_HZ, 0);
    ver_text(&b, "Hz (configured)");
    ver_end(&b);
    if (s->ser_ready) {
        b = ver_line(out, kind, "SER");
        ver_text(&b, "ESCC baud=");
        ver_number(&b, s->ser_baud, 0);
        ver_end(&b);
    }
    if (s->gfx.width && s->gfx.height && s->gfx.bpp) {
        b = ver_line(out, kind, "GFX");
        const struct gfx_provider *p = display_provider_by_kind(s->gfx_kind);
        ver_gfx_value(&b, s, p ? p->ver_name : NULL);
        ver_end(&b);
    }
}

const struct ver_backend platform_ver_backend = {
    .head = "PowerMac OS32 v" SYS_VERSION,
    .collect = pm_ver_collect,
    .devices = pm_ver_devices,
};
