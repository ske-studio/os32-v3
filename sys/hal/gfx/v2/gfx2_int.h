/* HAL v2 A0 declarations; HAL_V2_DESIGN §11. */
#ifndef GFX_V2_GFX2_INT_H
#define GFX_V2_GFX2_INT_H
#include <stdbool.h>
#include "types.h"
#include "os32_gfx2_3d.h"
/* Standalone HAL fixtures may omit the optional display service. */
extern int gfx_display_exclusive(u32 sid) __attribute__((weak));
static inline int display_busy(u32 sid)
{
    return gfx_display_exclusive && gfx_display_exclusive(sid);
}
#include "gfx_hal.h"
#include "gfx_hal2.h"
#include "draw_bind.h"
#include "gfx_sync.h"
#include "memmap.h"
#include "pgalloc.h"
/* Shared by the v1 shim and loadable video backends. */
static inline void gfx2_mode_fill_timing(GFX2_ModeInfo *m)
{
    u32 total = (u32)m->htotal * m->vtotal;
    if (!total || !m->pixclk_khz) return;
    u32 n = m->pixclk_khz * 1000u;
    m->hsync_khz10 = m->pixclk_khz * 10u / m->htotal;
    m->refresh_mhz = n / total * 1000u + (n % total * 1000u + total / 2u) / total;
}

struct addrspace;
#define GFX2_MAX_ADAPTERS 4
#define GFX2_MAX_SURFACES 1024
#define GFX2_HEAP_BLOCKS 2048
#define GFX2_CPU_R 1u
#define GFX2_CPU_W 2u
#define GFX2_SF_ALIAS 1
#define GFX2_SF_KEEP 2
struct gfx2_head {
    u32 scan_sid, pend_sid, mode_id, conn_mask;
    struct gfx2_binding binding;
};
struct gfx2_heap { u32 base, size, n; struct { u32 off, bytes, used; } blk[GFX2_HEAP_BLOCKS /* 2048 */]; };
struct gfx2_fence_st {
    u32 issued, reserved, completed, failed_upto, last_sweep; /* reserved: 予約済みで commit 前 (0 = 無し) */
    u32 failed_after; /* 確認済みの完了位置。失敗の区間の下限 (含まない)。 */
    u32 prev_failed_after, prev_failed_upto;
};
#define GFX2_AD_OK 0
#define GFX2_AD_LOST 1
#define GFX2_AD_LOST_HELD 2
struct gfx2_caller { int app_id; struct addrspace *as; u32 owner; };   /* C1 の gfx2_caller_get (§6-5) */
struct gfx2_adapter {
    u32 index, gen, state;               /* C1 (登録)・C3 (喪失で gen+1・state = GFX2_AD_*)・C1 (ACTIVE を外す時に gen+1) */
    u32 flags;                           /* C1 だけ (GFX2_AF_ACTIVE・ONBOARD。ACTIVE は全部の adapter で 1 つ) */
    u32 vram_phys;                       /* C1 (be->heap_range の phys。VRAM の面の PTE の元) */
    const struct gfx_provider *provider;
    GfxBackend *v1;                      /* C1。hook は呼ぶたびに a->v1-> から読む (H4 が書き換える、D2) */
    const struct GfxBackendV2 *be; void *ctx;   /* C1 (be は kernel または登録中の部品の表、常に非 NULL: v2 の表・C16 の shim・C16 の lost の表のどれか、§11-7) */
    u32 kind;                            /* Provider ledger identifier. */
    GFX2_Caps caps;                      /* C10 */
    struct gfx2_fence_st fence;          /* C3 だけが書く (reserved は reserve、issued は commit) */
    struct gfx2_heap heap;               /* C5 だけが書く */
    u32 heads; struct gfx2_head head[2]; /* C12・C13 だけが書く */
    u32 query_owner[32];
    u32 prop_owner, prop_dirty[2];
    i32 prop_saved[2][9];
    u32 restore_on_leave;                /* C12 */
};   /* 同期層の ctx は持たない。gfx2_sync_get で毎回引く (P1-2) */
#define GFX2_REF_CPU 4u                   /* access の bit。中核が emit の前に CPU で読める所まで待つ */
struct gfx2_surf_layout {                 /* 公開の GFX2_SurfaceLayout + align */
    u32 bytes, face_bytes, levels, flags; GFX2_SurfaceLevel level[13]; u32 align; };
/* 窓の pool・gpu_off・heap_off・sys_*・kva・priv は gfx2_windows_to_ram で差し替わる。 */
struct gfx2_surf {
    u32 sid, gen, adapter, alloc_ag, owner, state; /* C4 だけが書く (state は C7 の lock/unlock も gfx2_surf_state_set 経由で) */
    u16 d; u8 shape, levels, samples, raw; /* 作成の時だけ */
    u16 w, h; u8 fmt, pool, usage, tiling; u32 pitch, bytes, gpu_off;  /* C4 (作成の時だけ) */
    u32 last_write, last_read;           /* C3 だけ (gfx2_fence_note) */
    u8 lead, dev_wrote;                  /* 行頭から画素までの長さ、装置の書込み後 */
    u16 scan_ref, flags;                 /* C4 (scan_ref_get/put)。flags: GFX2_SF_ALIAS 1 (C4)・GFX2_SF_KEEP 2 (C4・C15) */
    u8 head, role;                       /* C4 (別名だけ。同期層の ctx を引く head) */
    struct gfx2_rect dirty;              /* C4 (gfx2_dirty_add)、C13 の present が未転送の外接矩形を残す */
    struct addrspace *map_as; u32 map_va, map_npages; /* C7 だけ */
    struct addrspace *held_as;        /* Exit record, kept with the quarantined PFNs. */
    u8 *staging; u32 staging_pitch;      /* C7 (同期の面の lock の写し) */
    u32 staging_pfn, staging_n, staging_owner; /* C7 (staging の連続の頁と持ち主、§7-5) */
    u8 *kva;                             /* C4 (作成の時に be->kva)・C18 (SYSMEM の P2V)。GART の面は NULL (§7-2) */
    u32 heap_off;                        /* C5 (gfx2_heap_alloc の結果、C4 が格納) */
    u32 gart_first, gart_n, gart_moved; /* C6 だけ (gart_moved は隔離へ移せた頁数) */
    u32 sys_pfn, sys_n;                  /* C18 だけ (SYSMEM の連続の頁、§7-2) */
    u32 priv[4];                         /* backend の私物 (GF: 予約の id・世代・node の番号、G9) */
};
struct gfx2_vaspace { u32 as_gen; u32 bits[(MEM_GFX2_MAP_END - MEM_GFX2_MAP_BASE) / 4096 / 32]; }; /* C7、4 本。帯の定数は sys/include/memmap.h (A0、§11-4) */
extern struct gfx2_adapter gfx2_adapters[GFX2_MAX_ADAPTERS /* 4 */];  /* 実体は C1 */
/* C1 allocates the persistent quarantine owner during gfx2 initialization. */
extern u32 gfx2_quar_owner;
#define GFX2_QUAR_OWNER gfx2_quar_owner
/* C4 alias sentinel: never a ledger-allocated owner. */
#define GFX2_OWNER_SCREEN 0xffffffffUL
extern u32 gfx2_pal[256];                                             /* 実体は C13 (§9-2 のパレットの写し) */
extern struct gfx2_surf gfx2_surfs[GFX2_MAX_SURFACES /* 1024 */];     /* 実体は C4 */

extern const GfxBackendV2 gfx2_v1_shim, gfx2_lost_be;
struct gfx2_adapter *gfx2_adapter_get(u32 a);
int gfx2_adapter_register(const struct gfx_provider *device, u32 flags);
void gfx2_detach_stopped_heads(struct gfx2_adapter *);
int gfx2_adapter_activate(struct gfx2_adapter *);
struct gfx2_adapter *gfx2_active(void);
int gfx2_backend_check(const GfxBackendV2 *be, const struct module_record *mod);
int gfx2_adapter_unregister(GfxBackend *v1);
int gfx2_caller_get(struct gfx2_caller *);
int gfx2_caps_from_v1(struct gfx2_adapter *, GFX2_Caps *);
void gfx2_caps_refresh(struct gfx2_adapter *a);
struct gfx2_surf *gfx2_find_alias(u32 adapter, u32 head, u32 role);

/* The surface this head shows: an application scan, or the borrowed display. */
static inline struct gfx2_surf *gfx2_head_scan(struct gfx2_adapter *a, u32 head)
{
    u32 sid = a->head[head].scan_sid;
    return sid ? &gfx2_surfs[sid % GFX2_MAX_SURFACES] :
                 gfx2_find_alias(a->index, head, GFX2_ROLE_DISPLAY);
}

void gfx2_draw_publish(struct gfx2_surf *s, const struct gfx2_alias_desc *desc);
int gfx2_binding_get(struct gfx2_adapter *a, u32 head, struct gfx2_binding **out);
int gfx2_planar_bound(void);
int gfx_hardware_scroll(struct gfx2_binding *b, int top);
void gfx2_scroll_end(struct gfx2_binding *b);
void gfx2_binding_invalidate(struct gfx2_binding *b);
void gfx2_binding_release(struct gfx2_adapter *a, struct gfx2_binding *b);
int gfx2_palette_apply(u32 id, u32 first, u32 count, const u32 *rgb);
int gfx2_palette_update(struct gfx2_adapter *a, u32 first, u32 count, const u32 *rgb);
int gfx2_palette_update_v1(struct gfx2_adapter *a, int first, int count, const u8 *rgb);
int gfx2_restore_palette16(struct gfx2_adapter *a, const u8 *rgb);
int gfx2_mode_apply(struct gfx2_adapter *a, u32 head, u32 conn_mask,
                    const GFX2_ModeInfo *mode, struct gfx2_surf *s);
int gfx2_raw_ready(struct gfx2_adapter *a, u32 head);
int gfx2_bind_prepare(struct gfx2_adapter *a, u32 head, const GFX2_ModeInfo *m,
                      struct gfx2_binding *next);
void gfx2_bind_abort(struct gfx2_adapter *a, struct gfx2_binding *next);
void gfx2_bind_commit(struct gfx2_adapter *a, u32 head, struct gfx2_binding *next);
int gfx2_bind_draw(struct gfx2_adapter *a, u32 head, const GFX2_ModeInfo *m);
int gfx2_dirty_alloc(struct gfx2_binding *b, const GFX2_ModeInfo *m);
void gfx2_dirty_free(struct gfx2_binding *b);
void gfx2_dirty_mark(void *ctx, const struct gfx2_rect *r);
struct gfx2_pattern;
int gfx2_range(u32 data, u32 pitch, u32 row, u32 h, int user, int write);
int gfx2_plan_actual(struct gfx2_adapter *a, const GFX2_Op *o,
                     const struct gfx2_caller *caller, int user,
                     const struct gfx2_pattern *active_pat, struct gfx2_exec *e);
int gfx2_plan_draw_hw(struct gfx2_adapter *a, struct gfx2_exec *e);
int gfx2_plan_route(struct gfx2_adapter *a, struct gfx2_exec *e);
void gfx2_planar_head_mode(struct gfx2_adapter *a, int started);
int gfx2_mode_find(struct gfx2_adapter *a, u32 head, u32 id, GFX2_ModeInfo *out);
int gfx2_v1_enum_head(const GfxBackend *v1, u32 head, GFX2_HeadInfo *o);
int gfx2_v1_enum_conn(const GfxBackend *v1, u32 conn, GFX2_ConnectorInfo *o);
int gfx2_v1_enum_mode(const GfxBackend *v1, u32 head, u32 fmt, u32 i, GFX2_ModeInfo *o);
int gfx2_sync_publish(u32 kind, u32 head, GfxSyncCtx *ctx);
int gfx2_sync_get(const struct gfx2_adapter *, u32 head, GfxSyncCtx **ctx, u32 *mode);
struct gfx2_surf *gfx2_surf_get(u32 sid, u32 caller_owner, int *rc);
struct gfx2_ext_ref { struct gfx2_surf *s; u32 access; /* GFX2_CPU_R | GFX2_CPU_W | GFX2_REF_CPU */
    const u8 *kva; const u32 *pfn; };     /* GFX2_REF_CPU の時だけ、どちらか片方 */
int  gfx2_surf_new_ex(struct gfx2_adapter *, const GFX2_SurfaceSpec *, u32 owner, struct gfx2_surf **, struct gfx2_surf_layout *);
int  gfx2_surf_layout(struct gfx2_adapter *, const struct gfx2_surf *, struct gfx2_surf_layout *);
int  gfx2_fence_commit_refs(struct gfx2_adapter *, u32 f, const struct gfx2_ext_ref *, u32 n);
void gfx2_fence_commit_fail_refs(struct gfx2_adapter *, u32 f, const struct gfx2_ext_ref *, u32 n, int rc);
void gfx2_ext_owner_exit(u32 owner);      /* query の返却と装置の値の書き戻し */
int gfx2_surf_new(struct gfx2_adapter *, u16 w, u16 h, u8 fmt, u8 pool, u8 usage, u32 owner, struct gfx2_surf **out);
int gfx2_surf_alias(struct gfx2_adapter *, const struct gfx2_alias_desc *, struct gfx2_surf **out);
void gfx2_surf_alias_discard(struct gfx2_surf *);
int gfx2_surf_alias_update(struct gfx2_surf *, const struct gfx2_alias_desc * );
int gfx2_surf_destroy(struct gfx2_surf *);
int gfx2_surf_state_set(struct gfx2_surf *, u32 st);
void gfx2_scan_ref_swap(struct gfx2_adapter *, u32 head, struct gfx2_surf *);
void gfx2_dirty_add(struct gfx2_surf *, const struct gfx2_rect *);
bool gfx2_sweep_needed(void);
void gfx2_sweep_empty(void);
void gfx2_closing_sweep(struct gfx2_adapter *);
u32 gfx2_fence_reserve(struct gfx2_adapter *);
int gfx2_fence_commit(struct gfx2_adapter *, u32 f, struct gfx2_surf *dst, struct gfx2_surf *src);
void gfx2_fence_commit_fail(struct gfx2_adapter *, u32 f, struct gfx2_surf *dst, struct gfx2_surf *src, int rc);
void gfx2_fence_abandon(struct gfx2_adapter *, u32 f);
int gfx2_fence_done(struct gfx2_adapter *, u32 f);
void gfx2_fence_drain_stopped(struct gfx2_adapter *);
int gfx2_fence_wait_k(struct gfx2_adapter *, u32 f, u32 dl_us);
int gfx2_cpu_begin(struct gfx2_surf *, u32 access, u32 dl_us);
void gfx2_cpu_end(struct gfx2_surf *, u32 access, const struct gfx2_rect *);
int gfx2_surf_quiesce(struct gfx2_surf *, u32 dl_us);
void gfx2_adapter_lost(struct gfx2_adapter *, int held);
void gfx2_adapter_recovered(struct gfx2_adapter *);
int gfx2_heap_init(struct gfx2_heap *, u32 base, u32 size);
int gfx2_heap_alloc(struct gfx2_heap *, u32 bytes, u32 align, u32 *off);
int gfx2_heap_free(struct gfx2_heap *, u32 off);
int gfx2_gart_alloc(struct gfx2_adapter *, struct gfx2_surf *, u32 owner);
int gfx2_gart_free(struct gfx2_adapter *, struct gfx2_surf *);
int gfx2_gart_pfns(const struct gfx2_surf *, const u32 **pfn, u32 *n);
int gfx2_gart_quarantine(struct gfx2_surf *);
int gfx2_map(struct gfx2_surf *, struct addrspace *, u32 *va);
int gfx2_unmap(struct gfx2_surf *);
int gfx2_surf_page(const struct gfx2_surf *, u32 k, u32 *pa, u32 *attr);
int gfx2_cpu_visible(const struct gfx2_surf *);
void gfx2_windows_to_ram(struct gfx2_adapter *a);
int gfx2_check_exec(struct gfx2_adapter *a, const struct gfx2_exec *ex, u32 *how);   /* C8 */
int gfx2_map_audit(const struct addrspace *);
int gfx2_sysmem_alloc(struct gfx2_surf *, u32 owner);
int gfx2_sysmem_free(struct gfx2_surf *);
void gfx2_flip_poll(struct gfx2_adapter *);
void gfx2_head_detach(struct gfx2_adapter *, u32 head);
void gfx2_map_detach(struct gfx2_surf *);
void gfx2_staging_drop(struct gfx2_surf *);
int gfx2_lock_revoke(struct gfx2_surf *s);   /* C7. C14 only; 0/IO/INVAL. */
void gfx2_vaspace_drop(struct addrspace *);
int gfx2_head_restore_v1(struct gfx2_adapter *, u32 head);
void gfx2_pal_set(u32 first, u32 count, const u32 *xrgb);
void gfx2_pal_set_v1(int first, int count, const u8 *rgb);
void gfx2_pal_reset16(void);
int gfx2_surf_quarantine(struct gfx2_surf *);
void gfx2_quarantine_drain(struct gfx2_adapter *);
int v1_bridge_begin(u32 role, u32 access);
void v1_bridge_end(u32 role, u32 access, u32 fence);
int v1_bridge_rebind(void);
int v1_bridge_retire(struct gfx2_adapter *a);
void gfx2_scan_ref_get(struct gfx2_surf *);
void gfx2_scan_ref_put(struct gfx2_surf *);

u32 gfx2_fmt_bytes(u32 fmt);
void gfx2_prop_owner_exit(u32 owner);

/* Physical stop closes the backend before address-space reclamation. */
static inline void gfx2_prop_before_stop(struct gfx2_adapter *a)
{
    if (a && a->prop_owner) gfx2_prop_owner_exit(a->prop_owner);
}

#endif
