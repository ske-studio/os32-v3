#ifndef USB_PLATFORM_H
#define USB_PLATFORM_H
#include "usb_driver_contract.h"
#include "types.h"
#define USB_HC_SLOTS 3u
#if __has_include("platform_usb_identity.h")
#include "platform_usb_identity.h"
#else
#define USB_PLATFORM_ROOT
#endif
/* PCI identity and measured BAR resources, supplied by the platform. */
struct usb_pci_fn {
    u8 bus, dev, fn, irq;
    u16 vendor, device;
    USB_PLATFORM_ROOT
    u32 bar_base[6], bar_size[6];
};
struct usb_hc;
/* Return 0 for the next candidate, clearing *hc before filling it. */
int usbp_hc_next(u32 *cur, struct usb_hc *hc);
int usbp_ehci_next(u32 *cur, struct usb_hc *hc);
#define USB_SG_PAGES 17u
/* With pages, bus is the offset into the first 4 KiB page and va is NULL. */
struct usb_dma { u32 bus; void *va; u32 size; const u32 *pages; };
/* Foreground storage transfers. A negative result invalidates the page list. */
int usbp_dma_pages(const void *va, u32 len, int to_mem, u32 *pages);
void *usbp_win_alloc(u32 bytes);
/* Page allocation, alignment and no 64KB crossing [HW2]; failure < 0.
 * Quarantine retains storage for the entire boot lifetime. */
int usbp_dma_alloc(u32 size, u32 align, struct usb_dma *out);
int usbp_dma_free(struct usb_dma *d);
int usbp_dma_quarantine(struct usb_dma *d);
enum { USBP_TO_DEV, USBP_TO_CPU };
/* Transfer ownership for this range. ED/TD are 16B and may share a PPC 32B
 * cache line. Common code must not assume partial-line invalidation works.
 * Platform supplies coherent USB DMA mappings (uncached or hardware snooped),
 * with sync acting only as a barrier. Stage 1 requires such a coherent
 * mapping; non-coherent machines are out of scope (ohci_dmamem carves
 * fixed 16B blocks). Architecture LE accessors own no cache policy. */
void usbp_dma_sync(struct usb_dma *d, u32 off, u32 len, int dir);
void *usbp_mem_alloc(u32 bytes);
void usbp_mem_free(void *p);
/* Map uncached: x86 UC (PCD=1, never the video WC map); PPC cache-inhibited and guarded. */
int usbp_mmio_map(const struct usb_pci_fn *f, u32 bar, volatile void **va);
void usbp_mmio_unmap(const struct usb_pci_fn *f, u32 bar);
u32 usbp_cfg_read32(const struct usb_pci_fn *f, u32 reg);
int usbp_cfg_write8(const struct usb_pci_fn *f, u32 reg, u8 v);
int usbp_cfg_cmd(const struct usb_pci_fn *f, u16 set, u16 clear);
#define USBP_IRQ_NONE 0
#define USBP_IRQ_HANDLED 1
/* ISR returns USBP_IRQ_NONE or USBP_IRQ_HANDLED. */
int usbp_irq_attach(const struct usb_pci_fn *f, int (*isr)(void *), void *arg);
void usbp_irq_detach(const struct usb_pci_fn *f);
/* 0 = the machine can register f->irq. */
int usbp_irq_line(const struct usb_pci_fn *f);
int usbp_tick_attach(void (*fn)(void));
void usbp_service_now(void);
u32 usbp_ms(void);
/* Foreground startup/stop only; never from tick. Common code assumes no IF state. */
/* One call waits at most 100ms (x86 cpu_delay_us); common code splits longer waits. */
void usbp_udelay(u32 us);
u32 usbp_irq_save(void);
void usbp_irq_restore(u32 f);
enum { USBP_INPUT_KBD, USBP_INPUT_MOUSE };
/* Input calls require IF=0. Sources 1..4; exhausted allocation returns <0. */
int usbp_input_src_alloc(int kind);
#ifdef KBOOT_USB_KEY_TRACE
void usbp_input_key_trace(u8 src, u8 usage, int down, int repeat);
#endif
int usbp_input_mouse(u8 src, i16 dx, i16 dy, u8 buttons);
void usbp_input_wheel(u8 src, i16 delta);
int usbp_input_release(int kind, u8 src);
#endif
