/* B1 managed USER page walk. Caller holds IRQs and has resolved a live AS.
 * T2c keeps table/data backing in the supervisor identity map; no CR3 switch. */
#include "paging.h"
#include "pgalloc.h"
#include "exec_shlib.h"
#include "exec.h"

int as_access_page(const struct addrspace *as, u32 va, int write, u32 *pa)
{
    u32 d, pte, table, expected, pdi = PDE_INDEX(va), result, frame, i;
    const u32 mask = PTE_FRAME_MASK;
    const u32 need = PTE_PRESENT | PTE_USER | (write ? PTE_RW : 0);
    if (!as->pd_phys || (as->pd_phys & ~mask) ||
        !pgalloc_page_owned(as->pd_phys / PAGE_SIZE, as->owner) ||
        !paging_is_present((uptr)P2V(as->pd_phys))) return 0;
    d = ((const volatile u32 *)P2V_IO(as->pd_phys))[pdi];
    if ((d & need) != need || (d & PTE_PS)) return 0;
    table = d & mask;
    if (va >= MEM_APP_BAND_BASE && va < MEM_APP_BAND_MAX_TOP)
        expected = as->app_pt_phys[pdi - APP_BAND_PDE];
    else if (va >= MEM_LEASE_BASE && va < MEM_LEASE_END)
        expected = as->lease_pt_phys[pdi - LEASE_PDE];
    else {
        expected = ((const u32 *)P2V(paging_kernel_pd_phys()))[pdi];
        if (!(expected & PTE_PRESENT) || (expected & PTE_PS)) return 0;
        expected &= mask;
        if (expected != paging_registered_pt(va)) return 0;
        goto shared;
    }
    if (!pgalloc_page_owned(expected / PAGE_SIZE, as->owner)) return 0;
shared:
    if (!expected || table != expected ||
        !paging_is_present((uptr)P2V(table))) return 0;
    pte = ((const volatile u32 *)P2V_IO(table))[PTE_INDEX(va)];
    if ((pte & need) != need) return 0;
    frame = pte & mask;
    result = frame | (va & ~mask);
    if (va >= MEM_LEASE_BASE && va < MEM_LEASE_END) {
        for (i = 0; i < MEM_LEASE_MAX; i++) {
            const struct as_lease *l = &as->leases[i];
            const struct ledger_surface *sf;
            if (!l->token || va < l->base ||
                (va - l->base) / PAGE_SIZE >= l->npages) continue;
            if (l->sid >= LEDGER_MAX_SURFACES) return 0;
            sf = &ledger_surfaces[l->sid];
            if (sf->gen != l->generation || !sf->lease_count ||
                sf->npages != l->npages ||
                (sf->backing != LEDGER_SB_RAM && sf->backing != LEDGER_SB_FIXED_RAM) ||
                sf->perm_max == LEDGER_PERM_NONE ||
                (write && (!(l->flags & PTE_RW) || sf->perm_max != LEDGER_PERM_RW)) ||
                !ledger_surface_validate(sf) ||
                frame != (sf->first + (va - l->base) / PAGE_SIZE) * PAGE_SIZE)
                return 0;
            goto allowed;
        }
        return 0;
    }
    if (va >= MEM_APP_BAND_BASE && va < MEM_APP_BAND_MAX_TOP) {
        if (pgalloc_page_owned(frame / PAGE_SIZE, as->owner)) {
            /* Table frames are never payload, even under the same owner. */
            if (frame == as->pd_phys) return 0;
            for (i = 0; i < MEM_APP_BAND_MAX_PDES; i++)
                if (frame == as->app_pt_phys[i]) return 0;
            for (i = 0; i < MEM_LEASE_MAX_PDES; i++)
                if (frame == as->lease_pt_phys[i]) return 0;
            goto allowed;
        }
        if (!write && exec_shlib_read_page(va, frame)) goto allowed;
        return 0;
    }
    if (result != va) return 0;
    if (va >= (u32)MEM_SHM_BASE && va - (u32)MEM_SHM_BASE < MEM_SHM_SIZE)
        goto allowed;
    if (!write && paging_boot_user_page(frame) && !(pte & PTE_RW))
        goto allowed;
    return 0;
allowed:
    *pa = result;
    return 1;
}
