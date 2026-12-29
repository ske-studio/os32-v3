/* P5 connection to P4's boot/resource owner. No register/ROM policy here. */
#ifndef GEFORCE_MODULE_H
#define GEFORCE_MODULE_H
#include <stdbool.h>
#include "gfx_hal.h"
#include "geforce_contract.h"
#include "video_service.h"
#include "stop_state.h"
#include "../../../kern/module/module_runtime.h"
#define GEFORCE_MODULE_OPS_VERSION 10u
#define GEFORCE_WC_BYTES 0x80000U
struct gf_production_resources;
struct gf3_test_ops;
struct gf1_test_ops;
struct gf4_test_ops;
struct gf4_restore_ops;
struct gf5;
struct gf5_test_ops;
/* Resident storage; module callbacks are published for the pinned boot owner.
 * Requests carry values only. Clearing requires an explicit cold measurement. */
struct geforce_heat_bridge {
    struct gf5_stop_state stop_state;
    void (*request)(i32 reason, i32 milli_c, i32 source_rc);
    int (*stop)(void);
    int (*clear)(void);
    bool (*backend_active)(void); /* App recovery belongs only to gfx enter. */
};
const struct gf3_test_ops *geforce_accel_ops(void);
const struct gf1_test_ops *geforce_foundation_ops(void);
/* Read the normal/restore slot on every call; do not retain across unload. */
const struct gf4_test_ops *geforce_display_ops(void);
const struct gf4_restore_ops *geforce_display_restore_ops(void);
/* Version 5 uses the reserved feature5_out; reread before each dispatch. */
const struct gf5_test_ops *geforce_feature5_ops(void);
/* Borrow the same production context until module stop completes. */
void geforce_backend_feature5_bind(struct gf5 *);
void gf_hook_feature5_bind(struct gf5 *);
int geforce_foundation_display(bool start);
void geforce_heat_notice(void);
/* Value-only stop request; do not retain any module pointers. The consumer
 * owns no-route sync/halt; geforce_return must retain its reboot semantics. */
void geforce_heat_stop_request(i32 reason, i32 milli_c, i32 source_rc);
int geforce_heat_latch_clear(void);
struct geforce_platform {
    struct video_device *device;
    /* reserve reports permanent BAR mapping readiness (1 ready, 0 unavailable);
     * identify performs first access once after acquisition.
     * Install before gfx_boot_reserve; retain context for the whole boot. */
    int (*reserve)(void);
    int (*identify)(void);
    int (*pc98_safe)(void);
    int (*point)(void *);
    void *opaque;
    u32 bar0_phys, display_phys;
    volatile u8 *bar0_va, *display_va;
    const struct gf_production_resources *resources;
    int (*stop)(void);
    /* Kernel-owned lease: 0=UC, 1=WC, negative=fatal. Stop is idempotent. */
    int (*wc_start)(void);
    int (*wc_stop)(void);
    /* Acceptance records only, after timing; no sample storage in production. */
    void (*report)(const char *record);
    int (*diag_use)(bool take);
    int (*diag_held)(void);
};
int geforce_diag_use(bool take);
int geforce_diag_held(void);
struct geforce_platform *geforce_platform_get(void);
int geforce_collect(void) __attribute__((weak));
int geforce_map(void) __attribute__((weak));
int geforce_boot_reserve(void) __attribute__((weak));
int geforce_pc98_safe(void);
int geforce_range_reserved(u32 base, u32 length);
/* Resolve one fully containing boot-reserved BAR, 0/-1. Invalid/overflowing
 * ranges and ambiguous matches fail without changing owner/rid outputs. */
int geforce_resource_lookup(u32 base, u32 bytes, u32 *owner, u32 *rid);
typedef struct {
    GfxBackend *backend;
    GfxCounters *counters;
    int *height, *flip, *page;
    struct geforce_platform *platform;
    const struct gf3_test_ops **accel_out;
    const struct gf1_test_ops **foundation_out;
    /* Version 5 appends to the version 4 prefix (including accel/foundation).
     * Kernel static slot addresses; C2 owns publication. Reread per dispatch.
     * The restore loan survives a saved display or retained-resource failure;
     * processing and completed unload close it. */
    const struct gf4_test_ops **display_out;
    const struct gf5_test_ops **feature5_out;
    const struct gf4_restore_ops **display_restore_out;
    struct geforce_heat_bridge *heat;
    const struct gfx_monitor_range *declared;
} GeforceModuleContext;
extern const GeforceModuleContext *geforce_context;
static inline const struct gf5_test_ops *gf_v2_features(void)
{
    return geforce_context && geforce_context->feature5_out ? *geforce_context->feature5_out : NULL;
}
extern GfxBackend geforce_backend_ops;
/* G1 definitions; G3 registers these and links gf_direct.o. */
int gf_direct_ok(void);
extern const GfxDirectOps gf_direct_ops;
void geforce_backend_bind(struct video_device *, int (*)(void),
                          int (*)(void *), void *);
void geforce_backend_stop_bind(int (*stop)(void));
void geforce_backend_wc_bind(int (*start)(void));
int geforce_wc_start(void);
int geforce_wc_stop(void);
void geforce_wc_report(const char *record);
int geforce_module_load(void);
#endif
