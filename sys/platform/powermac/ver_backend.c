#include "ver_backend_contract.h"
#include "sys/hal/input/usb_input.h"
#include "kboot_info.h"
#include "sys/arch/ppc/kernel_boot.h"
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
    s->boot.source = ppc_boot_info()->boot_source;
#endif
    s->dec_hz = PM_DEC_HZ;
    s->usb_kbd = usb_input_keyboard_available();
    s->pvr = saved_pvr;
    s->pvr_valid = pvr_valid;
    s->mpic_sources = pm_mpic_source_count();
}

static void ver_mpic_devices(const VerSnapshot *s, OS32_VerInfo *out)
{
    VerLineBuilder b;
    if (s->pvr_valid) {
        b = ver_line(out, VER_DEVICE, "CPU");
        ver_text(&b, "PowerPC PVR=");
        ver_number(&b, s->pvr, HEX32_DIGITS);
        ver_end(&b);
    }
    if (s->mpic_sources) {
        b = ver_line(out, VER_DEVICE, "IRQ");
        ver_text(&b, "MPIC sources=");
        ver_number(&b, s->mpic_sources, 0);
        ver_end(&b);
    }
    b = ver_line(out, VER_DEVICE, "DEC");
    ver_text(&b, "tick=");
    ver_number(&b, s->dec_hz, 0);
    ver_text(&b, "Hz (configured)");
    ver_end(&b);
    b = ver_line(out, VER_DEVICE, "KBD");
    ver_text(&b, s->usb_kbd ? "USB connected" : "USB not connected");
    ver_end(&b);
    if (s->ser_ready) {
        b = ver_line(out, VER_DEVICE, "SER");
        ver_text(&b, "ESCC baud=");
        ver_number(&b, s->ser_baud, 0);
        ver_end(&b);
    }
    ver_media(s, out, "PCM=");
    if (s->gfx.width && s->gfx.height && s->gfx.bpp)
        ver_display(s, out);
}

const struct ver_backend platform_ver_backend = {
    .head = "PowerMac OS32 v" SYS_VERSION,
    .collect = pm_ver_collect,
    .devices = ver_mpic_devices,
};
