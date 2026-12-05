#include "mode_endpoint.h"
#include "lease.h"

static struct addrspace space = {.owner=2};
struct ledger_surface ledger_surfaces[LEDGER_MAX_SURFACES];
static u32 pd[1024] __attribute__((aligned(4096)));
static u32 pt[1024] __attribute__((aligned(4096)));
static u32 pte[MEM_LEASE_MAX], maps, revokes, sources, ready=1;
static u32 role_sid[] = {4,5,6};
u32 paging_kernel_pd_phys(void) { return (u32)(uptr)pd; }
int paging_lease_root_context(const struct addrspace *as) { return as == &space; }
int ledger_surface_validate(const struct ledger_surface *s) { return s->npages == 1; }
int paging_lease_map(struct addrspace *as, const struct lease_mapping *m, u32 n)
{
    for (u32 i=0; i<n; i++) {
        pte[m[i].slot] = m[i].phys | m[i].flags;
        as->leases[m[i].slot] = (struct as_lease){m[i].token,m[i].sid,m[i].generation,
                                                 m[i].base,m[i].npages,m[i].flags};
        ledger_surfaces[m[i].sid].lease_count++;
    }
    maps += n;
    return 0;
}

static int acquire(u32 role, u32 count, u32 gen)
{
    if (gen != ledger_surfaces[0].gen) return OS32_ERR_STALE;
    if (!ready) return OS32_ERR_BUSY;
    sources++;
    struct surface_ref refs[4];
    struct lease_view views[4];
    for (u32 i=0; i<count; i++) refs[i]=(struct surface_ref){i,gen};
    struct lease_authority auth={space.owner,LEDGER_SF_PC98,role};
    return lease_acquire(&space,&auth,refs,count,LEDGER_PERM_RW,views);
}
static void revoke(void)
{
    revokes++;
    for (u32 i=0; i<MEM_LEASE_MAX; i++) {
        if (space.leases[i].token) ledger_surfaces[space.leases[i].sid].lease_count--;
        space.leases[i].token=0;
        pte[i]=0;
    }
}
static int change(u32 mode, int fault)
{
    for (int reservation=1; reservation<=3; reservation++)
        if (reservation == fault) return OS32_ERR_NOSPC;
    revoke();
    ready=0;
    if (fault == 4) {
        ready=1;
        return OS32_ERR_IO;
    }
    int rc=gfx2_mode_set(0,0,1,mode,scans[mode-1].sid);
    if (rc) return rc;
    for (u32 i=0; i<3; i++) role_sid[i]+=3;
    for (u32 i=0; i<4; i++) ledger_surfaces[i].gen++;
    ready=1;
    return 0;
}
static int trial(void)
{
    pd[0]=(u32)(uptr)pt | PTE_PRESENT;
    for (u32 i=0;i<4;i++) {
        ledger_surfaces[i]=(struct ledger_surface){.first=i+1,.npages=1,.gen=7,
            .backend=LEDGER_SF_PC98,.role=LEDGER_ROLE_CLIENT,.perm_max=LEDGER_PERM_RW,.planes=1};
        pt[i+1]=(i+1)*PAGE_SIZE | PTE_PRESENT;
    }
    if (acquire(LEDGER_ROLE_CLIENT,1,7)) return 1;
    u32 token=space.leases[0].token, entry=pte[0];
    if (!token || !entry) return 1;
    for (int fault=1; fault<=3; fault++) {
        if (change(2,fault)!=OS32_ERR_NOSPC || revokes || issues || !ready ||
            space.leases[0].token!=token || pte[0]!=entry || ledger_surfaces[0].gen!=7 ||
            role_sid[0]!=4 || role_sid[1]!=5 || role_sid[2]!=6) return 2;
    }
    if (change(2,4)!=OS32_ERR_IO || !ready || issues || pte[0] || revokes!=1 ||
        role_sid[0]!=4 || role_sid[1]!=5 || role_sid[2]!=6 ||
        acquire(LEDGER_ROLE_CLIENT,1,7) || space.leases[0].token==token) return 3;
    ready=0;
    u32 before=sources;
    for (u32 i=0;i<2;i++) {
        u32 role=i ? LEDGER_ROLE_CLIENT : LEDGER_ROLE_DISPLAY;
        if (acquire(role,1,7)!=OS32_ERR_BUSY || acquire(role,4,7)!=OS32_ERR_BUSY ||
            acquire(role,1,6)!=OS32_ERR_STALE || maps!=2 || sources!=before) return 4;
    }
    ready=1;
    if (change(2,0) || adapter.head[0].scan_sid!=12 ||
        change(1,0) || adapter.head[0].scan_sid!=11 || issues!=2 || publications!=2 ||
        ledger_surfaces[0].gen!=9) return 5;
    return 0;
}
void _start(void)
{
    int rc=trial();
    __asm__ volatile("int $0x80" :: "a"(1),"b"(rc));
    __builtin_unreachable();
}
