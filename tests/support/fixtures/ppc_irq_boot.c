/* PPC_IRQ_DESIGN §2, §9 N11-2: mac99 and PowerMac3,3 OF records. */
#include "kboot_capture.c"
#include "kernel_boot.h"
#include "tests/support/fixtures/fm_control/check.h"

#define MAC_PIC 0xfff64b20U
#define G4_PIC  0xff9054a8U
static const u32 mac[] = {
    0x6800,0,0,1,MAC_PIC,0x1c,1, 0x7800,0,0,1,MAC_PIC,0x1e,1
};
static const u32 bridge[] = {
    0x1000,0,0,0,G4_PIC,0x34,1, 0x1800,0,0,0,G4_PIC,0x35,1,
    0x2000,0,0,0,G4_PIC,0x36,1, 0x4000,0,0,0,G4_PIC,0x1b,1,
    0x4800,0,0,0,G4_PIC,0x1c,1, 0x5000,0,0,0,G4_PIC,0x3f,1,
    0x5800,0,0,0,G4_PIC,0x3a,1
};
static const u32 mixed[] = {
    0x7800,0,0,1,MAC_PIC,0x1e,1, 0x6800,0,0,1,42,0x11,0x1c,1
};

static const u32 *map;
static int bytes, bus;
static u32 pin = 1;
const struct pm_kboot_info *ppc_boot_info(void) { return &info; }
int ofw_parent(int node) { return node == 2 ? 1 : node == 1 ? 0 : bus; }

int ofw_getprop(int node, const char *name, void *buf, unsigned cap)
{
    u32 v[4] = {0};
    const u32 *data = v;
    int n = 4;
    if (!kstrcmp(name, "interrupt-map") && node == bus) {
        data = map;
        n = bytes;
    } else if (!kstrcmp(name, "interrupt-map-mask")) {
        v[0] = bus == 1 ? 0xfff800 : 0xf800;
        v[3] = bus == 1 ? 7 : 0;
        n = 16;
    } else if (!kstrcmp(name, "reg")) {
        v[0] = ((bus - 1) << 16) | (node << 11);
        n = 12;
    } else if (!kstrcmp(name, "class-code")) v[0] = 0x0c0310;
    else if (!kstrcmp(name, "interrupts")) v[0] = pin;
    else if (!kstrcmp(name, "#interrupt-cells")) v[0] = node == bus ? 1 : 2;
    else if (!kstrcmp(name, "#address-cells")) v[0] = node == 42;
    else return -1;
    if (buf && n <= (int)cap)
        for (int i = 0; i < n/4; i++) ((u32 *)buf)[i] = __builtin_bswap32(data[i]);
    return n;
}

int ofw_call(const char *name, unsigned ni, unsigned no, cell *args)
{
    check(!kstrcmp(name, "getproplen"), "OF service");
    args[2] = ofw_getprop(args[0], (const char *)args[1], 0, 0);
    return 0;
}

static void capture(const u32 *rows, int length, int pic)
{
    map = rows;
    bytes = length;
    info.irq.count = 0;
    info.pci.functions = 0;
    info.pci.bridge[0].id = 1;
    bus = rows == bridge ? 2 : 1;
    if (bus == 2) {
        pci_function(8, 1);
        pci_function(9, 1);
    } else pci_function(13, 0);
    info.mpic.v[0].node = pic;
    pci_irq_finish();
    check(info.pci.functions == bus && !info.pci.incomplete &&
          !info.pci.bridge[0].incomplete && !info.pci.bridge[1].incomplete, "PCI capture");
}

void _start(void)
{
    capture(mac, sizeof(mac), MAC_PIC);
    check(info.irq.count == 1 && pm_irq_pci(1,0,13,0) == 0x1c &&
          pm_irq_pci(2,0,13,0) == 0xff, "mac99 OHCI");
    capture(bridge, sizeof(bridge), G4_PIC);
    check(info.irq.count == 2 && pm_irq_pci(1,1,8,0) == 0x1b &&
          pm_irq_pci(1,1,9,0) == 0x1c, "G4 IRQ mask");
    capture(mixed, sizeof(mixed), 42);
    check(pm_irq_pci(1,0,13,0) == 0x1c, "IRQ parent address");
    capture(mac, 24, MAC_PIC);
    check(!info.irq.count, "short map");
    capture(mac, 1028, MAC_PIC);
    check(!info.irq.count, "long map");
    capture(mac, sizeof(mac), G4_PIC);
    check(!info.irq.count, "wrong PIC");
    capture(mac, -1, MAC_PIC);
    check(!info.irq.count, "missing map");
    pin = 0;
    capture(bridge, sizeof(bridge), G4_PIC);
    check(!info.irq.count, "invalid pin");
    passed();
}
