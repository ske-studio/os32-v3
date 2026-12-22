#include "host_mailbox.h"
#include "e82557_dma_layout.h"
#include "pcm_cs4231.h"
#include "sys/dev/video/geforce/command.h"

/* Borrowed by the resident client for the rest of boot, never stack storage. */
static SfsLan boot_sfs_lan;

static int boot_sfs_describe(void *ctx, struct SfsTransportInfo *out)
{
    const SfsLan *lan = ctx;
    out->nic = net_nic_name();
    out->peer_valid = lan->linked || lan->peer_fixed;
    for (unsigned i = 0; i < sizeof(out->peer); i++)
        out->peer[i] = out->peer_valid ? lan->peer[i] : 0;
    return 0;
}

static u32 boot_sfs_now(void *ctx)
{
    (void)ctx;
    return tick_count;
}

static void boot_sfs_idle(void *ctx)
{
    (void)ctx;
    _halt();
}

static int boot_sfs_can_wait(void *ctx)
{
    (void)ctx;
    return _irq_enabled();
}

static const SfsIo boot_sfs_clock = {
    .now = boot_sfs_now, .idle = boot_sfs_idle, .can_wait = boot_sfs_can_wait, .cancel = 0
};

static void kernel_boot_hostsvc(struct boot_context *boot)
{
    char peer[32]; /* Detect overlong MACs, as in serialfs_session.c. */
    int enabled = sysconfig_get_int(SYS_NETCD_CFG, "SFS_LAN", 0) == 1;
    int have_peer = sysconfig_get_str(SYS_NETCD_CFG, "SFS_LAN_PEER",
                                     peer, sizeof(peer)) > 0;
    if (!enabled && !have_peer) return;

    /* Use lan.mod's existing MAC parser for both consumers. No HELLO here. */
    if (!have_peer) peer[0] = '\0';
    int rc = sfs_lan_set_peer(&boot_sfs_lan, peer);
    if (rc) {
        kprintf(KLOG_ATTR, "[hostsvc] invalid/unavailable SFS_LAN_PEER rc=%d\n", rc);
        return;
    }
    /* Register LGY too before AUTO chooses. Without network configuration its
     * original, later boot point remains unchanged. */
    boot_platform_run(BOOT_NIC_LEGACY, boot);
    boot_legacy_started = 1;
    /* Preserve the loader's handshake when AUTO and peer are unchanged.
     * A different binding can still be replaced before users are published. */
    const u8 *net_peer = have_peer ? boot_sfs_lan.peer : 0;
    rc = net_start(NET_NIC_AUTO, net_peer);
    if (rc == OS32_ERR_BUSY) {
        net_unbind();
        rc = net_start(NET_NIC_AUTO, net_peer);
    }
    if (rc) {
        net_start(NET_NIC_AUTO, 0);
    }
    if (!rc && enabled) {
        sfs_lan_init(&boot_sfs_lan, 0, &boot_sfs_clock, 0);
        rc = sfs_lan_set_peer(&boot_sfs_lan, peer);
        if (!rc) {
            const struct SfsPersistentConfig cfg = {
                .io = &sfs_lan_io, .io_ctx = &boot_sfs_lan, .lan_enabled = 1,
                .describe = boot_sfs_describe
            };
            rc = sfs_persistent_start(&cfg);
        }
    }
    kprintf(KLOG_ATTR, "[hostsvc] start rc=%d\n", rc);
}

static void kernel_boot_lan(struct boot_context *boot)
{
    /* Allocate notification storage before either NIC can start link ticks. */
    int rc = host_mailbox_init();
    if (rc) kprintf(KLOG_ATTR, "[hostsvc] mailbox init rc=%d\n", rc);
    boot_platform_run(BOOT_PCI_RESOURCES, boot);
    if (memory_boot_dma_available()) {
        lan_module_load();
    }
    lan_module_pci_bind_fallback();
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

    /* 物理ページフレームアロケータ初期化 (paging_initの後) */
    if (!memory_boot_init(mem_kb)) {
        kprintf(KLOG_ATTR, "[MEM] bootstrap/stage failed; boot halted\n");
        for (;;) { _stop(); }
    }

    /* 共有メモリ初期化 (ガードページ設定 + R/W設定) */
    shm_init();
    exec_kapi_init();
    if (ring3_trampoline_init() || paging_boot_user_shared(exec_tramp_page_addr(), 2) != 0) {
        kprintf(KLOG_ATTR, "[MEM] shared USER boot failed; boot halted\n");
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
    legacy_init(); /* Core facades are ready before kdebug selftests. */
    kdebug_load();
    if (kdebug.state == KDEBUG_RUNNING) kdebug.ops.selftest_run();
    else kselftest_skipped();

    /* POST_ROOT: the loader needs root, paging and the page ledger. CD is
     * independent of services_boot, so MINIMAL/SQLITE_ONLY can read packages. */
    char netcd_alias[64];
    int netcd_boot = sysconfig_get_str(SYS_NETCD_CFG, "NETCD",
                                      netcd_alias, sizeof(netcd_alias)) > 0;
    if (netcd_boot) {
        kernel_boot_lan(boot);
        int rc = lan_module_netcd_register(netcd_alias);
        kprintf(KLOG_ATTR, "[netcd] register rc=%d\n", rc);
    }
    cd_module_load();
    /* Page owners exist now; failure retains the TVRAM CUI. */
    kcg_module_load();
    kernel_mount_children(boot->root_dev);

    services_stage = SERVICES_ROOT_READY;
    kprintf(KLOG_ATTR, "[services] ROOT_READY tick=%u\n", tick_count);
    unicode_file_load();
    services_stage = SERVICES_UNICODE;

    if (!netcd_boot) {
        kernel_boot_lan(boot);
    }
}
