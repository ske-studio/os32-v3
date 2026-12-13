#include "pci.h"
#include "device_reservation.h"
#include "pgalloc.h"
#include "../fm_control/check.h"

static u32 cfg[10], reads, forbidden;
static const struct ledger_resource record = {
    .bus = LEDGER_BUS_PCI, .bdf = 0xabed, .vendor = 0x1023, .device = 0x9660,
    .revision = 0xd3, .width_basis = LEDGER_WB_SIZING,
    .raw_bar = 0xfffff000, .decode_first = 0xfffff, .decode_end = 0x100000
};

u32 pci_cfg_read32(u32 bus, u32 dev, u32 fn, u32 reg)
{
    check(bus == 0xab && dev == 29 && fn == 5, "wrong BDF");
    check(reg <= 0x24 && !(reg & 3) && reg != 4, "unexpected register");
    u32 bit = 1U << (reg / 4);
    check(!(reads & bit), "duplicate read");
    reads |= bit;
    return cfg[reg / 4];
}

void pci_cfg_write32(u32 b, u32 d, u32 f, u32 r, u32 v) { ++forbidden; }
int pci_cfg_write16(u32 b, u32 d, u32 f, u32 r, u16 v) { ++forbidden; return -1; }
int pci_get(u32 i, void *out) { ++forbidden; return -1; }
int pci_bar_get(u32 b, u32 d, u32 f, u32 r, void *out) { ++forbidden; return -1; }

static void expect(struct ledger_resource r, int rc, u32 mask, const char *name)
{
    struct ledger_resource before = r;
    reads = 0;
    check(pci_resource_match(&r) == rc && reads == mask && !forbidden, name);
    for (u32 i = 0; i < sizeof(r); ++i)
        check(((u8 *)&r)[i] == ((u8 *)&before)[i], "saved record changed");
}

#define REJECT(field, value, rc) do { struct ledger_resource bad = record; \
    bad.field = (value); expect(bad, rc, 0, #field " " #value); } while (0)

int main(void)
{
    struct ledger_resource r = record;
    cfg[0] = 0x96601023;
    cfg[2] = 0x030000d3;
    cfg[3] = 0x00800000;
    cfg[4] = r.raw_bar;
    check(pci_resource_match(0) == DEVRES_E_INVAL && !reads, "null");
    REJECT(bus, LEDGER_BUS_FIXED, DEVRES_E_INVAL);
    REJECT(vendor, PCI_VENDOR_NONE, DEVRES_E_INVAL);
    REJECT(bar, 6, DEVRES_E_INVAL);
    REJECT(decode_first, 0xffffe, DEVRES_E_INVAL);
    REJECT(decode_end, 0x100001, DEVRES_E_INVAL);
    REJECT(raw_bar, 0xfffff001, DEVRES_E_INVAL);
    REJECT(raw_bar, 0xfffff002, DEVRES_E_INVAL);
    REJECT(width_basis, LEDGER_WB_RAW, DEVRES_E_UNVERIFIED);
    REJECT(width_basis, LEDGER_WB_PROBE_UNVERIFIED, DEVRES_E_UNVERIFIED);
    REJECT(width_basis, 0, DEVRES_E_UNVERIFIED);
    REJECT(width_basis, 7, DEVRES_E_UNVERIFIED);
    r.width_basis = LEDGER_WB_RAW;
    r.decode_end = r.decode_first;
    expect(r, DEVRES_E_INVAL, 0, "empty RAW");
    r.decode_end = record.decode_end;
    r.raw_bar |= 1;
    expect(r, DEVRES_E_INVAL, 0, "I/O BAR with RAW width");
    r = record;
    r.raw_bar = 8;
    r.decode_first = 0;
    expect(r, DEVRES_E_INVAL, 0, "zero base");

    /* Bits 0, 2, 3 are identity registers, bits 4..9 are BAR0..5. */
    r = record;
    expect(r, 0, 0x1d, "endpoint");
    cfg[0] = ~0U;
    expect(r, DEVRES_E_CHANGED, 1, "absent");
    cfg[0] = 0x96601022;
    expect(r, DEVRES_E_CHANGED, 1, "vendor");
    cfg[0] = 0x96611023;
    expect(r, DEVRES_E_CHANGED, 1, "device");
    cfg[0] = 0x96601023;
    cfg[2] ^= 1;
    expect(r, DEVRES_E_CHANGED, 5, "revision");
    cfg[2] ^= 1;
    cfg[3] ^= 1U << 16;
    expect(r, DEVRES_E_CHANGED, 0xd, "bridge");
    cfg[3] ^= 1U << 16;
    cfg[4] ^= 0x1000;
    expect(r, DEVRES_E_CHANGED, 0x1d, "base changed");
    cfg[4] = r.raw_bar | 8;
    expect(r, DEVRES_E_CHANGED, 0x1d, "attributes changed");
    cfg[4] = r.raw_bar;
    r.width_basis = LEDGER_WB_BARLEN_UPPER;
    expect(r, 0, 0x1d, "Trident");
    r.device++;
    expect(r, DEVRES_E_UNVERIFIED, 0, "other device");
    r.device--;
    r.raw_bar |= 8;
    expect(r, DEVRES_E_UNVERIFIED, 0, "Trident prefetch");
    r.raw_bar = record.raw_bar;
    r.bar = 3;
    expect(r, DEVRES_E_UNVERIFIED, 0, "Trident BAR3");

    r.bar = 5;
    r.width_basis = LEDGER_WB_DATASHEET;
    cfg[4] = 4;
    cfg[5] = 4; /* high DWORD must be skipped */
    cfg[9] = r.raw_bar |= 8;
    expect(r, 0, 0x3dd, "prefetch BAR5");
    cfg[8] = 4;
    expect(r, DEVRES_E_CHANGED, 0x1dd, "now upper half");
    r.raw_bar = record.raw_bar | 4;
    expect(r, DEVRES_E_INVAL, 0, "MEM64 BAR5");
    r.bar = 4;
    r.width_basis = LEDGER_WB_GLUE_CONST;
    cfg[8] = r.raw_bar;
    cfg[9] = 0;
    expect(r, 0, 0x3dd, "MEM64 BAR4");
    cfg[9] = 1;
    expect(r, DEVRES_E_CHANGED, 0x3dd, "nonzero high");
    passed();
}
