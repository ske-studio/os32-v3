#ifndef GFX2_SURFACE_ENDPOINT_H
#define GFX2_SURFACE_ENDPOINT_H

#define GFX2_LEASE_USER
#include "lease_endpoint.h"
#include "gfx_policy.h"
#include "kprintf.h"

static u32 sources;

u32 gfx_sf_backend(void) { return LEDGER_SF_PC98; }
static GfxBackend policy_backend = {.policy = GFX_POLICY_SHADOW};
GfxBackend *g_backend = &policy_backend;
void gfx_reinit_surface_roles(int finish, int display_only) {}
void __cdecl kprintf(u8 attr, const char *fmt, ...) {}
int system_surface_source(u32 role, struct surface_query_source *source) { return OS32_ERR_INVAL; }

int gfx_surface_source(u32 role, struct surface_query_source *source)
{
    ++sources;
    *source = (struct surface_query_source){.role = role, .backend = LEDGER_SF_PC98,
        .ready = 1, .count = role == LEDGER_ROLE_DISPLAY ? 4 : 1};
    for (u32 i = 0; i < source->count; ++i) {
        u32 sid = role == LEDGER_ROLE_DISPLAY ? i + 1 : 0;
        source->refs[i] = (struct surface_ref){sid, ledger_surfaces[sid].gen};
    }
    return 0;
}

static void init_planar_records(void)
{
    init_record(0, LEDGER_SF_PC98, LEDGER_ROLE_CLIENT, 7);
    for (u32 i = 1; i <= 4; ++i)
        init_record(i, LEDGER_SF_PC98, LEDGER_ROLE_DISPLAY, 7);
}

#endif
