/* Private ver/About snapshot. Public line ABI lives in os32_ver_info.h. */
#ifndef VER_INFO_H
#define VER_INFO_H

#include "os32_kapi_shared.h"
#include "os32_ver_info.h"
#include "sqlite_engine.h"

#define VER_BUILD_TEXT 32

struct usb_tick_counts { u32 reach, deny, run, idle; };

typedef struct {
    u32 cpu_measured, pit_valid, pit_hz, pit_input;
    u32 irq_master_vector, irq_slave_vector, timer_kind;
    u32 ser_ready, ser_mode, ser_baud, ser_fifo;
    u32 kbd_irq, usb_kbd;
    char pcm[72];
    GFX_ScreenInfo gfx; u32 gfx_active, gfx_kind;
    u32 api_version; char build[VER_BUILD_TEXT];
    int boot_ok, debug_ok; BootImageInfo boot; MemStat debug;
    ServicesVerState services;
    struct usb_tick_counts usb;
    u32 fpu_present; /* private: 1=hw, 0=none(emu); B16 fills, B17 displays */
    u32 pvr, pvr_valid, mpic_sources, dec_hz;
} VerSnapshot;

void ver_collect(VerSnapshot *s);
void ver_format(const VerSnapshot *s, OS32_VerInfo *out);

#endif
