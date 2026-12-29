/* Display contract: GF_FEAT4_DESIGN §2 and G2. */
#ifndef HWDEV_GF_DISPLAY_API_H
#define HWDEV_GF_DISPLAY_API_H
#include "data.h"
#include "../accel.h"
#include "../gfinit_mode.h"

#define GF4_HEADS 2U
#define GF4_MODES 96U
#define GF4_CURSOR_BYTES 16384U
#define GF4_CURSOR_ALIGN 4096U
#define GF4_STATE_VERSION 3U
#define GF4_SAVED_VERSION 3U

struct gf_display_context;
struct gf_production;

enum gf4_dpms { GF4_ON, GF4_STANDBY, GF4_SUSPEND, GF4_OFF };
struct gf4_mode { u32 id; struct gf4_timing t; enum gf3_fmt fmt; u32 pitch; };
struct gf4_cursor { const u32 *argb_pm; u32 bytes,pitch,w,h; i32 hot_x,hot_y; };
struct gf4_head_image {
    bool enabled,blank,cursor_visible,lut_dirty;
    struct gf4_mode mode; struct gf4_route route;
    struct gf3_surface front,back; struct gf_vram_reservation cursor;
    i32 x,y,hot_x,hot_y; u32 cursor_w,cursor_h,fp_on;
    enum gf4_dpms dpms; u8 palette[768]; u16 gamma[3][256];
    bool cursor_valid;
};
struct gf4_flip_hold {
    bool pending,base_written; struct gf3_surface old_front,new_front; u32 after;
    bool base_verified;
};
struct gf4_saved {
    u32 version,size,wanted_fifo,wanted_graph,wanted_heads;
    struct gf4_head_image head[GF4_HEADS]; struct gf4_flip_hold hold[GF4_HEADS];
};
struct gf4_state {
    u32 version,size,nmodes; struct gf4_mode modes[GF4_MODES];
    u8 mode_connector[GF4_MODES]; struct gf4_edid_state edid;
    u32 edid_connector; /* GF4_CONNECTORS means no detect image yet. */
    struct gf4_head_image head[GF4_HEADS]; struct gf4_tv_state tv[GF4_HEADS];
    struct gfinit_mode work[GF4_HEADS]; struct gf4_saved rollback;
    struct gf4_head_image next[GF4_HEADS];
    struct gfinit_mode committed[GF4_HEADS]; struct gf4_tv_state rollback_tv[GF4_HEADS];
};
struct gf4_exec_ops {
    i32 (*tmds_script)(void *,const struct gf4_route *,u32 khz,u32 dl);
    i32 (*external_mode)(void *,const struct gf4_route *,const struct gf4_mode *,u32 dl);
    void *owner;
    i32 (*external_dpms)(void *,const struct gf4_route *,enum gf4_dpms,u32 dl);
    i32 (*tv_gpio)(void *,bool on,u32 dl);
};
/* C2 owns these adapters; ctx borrows them. */
struct gf4_links {
    i32 (*i2c_port)(void *,u8 bus,struct gf4_i2c_port *);
    i32 (*admission)(void *,bool open);
    i32 (*failed)(void *,i32 cause,u32 dl);
    i32 (*scan_changed)(void *,u8 head,const struct gf3_surface *);
    void *owner;
};
struct gf4_ctx {
    struct gf2_chan *ch; struct gf3_ctx *accel; struct gf4_state *state;
    const struct gf4_data_ops *data; const struct gf4_exec_ops *exec;
    const struct gf4_route *routes; u32 nroutes,epoch,deadline; i32 last_rc;
    bool ready,accepting,reusable;
    struct gf_vram_reservation_node scan[GF4_HEADS][2],cursor[GF4_HEADS],test;
    struct layer_head *cursor_layer[GF4_HEADS];
    struct gf_vram_view cursor_view[GF4_HEADS]; struct gf4_flip_hold hold[GF4_HEADS];
    const struct gf4_links *links; struct gf_display_context *legacy;
    struct gfinit_pll_limits limits[GF4_HEADS]; bool limits_valid[GF4_HEADS];
    /* F5 owns a closed save when saved_closed && diagnostic_saved == NULL. */
    bool changing,saved_closed; i32 recovery_rc; u32 next_mode_id;
    struct gf_vram_reservation_node scan_next[GF4_HEADS][2]; u8 scan_bank[GF4_HEADS];
    struct gf4_dcb_values dcb; const struct gf4_saved *diagnostic_saved;
    /* B11-MMIO (tv.c) owns: TV load-detect result, nouveau dispnv04/tvnv17.h:73-87
     * pin_mask/subconnector; valid cleared by service start (PM 2026-11-04). */
    u8 tv_pin_mask,tv_subconnector; bool tv_sense_valid;
    /* X2/N2/N3: C2-recover owns the value copy shared by recover and
     * diagnostic STOP->START. Capture head/hold/IRQ before suspend changes
     * DPMS; never use state.rollback or overwrite diagnostic_saved. */
    struct gf4_saved hold_saved;
    /* Set before retire/release; retain through partial cleanup and any
     * diagnostic loan. Clear only after complete successful reset. */
    bool cleanup_pending;
    /* Optional cold-start M preparation, retained after devinit release. */
    bool memory_prepare_attempted; i32 memory_prepare_rc;
    const struct gfx_monitor_range *declared;
    u32 declared_routes,connected_routes;
    bool analog_only[GF4_MODES];
};

static inline bool gf4_timing_equal(const struct gf4_timing *a,const struct gf4_timing *b)
{
    return a->khz==b->khz && a->hd==b->hd && a->hs==b->hs &&
        a->he==b->he && a->ht==b->ht && a->vd==b->vd && a->vs==b->vs &&
        a->ve==b->ve && a->vt==b->vt && a->flags==b->flags;
}

static inline bool gf4_clone_pair(const struct gf4_route *a,const struct gf4_route *b)
{
    return a->type==b->type && a->connector!=b->connector &&
        (a->head_mask & b->head_mask) && a->or_mask && b->or_mask &&
        !(a->or_mask & (a->or_mask-1U)) && !(b->or_mask & (b->or_mask-1U)) &&
        !(a->or_mask & b->or_mask) &&
        !a->location && !b->location && !a->ext_type && !b->ext_type &&
        (a->type!=GF4_LVDS || a->dual_link==b->dual_link) &&
        (a->type!=GF4_TV || a->tv_norm==b->tv_norm);
}
static inline u8 gf4_outputs(const struct gf4_route *r)
{
    return r->or_mask | r->clone_outputs;
}
static inline bool gf4_mode_on_route(const struct gf4_ctx *c,u32 i,const struct gf4_route *r)
{
    return c->state->mode_connector[i]==r->connector &&
           (!c->analog_only[i] || r->type==GF4_ANALOG);
}
int gf4_modes(struct gf4_ctx *,u8,const struct gf4_mode **,u32 *);
int gf4_set_mode(struct gf4_ctx *,const struct gf4_route *,u32,const struct gf3_surface *,
                 const u8 *palette,u32 deadline);
int gf4_ddc_probe(struct gf4_ctx *,u8,u32);
int gf4_ddc_read(struct gf4_ctx *,u8,u8,u8 out[128],u32);
void gf4_stop_secondary(struct gf4_ctx *);
void gf4_probe_after_route(struct gf4_ctx *);
int gf4_dpms_set(struct gf4_ctx *,u8,enum gf4_dpms,u32);
int gf4_cursor_image(struct gf4_ctx *,u8,const struct gf4_cursor *,u32);
int gf4_cursor_move(struct gf4_ctx *,u8,i32,i32);
int gf4_cursor_show(struct gf4_ctx *,u8,bool);
int gf4_vblank_wait(struct gf4_ctx *,u8,u32,u32,u32 *);
int gf4_flip(struct gf4_ctx *,u8,const struct gf3_surface *,bool,u32);
int gf4_linear_lut(struct gf4_ctx *);
int gf4_gamma(struct gf4_ctx *,u8,const u16 rgb[3][256]);
int gf4_mode_calc(const struct gf4_mode *,const struct gf4_route *,const struct gfinit_mode_saved *,const struct gfinit_pll_limits *,const struct gf3_surface *,struct gfinit_mode *);
int gf4_mode_load(struct gf4_ctx *,u8,const struct gfinit_mode *,u32);
struct gf5_test_ops;
i32 gf4_display_save(struct gf4_ctx *,struct gf4_saved *,u32);
i32 gf4_display_restore(struct gf4_ctx *,const struct gf4_saved *,u32);
/* Initial-start diagnostics; stage is borrowed only for this call. */
i32 gf4_display_restore_stage(struct gf4_ctx *,const struct gf4_saved *,u32,const char **);
i32 gf4_surface_check(struct gf4_ctx *,const struct gf3_surface *,const struct gf4_mode *);
i32 gf4_route_check(struct gf4_ctx *,const struct gf4_route *);
i32 gf4_lut_load(struct gf4_ctx *,u8);
i32 gf4_heads_apply(struct gf4_ctx *,u32);
i32 gf4_timing_calc(const struct gf4_mode *,struct gfinit_mode *);
i32 gf4_format_calc(const struct gf4_mode *,const struct gf3_surface *,struct gfinit_mode *);
void gf4_fifo_calc(struct gfinit_mode *);
i32 gf4_pll_calc(const struct gf4_mode *,const struct gf4_route *,const struct gfinit_mode_saved *,const struct gfinit_pll_limits *,struct gfinit_mode *);
i32 gf4_analog_load(struct gf4_ctx *,const struct gf4_route *,const struct gfinit_mode *,u32);
i32 gf4_tmds_load(struct gf4_ctx *,const struct gf4_route *,const struct gfinit_mode *,u32);
i32 gf4_tv_load(struct gf4_ctx *,const struct gf4_route *,const struct gfinit_mode *,u32);
i32 gf4_tv_sense(struct gf4_ctx *,const struct gf4_route *,u32 dl);
i32 gf4_analog_dpms(struct gf4_ctx *,const struct gf4_route *,enum gf4_dpms,u32);
i32 gf4_tmds_dpms(struct gf4_ctx *,const struct gf4_route *,enum gf4_dpms,u32);
i32 gf4_tv_dpms(struct gf4_ctx *,const struct gf4_route *,enum gf4_dpms,u32);
static inline int gf4_encoder(struct gf4_ctx *ctx,const struct gf4_route *r,bool load,
                      const struct gfinit_mode *m,enum gf4_dpms dpms,u32 dl)
{
    switch (r->type) {
    case GF4_ANALOG: return load ? gf4_analog_load(ctx,r,m,dl) : gf4_analog_dpms(ctx,r,dpms,dl);
    case GF4_TMDS: case GF4_LVDS: return load ? gf4_tmds_load(ctx,r,m,dl) : gf4_tmds_dpms(ctx,r,dpms,dl);
    case GF4_TV: return load ? gf4_tv_load(ctx,r,m,dl) : gf4_tv_dpms(ctx,r,dpms,dl);
    default: return GF4_EUNSUPPORTED;
    }
}

static inline int ms_encoder(struct gf4_ctx *c,const struct gf4_route *r,bool load,
                               const struct gfinit_mode *m,enum gf4_dpms dpms,u32 dl)
{
    if (!r->clone_mask) return gf4_encoder(c,r,load,m,dpms,dl);
    for (u32 i=0;i<c->nroutes;i++) {
        u32 j=load || dpms==GF4_ON ? i : c->nroutes-1-i;
        if (!(r->clone_mask & (1U<<j))) continue;
        struct gf4_route member=c->routes[j];
        member.head=r->head;
        int rc=gf4_encoder(c,&member,load,m,dpms,dl);
        if (rc) return rc;
        if (load) dl=c->deadline;
    }
    return 0;
}
/* First-wave additions: GF_FEAT4_DESIGN, final 2026-11-04 addendum. */
i32 gf4_detect(struct gf4_ctx *,u32 dl);
i32 gf4_pllsel_calc(const struct gf4_head_image heads[GF4_HEADS],u32 *out);
i32 gf4_change_begin(struct gf4_ctx *,u32 dl);
i32 gf4_change_end(struct gf4_ctx *,u8 target,i32 operation_rc);
i32 gf4_blank_set(struct gf4_ctx *,u8 head,bool blank,u32 dl);
i32 gf4_cursor_restore(struct gf4_ctx *,u8 head);
i32 gf4_cursor_deadline(struct gf4_ctx *,u32 dl);
i32 gf4_cursor_apply(struct gf4_ctx *,u8 head,bool visible);
i32 gf4_cursor_close(void *owner,struct gf_vram_view *);
i32 gf4_flip_complete(struct gf4_ctx *,u8 head,u32 dl);
i32 gf4_palette_set(struct gf4_ctx *,u8 head,u32 first,u32 count,const u8 *rgb);
i32 gf4_dac_set(struct gf4_ctx *,const struct gf4_route *,bool on);
i32 gf4_scan_prepare(struct gf4_ctx *,u8 head,u32 mode_id,struct gf3_surface out[2],u32 dl);
i32 gf4_scan_discard(struct gf4_ctx *,u8 head,u32 dl);
/* C2-scan owns: first reservation of scan/cursor/test at service start, and
 * return of every display reservation after the display stopped (X1/X3). */
i32 gf4_scan_reserve_initial(struct gf4_ctx *,u32 dl);
i32 gf4_scan_release_all(struct gf4_ctx *,u32 dl);
/* C2-scan owns the body of links.scan_changed; C2-links stores it in the
 * resident gf4_links (owner = struct gf4_ctx *), PM 2026-11-04. */
i32 gf4_scan_changed(void *owner,u8 head,const struct gf3_surface *front);
/* C2-service owns: the resident owner table lent to F3 until module exit;
 * C3 passes it to gf3_service_owner_bind (X3, PM 2026-11-04). */
struct gf3_service_owner;
const struct gf3_service_owner *gf4_service_owner_table(void);
/* C2-service owns one resident production ctx; C3 calls before owner_bind.
 * C2-links supplies its resident callback table to this initial binding. */
i32 gf4_service_init(struct gf_production *,struct gf_display_context *legacy);
/* C2-links owns the resident links and exec tables. gf4_service_init sets
 * ctx->links/exec from these, then links->owner = ctx, before
 * gf4_service_bind (PM 2026-11-04, C2-links gaps). */
struct gf4_links *gf4_links_table(void);
const struct gf4_exec_ops *gf4_exec_table(void);
/* C2-recover owns the body of links.failed. */
i32 gf4_service_failed(void *owner,i32 cause,u32 dl);
i32 gf4_service_bind(struct gf4_ctx *,struct gf_display_context *,const struct gf4_links *);
i32 gf4_service_start(struct gf4_ctx *,u32 dl);
i32 gf4_service_stop(struct gf4_ctx *,u32 dl);
/* X2: suspend keeps reservations, state, snapshots and reciprocal loans;
 * close/fini(dl)/F2 stop/OFF precede invalidate and foundation cleanup.
 * Restart remains unpublished through objects_init and retained-surface
 * match/rebind; it changes neither saved_closed nor diagnostic_saved.
 * Required NULL/missing links: EINVAL; invalid state: ESTATE; changing:
 * EBUSY. Preserve lower rc, including OFF with a negative stop rc.
 * Lifecycle init/detect/restore stages start with now+GF2_TIMEOUT_US;
 * each stage keeps its absolute dl internally. Suspend/fini and existing
 * lower F2 deadlines stay unchanged. */
i32 gf4_service_suspend(struct gf4_ctx *,u32 dl);
i32 gf4_service_restart(struct gf4_ctx *,u32 dl);
i32 gf4_service_recover(struct gf4_ctx *,u32 dl);
i32 gf4_diagnostic_save(struct gf4_ctx *,struct gf4_saved *,u32 dl);
i32 gf4_diagnostic_restore(struct gf4_ctx *,const struct gf4_saved *,u32 dl);
i32 gf4_display_saved_release(struct gf4_ctx *,const struct gf4_saved *);
/* Terminal diagnostic cleanup, separate from restore and saved_release.
 * Require exact saved pointer, !legacy->engaged, F2 OFF, !ready and no F5
 * save. Retire -> saved_release -> release_all -> cleanup_reset; preserve
 * ownership/pending on failure for retry, and preserve original restore rc. */
i32 gf4_diagnostic_abandon(struct gf4_ctx *,const struct gf4_saved *);
/* Only after release_all success and diagnostic loan termination. Reset
 * head/hold, saved_closed/hold_saved.version, service scan/test and banks. */
void gf4_service_cleanup_reset(struct gf4_ctx *);
extern struct gf4_state gf4_display_state;
struct gf4_restore_ops {
    struct gf4_ctx *ctx;
    i32 (*restore)(struct gf4_ctx *,const struct gf4_saved *,u32 dl);
    i32 (*last_rc)(struct gf4_ctx *);
    i32 (*saved_release)(struct gf4_ctx *,const struct gf4_saved *);
    /* Management only; NULL until S1/S2 wiring. Reread slot before use. */
    i32 (*abandon)(struct gf4_ctx *,const struct gf4_saved *);
};
struct gf4_test_ops {
    struct gf4_ctx *ctx; __typeof__(&gf4_set_mode) set_mode;
    __typeof__(&gf4_ddc_read) ddc_read; __typeof__(&gf4_flip) flip;
    int (*last_rc)(struct gf4_ctx *);
    /* display_save binds diagnostic_save; restore uses the management slot. */
    __typeof__(&gf4_modes) modes;
    __typeof__(&gf4_detect) detect;
    void (*stop_secondary)(struct gf4_ctx *);
    __typeof__(&gf4_dpms_set) dpms_set;
    __typeof__(&gf4_cursor_image) cursor_image;
    __typeof__(&gf4_cursor_move) cursor_move;
    __typeof__(&gf4_cursor_show) cursor_show;
    __typeof__(&gf4_vblank_wait) vblank_wait;
    __typeof__(&gf4_gamma) gamma;
    __typeof__(&gf4_display_save) display_save;
    __typeof__(&gf4_palette_set) palette_set;
    __typeof__(&gf4_scan_prepare) scan_prepare;
    __typeof__(&gf4_scan_discard) scan_discard;
    __typeof__(&gf4_linear_lut) linear_lut;
};
/* Pure BIT 'T' selection; implementation belongs to C2-links-b. */
i32 gf4_tmds_script_select(const u8 *rom, u32 size,
                           const struct gf4_route *route, u32 khz, u32 *pc);
#endif
