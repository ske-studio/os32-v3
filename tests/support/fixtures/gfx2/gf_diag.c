/* DEVICE_RESERVATION_DESIGN ②-c. Production diagnostics on either side of first access. */
#include "production.h"
#include "diag/gf_foundation_test.h"
#include "diag/gf_command_test.h"
#include "gf1_test.h"
#include "geforce_module.h"

static struct gf_production p;
static u32 pci, mmio, rows, displays, marks;
static int same(const char *a, const char *b)
{
    while (*a && *a == *b) { a++; b++; }
    return *a == *b;
}
void serial_puts_polled(const char *s)
{
    if (same(s, " owner=production")) marks |= 1;
    if (same(s, "precheck")) marks |= 2;
    if (same(s, "unavailable")) marks |= 4;
    if (same(s, "GF1 end rc=") || same(s, "GF2 end rc=")) marks |= 8;
}
u16 pci_cfg_read16(u32 b, u32 d, u32 f, u32 reg) { pci++; return RECOVER_COMMAND_STOP; }
u32 pci_cfg_read32(u32 b, u32 d, u32 f, u32 reg) { pci++; return RECOVER_GF_DEVICE; }
static int read_reg(void *ctx, u32 bar, u32 off, u32 width, u32 *out)
{
    if (off != RECOVER_PMC_ENABLE) return -1;
    *out = 0; mmio++; return 0;
}
static int row(void *ctx, u32 y, u8 *dst) { rows++; return -1; }
static int display(bool start) { displays++; return -1; }
static u32 ticks(void *ctx) { return 0; }
static int now(void *ctx, u32 *out) { *out = 0; return 0; }
static int wait_us(void *ctx, u32 us) { return 0; }
static int first(struct gf_foundation *f, const struct gf1_test_request *q, struct gf1_test_reply *r)
{
    *r = (struct gf1_test_reply){.command=RECOVER_COMMAND_STOP};
    return 0;
}
static int second(struct gf_foundation *f, const struct gf2_test_request *q, struct gf2_test_reply *r)
{
    *r = (struct gf2_test_reply){0};
    return 0;
}
const struct gf1_test_ops *geforce_foundation_ops(void)
{
    static const struct gf2_test_ops command = {.call=second};
    static const struct gf1_test_ops ops = {.production=&p.foundation,.call=first,.command=&command};
    return &ops;
}
struct recover *recover_owner(void) { static struct recover r; return &r; }

static int run(void)
{
    const struct recover_ops base = {.ticks=ticks};
    p.foundation.io.timing.clock_us = now;
    p.foundation.io.timing.wait_us = wait_us;
    p.display.io.read = read_reg;
    p.prepared = 1;
    for (u32 i=GF1_STATUS; i<=GF1_INSTMEM; i++) {
        struct gf1_request q = {.size=sizeof(q),.test=i};
        marks = 0;
        int rc = gf_foundation_test(&q, &p.foundation, &base, display, row, 0);
        if (pci || mmio || rows || displays) return 1;
        if (rc != GF1_EINVAL || q.rc != rc || q.session || marks != 15) return 2;
    }
    for (u32 i=GF2_STATUS; i<=GF2_VBLANK; i++) {
        struct gf2_request q = {.size=sizeof(q),.test=i};
        marks = 0;
        int rc = gf_command_test(&q, &p.foundation, row, 0);
        if (pci || mmio || rows || displays) return 3;
        if (rc != GF2_EINVAL || q.rc != rc || q.session || marks != 15) return 4;
    }
    p.prepared = 2;
    struct gf1_request a = {.size=sizeof(a),.test=GF1_STATUS};
    struct gf2_request b = {.size=sizeof(b),.test=GF2_STATUS};
    if (gf_foundation_test(&a,&p.foundation,&base,display,row,0) || a.rc || pci!=1 || mmio!=1) return 5;
    if (gf_command_test(&b,&p.foundation,row,0) || b.rc || pci!=2 || mmio!=1) return 6;
    return 0;
}
void _start(void) { int rc=run(); __asm__ volatile("int $0x80"::"a"(1),"b"(rc)); }

/* No recovery trial or PCI discovery is needed for a production snapshot. */
#include "gf_bus.inc"
u32 recover_gf_dev(void) { pci++; return 0; }
int recover_target_address(const struct recover_target *t, u32 dir, struct recover_bus_access *a) { __builtin_trap(); }
int recover_safe_point(struct recover *r) { __builtin_trap(); }
int recover_hal_wait_frame(void *ctx, u32 us) { __builtin_trap(); }
int trial_step(struct recover *r, const struct recover_token *t, bool approved,
               int (*operation)(struct recover *, void *), void *arg) { __builtin_trap(); }
int gf_accel_test(u32 id) { __builtin_trap(); }
int gf_display_test(u32 id) { __builtin_trap(); }
int gf5_test(u32 id) { __builtin_trap(); }
int gf_prim_bench(u32 id) { __builtin_trap(); }
