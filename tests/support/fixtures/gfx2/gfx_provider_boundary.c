#include "sys/hal/gfx/gfx_core.c"
#include "sys/kern/exec/exec_gfx_poll.h"

GfxBackend gfx_backend_pc98, gfx_backend_pegc;
struct ledger_surface ledger_surfaces[LEDGER_MAX_SURFACES];
static struct ledger_surface client;
unsigned input_test_irq;
static unsigned polls, exits, claims, locks, errors, messages;

struct ledger_surface *ledger_surface_find(u32 backend, u32 role)
{
    return client.backend == backend && role == LEDGER_ROLE_CLIENT ? &client : NULL;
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
int con_sink_is_enabled(void) { return 0; }
void gfx_policy_reeval(void) { }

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
    if (gfx_kapi_claim() >= 0 || claims || locks || errors != 1 || messages != 1) return 6;
    return 0;
}

void _start(void)
{
    int rc = verify();
    __asm__ volatile("int $0x80" :: "a"(1), "b"(rc));
    __builtin_unreachable();
}
