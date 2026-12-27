#include "sys/dev/block/netcd.h"
#include "host_mailbox.h"
#include "e82557_dma_layout.h"
#include "pcm_cs4231.h"
#include "sys/dev/video/geforce/command.h"

static void kernel_boot_hostsvc(struct boot_context *boot)
{
    char peer[32];
    if (sysconfig_get_int(SYS_NETCD_CFG, "SFS_LAN", 0) != 1 &&
        sysconfig_get_int(SYS_SYSTEM_CFG, "SFS_LAN", 0) != 1 &&
        sysconfig_get_str(SYS_NETCD_CFG, "SFS_LAN_PEER", peer, sizeof(peer)) <= 0)
        return;
    boot_platform_run(BOOT_NIC_LEGACY, boot);
    boot_legacy_started = 1;
    kprintf(KLOG_ATTR, "[hostsvc] start rc=%d\n", pc98_sfs_start());
}

static void kernel_boot_e82557(struct boot_context *boot)
{
    /* Allocate notification storage before either NIC can start link ticks. */
    int rc = host_mailbox_init();
    if (rc) kprintf(KLOG_ATTR, "[hostsvc] mailbox init rc=%d\n", rc);
    boot_platform_run(BOOT_PCI_RESOURCES, boot);
    if (memory_boot_dma_available()) {
        e82557_boot();
    }
    e82557_pci_bind_fallback();
    kernel_boot_hostsvc(boot);
}

static void kernel_boot_memory(u32 mem_kb, struct boot_context *boot)
{
    /* ページング初期化 (メモリ保護有効化) */
    tvram_print(37, 2, "PAGE...", TATTR_GREEN);
    paging_init(mem_kb);
    tvram_print(44, 2, "OK", TATTR_WHITE);

    /* コンベンショナルメモリ再利用 (ブート後のローダー領域等を解放) */
    paging_reclaim_conventional();

    boot_platform_run(BOOT_FONT, boot);

    /* Preserve the x86 CR0/x87 initialization after paging and fonts. */
    arch_boot_after_paging();

    machcfg_begin(platform_machcfg_seed());
    /* 物理ページフレームアロケータ初期化 (paging_initの後) */
    if (!memory_boot_init(mem_kb)) {
        kprintf(KLOG_ATTR, "[MEM] bootstrap/stage failed; boot halted\n");
        for (;;) { _stop(); }
    }

    /* D の予約・恒等写像確認の後だけ池を使う。PCI/PCM が span を取る前に
     * 自己診断で R4 の同居と回収後の空き数を確認する。 */
    if (memory_boot_dma_available()) {
        STATIC_ASSERT(E82557_DMA0_PAGES + E82557_DMA1_PAGES +
                      PC98_USB_HCS * USB_HC_DMA_MAX +
                      PCM_RING_BYTES / MEM_PAGE_SIZE +
                      GF2_STAGING_BYTES / MEM_PAGE_SIZE <= DMA_POOL_PAGES,
                      pc98_dma_pool_budget);
        dma_pool_init();
    } else {
        kprintf(KLOG_ATTR, "[dma] RAM short; pool/PCI/PCM skipped\n");
    }

    /* 共有メモリ初期化 (ガードページ設定 + R/W設定) */
    shm_init();
    exec_kapi_init();
    if (ring3_trampoline_init() || paging_boot_user_shared(exec_tramp_page_addr(), 2) != 0) {
        kprintf(KLOG_ATTR, "[MEM] shared USER boot failed; boot halted\n");
        for (;;) { _stop(); }
    }
}

static void kernel_boot_root_ready(struct boot_context *boot)
{
    legacy_init(); /* Core facades are ready before kdebug selftests. */
    kdebug_load();
    if (kdebug.state == KDEBUG_RUNNING) kdebug.ops.selftest_run();
    else kselftest_skipped();

    machcfg_report("pc98", 0, 0);
    boot_platform_run(BOOT_AUTO_MOUNT, boot);

    /* POST_ROOT: the loader needs root, paging and the page ledger. CD is
     * independent of services_boot, so MINIMAL/SQLITE_ONLY can read packages. */
    char netcd_alias[64];
    int netcd_boot = sysconfig_get_str(SYS_NETCD_CFG, "NETCD",
                                      netcd_alias, sizeof(netcd_alias)) > 0;
    if (netcd_boot) {
        kernel_boot_e82557(boot);
        int rc = netcd_register(netcd_alias);
        kprintf(KLOG_ATTR, "[netcd] register rc=%d\n", rc);
    }
    vfs_register_fs(&iso9660_ops);
    atapi_module_load();
    /* Page owners exist now; failure retains the TVRAM CUI. */
    kcg_module_load();

    if (!netcd_boot) {
        kernel_boot_e82557(boot);
    }
    kernel_mount_children(vfs_devname("/"));

    services_stage = SERVICES_ROOT_READY;
    kprintf(KLOG_ATTR, "[services] ROOT_READY tick=%u\n", tick_count);
    unicode_file_load();
    services_stage = SERVICES_UNICODE;
}
