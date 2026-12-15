/* Failure paths stop before publishing a scan. */
#ifndef GF_MODESET_PUBLISH
#define GF_MODESET_PUBLISH() __builtin_trap()
#endif
int gfx2_surf_quiesce(struct gfx2_surf *s,u32 dl){return 0;}
#ifndef GF_CURSOR_LAYER_TEST
void gfx2_head_detach(struct gfx2_adapter *a,u32 h){GF_MODESET_PUBLISH();}
#endif
void gfx2_scan_ref_swap(struct gfx2_adapter *a,u32 h,struct gfx2_surf *s){GF_MODESET_PUBLISH();}
void gfx_policy_scan_changed(void){GF_MODESET_PUBLISH();}
int gfx_fullscreen_owner(void){return 0;}
const GfxBackendV2 gfx2_v1_shim={0};
int gfx_reinit_surface_roles(int finish,int display_only){__builtin_trap();}
void gfx2_adapter_lost(struct gfx2_adapter *a, int held)
{
    if (a->state == GFX2_AD_OK) {
        a->gen++;
        a->state = held || a->be->stop(a->ctx) ? GFX2_AD_LOST_HELD : GFX2_AD_LOST;
    } else if (held) {
        a->state = GFX2_AD_LOST_HELD;
    }
}
void gfx2_adapter_recovered(struct gfx2_adapter *a) { a->state = GFX2_AD_OK; }
