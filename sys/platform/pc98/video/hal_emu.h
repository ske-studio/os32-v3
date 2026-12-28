/* hal-emu v1: NP21/W の仮想画面装置の契約と、起動の時に呼ぶ口。 */
#ifndef OS32_HAL_EMU_H
#define OS32_HAL_EMU_H
#include "gfx_hal.h"

/* 32 bit の IN / OUT だけ。命令は OUT が戻った時に終わっている。 */
#define HE_PORT   0xFAC0u   /* IN = HE_ID、OUT = 命令の物理番地 */
#define HE_STATUS 0xFAC4u
#define HE_CAPS   0xFAD0u
#define HE_ID     0x314C4148u
#define HE_CAP_NEED 3u      /* 表示と 2D */

enum { HE_OK, HE_INVALID, HE_ADDRESS, HE_UNSUPPORTED, HE_BUSY, HE_IO };
enum { HE_FILL = 1, HE_COPY = 2, HE_MODE = 16, HE_PALETTE = 18, HE_DISABLE = 24 };
#define HE_INDEX8 1u

struct he_cmd {
    u32 magic, op, flags, fmt;
    u32 dst, dp, w, h;
    u32 src, sp, sw, sh;
    u32 fg, bg, aux, arg;
};
STATIC_ASSERT(sizeof(struct he_cmd) == 64, he_cmd_layout);

extern GfxBackend gfx_backend_hal_emu __attribute__((weak));
int hal_emu_detect(void) __attribute__((weak));        /* 1 = 有る。画面は変えない */
int hal_emu_boot_reserve(void) __attribute__((weak));  /* 1 = 面を用意した */
#endif
