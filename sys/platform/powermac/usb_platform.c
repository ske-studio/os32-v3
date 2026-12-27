/* OpenHCI 1.0a; MPC7450UM ch.5 (I/G mappings, sync/eieio).
 * DMA is remapped cache-inhibited before use, like gmac_dma.c's control page.
 * UniNorth's identity 16MB DMA window is the same as gmac_tree.c/pm_dma_bus. */
#include "arch_io.h"
#include "usb_boot.h"
#include "mpic.h"
#include "rh_observe.h"
#include "via_window.h"
#include "sys/hal/input/usb_input.h"
#include "input_usb.h"
#include "sys/hal/input/in2_int.h"
#include "mouse_pointer_contract.h"
#include "usb_platform.h"
#include "memmap.h"
#include "platform_ppc_memmap.h"
#include "sys/kern/mm/paging.h"
#include "sys/kern/mm/kmalloc.h"
#include "sys/kern/irq/tick.h"
#include "sys/hal/time/tick_clock.h"
#include "kprintf.h"
#include <stdarg.h>

_Static_assert(PM_USB_PAGE == PAGE_SIZE, "USB page size");

static u32 tb_frequency;
static struct {
    const struct pm_usb_root *root;
    u32 bdf, va, pa;
    int used;
} maps[USB_HC_SLOTS];
static PointerOps usb_pointer;

static u8 usb_mouse_snapshot(i16 *dx, i16 *dy, u8 *buttons, i16 *x, i16 *y)
{
    u32 flags = ppc_irq_save();
    int present = usb_input_mouse_available();
    if (present) mouse_legacy_snapshot(dx, dy, buttons, x, y);
    ppc_irq_restore(flags);
    return present ? MOUSE_MODE_BUS : MOUSE_MODE_NONE;
}

static void usb_mouse_text_cell(i16 x, i16 y, int *cx, int *cy)
{
    *cx = x < 0 ? -1 : x / 8;
    const int top = (int)PM_RH_TOP;
    *cy = y < top ? -1 : (y - top) / 16;
}

static const MousePointerBackend usb_mouse_backend = {
    .snapshot = usb_mouse_snapshot,
    .text_cell = usb_mouse_text_cell,
};

void pm_usb_platform_init(u32 hz)
{
    tb_frequency = hz;
    usb_pointer = empty_pointer;
    mouse_pointer_backend_register(&usb_mouse_backend);
    mouse_pointer_init_position();
    usb_pointer.poll = mouse_poll;
    usb_pointer.available = usb_input_mouse_available;
    usb_pointer.cursor_show = mouse_cursor_show;
    usb_pointer.bounds = mouse_set_bounds;
    usb_pointer.cursor_mode = mouse_cursor_set_mode;
    usb_pointer.cursor_hide = mouse_cursor_hide;
    pointer_register(&usb_pointer);
}
u32 usbp_irq_save(void) { return ppc_irq_save(); }
void usbp_irq_restore(u32 f) { ppc_irq_restore(f); }
void usbp_dma_sync(struct usb_dma *d, u32 off, u32 len, int dir)
{
    (void)d; (void)off; (void)len; (void)dir;
    __asm__ volatile("sync; eieio" ::: "memory");
}
void *usbp_mem_alloc(u32 bytes) { return kmalloc(bytes); }
void usbp_mem_free(void *p) { kfree(p); }
static u32 bdf(const struct usb_pci_fn *f)
{ return ((u32)f->bus << 16) | ((u32)f->dev << 11) | ((u32)f->fn << 8); }
u32 usbp_cfg_read32(const struct usb_pci_fn *f, u32 reg)
{
    u32 value;
    if (!f->root || pm_pci_access(&f->root->pci, bdf(f), reg, 4, 0, &value))
        return U32_MAX;
    return value;
}
int usbp_cfg_cmd(const struct usb_pci_fn *f, u16 set, u16 clear)
{
    u32 command, actual;
    if (!f->root || pm_pci_access(&f->root->pci, bdf(f), 4, 2, 0, &command)) return -1;
    command = (command | set) & ~clear;
    if (pm_pci_access(&f->root->pci, bdf(f), 4, 2, 1, &command) ||
        pm_pci_access(&f->root->pci, bdf(f), 4, 2, 0, &actual)) return -1;
    return ((actual ^ command) & (set | clear)) ? -1 : 0;
}
int usbp_mmio_map(const struct usb_pci_fn *f, u32 bar, volatile void **va)
{
    if (!f->root || bar || !va || !f->bar_size[0]) return -1;
    u32 bus = f->bar_base[0];
    for (u32 i = 0; i < f->root->nwin; i++) {
        const struct pm_pci_window *w = &f->root->win[i];
        if (w->ss != 2 || bus < w->pci_base || bus - w->pci_base >= w->bytes ||
            PM_USB_PAGE > w->bytes - (bus - w->pci_base)) continue;
        u32 pa = w->cpu_base + bus - w->pci_base;
        if (pa & (PM_USB_PAGE - 1)) return -1;
        if (pm_via_phys_overlap(pa, PM_USB_PAGE)) {
            usbp_log("USB SKIP bdf=%02x:%02x.%u pa=%08x reason=via-overlap",
                     f->bus, f->dev, f->fn, pa);
            return -1;
        }
        u32 slot;
        for (slot = 0; slot < USB_HC_SLOTS; slot++)
            if (maps[slot].used && maps[slot].bdf == bdf(f) &&
                maps[slot].root == f->root && maps[slot].pa == pa) {
                *va = (volatile void *)maps[slot].va;
                return 0;
            }
        for (slot = 0; slot < USB_HC_SLOTS && maps[slot].used; slot++) {}
        if (slot == USB_HC_SLOTS) return -1;
        u32 address = PPC_BOOT_USB_VA + (2 + slot) * PM_USB_PAGE;
        if (paging_map_phys(address, pa, 1, PAGE_RW | PTE_PCD)) return -1;
        maps[slot].root = f->root;
        maps[slot].pa = pa;
        maps[slot].bdf = bdf(f);
        maps[slot].va = address;
        maps[slot].used = 1;
        *va = (volatile void *)address;
        usbp_log("USB OHCI BAR0 bdf=%02x:%02x.%u pa=%08x",
                 f->bus, f->dev, f->fn, pa);
        return 0;
    }
    return -1;
}
void usbp_mmio_unmap(const struct usb_pci_fn *f, u32 bar)
{
    if (bar) return;
    for (u32 i = 0; i < USB_HC_SLOTS; i++)
        if (maps[i].used && maps[i].root == f->root && maps[i].bdf == bdf(f)) {
            (void)paging_set_not_present(maps[i].va, maps[i].va + PM_USB_PAGE - 1);
            maps[i].used = 0;
        }
}

int usbp_irq_line(const struct usb_pci_fn *f)
{
    return f->irq == 0xff || pm_mpic_line_add(f->irq);
}

int usbp_tick_attach(void (*fn)(void)) { return tick_register(PM_TICK_USB, fn); }
static u64 tb(void)
{
    u32 hi, lo, again;
    do {
        __asm__ volatile("mftbu %0" : "=r"(hi));
        __asm__ volatile("mftb %0" : "=r"(lo));
        __asm__ volatile("mftbu %0" : "=r"(again));
    } while (hi != again);
    return ((u64)hi << 32) | lo;
}
/* lib/divdi3.c supplies the integer division. */
u32 usbp_ms(void) { return (u32)(tb() / (tb_frequency / 1000u)); }
void usbp_udelay(u32 us)
{
    if (us > 100000) us = 100000;
    u64 start = tb(), ticks = ((u64)tb_frequency * us + 999999) / 1000000;
    while (tb() - start < ticks) {}
}
void usbp_log(const char *fmt, ...)
{
    u32 words[16], n = 0;
    va_list ap;
    va_start(ap, fmt);
    for (const char *p = fmt; *p && n < 16; p++) {
        if (*p != '%') continue;
        int width, left; char pad;
        p++;
        char spec = kprintf_spec(&p, &width, &left, &pad);
        if (spec == '%') continue;
        words[n++] = spec == 's' ? (u32)va_arg(ap, const char *) : va_arg(ap, u32);
        if (!*p) break;
    }
    va_end(ap);
    kvprintf(7, fmt, words);
    kprintf(7, "\n");
}
