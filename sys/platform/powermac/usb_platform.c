#include "input_service.h"
#include "ppc_tb.h"
#include "sys/input/input_policy.h"
#include "sys/dev/usb/usb_shell.h"
#include "sys/dev/usb/usb_parts.h"
/* OpenHCI 1.0a; MPC7450UM ch.5 (I/G mappings, sync/eieio).
 * DMA is remapped cache-inhibited before use, like gmac_dma.c's control page.
 * UniNorth's identity 16MB DMA window is the same as gmac_tree.c/pm_dma_bus. */
#include "arch_io.h"
#include "usb_boot.h"
#include "pci_decode_contract.h"
#include "sys/dev/usb/ohci_priv.h"
#include "pci_capture.h"
#include "sys/dev/usb/usb_core.h"
#include "mpic.h"
#include "rh_observe.h"
#include "via_window.h"
#include "sys/hal/input/usb_input.h"
#include "sys/hal/input/in2_int.h"
#include "mouse_pointer_contract.h"
#include "usb_platform.h"
#include "memmap.h"
#include "platform_ppc_memmap.h"
#include "sys/kern/mm/paging.h"
#include "sys/kern/irq/tick.h"
#include "sys/hal/time/tick_clock.h"

#define USB_MAP_SLOTS (USB_HC_SLOTS + 1)
#define EHCI_BAR_BYTES 256u

_Static_assert(PM_USB_PAGE == PAGE_SIZE, "USB page size");

static u32 tb_frequency;
static struct {
    const struct pm_usb_root *root;
    u32 bdf, va, pa;
    int used;
} maps[USB_MAP_SLOTS];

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
    .available = usb_input_mouse_available,
    .snapshot = usb_mouse_snapshot,
    .text_cell = usb_mouse_text_cell,
};

void pm_usb_platform_init(u32 hz)
{
    tb_frequency = hz;
    mouse_pointer_backend_register(&usb_mouse_backend);
    mouse_pointer_init_position();
}
void usbp_dma_sync(struct usb_dma *d, u32 off, u32 len, int dir)
{
    (void)d; (void)off; (void)len; (void)dir;
    __asm__ volatile("sync; eieio" ::: "memory");
}
/* Open Firmware PCI Binding 2.1. Cursor is the next root:BDF. */
static int hc_next(u32 *cur, struct usb_hc *hc, u32 class_code)
{
    for (u32 root = *cur >> 16; root < pm_usb_root_count; root++) {
        struct pm_usb_root *pm_usb_root = &pm_usb_roots[root];
        pm_usb_root->pci = (struct pm_pci){pm_usb_root->first, pm_usb_root->last, 0,
                                          pm_bridge_lookup(pm_usb_root->host_id)};
        if (!pm_usb_root->pci.bridge) continue;
        for (u32 bus = pm_usb_root->first; bus <= pm_usb_root->last; bus++)
            for (u32 dev = bus == pm_usb_root->first ? 11 : 0; dev < 32; dev++)
                for (u32 fn = 0; fn < 8; fn++) {
                    u32 key = (root << 16) | (bus << 8) | (dev << 3) | fn;
                    if (key < *cur) continue;
                    *hc = (struct usb_hc){0};
                    hc->pci = (struct usb_pci_fn){.root = pm_usb_root, .bus = bus, .dev = dev, .fn = fn};
                    struct usb_pci_fn first = {.root = pm_usb_root, .bus = bus, .dev = dev, .fn = 0};
                    if (fn && !(usbp_cfg_read32(&first, 0x0c) & 0x00800000u)) break;
                    u32 id = usbp_cfg_read32(&hc->pci, 0);
                    if ((id & 0xffff) == 0xffff) { if (!fn) break; continue; }
                    if ((usbp_cfg_read32(&hc->pci, 8) >> 8) != class_code) continue;
                    hc->pci.vendor = id; hc->pci.device = id >> 16;
                    u32 bar = usbp_cfg_read32(&hc->pci, 0x10);
                    if ((bar & 15) || !(bar & ~15u)) continue;
                    hc->pci.bar_base[0] = bar;
                    hc->pci.bar_size[0] = class_code == 0x0c0320 ? EHCI_BAR_BYTES : PM_USB_PAGE;
                    hc->pci.irq = pm_irq_pci(pm_usb_root->host_id, bus, dev, fn);
                    *cur = key + 1;
                    return 0;
                }
    }
    return -1;
}

int usbp_hc_next(u32 *cur, struct usb_hc *hc)
{
    return hc_next(cur, hc, 0x0c0310);
}

int usbp_ehci_next(u32 *cur, struct usb_hc *hc)
{
    while (!hc_next(cur, hc, 0x0c0320)) {
        u32 blocked;
        if (usbp_mmio_map(&hc->pci, 0, &hc->regs)) continue;
        int rc = usbp_cfg_cmd(&hc->pci, PCI_CMD_MEM_ENABLE, 0);
        if (!rc) rc = ehci_early_quiesce(hc, &blocked);
        usbp_mmio_unmap(&hc->pci, 0);
        if (!rc) return 0;
    }
    return -1;
}

static u32 bdf(const struct usb_pci_fn *f)
{ return ((u32)f->bus << 16) | ((u32)f->dev << 11) | ((u32)f->fn << 8); }
u32 usbp_cfg_read32(const struct usb_pci_fn *f, u32 reg)
{
    u32 value;
    if (!f->root || pm_pci_access(&f->root->pci, bdf(f), reg, 4, 0, &value))
        return U32_MAX;
    return value;
}
int usbp_cfg_write8(const struct usb_pci_fn *f, u32 reg, u8 v)
{
    u32 value = v;
    return pm_pci_access(&f->root->pci, bdf(f), reg, 1, 1, &value);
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
            f->bar_size[0] > w->bytes - (bus - w->pci_base)) continue;
        u32 pa = w->cpu_base + bus - w->pci_base;
        u32 offset = pa & (PM_USB_PAGE - 1);
        if (offset + f->bar_size[0] > PM_USB_PAGE) return -1;
        pa -= offset;
        if (pm_via_phys_overlap(pa, PM_USB_PAGE)) {
            usbp_log("USB SKIP bdf=%02x:%02x.%u pa=%08x reason=via-overlap",
                     f->bus, f->dev, f->fn, pa);
            return -1;
        }
        u32 slot;
        for (slot = 0; slot < USB_MAP_SLOTS; slot++)
            if (maps[slot].used && maps[slot].bdf == bdf(f) &&
                maps[slot].root == f->root && maps[slot].pa == pa) {
                *va = (volatile void *)(maps[slot].va + offset);
                return 0;
            }
        for (slot = 0; slot < USB_MAP_SLOTS && maps[slot].used; slot++) {}
        if (slot == USB_MAP_SLOTS) return -1;
        u32 address = PPC_BOOT_USB_VA + (2 + slot) * PM_USB_PAGE;
        if (paging_map_phys(address, pa, 1, PAGE_RW | PTE_PCD)) return -1;
        maps[slot].root = f->root;
        maps[slot].pa = pa;
        maps[slot].bdf = bdf(f);
        maps[slot].va = address;
        maps[slot].used = 1;
        *va = (volatile void *)(address + offset);
        usbp_log("[usb] %s bar0 bdf=%02x:%02x.%u pa=%08x",
                 f->bar_size[0] == EHCI_BAR_BYTES ? "ehci" : "ohci",
                 f->bus, f->dev, f->fn, pa + offset);
        return 0;
    }
    return -1;
}
void usbp_mmio_unmap(const struct usb_pci_fn *f, u32 bar)
{
    if (bar) return;
    for (u32 i = 0; i < USB_MAP_SLOTS; i++)
        if (maps[i].used && maps[i].root == f->root && maps[i].bdf == bdf(f)) {
            (void)paging_set_not_present(maps[i].va, maps[i].va + PM_USB_PAGE - 1);
            maps[i].used = 0;
        }
}

int usbp_irq_line(const struct usb_pci_fn *f)
{
    return f->irq == 0xff || pm_mpic_line_add(f->irq);
}

int usbp_tick_attach(void (*fn)(void)) { return tick_register(0, fn); }
/* lib/divdi3.c supplies the integer division. */
u32 usbp_ms(void) { return (u32)(ppc_read_tb64() / (tb_frequency / 1000u)); }
void pm_usb_boot(u32 tb_hz)
{
    pm_usb_platform_init(tb_hz);
    input_bridge_boot(IKM_PLATFORM_MAC, 0);
    if (!pm_usb_root_count) usbp_log("[usb] no OHCI candidate");
    else if (!usb_load()) usb_shell_start();
}
