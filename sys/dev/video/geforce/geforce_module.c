#include "gfx_lifecycle.h"
#include "gfx_monitor.h"
#include "kernel_tick.h"   /* tick_count */
#include "sys/hal/gfx/v2/gfx2_int.h"
#include "debug_probe.h"
#include "geforce_module.h"
#include "geforce_imports.h"
#include "../../../platform/pc98/video/geforce/geforce_tick.h"
#include "production.h"
#include "platform_module_pair.h"
#include "config.h"
#include "os32_generations.h"
#include "gfx_internal.h"
#include "sys/hal/gfx/gfx_module.h"
#include "../../../kern/mm/pgalloc.h"
#include "kstring.h"
#include "kprintf.h"
#include "reboot.h"
#include "pc98_route.h"
#include "../../../fs/vfs.h"
#include "serial_diag.h"
#include "io.h"
#include "time_units.h"
#include "display/api.h"
#include "leave_log.h"
#include "con_sink.h"

extern const u32 geforce_kexports[];
extern const struct module_symbol_contract geforce_import_contracts[], geforce_export_contracts[];
static struct gfx_module mod;
static const struct gf3_test_ops *accel_slot;
static const struct gf1_test_ops *foundation_slot;
/* OS32 module loans, GF_FEAT4_DESIGN C3-slot. C2 owns publication and
 * operation-time closure; the kernel owns these addresses until unload. */
static const struct gf4_test_ops *display_slot;
static const struct gf4_restore_ops *display_restore_slot;
static const struct gf5_test_ops *feature5_slot;
const struct gf3_test_ops *geforce_accel_ops(void)
{ return mod.registered ? accel_slot : 0; }
const struct gf1_test_ops *geforce_foundation_ops(void)
{ return mod.registered ? foundation_slot : 0; }
const struct gf4_test_ops *geforce_display_ops(void)
{ return mod.registered ? display_slot : 0; }
const struct gf4_restore_ops *geforce_display_restore_ops(void)
{ return mod.registered ? display_restore_slot : 0; }
const struct gf5_test_ops *geforce_feature5_ops(void)
{ return mod.registered ? feature5_slot : 0; }
/* Thermal work runs only at cooperative foreground points. */
static bool heat_notice_pending;
static struct geforce_heat_bridge heat_bridge={.request=geforce_heat_stop_request};
static bool foreground_deadline_valid;
static u32 foreground_next_tick;
bool geforce_fg_due(u32 now_tick)
{
    return heat_bridge.stop_state.state==GF5_STOP_REQUESTED || !foreground_deadline_valid ||
        (i32)(now_tick-foreground_next_tick)>=0;
}
/* F5 owns the absolute microsecond deadlines. Cache values only, never its
 * context. Floor the delay using a tick sampled before clock64 so the cheap
 * syscall gate may wake early but cannot postpone the shortest F5 deadline.
 * Limit the cache to one second (also keeps division strictly 32-bit). */
static void foreground_deadline_update(const struct gf5_test_ops *ops)
{
    foreground_deadline_valid=false;
    if (!ops || !ops->ctx || !ops->ctx->links.clock64) return;
    struct gf5 *g=ops->ctx;
    u32 tick=tick_count;
    u64 now, next;
    if (g->links.clock64(g->links.owner,&now)) return;
    next=now+USEC_PER_SEC;
    const u64 deadlines[]={g->next_sensor,g->next_auto,g->next_step,g->next_toggle};
    for (u32 i=0;i<sizeof(deadlines)/sizeof(deadlines[0]);i++)
        if (deadlines[i] && deadlines[i]<next) next=deadlines[i];
    if ((g->fan.sensor_poll && !g->next_sensor) ||
        (g->fan.mode==GF5_FAN_AUTO && !g->next_auto)) next=now;
    u32 delay=next>now ? (u32)(next-now) : 0;
    /* tick_count は物理 IRQ と独立した 100Hz のジフィ。 */
    foreground_next_tick=tick+delay/(USEC_PER_SEC/PIT_HZ);
    foreground_deadline_valid=true;
}

void geforce_heat_stop_request(i32 reason,i32 milli_c,i32 source_rc)
{
    /* Preserve the first cause across nested waits and repeated requests. */
    if (heat_bridge.stop_state.state!=GF5_STOP_NORMAL) return;
    heat_bridge.stop_state=(struct gf5_stop_state){GF5_STOP_REQUESTED,reason,milli_c,source_rc};
}
int geforce_heat_latch_clear(void)
{
    if (heat_bridge.stop_state.state==GF5_STOP_NORMAL) return 0;
    if (heat_bridge.stop_state.state==GF5_STOP_REQUESTED || !mod.registered || !heat_bridge.clear)
        return GF5_ESTATE;
    int rc=heat_bridge.clear();
    if (!rc) heat_bridge.stop_state=(struct gf5_stop_state){0};
    return rc;
}
static void heat_stop_consume(void)
{
    if (heat_bridge.stop_state.state!=GF5_STOP_REQUESTED) return;
    /* Stop the GPU first. Recover the current app only if it uses GeForce. */
    bool recover_app=heat_bridge.backend_active && heat_bridge.backend_active();
    int stop_rc=heat_bridge.stop ? heat_bridge.stop() : GF5_ESTATE;
    if (stop_rc || !pc98_route_safe || !pc98_route_safe()) {
        int sync_rc=vfs_sync();
        /* Emergency output must not use a console on the stopped device. */
        serial_puts_polled("[geforce] heat halt reason="); serial_diag_i32(heat_bridge.stop_state.reason);
        serial_puts_polled(" milli_c="); serial_diag_i32(heat_bridge.stop_state.milli_c);
        serial_puts_polled(" source_rc="); serial_diag_i32(heat_bridge.stop_state.source_rc);
        serial_puts_polled(" stop_rc="); serial_diag_i32(stop_rc);
        serial_puts_polled(" sync_rc="); serial_diag_i32(sync_rc);
        serial_puts_polled("\n");
        _disable();
        for (;;) { _halt(); }
    }
    heat_bridge.stop_state.state=GF5_STOPPED;
    /* Stop and route precede the existing GUI -> CUI handoff. */
    gfx_display_heat_stopped(recover_app);
    heat_notice_pending=true;
    geforce_heat_notice();
}
/* GUI output is buffered and discarded on CUI return. Print once after the
 * existing shell handoff has restored the text console. */
void geforce_heat_notice(void)
{
    if (!heat_notice_pending || con_sink_is_enabled()) return;
    heat_notice_pending=false;
    kprintf(KLOG_ATTR,"[geforce] heat stop reason=%d milli_c=%d source_rc=%d\n",
            heat_bridge.stop_state.reason,heat_bridge.stop_state.milli_c,heat_bridge.stop_state.source_rc);
}

void geforce_foreground_poll(void)
{
    const struct gf5_test_ops *ops=geforce_feature5_ops();
    if (ops && ops->service_poll) (void)ops->service_poll(ops->ctx);
    foreground_deadline_update(ops);
    /* No module context is used after the common stop. */
    heat_stop_consume();
}
GfxBackend gfx_backend_geforce = GFX_BACKEND_ABSENT;
static GeforceModuleContext context = {
    .backend=&gfx_backend_geforce, .counters=&gfx_counters,
    .height=&gfx_current_height, .flip=&gfx_flip_enabled, .page=&gfx_display_page,
    .accel_out=&accel_slot, .foundation_out=&foundation_slot,
    .display_out=&display_slot, .feature5_out=&feature5_slot,
    .display_restore_out=&display_restore_slot, .heat=&heat_bridge
};
int geforce_pc98_safe(void)
{
    const struct geforce_platform *p = geforce_platform_get();
    return !p || !p->pc98_safe || p->pc98_safe();
}
/* The boot hook checks that all required BAR mappings are ready.
 * RAM CLIENT is never confused with BAR1 DISPLAY, nor allocated for PEGC. */
int geforce_boot_reserve(void)
{
    const struct geforce_platform *p = geforce_platform_get();
    u32 first;
    struct ledger_surface sf = {
        .npages=MEM_GFX_BB8_SIZE / PAGE_SIZE,
        .width=MEM_GFX_BB8_WIDTH, .height=MEM_GFX_BB8_HEIGHT, .pitch=MEM_GFX_BB8_PITCH,
        .owner=LEDGER_OWNER_KERNEL, .backing=LEDGER_SB_MMIO, .backend=LEDGER_SF_GEFORCE,
        .role=LEDGER_ROLE_DISPLAY, .format=GFX_FMT_PACKED8, .planes=1,
        .cache=LEDGER_CACHE_UC, .perm_max=LEDGER_PERM_RW
    };
    if (!p || !p->reserve || !p->reserve()) return 0;
    sf.first = p->display_phys / PAGE_SIZE;
    u32 sid;
    if (!ledger_surface_create(&sf, &sid)) return 0;
    if (!pgalloc_alloc_n_owner(LEDGER_OWNER_BOOT, sf.npages, MEM_PHYS_EXEC_FLOOR / PAGE_SIZE,
                              pgalloc_limit_pfn(), LEDGER_TOP_DOWN, &first)) goto release_display;
    sf.first=first; sf.owner=LEDGER_OWNER_BOOT; sf.backing=LEDGER_SB_RAM;
    sf.role=LEDGER_ROLE_CLIENT; sf.cache=LEDGER_CACHE_WB;
    kmemset(P2V(first * PAGE_SIZE), 0, MEM_GFX_BB8_SIZE);
    if (ledger_surface_create(&sf, 0)) return 1;
    (void)pgalloc_free_n_owner(sf.owner, first, sf.npages);
release_display:
    (void)ledger_surface_release(sid);
    return 0;
}
static int geforce_return(void *opaque)
{
    struct geforce_platform *p = opaque;
    if (!p->diag_held()) return 0;
    struct gfx2_adapter *a = gfx2_active();
    if (a && a->v1 == &gfx_backend_geforce) gfx2_prop_before_stop(a);
    struct gf_display_context *video = p->device ? p->device->context : 0;
    struct gf_io *leave_io = video ? &video->io : 0;
    int rc = p->stop ? p->stop() : 0;
    /* Match backend stop: sample after quiesce, before 98 restore/redraw. */
    geforce_leave_log(leave_io, rc);
    if (pc98_route_to_98()) rc = -1;
    return rc;
}
static int started(struct module_record *r, u32 *exports)
{
    if (!module_text_contains(r, exports[2])) return MODULE_INIT_FAILED;
    const struct probe_decl *probe_table = 0;
    u32 probe_count = 0;
    probe_get_decls_fn get_decls = (probe_get_decls_fn)(uptr)exports[2];
    if (get_decls(&probe_table, &probe_count) ||
        debug_probe_register(mod.handle, probe_table, probe_count)) return MODULE_INIT_FAILED;
    if (context.platform) {
        /* The module and platform stay pinned until reboot. */
        static struct reboot_hook hook = { .run = geforce_return };
        hook.context = context.platform;
        sys_register_reboot(&hook);
    }
    return 0;
}

static struct gfx_module mod = {
    .backend = &gfx_backend_geforce, .context = &context, .started = started
};

static int geforce_detach(struct module_record *r)
{
    (void)r;
    if (mod.handle.generation && debug_probe_unregister(mod.handle)) return 0;
    int rc = gfx2_adapter_unregister(&gfx_backend_geforce);
    /* Close admission even when the module must retain its resources. */
    accel_slot=0;
    display_slot=0;
    /* A refused detach keeps the management loan for retained resources. */
    const struct gf4_restore_ops *restore=display_restore_slot;
    display_restore_slot=0;
    /* Device context and restoration callbacks live for the whole boot. */
    const struct geforce_platform *p=context.platform;
    const struct gf_production *owner=p ? p->opaque : 0;
    if (rc || mod.registered || (owner && (owner->foundation.registered ||
        owner->foundation.running || owner->foundation.bm ||
        owner->foundation.mapped || owner->foundation.imem.used ||
        owner->chan.state != GF2_OFF || owner->chan.fault.latched ||
        owner->chan.mapped || owner->chan.vram_reserved ||
        owner->chan.staging_live))) {
        display_restore_slot=restore;
        return 0;
    }
    if (geforce_tick_bind(0,0)) {
        display_restore_slot=restore;
        return 0;
    }
    foundation_slot=0;accel_slot=0;
    feature5_slot=0;
    return 1;
}
int geforce_module_load(void)
{
    if (mod.handle.generation) return MODULE_BUSY;
    foundation_slot=0;
    accel_slot=0;
    display_slot=0;
    display_restore_slot=0;
    feature5_slot=0;
    context.platform=geforce_platform_get();
    context.declared=gfx_monitor_declared();
    u32 pair = 0;
    int pair_valid = platform_module_pair(&pair);
    const struct module_request request = {
        .path = SYS_GEFORCE_MOD, .name="geforce",
        .policy={KAPI_VERSION, OS32_MEMORY_LAYOUT_GENERATION, GEFORCE_MODULE_ABI_GEN,
            pair, GEFORCE_MODULE_OPS_VERSION, pair_valid,
            GEFORCE_IMPORT_COUNT, geforce_import_contracts, geforce_export_contracts, MODULE_ID_GEFORCE},
        .imports=geforce_kexports, .lifecycle={.detach=geforce_detach}
    };
    int rc = gfx_module_load(&mod, &request);
    if (rc) {
        /* module_start can fail after registration, as can module_exports. */
        foundation_slot=0;accel_slot=0;
        display_slot=0;display_restore_slot=0;feature5_slot=0;
    }
    kprintf(KLOG_ATTR, "[geforce] module rc=%d pair=%08x registered=%d\n", rc, pair, mod.registered);
    return rc;
}
