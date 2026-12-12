#include "sys/dev/video/geforce/geforce_module.c"
#include "display_provider.h"
/* This model owns only an alias. */
int gfx2_heap_free(struct gfx2_heap *h, u32 off) { __builtin_trap(); }
int gfx2_gart_free(struct gfx2_adapter *a, struct gfx2_surf *s) { __builtin_trap(); }
int gfx2_sysmem_free(struct gfx2_surf *s) { __builtin_trap(); }
int gfx2_surf_quarantine(struct gfx2_surf *s) { __builtin_trap(); }
int gfx2_unmap(struct gfx2_surf *s) { __builtin_trap(); }
static struct gfx_provider device;
static unsigned releases,freed,stops,returned,release_order;
static int stop_rc;
static int model_stop(void *ctx) {stops++; return stop_rc;}
static void model_release(void *ctx) {releases++; release_order = stops == 1 && !returned;}
static const GfxBackendV2 model={.stop=model_stop};
static const struct native_ops binding_ops={0};
static u8 dirty;
const GfxBackendV2 gfx2_lost_be={0};
const struct gfx_provider *display_provider_for(const GfxBackend *b){return &device;}
void kfree(void *p){if(p==&dirty) freed++;}
void gfx_policy_reeval(void){}
static int probe(int fail)
{
    gfx_backend_geforce.native_release=model_release;
    struct gfx2_adapter *a=&gfx2_adapters[0];
    struct gfx2_surf *s=&gfx2_surfs[5];
    *s=(struct gfx2_surf){.sid=5,.state=GFX2_ST_IDLE,.role=GFX2_ROLE_DRAW};
    *a=(struct gfx2_adapter){.gen=1,.provider=&device,.v1=&gfx_backend_geforce,.be=&model,.heads=2};
    a->head[1].binding=(struct gfx2_binding){.alias=s,.ops=&binding_ops,.dirty=&dirty};
    stop_rc=fail ? OS32_ERR_IO : 0;
    freed=releases=stops=returned=release_order=0;
    static struct gf4_state marker;
    context.display_state=&marker;
    int rc=geforce_detach(0);
    returned=1;
    return stops!=1 || release_order!=!fail || rc!=!fail || freed!=1 || releases!=!fail || s->sid==5 ||
        context.display_state!=(fail ? &marker : 0) ||
        gfx2_adapter_unregister(&gfx_backend_geforce)!=stop_rc;
}
void _start(void){int rc=probe(1)||probe(0);__asm__ volatile("int $0x80"::"a"(1),"b"(rc));__builtin_unreachable();}
__typeof__(gfx_counters) gfx_counters;
__typeof__(gfx_current_height) gfx_current_height;
__typeof__(gfx_flip_enabled) gfx_flip_enabled;
__typeof__(gfx_display_page) gfx_display_page;
i32 debug_probe_unregister(struct module_handle handle){__builtin_trap();}
int geforce_tick_bind(void (*poll)(void *),void *arg){return 0;}
