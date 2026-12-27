/* PowerMac early LAN interface; wire headers are encoded byte by byte. */
#ifndef POWERMAC_LAN_BOOT_H
#define POWERMAC_LAN_BOOT_H

#include "types.h"

typedef unsigned long long u64;
enum dma_sync;
struct gem;
struct gem_dma;
struct gem_io;
struct gem_phy_sample;
struct ppc_boot_alias;

enum lan_rc {
    LAN_OK = 0,
    LAN_AGAIN = 1,
    LAN_EINVAL = -1,
    LAN_ENODEV = -2,
    LAN_ERANGE = -3,
    LAN_ETIME = -4,
    LAN_EIO = -5,
    LAN_EUNSUPPORTED = -6,
    LAN_EBUSY = -7,
};

#define PM_GMAC_PROFILE_UNINORTH 1u

struct pm_pci_window { u32 ss, pci_base, cpu_base, bytes; };
#define PM_GMAC_BOOT_ID_OVERRIDE 1u
#define PM_GMAC_PEER_OVERRIDE 2u
struct pm_clock_boot { u32 pa, mask, valid; };
struct pm_gmac_boot {
    struct pm_clock_boot clock;
    u32 root_node, node, root_pa, bus_first, bus_last;
    u32 bdf, bar_reg, bar_bus, bar_pa, bar_bytes, vendor_device;
    u8 mac[6], peer_mac[6], boot_id[16];
    u32 nwin;
    struct pm_pci_window win[8];
    u32 dma_cpu_base, dma_bus_base, dma_bytes, profile;
    u32 override_flags;
};
#include "pci_capture.h"
struct pm_pci { u32 bus_first, bus_last, target_bdf; struct pm_bridge_state *bridge; };
u32 pm_pci_access(const struct pm_pci *, u32 bdf, u32 reg, u32 width, int write, u32 *value);
u32 pm_hwb_cfg_read(u32 bdf, u32 offset, u32 width, u32 *value);
u32 pm_hwb_cfg_write(u32 bdf, u32 offset, u32 width, u32 value);

int pm_gmac_known(void);
int pm_gmac_capture(struct pm_gmac_boot *out);
int pm_gmac_clock(const struct pm_gmac_boot *b, u32 clock_va);
void pm_gmac_boot_id(struct pm_gmac_boot *b, u64 tb, u32 pvr);
void pm_pci_boot(const struct pm_pci *window, u32 probe_bdf);
void pm_pci_enumerate(void);
int pm_pci_read32(struct pm_pci *, u32 bdf, u32 reg, u32 *value);
int pm_pci_write32(struct pm_pci *, u32 bdf, u32 reg, u32 value);
/* Pointer is equivalent to the design's out[4], with an incomplete type. */
int pm_gmac_alias_plan(const struct pm_gmac_boot *, struct ppc_boot_alias *out);
/* 0: proceed (Master read back clear, or GMAC absent/unknown and PCI untouched); negative: Master remained set after clearing, stop. */
void pm_gmac_quiesce_setup(const struct pm_gmac_boot *, const struct pm_pci *);
int pm_gmac_quiesce_setup_rh(const struct pm_gmac_boot *, const struct pm_pci *, u32 clock_va);
struct pm_gmac_rh_sample { u32 command, tx_enable, rx_enable, valid; int clock_rc; };
const struct pm_gmac_rh_sample *pm_gmac_rh_sample(void);
int pm_gmac_early_quiesce(void);
int pm_gmac_dma_init(const struct pm_gmac_boot *, struct gem_dma *out);
int pm_gmac_dma_sync(void *cpu, u32 bytes, enum dma_sync op);
int pm_lan_gem_io(const struct pm_gmac_boot *, struct gem_io *out);
int pm_dma_bus(u32 pa, u32 bytes, u32 *bus);
int pm_lan_log_register(void);
/* Scratch remains valid until the next peek; complete only after a peek.
 * LAN_OK removes the head, LAN_AGAIN retains it. status bit 0 means saturation. */
int pm_lan_log_peek(const u8 **data, u32 *len, u64 *seq,
                    u64 *records, u64 *bytes, u32 *status);
void pm_lan_log_complete(int result);
void pm_lan_phy_observer(void (*notify)(const struct gem_phy_sample *, int));
int pm_lan_start(const struct pm_gmac_boot *);
void pm_lan_poll(u64 now);
/* Borrow the existing device only while the service is RUNNING. */
struct gem *pm_lan_running_gem(u8 mac[6]);

_Static_assert(LAN_OK == 0, "LAN_OK");
_Static_assert(LAN_AGAIN == 1, "LAN_AGAIN");
_Static_assert(LAN_EINVAL == -1, "LAN_EINVAL");
_Static_assert(LAN_ENODEV == -2, "LAN_ENODEV");
_Static_assert(LAN_ERANGE == -3, "LAN_ERANGE");
_Static_assert(LAN_ETIME == -4, "LAN_ETIME");
_Static_assert(LAN_EIO == -5, "LAN_EIO");
_Static_assert(LAN_EUNSUPPORTED == -6, "LAN_EUNSUPPORTED");
_Static_assert(LAN_EBUSY == -7, "LAN_EBUSY");

void pm_link_log_poll(void);
#endif
