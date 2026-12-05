#ifndef GFX2_LEASE_ENDPOINT_H
#define GFX2_LEASE_ENDPOINT_H

#include "lease.h"
#include "exec_surface.h"
#include "surface_query.h"
#include "appslot.h"
#include "os32_kapi_shared.h"

static struct addrspace space = {.owner = 2};
struct ledger_surface ledger_surfaces[LEDGER_MAX_SURFACES];
static u32 pd[PTE_COUNT] __attribute__((aligned(PAGE_SIZE)));
static u32 pt[PTE_COUNT] __attribute__((aligned(PAGE_SIZE)));
static u32 ptes[MEM_LEASE_MAX], maps, unmaps;

u32 paging_kernel_pd_phys(void) { return (u32)(uptr)pd; }
int paging_lease_root_context(const struct addrspace *as) { return as == &space; }
int ledger_surface_validate(const struct ledger_surface *s) { return s->npages == 1; }
int ledger_surface_release(u32 sid) { return OS32_ERR_INVAL; }

/* The mapper owns PTE installation. The product owns release, the token
 * allocator, validation, and the last-DISPLAY restore decision. */
int paging_lease_map(struct addrspace *as, const struct lease_mapping *m, u32 n)
{
    for (u32 i = 0; i < n; ++i) {
        ptes[m[i].slot] = m[i].phys | m[i].flags;
        as->leases[m[i].slot] = (struct as_lease){m[i].token, m[i].sid, m[i].generation,
                                                m[i].base, m[i].npages, m[i].flags};
        ledger_surfaces[m[i].sid].lease_count++;
    }
    maps += n;
    return 0;
}

int paging_lease_unmap(struct addrspace *as, u32 base, u32 npages)
{
    for (u32 i = 0; i < MEM_LEASE_MAX; ++i) {
        if (as->leases[i].base != base || !as->leases[i].token) continue;
        if (npages != 1 || !ptes[i]) return OS32_ERR_INVAL;
        ptes[i] = 0;
        ++unmaps;
        return 0;
    }
    return OS32_ERR_INVAL;
}

static void init_record(u32 sid, u32 backend, u32 role, u32 generation)
{
    pd[0] = (u32)(uptr)pt | PTE_PRESENT;
    space.pd_phys = (u32)(uptr)pd;
    pt[sid + 1] = (sid + 1) * PAGE_SIZE | PTE_PRESENT;
    ledger_surfaces[sid] = (struct ledger_surface){
        .first = sid + 1, .npages = 1, .gen = generation, .backend = backend,
        .role = role, .perm_max = LEDGER_PERM_RW, .planes = 1,
        .width = 4, .height = 2, .pitch = 4,
    };
}

#ifndef GFX2_REAL_BRIDGE
int v1_bridge_begin(u32 role, u32 access) { return 0; }
void v1_bridge_end(u32 role, u32 access, u32 fence) {}
#endif

#ifdef GFX2_LEASE_USER
static AppSlot user = {.state = APP_STATE_RUNNING, .hdr_flags = OS32X_FLAG_GFX};
volatile u32 kctx_irq_depth, kctx_exc_depth;

void *kmemcpy(void *dst, const void *src, u32 n)
{
    for (u32 i = 0; i < n; ++i) ((u8 *)dst)[i] = ((const u8 *)src)[i];
    return dst;
}

AppSlot *appslot_get(int id) { return id == 1 ? &user : 0; }
int appslot_gfx_owner(void) { return 1; }
int con_sink_is_enabled(void) { return 0; }

int caller_access_get(struct caller_access *caller)
{
    *caller = (struct caller_access){.as = &space, .app_id = 1, .owner = space.owner,
                                     .origin = CALLER_USER};
    return 1;
}

int check_caller_write_range(const struct caller_access *caller, void *dst, u32 len)
{
    return dst && len;
}

int copy_caller_bytes(const struct caller_access *caller, const void *src, void *dst, u32 len)
{
    if (!src || !dst) return 0;
    kmemcpy(dst, src, len);
    return 1;
}

int copy_to_caller(const struct caller_access *caller, void *dst, const void *src, u32 len)
{
    return copy_caller_bytes(caller, src, dst, len);
}
#endif

#endif
