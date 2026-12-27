/* Build-selected display provider (第 5 段 B4): which backends a platform has,
 * how the boot preference (GFX=) picks one, and which backend is the last resort.
 * The dirty queue, back buffers, generations and surface leases stay in gfx/.
 * PC-98: sys/platform/pc98/gfx_selector.c。PowerMac: sys/platform/powermac/display_provider.c。 */
#ifndef OS32_DISPLAY_PROVIDER_H
#define OS32_DISPLAY_PROVIDER_H

#include <stdbool.h>
#include "types.h"
#include "gfx_hal.h"
/* -Iplatform/$(PLATFORM) で選ぶ。DISPLAY_FALLBACK_BACKEND = probe なしで必ず
 * 使える backend の番地 (リンク時定数。g_backend の静的な初期値にも使う)。 */
#include <platform_display_fallback.h>
#ifndef DISPLAY_BUILTIN_PREF
#define DISPLAY_BUILTIN_PREF (-1)
#endif

GfxBackend *display_provider_fallback(void);
void display_provider_set_fallback(GfxBackend *be);

#define GFX_PREF_AUTO 0

struct gfx_provider {
    const char *ver_name;
    u8 bundle_role;
    bool client_before_init, auto_probe, init_by_query;
    u32 (*key)(void);
    void (*cancel)(void);
    int (*load)(void);
    GfxBackend *v1;
    u32 kind;
    const struct GfxBackendV2 *software_ops;
    struct GfxSyncCtx **sync;
    bool display_per_plane;
    int (*start_selected_mode)(int legacy200, u8 *const planes[], u32 plane_bytes);
    const char *driver;
    u32 connector_type, shim_scanout_formats;
    u8 scan_pool;
    bool shutdown_on_switch, stop_before_detach, fixed_scan, leave_on_switch;
    u8 ext2d_hw, ext2d_now; /* Bits indexed by GFX2_EXT_* code. */
    u8 overlay_hw; /* bit 0: YUY2 nearest, bit 1: stop */
    int (*apply_palette)(void *provider, u32 first, u32 count, const u32 *effective_rgb);
    u32 native_hw;        /* GFX2_CAP2D bits */
    u32 tiled_surface_hw; /* code 8 */
    u32 reserved_3d_hw;   /* bit 0 = DRAW, bit 10 = QUERY */
};

extern const struct gfx_provider *const display_table;
extern const u32 display_table_count;
void gfx_set_backend_pref(int pref);
int display_provider_pref_named(const char *name);
int display_surfaces_ready(u32 kind);
void display_provider_load_modules(void);

const struct gfx_provider *display_provider_for(const GfxBackend *backend);
const struct gfx_provider *display_provider_by_kind(u32 kind);
int display_provider_register_selected(const struct gfx_provider *device);
int display_provider_font_ready(void);
void display_provider_post_init(void) __attribute__((weak));

int display_provider_preference(void);
typedef int (*display_try_fn)(GfxBackend *, int);
int display_provider_select(int pref, int legacy200, GfxBackend *only, display_try_fn try_one);
int display_provider_probe(GfxBackend *be);
void display_provider_cancel(GfxBackend *be);
int display_provider_initialized(GfxBackend *be);

/* backend の台帳上の種別 (LEDGER_SF_*)。知らない backend は 0。 */
u32 display_provider_ledger(const GfxBackend *backend);

/* 起動時の ⑥ (識別 → 予約 → 写像 → BB → SURFACE の登録、TASK_T1_LEDGER §3-8)。
 * probe は呼ばない。bind_client は CLIENT 面を共通の bb へ結ぶ共通側の関数で、
 * CLIENT の登録の後・DISPLAY の登録の前に 1 回呼ばれる。 */
void display_provider_boot_reserve(int pref, void (*bind_client)(void));

/* 選択中の backend の DISPLAY が SURFACE の記録いくつで表されるか (1 以上) と、
 * 複数のとき plane 番目の記録の先頭 PFN。 */
int display_provider_bundle_ok(u32 role, u32 backend);
u32 display_provider_display_records(u32 ledger_backend);
u32 display_provider_display_first(u32 plane);

/* Platform lifecycle policy. Common core retains mode selection and binding.
 * client_before_init: the backend consumes ledger CLIENT during init. */
int display_provider_client_before_init(const GfxBackend *backend);
int display_provider_init_failed(GfxBackend *backend);
int display_provider_idle_safe(int pref);
void display_provider_raster_reset(void);
int display_provider_restore_fallback(GfxBackend *backend);
u32 display_provider_ver_kind(const GfxBackend *backend);

#endif
