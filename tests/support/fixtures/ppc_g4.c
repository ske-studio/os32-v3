#include "kboot_info.h"
#include "kernel_boot.h"
#include "kboot_log.h"
#include "mpic_tree.h"
#include "port_service.h"
#include "rh_observe.h"
#include "kstring.h"
#include "tests/support/fixtures/fm_control/check.h"

/* 0 success, 1 prepare failed, 2 drain timeout, 3 sink registry full,
 * 4 transmission stalls after registration. */
static unsigned drains, reads, writes, ports, receivers;
static struct pm_kboot_info info;
u32 ppc_read_pvr(void) { return 0x000c0209; }
u32 ppc_read_hid0(void) { return 0; }
void ppc_7400_stream_stop(void) {}
void ppc_stop(void) { check(0, "boot stopped"); __builtin_unreachable(); }
void ofw_init(ppc_ci ci) {}
int ofw_setup(struct ofw_env *e) { e->out = 1; return 0; }
int ofw_write(int ih, const void *p, unsigned n) { return n; }
int ofw_open(const char *s) { return -1; }
int ofw_finddevice(const char *s) { return 1; }
int ofw_call(const char *s, unsigned n, unsigned m, cell *a) { a[1] = 2; return 0; }
int ofw_call_method(const char *s, int h, unsigned n, unsigned m, cell *a)
{
    if (!kstrcmp(s, "translate")) a[2] = 1;
    return 0;
}
int ofw_getprop(int h, const char *s, void *p, unsigned cap)
{
    if (!kstrcmp(s, "device_type")) { kmemcpy(p, "display", 8); return 8; }
    u32 v = !kstrcmp(s, "address") ? 0x90000000 : !kstrcmp(s, "width") ? 1920 :
        !kstrcmp(s, "linebytes") ? 2048 : !kstrcmp(s, "height") ? 1200 :
        !kstrcmp(s, "depth") ? 8 : 1;
    for (int i = 0; i < 4; i++) ((u8 *)p)[i] = v >> (24 - 8*i);
    return 4;
}
unsigned ofw_detach(void) { return 1; }
const struct pm_kboot_info *pm_kboot_capture(ppc_ci ci) { return &info; }
int pm_mpic_resolve(const struct pm_kboot_info *i, u32 *pa, u32 *bytes, int *order)
{
    *pa = 0x80000000;
    *bytes = 4096;
    return PM_MPIC_OK;
}
int pm_dac_window(const struct pm_pci_capture *c, int node, u32 *pa) { return 0; }
int pm_kboot_reserve(struct pm_kboot_info *i) { return PM_KBOOT_RESERVE_OK; }
int pm_memory_validate(const struct pm_kboot_info *i) { return 1; }
int pm_escc_prepare(const struct ofw_env *e, struct pm_escc *s)
{
    *s = (struct pm_escc){0x80100000, 0x80100010};
    return FAILURE == 1 ? -1 : 0;
}
int pm_escc_drain(const struct pm_escc *s) { drains++; return FAILURE == 2 ? -1 : 0; }
unsigned ppc_load8(unsigned va) { reads++; return 0; }
void ppc_store8(unsigned va, unsigned value) {}
void port_register(const PortOps *ops) { ports++; }
void pm_escc_rx_bind(const struct pm_escc *s) { receivers++; }
int pm_escc_write(const struct pm_escc *s, const char *p, unsigned n) { writes++; return FAILURE == 4 ? -1 : 0; }
int pm_escc_trygetchar(void) { return -1; }
int pm_escc_getchar_kapi(void) { return -1; }
void pm_escc_diag(u32 *a, u32 *b, u32 *c, u32 *d) {}
static int discard(void *ctx, const char *p, u32 n) { return 0; }

void pm_kernel_takeover(const struct pm_kboot_info *i)
{
    const struct ppc_boot_devices *d = ppc_boot_devices();
    struct ppc_boot_alias a;
    const struct pm_rh_fb *fb = pm_rh_full_framebuffer();
    check(d->fb_full_rc == PM_RH_FULL_OK && fb->bytes == 0x258000 &&
          d->fb_va == 0xfe000000 && ppc_boot_alias_plan(fb->pa, fb->bytes, d->fb_va, &a) &&
          a.bytes == fb->bytes && a.va + a.bytes <= PPC_BOOT_ESCC_VA, "G4 framebuffer");
    int mapped = FAILURE == 0 || FAILURE >= 3, live = FAILURE == 0 || FAILURE == 4;
    check(drains == (FAILURE != 1) && reads == 2 * drains, "ESCC probes");
    check(!!d->escc_csr_va == mapped && !!d->escc_data_va == mapped &&
          !!i->escc_pa == mapped, "ESCC alias");
    if (FAILURE == 3) {
        static const struct pm_log_sink full[] = {{discard}, {discard}};
        for (unsigned j = 0; j < 2; j++) pm_log_add_sink(&full[j]);
    }
    int rc = pm_log_escc_init(d->escc_csr_va, d->escc_data_va);
    pm_log_write("log", 3);
    pm_log_escc_write("x", 1);
    check((!rc) == live && ports == live && receivers == live &&
          writes == (FAILURE == 4 ? 1U : 2U * live), "serial registration or polling");
    passed();
    __builtin_unreachable();
}
void _start(void) { ppc_kernel_start(0); }
