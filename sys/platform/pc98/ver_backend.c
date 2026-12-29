#include "ver_backend_contract.h"
#include "boot_diag.h"
#include "cpu.h"
#include "config.h"
#include "input_service.h"

static void pc98_ver_collect(VerSnapshot *s)
{
    struct boot_diag diag;

    s->fpu_present = arch_fp_present();
    platform_boot_diag(&diag);
    s->timer_kind = diag.timer_kind;
    s->pit_valid = diag.timer_valid;
    s->pit_hz = diag.timer_hz;
    s->pit_input = diag.timer_input;
    s->irq_master_vector = diag.irq_master_vector;
    s->irq_slave_vector = diag.irq_slave_vector;
    s->kbd_irq = input_irq();
}

static void ver_8259_devices(const VerSnapshot *s, OS32_VerInfo *out)
{
    VerLineBuilder b;
    b = ver_line(out, VER_DEVICE, "CPU");
    ver_text(&b, "x86 32-bit; calib=");
    ver_text(&b, s->cpu_measured ? "measured" : "default");
#ifdef OS32_X87_EMU_LINKED
    ver_text(&b, s->fpu_present ? "; FPU=hw" : "; FPU=none(emu)");
#else
    ver_text(&b, s->fpu_present ? "; FPU=hw" : "; FPU=none");
#endif
    ver_end(&b);
    b = ver_line(out, VER_DEVICE, "PIC");
    ver_text(&b, "8259A x2; vectors=");
    ver_number(&b, s->irq_master_vector, 2);
    ver_text(&b, "h/");
    ver_number(&b, s->irq_slave_vector, 2);
    ver_text(&b, "h (configured)");
    ver_end(&b);
    b = ver_line(out, VER_DEVICE, "PIT");
    if (s->pit_valid && s->timer_kind == BOOT_TIMER_8254) {
        ver_text(&b, "8254 tick="); ver_number(&b, s->pit_hz, 0);
        ver_text(&b, "Hz input="); ver_number(&b, s->pit_input, 0);
        ver_text(&b, "Hz");
    } else ver_text(&b, "unknown");
    ver_end(&b);
    b = ver_line(out, VER_DEVICE, "KBD");
    ver_text(&b, "8251-compatible; IRQ"); ver_number(&b, s->kbd_irq, 0);
    ver_text(&b, " (configured)");
    ver_end(&b);
    b = ver_line(out, VER_DEVICE, "SER");
    if (!s->ser_ready) ver_text(&b, "not initialized");
    else if (s->ser_mode != KAPI_SER_MODE_COMPAT && s->ser_mode != KAPI_SER_MODE_VFAST)
        ver_text(&b, "unknown");
    else {
        ver_text(&b, "8251 baud="); ver_number(&b, s->ser_baud, 0);
        ver_text(&b, s->ser_mode == KAPI_SER_MODE_VFAST ? " mode=VFAST FIFO=" : " mode=compat FIFO=");
        ver_text(&b, s->ser_fifo ? "yes" : "no");
    }
    ver_end(&b);
    ver_media(s, out, "OPN=configured PCM=");
    ver_display(s, out);
}

const struct ver_backend platform_ver_backend = {
    .head = "PC-9821 OS32 v" SYS_VERSION " (Ring3 Native)",
    .collect = pc98_ver_collect,
    .devices = ver_8259_devices,
};
