/* Failure paths stop before publishing a scan. */
int gfx2_surf_quiesce(struct gfx2_surf *s,u32 dl){return 0;}
void gfx2_head_detach(struct gfx2_adapter *a,u32 h){__builtin_trap();}
void gfx2_scan_ref_swap(struct gfx2_adapter *a,u32 h,struct gfx2_surf *s){__builtin_trap();}
void gfx_policy_scan_changed(void){__builtin_trap();}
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
