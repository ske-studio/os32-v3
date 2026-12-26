#include "boot_usr.h"
#include "boot_fsck.h"
#include "platform_trap_sink.h"
#include "arch_io.h"
#include "platform_machcfg.h"
#include "ide_boot.h"
#include "loop_boot.h"
#include "sqlite_engine.h"
#include "boot_token.h"
/* PowerPC core-ready init (milestone 2, PPC_KBOOT_DESIGN sections 2 and 4).
 *
 * Entered through sys/kern/init/kernel_start.c (the common three-phase skeleton) from
 * sys/platform/powermac/kernel_boot.c with IR=DR=1, EE=0, plan-D paging live
 * and the ESCC/MPIC I/G aliases mapped. Brings the common mm online, proves
 * trap/guard/flush, MPIC delivery and the 1 kHz decrementer with real
 * operations, then idles with EE=1. The nine KBOOT lines are the acceptance
 * contract read by kboot_run.py (旧版 3c4a2c5ec78d); every pass word below is computed.
 *
 * Not PC-98 sys/platform/pc98/kernel.c: no VFS, root mount, module load, exec_init or
 * user entry (those are milestone 3). Nothing here claims those services. */
#include "sys/hal/time/tick_clock.h"
#include "types.h"
#include "memmap.h"
#include "platform_ppc_memmap.h"
#include "platform_kboot_layout.h"
#include "kprintf.h"
#include "kernel_boot.h"
#include "kernel_start.h"
#include "kernel_probe.h"
#include "hwb_window.h"
#include "hwb_resource.h"
#include "kboot_info.h"
#include "kboot_report.h"
#include "via_window.h"
#include "kboot_log.h"
#include "lan_boot.h"
#include "usb_boot.h"
#include "mpic.h"
#include "sys/kern/irq/irq.h"
#include "ppc_trap.h"
#include "ppc_oea.h"
#include "ppc_hpt.h"
#include "arch_cpu.h"
#include "paging.h"
#include "rh_observe.h"
#include "sys/dev/net/gem/gem.h"
#include "memory_boot.h"
#include "pgalloc.h"
#include "physmem.h"
#include "kmalloc.h"
#include "shm.h"
#include "clock_source.h"
#include "kernel_tick.h"
#include "wall_time.h"
#if KBOOT_LINK || KBOOT_SH
#include "sys/kern/idle_work.h"
#endif

#if KBOOT_SH
#include "soft_opna_contract.h"
#include "root_boot.h"
#include "kernel_mount_children.h"
#include "pm_console.h"
#include "pointer_service.h"
#include "console_backend.h"
#include "unicode_file.h"
#include "display_text.h"
#include "sys/kern/console/font_source_kcg.h"
#include "sys/hal/gfx/gfx.h"
#include "sys/kern/console/gfx_console.h"
#include "sys/hal/gfx/v2/gfx2_int.h"
#include "config.h"
#include "console.h"
#include "text_screen.h"
#if KBOOT_SH
#include "shell_loop_ops.h"
#include "sys/kern/gfx/osri/gfx_osri_boot.h"
#include "input_boot.h"
#include "hostfs.h"
#include "bootlog.h"
#include "kselftest.h"
#include "kdebug_resident_contract.h"
#include "kstring.h"
#include "sys/fs/serialfs/serialfs.h"
#if KBOOT_LINK
#include "sys/platform/powermac/link_platform.h"
#endif
#endif
#include "exec_boot.h"
#include "exec.h"
extern u32 sys_mem_kb;
int pm_root_image(struct boot_root_image *image, u32 frame_bytes);
#endif

int platform_boot_staging_in_use(void)
{
#if OS32_FEATURE_IDE && !OS32_HOOK_IME
    if (pm_root_unit != -1) return 0;
#endif
    return ppc_boot_info()->root_frame_bytes != 0;
}

#ifndef KBOOT_NEGATIVE
#define KBOOT_NEGATIVE 0
#endif
#define KBOOT_MEM_KB 16384U
#define KBOOT_ATTR 0x07

static struct pm_gmac_boot lan_boot;
static volatile u32 ipi_seen;
static unsigned char flush_a[PAGE_SIZE] __attribute__((aligned(PAGE_SIZE)));
static unsigned char flush_b[PAGE_SIZE] __attribute__((aligned(PAGE_SIZE)));
#if !KBOOT_SH
static unsigned char user_gate[PAGE_SIZE] __attribute__((aligned(PAGE_SIZE)));
#endif

static void kboot_stop(const char *why) __attribute__((noreturn));
static void kboot_stop(const char *why)
{
    kprintf(KBOOT_ATTR, "FATAL kboot %s\r\n", why);
    arch_cpu_stop();
}

#if KBOOT_SH
void synth_panic(void)
{
    kboot_stop("OPNA");
}
#endif

#include "pci_boot_memory.inc"

static void check_dec_samples(const struct ppc_dec_sample *s0,
                              const struct ppc_dec_sample *s1, bool valid,
                              u32 hz, u32 ticks)
{
    typedef unsigned long long u64_time;
    u64_time a0 = s0->tb_before, b0 = s0->tb_after;
    u64_time a1 = s1->tb_before, b1 = s1->tb_after;
    u64_time r0 = ((u64_time)s0->raw_hi << 32) | s0->raw_lo;
    u64_time r1 = ((u64_time)s1->raw_hi << 32) | s1->raw_lo;
    u64_time got = r1 >= r0 ? r1 - r0 : 0;
    u64_time dmin = 0, dmax = 0, low = 0, high = 0;
    const char *why;
    if (!valid) why = "missing";
    else if (a0 == a1 && b0 == b1 && r0 == r1) why = "same-sample";
    else if (a0 > b0 || b0 > a1 || a1 > b1) why = "order";
    else if (r1 <= r0) why = "raw-order";
    else {
        dmin = a1 - b0;
        dmax = b1 - a0;
        if (dmax > ~0ULL / PM_DEC_HZ) why = "overflow";
        else {
            low = dmin * PM_DEC_HZ / hz;
            high = dmax * PM_DEC_HZ / hz;
            if (got < high && high - got > high / 50 + 2) why = "rate-low";
            else if (got > low && got - low > low / 50 + 2) why = "rate-high";
            else return;
        }
    }
#define DEC_WORDS(x) (u32)((x) >> 32), (u32)(x)
    kprintf(KBOOT_ATTR, "KBOOT dec_rate got=%08x%08x L=%08x%08x U=%08x%08x "
            "dmin=%08x%08x dmax=%08x%08x ticks=%u reason=%s\r\n",
            DEC_WORDS(got), DEC_WORDS(low), DEC_WORDS(high), DEC_WORDS(dmin),
            DEC_WORDS(dmax), ticks, why);
    kprintf(KBOOT_ATTR, "KBOOT dec_rate a0=%08x%08x b0=%08x%08x a1=%08x%08x "
            "b1=%08x%08x width0=%08x%08x width1=%08x%08x\r\n",
            DEC_WORDS(a0), DEC_WORDS(b0), DEC_WORDS(a1), DEC_WORDS(b1),
            DEC_WORDS(b0-a0), DEC_WORDS(b1-a1));
#undef DEC_WORDS
    kboot_stop("dec_rate");
}

/* D2 provider. Line 1 is the complete, build-independent verdict (the
 * negative-image contract matches it exactly); line 2 is the variable frame.
 * addr is DAR for a DSI, SRR0 for an ISI, 0 for vectors without a fault address. */
void pm_trap_report(const struct ppc_frame *f, u32 reason, const char *status, int halt)
{
    u32 addr = ppc_fault_address(f);
    kprintf(KBOOT_ATTR, "FATAL trap vector=0x%x reason=0x%x addr=0x%x\r\n",
            f->vector, reason, addr);
    kprintf(KBOOT_ATTR, "  frame srr0=0x%x srr1=0x%x lr=0x%x sp=0x%x\r\n",
            f->srr0, f->srr1, f->lr, f->gpr[1]);
    kprintf(KBOOT_ATTR, "%s\r\n", status);
#if KBOOT_SH
    pm_console_fault("FATAL trap", f->vector, f->srr0, addr, status, halt);
#else
    (void)halt;
#endif
}

void ppc_trap_fatal_sink(const struct ppc_frame *f, u32 reason)
{
    pm_trap_report(f, reason, " System halted.", 1);
}

/* Upper-BAT valid bits (Vs|Vp) still set anywhere: 0 after C4's retirement. */
#define BAT_V(spr) ({ u32 v_; __asm__ volatile("mfspr %0,%1" : "=r"(v_) : "i"(spr)); v_ & 3U; })
static u32 bat_valid(void)
{
    u32 n = BAT_V(PPC_SPR_IBAT0U) + BAT_V(PPC_SPR_IBAT1U) + BAT_V(PPC_SPR_IBAT2U) +
            BAT_V(PPC_SPR_IBAT3U) + BAT_V(PPC_SPR_DBAT0U) + BAT_V(PPC_SPR_DBAT1U) +
            BAT_V(PPC_SPR_DBAT2U) + BAT_V(PPC_SPR_DBAT3U);
    /* BAT4-7 exist only on the 7455 with HID0[HIGH_BAT_EN]. */
    if (ppc_read_pvr() >> 16 == PPC_PVR_7455 && (ppc_read_hid0() & PPC_HID_HIGHBAT))
        n += BAT_V(PPC_SPR_IBAT4U) + BAT_V(PPC_SPR_IBAT5U) + BAT_V(PPC_SPR_IBAT6U) +
             BAT_V(PPC_SPR_IBAT7U) + BAT_V(PPC_SPR_DBAT4U) + BAT_V(PPC_SPR_DBAT5U) +
             BAT_V(PPC_SPR_DBAT6U) + BAT_V(PPC_SPR_DBAT7U);
    return n;
}

static int probe_dsi(u32 va)
{
    u32 flags = ppc_irq_save();
    if (!ppc_trap_onfault((u32)ppc_probe_read_insn, va, PPC_TRAP_DSI_MISS,
                          (u32)ppc_probe_read_resume)) { ppc_irq_restore(flags); return 0; }
    int faulted = ppc_probe_read(va);
    ppc_trap_onfault_clear();
    ppc_irq_restore(flags);
    return faulted == 1;
}
static int probe_isi(u32 va)
{
    u32 flags = ppc_irq_save();
    if (!ppc_trap_onfault(va, va, PPC_TRAP_ISI, (u32)ppc_probe_exec_resume)) { ppc_irq_restore(flags); return 0; }
    int faulted = ppc_probe_exec(va);
    ppc_trap_onfault_clear();
    ppc_irq_restore(flags);
    return faulted == 1;
}
/* Remap one VA between two frames with the common mm call. paging_set_page()
 * ends in arch_mmu_flush_tlb() (sys/kern/mm/paging_map.inc); with plan D that must drop
 * the HPT entry and the TLB, or the old frame stays visible through the VA. */
static int probe_flush(void)
{
    volatile unsigned char *va = flush_a;
    flush_a[0] = 0xA5; flush_b[0] = 0x5B;
    if (*va != 0xA5) return 0;                       /* HPT entry for A is live */
    if (paging_set_page((u32)flush_a, V2P(flush_b), PAGE_RW) != 0) return 0;
    int moved = *va == 0x5B;
    if (paging_set_page((u32)flush_a, V2P(flush_a), PAGE_RW) != 0) return 0;
    return moved && *va == 0xA5;
}

static void ipi_handler(struct ppc_frame *f) { (void)f; ++ipi_seen; }
static int wait_until(volatile u32 *value, u32 target, u32 tb_hz, u32 ms)
{
    unsigned long long end = ppc_read_tb64() + (unsigned long long)tb_hz / 1000 * ms;
    while (*value < target)
        if (ppc_read_tb64() >= end) return 0;
    return 1;
}

/* RH2: show the sampled PHY ID on the FB band (real G4 PHY unknown until sampled). */
static void rh_phy_notify(const struct gem_phy_sample *p, int rc)
{
    (void)rc;
    pm_rh_phy(p->port, p->addr, p->id1, p->id2);
}

static int lan_log_rc;
#if KBOOT_SH
static int root_ready;
#endif

#if PPC_FD_PROFILE || KBOOT_SHELL_LAYOUT_DIAG
static void report_regions(const char *name, const struct pm_regions *regions)
{
    for (unsigned i = 0; i < regions->count; i++) {
        const struct pm_region *r = &regions->v[i];
        kprintf(KBOOT_ATTR, "KBOOT OF-RANGE %s %u %u\r\n",
                name, r->start, r->start + r->size);
    }
}

#endif

#if KBOOT_SHELL_LAYOUT_DIAG
#include "ppc_pd.h"

static u32 layout_read(u32 pa, void *unused)
{
    (void)unused;
    return *(const u32 *)P2V(pa);
}

static void shell_layout_report(const struct pm_kboot_info *info)
{
    u32 root = arch_mmu_current_root();
    u32 resident_end = (u32)&__kernel_resident_end;
    for (u32 i = 0; i < info->hole_count; i++) {
        const struct pm_region *h = &info->hole[i];
        for (u32 off = 0; off < h->size; off += PAGE_SIZE)
            if (paging_is_present(h->start + off)) kboot_stop("mapped_hole");
    }
    u32 pfn;
    if (info->high_end) {
        if (!pgalloc_alloc_n_owner(LEDGER_OWNER_BOOT, 1, MEM_HIGH_RAM_BASE / PAGE_SIZE,
                                   pgalloc_limit_pfn(), LEDGER_TOP_DOWN, &pfn))
            kboot_stop("high_alloc");
        volatile u32 *page = (volatile u32 *)P2V(pfn * PAGE_SIZE);
        for (u32 i = 0; i < PAGE_SIZE / sizeof(u32); i++) page[i] = pfn ^ i;
        for (u32 i = 0; i < PAGE_SIZE / sizeof(u32); i++)
            if (page[i] != (pfn ^ i)) kboot_stop("high_read");
        if (!pgalloc_free_n_owner(LEDGER_OWNER_BOOT, pfn, 1)) kboot_stop("high_free");
        kprintf(KBOOT_ATTR, "KBOOT HIGH checked=%u holes=%u\r\n", pfn, info->hole_count);
    }
    report_regions("reg", &info->ram);
    report_regions("available", &info->available);
    kprintf(KBOOT_ATTR, "KBOOT OF-IMAGE end=%u reserved=%u reg=%u available=%u\r\n",
            resident_end, info->image_end - resident_end, info->ram.count, info->available.count);
    unsigned image = 0, heap = 0, stack = 0, guard = 0, available = 0;
    for (u32 va = MEM_SHELL_LOAD_ADDR; va < MEM_SHELL_STACK_TOP; va += PAGE_SIZE) {
        struct ppc_translation t;
        u32 end = va + PAGE_SIZE, cursor = va;
        for (unsigned i = 0; i < info->available.count && cursor < end; i++) {
            const struct pm_region *r = &info->available.v[i];
            if (r->start > cursor) break;
            if (r->start + r->size > cursor) cursor = r->start + r->size;
        }
        available += cursor >= end;
        int mapped = ppc_pd_lookup_read(root, va, 1, 0, &t, layout_read, NULL);
        if (va == MEM_SHELL_GUARD) {
            guard = !mapped && !(paging_pte_raw(va) & PTE_PRESENT);
            continue;
        }
        if (!mapped || t.pa != va || t.attr != 0x10 ||
            !(paging_pte_raw(va) & PTE_RW)) continue;
        if (va < MEM_SHELL_HEAP_BASE) image++;
        else if (va < MEM_SHELL_GUARD) heap++;
        else stack++;
    }
    kprintf(KBOOT_ATTR, "KBOOT SHELL-LAYOUT image=%u heap=%u guard=%u stack=%u available=%u\r\n",
            image, heap, guard, stack, available);
}
#endif

/* 局面 1 (EE=0): ログ・共通の mm・トラップの実証・時計・MPIC。 */
void platform_boot_machine(void)
{
    const struct ppc_boot_devices *dev = ppc_boot_devices();
    const struct pm_kboot_info *info = ppc_boot_info();
    pm_rh_bind(PM_RH_BAND ? dev->fb_va : 0);
    pm_rh_stage(1);
    if (!info) arch_cpu_stop();
    if (dev->escc_csr_va && pm_log_escc_init(dev->escc_csr_va, dev->escc_data_va))
        pm_rh_stage(PM_RH_ESCC_INIT);
#if PM_RH_BAND == 2
    pm_rh_stage(10);
#endif

#if KBOOT_SH
    pm_console_stream_init();
#endif
    lan_log_rc = pm_lan_log_register();

    unsigned long long ram = 0;
    for (u32 i = 0; i < info->ram.count; i++) ram += info->ram.v[i].size;
#if PPC_FD_PROFILE
    report_regions("reg", &info->ram);
    report_regions("available", &info->available);
    kprintf(KBOOT_ATTR, "KBOOT FD resident=%u frame=%u hpt=%u\r\n",
            (u32)&__kernel_resident_end, info->root_frame_bytes, info->hpt_pa);
#endif
    pm_report_handoff(info, (u32)ram, arch_mmu_current_root(), bat_valid());

    /* Common mm: allocator/ledger, shared region, kernel heap (x86 order of
     * memory_boot_init -> shm_init; kmalloc is independent of both). */
    lan_boot = info->gmac;
    pm_lan_phy_observer(rh_phy_notify);
    pci_boot_memory(info, dev);
    pm_hwb_window_init();
#if PM_LOAD_KDEBUG
    pm_hwb_resource_init(info, pm_gmac_rh_sample()->valid);
#endif
#if KBOOT_SHELL_LAYOUT_DIAG
    shell_layout_report(info);
#endif
    shm_init();
    /* Same contract as x86 kernel_boot_memory(): shm_free/shm_lock toggle RW
     * on the *shared USER* mapping that paging_boot_user_shared() establishes
     * (sys/kern/mm/paging_map.inc). Its second argument is exec's trampoline page on
     * x86; milestone 2 has no exec, so a dedicated, never-executed, read-only
     * zero page stands in until exec/ provides the real one (milestone 3). */
#if KBOOT_SH
    /* S-B: the shared USER page is exec's KAPI trampoline, as on x86. */
    sys_mem_kb = memory_boot_high_end() ? memory_boot_high_end() * (PAGE_SIZE / 1024) : KBOOT_MEM_KB;
    exec_kapi_init();
    int shared_user = ring3_trampoline_init() == 0 &&
                      paging_boot_user_shared(exec_tramp_page_addr(), 2) == 0;
#else
    int shared_user = paging_boot_user_shared((u32)user_gate, 1) == 0;
#endif
    if (!shared_user) kboot_stop("KAPI trampoline");
#if KBOOT_SH
    /* The fixed 192 KiB heap cannot hold the 296 KiB resident font. Reserve
     * a separate RAM arena before any heap clients exist; leave KAPI/SHM's
     * fixed layout intact. Allocation failure retains the stream-only path. */
    u32 heap_pfn;
    if (pgalloc_alloc_n_owner(LEDGER_OWNER_BOOT, PM_CONSOLE_HEAP_BYTES / PAGE_SIZE,
            MEM_POOL_BASE / PAGE_SIZE, pgalloc_limit_pfn(), LEDGER_TOP_DOWN, &heap_pfn))
        kmalloc_init(P2V(heap_pfn * PAGE_SIZE), PM_CONSOLE_HEAP_BYTES);
    else
#endif
        kmalloc_init((void *)KHEAP_BASE, KHEAP_SIZE);
    void *heap = kmalloc(256);
    int heap_ok = heap && kmalloc_used() >= 256;
    if (heap) { *(volatile u32 *)heap = 0x4b424f54; kfree(heap); }
    /* A full round trip: the block must really return to the free state. */
    void *shared = shm_alloc(1);
    int shm_ok = shared_user && shared;
    if (shared) {
        *(volatile u32 *)shared = 0x4b424f54;
        shm_ok = shm_ok && shm_lock(shared) == 0 && shm_free(shared) == 0;
        void *again = shm_alloc(1);
        shm_ok = shm_ok && again == shared && *(volatile u32 *)again == 0 &&
                 shm_free(again) == 0;
    }
    u32 online = pgalloc_model_state() == PGALLOC_ONLINE && pgalloc_free_pages() > 0;
    if (!online || !heap_ok || !shm_ok || pm_report_successes) {
        kprintf(KBOOT_ATTR, "KBOOT MEMORY online=%u heap=%u shm=%u\r\n",
                online, heap_ok, shm_ok);
    }

#if KBOOT_NEGATIVE == 1
    (void)ppc_probe_read(0x80000);              /* unarmed low-guard fault */
    kboot_stop("negative-1 survived");
#elif KBOOT_NEGATIVE == 2
    ppc_probe_syscall();                        /* unsupported entry */
    kboot_stop("negative-2 survived");
#endif

    int dsi = probe_dsi(0x80000);               /* low 1MiB is not present */
    int isi = probe_isi(0x80000);
    int guard = probe_dsi(MEM_STACK_GUARD);     /* kernel stack guard page */
    int flush = probe_flush();
    if (!dsi || !isi || !guard || !flush || pm_report_successes) {
        kprintf(KBOOT_ATTR, "KBOOT TRAP dsi=%s isi=%s guard=%s flush=%s\r\n",
                dsi ? "pass" : "bad", isi ? "pass" : "bad",
                guard ? "pass" : "bad", flush ? "pass" : "bad");
    }

    /* The decrementer handler must exist before EE is first enabled: a DEC
     * exception left pending by firmware would otherwise be unregistered. */
    pm_clock_bind(info);
    if (platform_clock_init(pm_tick_hz()) != 0) kboot_stop("clock_init");
    if (ppc_dec_start(info->tb_hz, pm_tick_hz()) != 0) kboot_stop("dec_start");
    ppc_dec_sample_enable(true);
    pm_via_prepare();

    if (pm_mpic_init(dev->mpic_va, dev->mpic_bytes, dev->mpic_order) != PM_MPIC_INIT_OK)
        kboot_stop("mpic_init");
    irq_topology_check();
    pm_mpic_set_ipi_handler(ipi_handler);
#if PM_RH_BAND == 2
    pm_rh_stage(11);
#endif
}

static void apply_machine_config(void)
{
    u32 pvr = ppc_read_pvr();
    struct machcfg_seed seed;
    ppc_cpu_power_apply(pvr, machcfg_get()->nap7450);
    machcfg_report("powermac", pvr, pm_machcfg_seed(pvr, &seed));
    u32 hid = ppc_read_hid0();
    kprintf(KBOOT_ATTR, "MACHCFG HID0 pvr=0x%x hid0=0x%x nap=%u\r\n",
            ppc_read_pvr(), hid, (unsigned)!!(hid & PPC_HID_NAP));
}

/* 局面 2 (EE=1): MPIC の配送と時計の実証・root・LAN・コンソール・入力。 */
#if KBOOT_SH
#if !PM_PRODUCT_BOOT
static int start_media_root(const struct pm_kboot_info *info)
{
    struct boot_root_image img = {0};
    if (!info->root_frame_bytes) {
        machcfg_finish(0);
        apply_machine_config();
        return 0;
    }
    u32 owned_before = ledger_owner_pages(LEDGER_OWNER_BOOT);
    int registered = 0;
    int rc = pm_root_image(&img, info->root_frame_bytes);
    if (!rc) rc = pm_root_boot(&img, &registered);
    if (!rc) machcfg_load_root();
    else machcfg_finish(0);
    apply_machine_config();
    u32 pages = MEM_BOOT_STAGING_SIZE / PAGE_SIZE;
    u32 free_before, free_after;
    if (pm_root_release(&img, registered, PM_ROOT_FRAME_BASE / PAGE_SIZE, pages,
                        &free_before, &free_after))
        kboot_stop("root page release");
    kprintf(KBOOT_ATTR, "KBOOT ROOT rc=%d registered=%d bytes=%u staging_pages=%u\r\n",
            rc, registered, img.bytes, pages);
    kprintf(KBOOT_ATTR, "KBOOT ROOT owner_before=%u owner_after=%u free_before=%u free_after=%u\r\n",
            owned_before, ledger_owner_pages(LEDGER_OWNER_BOOT), free_before, free_after);
    return !rc;
}
#endif
#endif

void platform_boot_services(void)
{
    const struct ppc_boot_devices *dev = ppc_boot_devices();
    const struct pm_kboot_info *info = ppc_boot_info();
    int delivered = pm_mpic_send_self_ipi(0) &&     /* 1 = sent */
                    wait_until(&ipi_seen, 1, info->tb_hz, 200) &&
                    pm_mpic_send_self_ipi(0) &&
                    wait_until(&ipi_seen, 2, info->tb_hz, 200) && ipi_seen == 2;
    if (!delivered || pm_report_successes) {
        kprintf(KBOOT_ATTR, "KBOOT MPIC sources=%u priority=0 cpu=0 delivery=%s\r\n",
                pm_mpic_source_count(), delivered ? "pass" : "bad");
    }

    if (!wait_until((volatile u32 *)&tick_count, 1, info->tb_hz, 1000))
        kboot_stop("no tick");
    /* The clock provider must advance with the time base: read it twice
     * at least ~20 ms apart and compare its microseconds with the TB interval. */
    u32 us0 = 0, us_lo = 0, us_hi = 0, hi0 = 0;
    struct ppc_dec_sample s0 = {0}, s1 = {0};
    u32 saved = ppc_irq_save();                 /* contract: read with IF=0 */
    int ok0 = ppc_dec_sample_read(&s0);
    unsigned long long tb0_a = ppc_read_tb64();
    int clock_ok = platform_clock_read_us(&us0, &hi0) == 0;
    unsigned long long tb0_b = ppc_read_tb64();
    ppc_irq_restore(saved);
    u32 after = tick_count + 3;
    if (!wait_until((volatile u32 *)&tick_count, after, info->tb_hz, 1000))
        kboot_stop("no tick");
    saved = ppc_irq_save();
    int ok1 = ppc_dec_sample_read(&s1);
    unsigned long long tb1_a = ppc_read_tb64();
    clock_ok = platform_clock_read_us(&us_lo, &us_hi) == 0 && clock_ok;
    unsigned long long tb1_b = ppc_read_tb64();
    ppc_dec_sample_enable(false);
    u32 ticks = tick_count;
    ppc_irq_restore(saved);
    check_dec_samples(&s0, &s1, ok0 == 0 && ok1 == 0, info->tb_hz, ticks);
    if (!clock_ok || hi0 || us_hi) kboot_stop("clock_read");
    u32 want = (u32)((tb1_b - tb0_a) * 1000000 / info->tb_hz);
    unsigned long long lower = (tb1_a - tb0_b) * 1000000 / info->tb_hz;
    unsigned long long upper = (tb1_b - tb0_a) * 1000000 / info->tb_hz;
    u32 got = us_lo - us0;
    /* Each endpoint's conversion can round down by one microsecond. */
    if (want < 10000 || (unsigned long long)got + 1 < lower ||
        (unsigned long long)got > upper + 1)
        kboot_stop("clock_rate");
    pm_report_clock(OS32_TICK_HZ, ticks, us_lo);
#if PM_RH_BAND == 2
    pm_rh_stage(12);
#endif

    pm_pci_enumerate();
    boot_token_init();
    boot_token_get(lan_boot.boot_id);
    int work_rc = 0;
#if KBOOT_SH
    wall_time_start();
#endif
#if KBOOT_SH && KBOOT_LINK
    work_rc = idle_work_register(pm_link_service_once);
    if (work_rc) kprintf(KBOOT_ATTR, "TERMINAL WORK error rc=%d\r\n", work_rc);
#endif
#if KBOOT_SH && KBOOT_LINK
    int lan_started = 0;
#endif
#if KBOOT_SH
    kprintf(KBOOT_ATTR, "FB full_rc=%d color_rc=%d\r\n",
            dev->fb_full_rc, dev->fb_color_rc);
#if OS32_FEATURE_IDE
    if (pm_root_unit != -1) {
        int registered;
        pm_ide_boot();
        int rc = pm_root_select();
        if (rc) {
            kprintf(KBOOT_ATTR, "HDD root unit=%d partition=%u select rc=%d\r\n",
                    pm_root_unit, pm_root_partition, rc);
            kboot_stop("HDD select");
        }
        rc = pm_root_boot(0, &registered);
        if (rc) {
            kprintf(KBOOT_ATTR, "HDD root hd%d mount/path rc=%d\r\n", pm_root_unit, rc);
            kboot_stop("HDD root");
        }
#if OS32_HOOK_IME && !PM_PRODUCT_BOOT
        /* Validate the embedded pair without registering it as the root. */
        struct boot_root_image paired_image = {0};
        if (info->root_frame_bytes) {
            pm_root_image(&paired_image, info->root_frame_bytes);
            u32 before, after;
            if (pm_root_release(&paired_image, 0, PM_ROOT_FRAME_BASE / PAGE_SIZE,
                                MEM_BOOT_STAGING_SIZE / PAGE_SIZE, &before, &after))
                kboot_stop("HDD pair page release");
        }
#endif
        machcfg_load_root();
        apply_machine_config();
        root_ready = 1;
    } else
#endif
    {
#if PM_PRODUCT_BOOT
        kboot_stop("HDD boot path");
#else
        root_ready = start_media_root(info);
#endif
    }
#endif
#if KBOOT_SH
    int hostfs_rc = 0;
    struct sfs_lan_config lan = { .enabled = 1 };
#if KBOOT_LINK
    if (root_ready) {
        hostfs_rc = sfs_lan_config_read(1, &lan);
        if (!hostfs_rc && lan.fixed)
            kmemcpy(lan_boot.peer_mac, lan.peer, sizeof(lan.peer));
    }
#endif
#endif
    if (!work_rc && dev->gmac_ready && lan_log_rc == 0) {
#if KBOOT_SH && KBOOT_LINK
        lan_started = pm_lan_start(&lan_boot) == LAN_OK;
#else
        (void)pm_lan_start(&lan_boot);
#endif
    } else {
        kprintf(KBOOT_ATTR, "LAN OFF code=%d\r\n",
                work_rc ? work_rc : dev->gmac_ready ? lan_log_rc : LAN_ENODEV);
    }

    unsigned long long start = ppc_read_tb64();
    u32 tick0 = tick_count;
    pm_report_ready(start);
    unsigned long long now;
    do {
        now = ppc_read_tb64();
#if KBOOT_SH && KBOOT_LINK
        if (lan_started) pm_lan_poll(now);
#else
        pm_lan_poll(now);
#endif
#if KBOOT_LINK
        /* GEM can bind during this direct boot poll, before the LAN callback takes over. */
        idle_work_run();
#endif
    } while (now - start < 2ULL * info->tb_hz);
    pm_report_alive(now, start, tick0, info);
#if KBOOT_SH && KBOOT_LINK
    if (lan_started) pm_link_enable_lan();
#endif
#if KBOOT_SH
    if (!root_ready) return;
    {
        (void)pm_hostfs_boot(info->tb_hz, hostfs_rc, lan.enabled);
#if OS32_FEATURE_IDE
        if (pm_root_unit == -1) pm_ide_boot();
        pm_cd_boot();
#endif
        pm_loop_boot();
        kernel_mount_children(vfs_devname("/"));
#if OS32_FEATURE_IDE && !PM_PRODUCT_BOOT
        if (pm_root_unit == -1) pm_media_disks();
#endif
#if PM_RH_BAND == 2
        pm_rh_stage(13);
#endif
        if (!pm_console_text_start()) boot_splash_begin();
        /* Before pm_usb_boot (mouse_init): the default must precede the cursor. */
        u32 fb_w, fb_h;
        pm_console_text_size(&fb_w, &fb_h);
        if (fb_w && fb_h)
            pointer_set_default_bounds(fb_w > 32768 ? 32767 : fb_w - 1,
                                       fb_h > 32768 ? 32767 : fb_h - 1);
        pm_usb_boot(info->tb_hz);
        kprintf(KBOOT_ATTR, "[pci] empty slots by machine check: %u\r\n",
                ppc_pci_machine_checks());
        pm_snd_boot();
        soft_opna_register();
#if KBOOT_LINK
        if (!work_rc) pm_link_enable_usb();
#else
        work_rc = pm_terminal_work_register();
        if (work_rc) kprintf(KBOOT_ATTR, "TERMINAL WORK error rc=%d\r\n", work_rc);
#endif
        pm_input_boot();
    }
#else
    machcfg_finish(0);
    apply_machine_config();
#endif
}

/* 局面 3: exec の用意と常駐シェル。link-sh の媒体 root が無ければ共通の前景待ちを続ける。 */
void platform_boot_run(void)
{
#if KBOOT_SH
    if (root_ready) {
        int checking = boot_root_pending();
        if (checking) {
            pm_exec_boot();
            boot_splash_end();
            boot_root_check();
        }
        boot_usr_mount();
#if OS32_HOOK_KAPI_DB && !PPC_FD_PROFILE
        services_stage = SERVICES_UNICODE;
        services_boot();
#endif
        if (!checking) pm_exec_boot();
        boot_splash_end();
        idle_work_run();
#if PM_LOAD_KDEBUG
        if (kdebug.ops.selftest_run) kdebug.ops.selftest_run();
        else kselftest_skipped();
#else
        kprintf(0xA1, "[selftest] skipped (KDEBUG=0)\n");
#endif
        bootlog_save();
        shell_loop_run(&pm_shell_loop_ops);
    }
#endif
#if KBOOT_SH && KBOOT_LINK
    for (;;) idle_wait_step();
#else
    for (;;) {
        pm_lan_poll(ppc_read_tb64());
#if KBOOT_LINK
        idle_work_run();
#endif
    }
#endif
}
