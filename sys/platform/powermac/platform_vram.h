#ifndef PLATFORM_VRAM_H
#define PLATFORM_VRAM_H
#include "sys/arch/ppc/kernel_boot.h"
#include "rh_observe.h"

static inline void *platform_vram_va(u32 phys)
{
    const struct ppc_boot_devices *dev = ppc_boot_devices();
    const struct pm_rh_fb *fb = pm_rh_full_framebuffer();
    if (!fb || !dev->fb_va || dev->fb_full_rc != PM_RH_FULL_OK) return NULL;
    /* The ledger names the first mapped page, including its leading bytes. */
    u32 offset = fb->pa % MEM_PAGE_SIZE;
    u32 delta = phys - (fb->pa - offset);
    if (delta >= fb->bytes + offset) return NULL;
    return (void *)(uptr)(dev->fb_va - offset + delta);
}
#endif
