#include "sys/platform/pc98/gfx_config.h"
#include "sys/hal/gfx/gfx_core.c"
struct kdebug kdebug;
u8 kdebug_post_probe_armed;
#include "sys/kern/exec/exec_gfx_poll.h"
#include "sys/platform/pc98/ver_backend.c"
void gfx2_planar_head_mode(struct gfx2_adapter *a, int started) {}


const GfxBackendV2 gfx2_v1_shim = {0};
int planar_apply_palette(void *provider, u32 first, u32 count, const u32 *rgb) { return 0; }
GfxBackend gfx_backend_pc98, gfx_backend_pegc, gfx_backend_cirrus;
GfxBackend gfx_backend_trident, gfx_backend_geforce;
static int registry_case, active_rc;
static u32 seen[5], seen_count;
struct ledger_surface ledger_surfaces[LEDGER_MAX_SURFACES];
static struct ledger_surface client, packed;
unsigned input_test_irq;
static unsigned polls, exits, claims, locks, errors, messages;

struct ledger_surface *ledger_surface_find(u32 backend, u32 role)
{
    if (packed.backend && backend == packed.backend && role == LEDGER_ROLE_CLIENT) return &packed;
    if (client.backend == backend && role == LEDGER_ROLE_CLIENT) return &client;
    for (u32 i = 0; i < LEDGER_MAX_SURFACES; i++)
        if (ledger_surfaces[i].npages && ledger_surfaces[i].backend == backend &&
            ledger_surfaces[i].role == role) return &ledger_surfaces[i];
    return NULL;
}

void geforce_foreground_poll(void) { polls++; }
bool geforce_fg_due(u32 now) { return now == 7; }
void gf_display_owner_exit(int id) { if (id == 3) exits++; }
int kcg_module_ready(void) { return 0; }
void shell_print(const char *s, u8 attr)
{
    if (attr == ATTR_RED && !__builtin_strcmp(s, "Error: KCG unavailable -> CUI\n")) messages++;
}
void kapi_sys_exit(int status) { if (status == 1) errors++; }
int input_display_restore_lock(unsigned int *flags) { (void)flags; locks++; return -1; }
int res_owner_get(void) { claims++; return 0; }
static int gui;
int con_sink_is_enabled(void) { return gui; }
void gfx_policy_reeval(void) { }

static unsigned starts, enters, binds, registrations, diagnostics, bad;
static int missing, fallback, fail_start;
static const GfxMode planar_modes[] = {
    {.width=640, .height=400, .pitch=80, .format=GFX_FMT_PLANAR4},
    {.width=640, .height=200, .pitch=80, .format=GFX_FMT_PLANAR4}
};
static const GfxMode packed_mode = {.width=640, .height=400, .pitch=640, .format=GFX_FMT_PACKED8};
static int probes;

unsigned long gfx_surface_unready;
u32 paging_current_cr3(void) { return 0; }
u32 paging_kernel_pd_phys(void) { return 0; }
void paging_load_cr3(u32 pd) { (void)pd; }
int lease_cancel_surface(u32 sid) { (void)sid; return 0; }
int lease_revoke_surface(u32 sid) { (void)sid; return 0; }
int ledger_surface_regen(u32 sid, const struct ledger_surface *sf) { return 1; }
int v1_bridge_rebind(void) { binds++; return 0; }
void palette_shadow_reset(void) {}
void gfx2_pal_reset16(void) {}
void pc98_splash_raster_reset(void) {}
int gfx_return_emergency(u32 owner, int reason) { return 0; }
void kprintf(u8 attr, const char *fmt, ...) {}
int serial_gate_active(void) { return 0; }
void serial_puts_polled(const char *s)
{
    if (s[0] == '[') {
        diagnostics++;
        if (!binds || (gfx_is_started() != (enters != 0))) bad++;
    }
}

int pc98_start_selected_mode(int legacy200, u8 *const planes[], u32 bytes)
{
    starts++;
    if (!registrations || gfx_is_started() || gfx_current_height != (legacy200 ? 200 : 400) ||
        bytes != (legacy200 ? GFX_PLANE_SZ_200 : GFX_PLANE_SZ) ||
        prev_dirty.count != (legacy200 ? 7 : 0)) bad++;
    for (unsigned i = 0; i < 4; i++)
        if (planes[i] != (u8 *)P2V(client.first * PAGE_SIZE) + i * 32768) bad++;
    return fail_start ? -1 : 0;
}
int gfx2_adapter_register(const struct gfx_provider *device, u32 flags)
{
    if (registry_case) {
        if (seen_count >= 5 || device != display_provider_by_kind(device->kind) ||
            device != display_provider_for(device->v1) || !device->sync) bad++;
        else seen[seen_count++] = device->kind;
        return flags & GFX2_AF_ACTIVE ? active_rc : OS32_ERR_FULL;
    }
    if (flags & GFX2_AF_ACTIVE) {
        registrations++;
        if (fallback && (device->v1 != &gfx_backend_pc98 || bb[0] != (u8 *)P2V(client.first * PAGE_SIZE))) bad++;
        /* The post-registration bind must observe the new backing. */
        if (fallback) client.first++;
        if (missing) client.closing = 1;
    }
    return 0;
}
static void enter(void) { if (!gfx_is_started() || !binds || diagnostics) bad++; enters++; }
static void packed_init(void) {}
static int probe(void) { return !fallback || !probes++; }

static int select_ready(GfxBackend *be, int legacy)
{
    if (!display_provider_key(be) || !display_provider_probe(be)) return OS32_ERR_IO;
    return be == &gfx_backend_pegc ? 0 : OS32_ERR_IO;
}

static int registry_cases(void)
{
    const struct gfx_provider *selected = display_provider_for(&gfx_backend_trident);
    GfxBackend visible = {.modes = &packed_mode, .probe = probe};
    gfx_backend_pc98 = gfx_backend_pegc = gfx_backend_cirrus = visible;
    for (u32 i = 0; i < 4; ++i)
        ledger_surfaces[i] = (struct ledger_surface){.npages=1,
            .backend=i < 2 ? LEDGER_SF_CIRRUS : LEDGER_SF_PEGC,
            .role=i & 1 ? LEDGER_ROLE_DISPLAY : LEDGER_ROLE_CLIENT};
    /* AUTO skips a candidate without DISPLAY before touching the device. */
    ledger_surfaces[1].npages = 0;
    fallback = 1;
    probes = 0;
    if (display_provider_select(GFX_PREF_AUTO, 0, NULL, select_ready) ||
        probes != 1) return 9;
    ledger_surfaces[1].npages = 1;
    registry_case = 1;
    const u32 order[] = {LEDGER_SF_TRIDENT, LEDGER_SF_CIRRUS, LEDGER_SF_PEGC, LEDGER_SF_PC98};
    if (!selected || display_provider_by_kind(0) || display_provider_by_kind(99)) return 9;
    for (u32 kind = 1; kind < 99; kind++) {
        const struct gfx_provider *device = display_provider_by_kind(kind);
        if (device && device->scan_pool != (device->fixed_scan ? 0 : GFX2_POOL_VRAM)) return 9;
    }
    if (!display_provider_by_kind(LEDGER_SF_GEFORCE)) return 9;
    active_rc = OS32_ERR_NOSYS;
    if (display_provider_register_selected(selected) || seen_count != 1) return 9;
    seen_count = 0;
    active_rc = OS32_ERR_INVAL;
    if (display_provider_register_selected(selected) != active_rc || seen_count != 1) return 9;
    seen_count = 0;
    active_rc = 0;
    if (display_provider_register_selected(selected) || seen_count != 4) return 9;
    for (u32 i = 0; i < 4; i++)
        if (seen[i] != order[i]) return 9;
    if (display_provider_register_selected(selected) || seen_count != 5 || seen[4] != order[0])
        return 9;
    if (probes != 1) return 9;
    fallback = 0;
    registry_case = 0;
    return bad ? 9 : 0;
}

static int start_cases(void)
{
    gui=1;
    gfx_backend_pc98 = (GfxBackend){.name="pc98", .modes=planar_modes, .mode_count=2, .enter=enter};
    gfx_backend_pegc = (GfxBackend){.name="packed", .modes=&packed_mode, .mode_count=1, .enter=enter,
        .init=packed_init, .probe=probe};
    client = (struct ledger_surface){.backend=LEDGER_SF_PC98, .first=42, .npages=32,
        .planes=4, .format=GFX_FMT_PLANAR4, .plane_offset={0,32768,65536,98304}};
    packed = (struct ledger_surface){.backend=LEDGER_SF_PEGC, .first=200, .npages=64,
        .planes=1, .format=GFX_FMT_PACKED8};
    for (unsigned i=0; i<LEDGER_MAX_SURFACES; i++) ledger_surfaces[i]=(struct ledger_surface){0};
    ledger_surfaces[0]=packed;
    ledger_surfaces[0].role=LEDGER_ROLE_DISPLAY;
    gfx_set_backend_pref(LEDGER_SF_PC98);
    gfx_prepare_backend();
    if (starts || registrations || enters || devres_current() != LEDGER_MAX_OWNERS) return 7;
    gfx_shutdown();
    if (devres_current() || devres_acquire(LEDGER_OWNER_GFX) ||
        display_provider_select(LEDGER_SF_PC98, 0, NULL, try_backend) != OS32_ERR_BUSY ||
        devres_current() != LEDGER_OWNER_GFX) return 7;
    devres_release(LEDGER_OWNER_GFX);
    for (unsigned i=0; i<6; i++) {
        int packed_ok = i==5;
        missing = i==2;
        fallback = i==3;
        fail_start = i==4;
        enters=starts=registrations=binds=diagnostics=0;
        client.closing=0;
        probes=0;
        prev_dirty.count=7;
        gfx_set_backend_pref(fallback || packed_ok ? LEDGER_SF_PEGC : LEDGER_SF_PC98);
        gfx_init_mode(i==1, NULL, false);
        if (fallback) {
            if (gfx_is_started() || devres_current() || registrations) return 8;
            continue;
        }
        gfx_shutdown();
        if (bad || starts != (!packed_ok && !missing) || registrations != 1 ||
            enters != (!missing && !fail_start) || diagnostics != 1) return 8;
    }
    return 0;
}

/* Dependencies of the CUI shutdown path and the PC-98 device lines. */
int ring3_call_from_user(void) { return 0; }
int caller_access_get_user(struct caller_access *out) { (void)out; return 0; }
struct gfx2_adapter *gfx2_active(void) { return NULL; }
void gfx2_detach_stopped_heads(struct gfx2_adapter *a) { (void)a; }
u32 input_irq(void) { return 1; }

static int query_480(GFX_ScreenInfo *info)
{
    *info = (GFX_ScreenInfo){.width=640, .height=480, .bpp=8};
    return 0;
}

static int query_planar(GFX_ScreenInfo *info)
{
    *info = (GFX_ScreenInfo){.width=640, .height=400, .bpp=4};
    return 0;
}

static int cirrus_present, fail_cirrus_init;
static int pegc_stops;
static void pegc_shutdown(void)
{
    if (devres_current() != LEDGER_OWNER_GFX) bad++;
    pegc_stops++;
}
int np2_detect(void) { return 1; }
int cirrus_probe_allowed(void);
static int cirrus_probe(void) { cirrus_probe_allowed(); return cirrus_present; }
static void cirrus_init(void) { if (fail_cirrus_init) cirrus_present = 0; }

static int has_gfx_line(const char *expected)
{
    VerSnapshot snapshot = {0};
    OS32_VerInfo report = {0};
    gfx_ver_state(&snapshot.gfx, &snapshot.gfx_kind, &snapshot.gfx_active);
    ver_8259_devices(&snapshot, &report);
    for (u32 i = 0; i < report.count; i++)
        if (!kstrcmp(report.lines[i].text, expected)) return 1;
    return 0;
}

static int ver_target_cases(void)
{
    static const GfxMode mode = {.width=640, .height=480, .pitch=640, .format=GFX_FMT_PACKED8};
    gfx_set_backend_pref(GFX_PREF_AUTO);
    gfx_backend_cirrus = (GfxBackend){0};
    gfx_backend_pc98.query = query_planar;
    gfx_backend_pegc = (GfxBackend){.name="packed", .modes=&mode, .mode_count=1, .query=query_480,
                                    .init=packed_init, .probe=probe};
    gui = 1;
    fallback = 0;
    client = (struct ledger_surface){.backend=LEDGER_SF_PC98, .first=42, .npages=32,
        .planes=4, .format=GFX_FMT_PLANAR4, .plane_offset={0,32768,65536,98304}};
    packed = (struct ledger_surface){.backend=LEDGER_SF_PEGC, .first=200, .npages=75,
                                     .planes=1, .format=GFX_FMT_PACKED8};
    kmemset(ledger_surfaces, 0, sizeof(ledger_surfaces));
    ledger_surfaces[0] = packed;
    ledger_surfaces[0].role = LEDGER_ROLE_DISPLAY;
    gfx_prepare_backend();
    gfx_backend_cirrus = gfx_backend_pegc;
    gfx_backend_cirrus.name = "cirrus-gd54xx";
    gfx_backend_cirrus.init = cirrus_init;
    gfx_backend_cirrus.probe = cirrus_probe;
    if (!has_gfx_line("GFX: packed 640x480x8 bpp; GUI target")) return 10;
    ledger_surfaces[1] = ledger_surfaces[0];
    ledger_surfaces[1].backend = LEDGER_SF_CIRRUS;
    ledger_surfaces[2] = packed;
    ledger_surfaces[2].backend = LEDGER_SF_CIRRUS;
    ledger_surfaces[2].role = LEDGER_ROLE_CLIENT;
    ledger_surfaces[2].first += packed.npages;
    if (!has_gfx_line("GFX: unknown; GUI target")) return 11;
    gfx_prepare_backend();
    if (!has_gfx_line("GFX: packed 640x480x8 bpp; GUI target")) return 14;
    gfx_init_mode(0, NULL, false);
    if (!has_gfx_line("GFX: packed 640x480x8 bpp; active")) return 14;
    gfx_backend_pegc.shutdown = pegc_shutdown;
    gfx_shutdown();
    if (pegc_stops != 1 || devres_current() || bad) return 14;
    if (!has_gfx_line("GFX: packed 640x480x8 bpp; GUI target")) return 14;

    gfx_set_backend_pref(LEDGER_SF_CIRRUS);
    gfx_init_mode(0, NULL, false);
    if (!has_gfx_line("GFX: pc98 640x400x4 bpp; active")) return 15;
    gfx_shutdown();
    if (!has_gfx_line("GFX: pc98 640x400x4 bpp; GUI target")) return 15;

    gfx_set_backend_pref(GFX_PREF_AUTO);
    cirrus_present = 1;
    fail_cirrus_init = 1;
    gfx_init_mode(0, NULL, false);
    if (gfx_is_started() || devres_current() ||
        display_provider_preference() != LEDGER_SF_PC98) return 16;
    gfx_shutdown();
    if (!has_gfx_line("GFX: pc98 640x400x4 bpp; GUI target")) return 16;

    gfx_set_backend_pref(GFX_PREF_AUTO);
    cirrus_present = 1;
    fail_cirrus_init = 0;
    gfx_init_mode(0, NULL, false);
    if (!has_gfx_line("GFX: cirrus-gd54xx 640x480x8 bpp; active")) return 12;
    gfx_shutdown();
    if (!has_gfx_line("GFX: cirrus-gd54xx 640x480x8 bpp; GUI target")) return 13;
    return 0;
}

static int verify(void)
{
    GfxMode m = {.width = 640, .height = 200, .pitch = 80, .format = GFX_FMT_PLANAR4};
    client = (struct ledger_surface){.backend = LEDGER_SF_PC98, .planes = 4,
        .format = m.format, .npages = 32, .plane_offset = {0,32768,65536,98304}};
    for (unsigned i = 0; i <= 4; i++) {
        if (!gfx_mode_fits(&gfx_backend_pc98, &m)) return 1;
        if (i == 4) break;
        ledger_surfaces[i] = (struct ledger_surface){.backend = client.backend,
            .role = LEDGER_ROLE_DISPLAY, .npages = 4};
    }
    ledger_surfaces[1].npages = 3;
    if (gfx_mode_fits(&gfx_backend_pc98, &m)) return 2;
    ledger_surfaces[1].npages = 4;
    ledger_surfaces[1].closing = 1;
    if (gfx_mode_fits(&gfx_backend_pc98, &m)) return 2;
    ledger_surfaces[1].closing = 0;
    ledger_surfaces[1].npages = U32_MAX / PAGE_SIZE + 1;
    if (gfx_mode_fits(&gfx_backend_pc98, &m)) return 2;
    ledger_surfaces[1].npages = 4;
    client.plane_offset[2] = client.plane_offset[1] + 15999;
    if (gfx_mode_fits(&gfx_backend_pc98, &m)) return 2;
    client.plane_offset[2] = 65536;
    client.backend = LEDGER_SF_PEGC;
    client.planes = 1;
    client.format = m.format = GFX_FMT_PACKED8;
    m.pitch = 640;
    if (gfx_mode_fits(&gfx_backend_pegc, &m)) return 3;
    ledger_surfaces[0].backend = client.backend;
    ledger_surfaces[0].npages = 32;
    if (!gfx_mode_fits(&gfx_backend_pegc, &m)) return 3;
    ledger_surfaces[0].npages = 31;
    if (gfx_mode_fits(&gfx_backend_pegc, &m)) return 3;
    ledger_surfaces[0].npages = 32;
    ledger_surfaces[1] = ledger_surfaces[0];
    if (gfx_mode_fits(&gfx_backend_pegc, &m)) return 3;
    exec_gfx_poll();
    exec_gfx_poll_if_due(6);
    if (polls != 1 || !exec_gfx_poll_due(7)) return 4;
    appslot_gfx_owner_exit(3);
    if (exits != 1) return 5;
    if (gfx_kapi_claim(0) >= 0 || claims || locks || errors != 1 || messages != 1) return 6;
    return 0;
}

void _start(void)
{
    int rc = verify();
    if (!rc) rc = registry_cases();
    if (!rc) rc = start_cases();
    if (!rc) rc = ver_target_cases();
    __asm__ volatile("int $0x80" :: "a"(1), "b"(rc));
    __builtin_unreachable();
}
