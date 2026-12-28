#include "kboot_info.h"
#include "kernel_boot.h"
#include "console_output.h"
#include "mpic_tree.h"
#include "port_service.h"
#include "rh_observe.h"
#include "kstring.h"
#include "tests/support/fixtures/fm_control/check.h"

/* 0 success, 1 prepare failed, 2 drain timeout, 3 transmission stalls after registration. */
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
static const PortOps *port;
void port_register(const PortOps *ops) { port = ops; ports++; }
void pm_escc_rx_bind(const struct pm_escc *s) { receivers++; }
int pm_escc_write(const struct pm_escc *s, const char *p, unsigned n) { writes++; return FAILURE == 3 ? -1 : 0; }
int pm_escc_trygetchar(void) { return -1; }
int pm_escc_getchar_kapi(void) { return -1; }
void pm_escc_diag(u32 *a, u32 *b, u32 *c, u32 *d) {}
int con_sink_is_enabled(void) { return 0; }
volatile u32 kctx_irq_depth;
int pm_console_halted;

void pm_kernel_takeover(const struct pm_kboot_info *i)
{
    const struct ppc_boot_devices *d = ppc_boot_devices();
    struct ppc_boot_alias a;
    const struct pm_rh_fb *fb = pm_rh_full_framebuffer();
    check(d->fb_full_rc == PM_RH_FULL_OK && fb->bytes == 0x258000 &&
          d->fb_va == 0xfe000000 && ppc_boot_alias_plan(fb->pa, fb->bytes, d->fb_va, &a) &&
          a.bytes == fb->bytes && a.va + a.bytes <= PPC_BOOT_ESCC_VA, "G4 framebuffer");
    int mapped = FAILURE == 0 || FAILURE == 3;
    check(drains == (FAILURE != 1) && reads == 2 * drains, "ESCC probes");
    check(!!d->escc_csr_va == mapped && !!d->escc_data_va == mapped &&
          !!i->escc_pa == mapped, "ESCC alias");
    int rc = pm_escc_port_init(d->escc_csr_va, d->escc_data_va);
    if (port) port->puts("log");
    emergency_output.puts_polled("x");
    /* 直列が無くても口は登録する (起動時の画面への写し)。 */
    check((!rc) == mapped && ports == 1 && receivers == mapped &&
          writes == (FAILURE == 3 ? 1U : 2U * mapped), "serial registration or polling");
    passed();
    __builtin_unreachable();
}
void _start(void) { ppc_kernel_start(0); }
