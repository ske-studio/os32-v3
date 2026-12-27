#include "../fail.h"
#include "sys/dev/video/geforce/geforce_module.c"
#include "display_provider.h"
int gfx2_gart_free(struct gfx2_adapter *a, struct gfx2_surf *s) { __builtin_trap(); }
int gfx2_sysmem_free(struct gfx2_surf *s) { __builtin_trap(); }
int gfx2_gart_quarantine(struct gfx2_surf *s) { __builtin_trap(); }
void gfx2_map_detach(struct gfx2_surf *s) { __builtin_trap(); }
int gfx2_unmap(struct gfx2_surf *s) { return 0; }
static struct gfx_provider device;
static unsigned releases,freed,stops,returned,release_order;
static unsigned completed, queries, reservations;
static int stop_rc;
static int model_stop(void *ctx)
{
    stops++;
    if (!stop_rc) completed = 2;
    return stop_rc;
}
static int model_state(void *ctx, u32 *done, u32 *failed)
{
    queries++;
    *done = completed;
    *failed = 0;
    return 0;
}
static int release_v(void *ctx, struct gfx2_surf *s)
{
    if (!completed || returned) return OS32_ERR_IO;
    --reservations;
    return 0;
}
static void model_release(void *ctx) {releases++; release_order = stops == 1 && !returned;}
static const GfxBackendV2 model={.stop=model_stop,.fence_state=model_state,.release=release_v};
static const struct native_ops binding_ops={0};
static u8 dirty[PAGE_SIZE] __attribute__((aligned(PAGE_SIZE)));
const GfxBackendV2 gfx2_lost_be={0};
const struct gfx_provider *display_provider_for(const GfxBackend *b){return &device;}
void kfree(void *p) {}
void gfx_policy_reeval(void){}
static int probe(int fail)
{
    gfx_backend_geforce.native_release=model_release;
    struct gfx2_adapter *a=&gfx2_adapters[0];
    struct gfx2_surf *s=&gfx2_surfs[5];
    *s=(struct gfx2_surf){.sid=5,.state=GFX2_ST_IDLE,.role=GFX2_ROLE_DRAW};
    *a=(struct gfx2_adapter){.gen=1,.provider=&device,.v1=&gfx_backend_geforce,.be=&model,.heads=2};
    struct gfx2_surf *v=&gfx2_surfs[6], *old=&gfx2_surfs[7];
    *v=(struct gfx2_surf){.sid=6,.pool=GFX2_POOL_VRAM,.state=GFX2_ST_IDLE,.last_write=2};
    *old=(struct gfx2_surf){.sid=7,.pool=GFX2_POOL_VRAM,.state=GFX2_ST_QUAR,.last_read=1};
    if (gfx2_heap_init(&a->heap,0,8192) || gfx2_heap_alloc(&a->heap,4096,1,&old->heap_off) ||
        gfx2_heap_alloc(&a->heap,4096,1,&v->heap_off)) FAIL("gf detach VRAM allocation");
    reservations=2;
    completed=queries=0;
    a->fence.issued=2;
    a->head[1].binding=(struct gfx2_binding){.alias=s,.ops=&binding_ops,.dirty=dirty,.backing=v,
        .dirty_pages={LEDGER_OWNER_KERNEL,V2P(dirty)/PAGE_SIZE,1,PAGE_SIZE}};
    stop_rc=fail ? OS32_ERR_IO : 0;
    freed=releases=stops=returned=release_order=0;
    int rc=geforce_detach(0);
    returned=1;
    if (stops!=1 || release_order!=!fail || rc!=!fail || freed!=1 || releases!=!fail || s->sid==5 ||
        gfx2_adapter_unregister(&gfx_backend_geforce)!=stop_rc) FAIL("gf detach");
    if (fail) {
        if (queries || reservations!=2 || a->head[1].binding.backing!=v ||
            v->state!=GFX2_ST_IDLE || old->state!=GFX2_ST_QUAR) FAIL("gf detach VRAM failed stop");
    } else if (a->fence.completed!=2 || reservations || v->state!=GFX2_ST_FREE ||
               old->state!=GFX2_ST_FREE || a->heap.n!=1 || a->heap.blk[0].used) FAIL("gf detach VRAM");
    return 0;
}
void _start(void){int rc=probe(1);if(!rc) rc=probe(0);__asm__ volatile("int $0x80"::"a"(1),"b"(rc));__builtin_unreachable();}
__typeof__(gfx_counters) gfx_counters;
__typeof__(gfx_current_height) gfx_current_height;
__typeof__(gfx_flip_enabled) gfx_flip_enabled;
__typeof__(gfx_display_page) gfx_display_page;
i32 debug_probe_unregister(struct module_handle handle){__builtin_trap();}
i32 debug_probe_register(struct module_handle owner,const struct probe_decl *decls,u32 count){__builtin_trap();}
void sys_register_reboot(struct reboot_hook *hook){__builtin_trap();}
int pc98_route_to_98(void){__builtin_trap();}
int geforce_tick_bind(void (*poll)(void *),void *arg){return 0;}

int pgalloc_free_n_owner(u32 owner, u32 pfn, int n)
{
    if (owner != LEDGER_OWNER_KERNEL || pfn != V2P(dirty)/PAGE_SIZE || n != 1) __builtin_trap();
    freed++;
    return 1;
}
