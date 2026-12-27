#include "platform_ver.h"
#include "display_provider.h"
#include "bootinfo.h"
#if PPC_FD_PROFILE
#include "kapi_table.h"
#endif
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
    /* Read the installed diagnostic slot. A published DB provider returns
     * SQLITE_MISUSE for an invalid handle, the absent provider returns NOSYS. */
    s->services.public = ppc_kapi_table.db_error_code &&
                         ppc_kapi_table.db_error_code(-2) != OS32_ERR_NOSYS;
#else
    services_ver_state(&s->services);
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

static void pm_ver_image(const VerSnapshot *s, OS32_VerInfo *out)
{
    VerLineBuilder b;
    if (s->boot.crc_valid) {
        b = ver_line(out, OS32_VER_IDENTITY | OS32_VER_INDENT,
                     s->boot.source == BOOTINFO_SRC_HDD ? "Image CRC" : "Root image CRC");
        ver_number(&b, s->boot.image_crc, HEX32_DIGITS);
        ver_text(&b, " (");
        ver_number(&b, s->boot.image_size, 0);
#if PPC_FD_PROFILE
        ver_text(&b, " bytes, FD loader)");
#else
        ver_text(&b, " bytes)");
#endif
        ver_end(&b);
    }
#if PPC_FD_PROFILE
    if (!s->boot.crc_valid) return;
    b = ver_line(out, OS32_VER_DEBUG | OS32_VER_INDENT, "services");
    ver_text(&b, s->services.public ? "SQLITE_ONLY public=" : "MINIMAL public=");
    ver_number(&b, s->services.public, 0);
#else
    b = ver_line(out, OS32_VER_DEBUG, "sqlite stack high-water");
    /* This legacy diagnostic has '=' rather than ': '. */
    b.used -= 2;
    ver_text(&b, "="); ver_number(&b, s->services.stack_used, 0);
    ver_text(&b, " of "); ver_number(&b, s->services.stack_size, 0);
    ver_end(&b);
    b = ver_line(out, OS32_VER_DEBUG | OS32_VER_INDENT, "services");
    ver_saved_text(&b, s->services.state, sizeof(s->services.state));
    ver_text(&b, " public="); ver_number(&b, s->services.public, 0);
#endif
    ver_end(&b);
}

const struct ver_backend pm_ver_backend = {
    .head = "PowerMac OS32 v" SYS_VERSION,
    .collect = pm_ver_collect,
    .devices = pm_ver_devices,
    .image = pm_ver_image,
};
