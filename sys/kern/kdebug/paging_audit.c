#include "sys/kern/mm/paging.h"
#include "sys/kern/mm/pgalloc.h"
#include "platform_memory.h"
#include "selftest_internal.h"
#include "platform_kdebug_kbd.h"

static u32 first_va, first_want, first_pte;

static void mismatch(int *bad, u32 va, u32 want, u32 pte)
{
    if (!(*bad)++) {
        first_va = va;
        first_want = want;
        first_pte = pte;
    }
}

void paging_audit_report(const char *tag, int bad)
{
    kprintf(0xC1, "[audit] %s va=%x want=%x pte=%x bad=%d\n",
            tag, first_va, first_want, first_pte, bad);
}

#define MM_NP   0   /* not-present */
#define MM_RW   1   /* present + RW, supervisor */
#define MM_RO   2   /* present + RO, supervisor */
#define MM_ROU  3   /* present + RO + USER (KAPI 踏み台だけ) */
/* present + RW + **USER**。MM_RW と分けるまで、この検査は RW を見た時点で
 * MM_RW を返していて **USER の混入を見分けられなかった** (票 §1-3、
 * Codex 往復 3 B6)。DMA プールに USER が立つと CPL=3 のアプリが装置の
 * 記述子を書ける — 見えない差なので、ここで名前を分ける。 */
#define MM_RWU  4

/* 期待値。**固定番地 (スタックとそのガード) を浮動番地 (SHM) より先に見る。**
 * 逆にすると、SHM がスタックを飲んでいる今の状態を「期待どおり」と読んで
 * しまい、この自己診断そのものが穴を隠す。 */
static u8 memmap_want_at(const struct paging_audit_view *v, u32 a, u32 tramp)
{
    if (a == v->shell_guard) return MM_NP;
    if (v->sqlite_guard && a == v->sqlite_guard) return MM_NP;
    if (tramp == v->user_base && a >= v->user_base &&
        (a - v->user_base) / PAGE_SIZE < v->user_pages) return MM_ROU;     /* exec.c の KAPI 踏み台 */

    /* コンベンショナルメモリ */
    if (platform_span_has(&platform_memory_attributes.low_absent, a)) return MM_NP;
    if (a < MEM_CONV_END) return MM_RW;
    if (a < platform_memory_attributes.bios_rom.first) return MM_RW;   /* VRAM */
    if (a < platform_memory_attributes.bios_rom.end) return MM_RO;

    if (a >= MEM_FIXED_PAGING_GUARD_BASE && a < MEM_FIXED_PAGING_BASE) return MM_NP;
    if (a >= MEM_FIXED_PAGING_BASE && a < MEM_FIXED_PAGING_FRAME_END) return MM_RW;

    /* カーネル帯域 — ここは KHEAP_BASE 以降が全部浮動番地。
     * **浮動番地の規則は帯の中にだけ適用する。** 帯の境界 MEM_KERNEL_BAND_END
     * は固定番地なので、育ちすぎた SHM が境界を越えて「期待どおり」を
     * 主張してはいけない。そうしないと、予算を超えた配置で SHM 後方ガードが
     * SQLite 帯の先頭ページを not-present にしても、期待値が同じ壊れた定数から
     * 作られているせいで一致してしまう (= 自己診断が穴を隠す)。 */
    if (a >= KERNEL_LOAD_ADDR && a <= MEM_KERNEL_BAND_END) {
        if (a >= MEM_SHM_GUARD_LO && a < MEM_SHM_BASE) return MM_NP;
        if (a >= MEM_SHM_BASE && a <= MEM_SHM_END) {
            u32 page = (a - MEM_SHM_BASE) / PAGE_SIZE;
            return v->shm_ro[page / BITS_PER_U32] & (1UL << (page % BITS_PER_U32)) ? MM_ROU : MM_RWU;
        }
        if (a >= MEM_SHM_GUARD_HI && a < MEM_SHM_GUARD_HI + PAGE_SIZE)
            return MM_NP;
        return MM_RW;                           /* SLACK */
    }

    /* 固定 PD/PT 枠の後: カーネルスタックとそのガード。 */
    if (a >= MEM_STACK_GUARD && a <= MEM_STACK_GUARD_END) return MM_NP;
    return MM_RW;                               /* シェルの帯まで: スタック + heap */
}

int paging_master_audit(u32 tramp)
{
    int bad = 0;
    struct paging_audit_view view;
    kdi_paging_audit_view(&view);
    const struct paging_audit_view *v = &view;
    if (v->lowmap_busy) return -1;
    first_va = first_want = first_pte = 0;
    if (!v->enabled || !v->fixed_valid) return 1;
    const u32 *page_directory = P2V(paging_kernel_pd_phys());
    /* Each of these is a call into the kernel: fetch once, not per page. */
    const struct ledger_region *regions = ledger_regions;
    u32 region_count = ledger_region_count, uc_count = 0;
    struct platform_memory_span uc[2];
    while (uc_count < 2 && platform_memory_uc_ram(uc_count, &uc[uc_count])) uc_count++;
    for (u32 di = 0; di < PDE_COUNT; di++) {
        u32 d = page_directory[di];
        if (di >= APP_BAND_PDE && di < (MEM_LEASE_END >> PDE_SHIFT)) {
            if (d) mismatch(&bad, di << PDE_SHIFT, 0, d);
            continue;
        }
        /* Registered pointers guard the dereference even for a corrupt PDE. */
        if (d & PTE_PRESENT) {
            if (!v->tables[di] || (d & ~(u32)(PAGE_SIZE - 1)) != V2P(v->tables[di]) ||
                (d & (PAGE_RW | PTE_PS | PTE_PCD | PTE_PWT)) != PAGE_RW) {
                mismatch(&bad, di << PDE_SHIFT, V2P(v->tables[di]) | PAGE_RW, d);
                continue;
            }
        } else if (!v->tables[di] && di * PTE_COUNT >= pgalloc_limit_pfn()) continue;
        for (u32 ti = 0; ti < PTE_COUNT; ti++) {
            u32 p = di * PTE_COUNT + ti, a = p * PAGE_SIZE;
            if (a >= platform_memory_attributes.unaudited_first) break;
            if (platform_span_has(&platform_memory_attributes.unaudited, a)) continue;
            u32 e = (d & PTE_PRESENT) ? v->tables[di][ti] : 0;
            u32 want = 0;
            if (a <= MEM_SHELL_BAND_END) {
                u8 kind = memmap_want_at(v, a, tramp);
                if (kind != MM_NP) want = PTE_PRESENT;
                if (kind == MM_RW || kind == MM_RWU) want |= PTE_RW;
                if (kind == MM_RWU || kind == MM_ROU) want |= PTE_USER;
                want |= native_cache_bits(a);
            } else if ((p < v->identity_end || pgalloc_audit_ram(p)) &&
                       !(a >= platform_memory_geometry.system_first &&
                         a < platform_memory_geometry.system_end)) {
                want = PAGE_RW;
                for (u32 i = 0; i < uc_count; i++)
                    if (platform_span_has(&uc[i], a)) want |= PTE_PCD;
            }
            for (u32 ri = 0; ri < region_count; ri++) {
                const struct ledger_region *r = &regions[ri];
                if (r->type != LEDGER_R_DEVICE || p < r->first || p >= r->end) continue;
                /* Only the exact static/dynamic union is mapped, not its hull. */
                want = 0;
                for (u32 k = 0; k < LEDGER_MAX_RESOURCES; k++) {
                    if ((r->res_mask & (1U << k)) && ledger_resource_page_mapped(k, p))
                        want = PAGE_RW | PTE_PCD;
                }
            }
            if (a == v->shell_guard) want = 0;
            if (v->sqlite_guard && a == v->sqlite_guard) want = 0;
            if (!(want & PTE_PRESENT)) {
                if (e & PTE_PRESENT) mismatch(&bad, a, 0, e);
                continue;
            }
            if ((e & (PTE_FRAME_MASK | PAGE_RW | PTE_USER | PTE_PCD | PTE_PWT)) !=
                (a | want)) mismatch(&bad, a, a | want, e);
            if ((want & PTE_USER) && !(d & PTE_USER))
                mismatch(&bad, a, d | PTE_USER, d);
        }
    }
    return bad;
}
