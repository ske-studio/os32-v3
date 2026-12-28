#include "kernel_start.h"
#include "arch_io.h"
#include "boot_fsck.h"
#include "boot_usr.h"
#include "bootlog.h"
#include "clock_source.h"
#include "console_attr.h"
#include "dev_name.h"
#include "exec.h"
#include "fd_redirect.h"
#include "idle_work.h"
#include "irq.h"
#include "kernel_mount_children.h"
#include "kmalloc.h"
#include "kprintf.h"
#include "kselftest.h"
#include "legacy_guest.h"
#include "machcfg_contract.h"
#include "memory_boot.h"
#include "kdebug_resident_contract.h"
#include "paging.h"
#include "path.h"
#include "pgalloc.h"
#include "pipe_buffer.h"
#include "platform_boot.h"
#include "platform_memory.h"
#include "shell_loop.h"
#include "shlib.h"
#include "shm.h"
#include "soft_opna_contract.h"
#include "sqlite_engine.h"
#include "sys.h"
#include "unicode_file.h"
#include "wall_time.h"

static int interrupts_enabled;

/* 画面とログの両方に出す。PC-98 の kprintf は console_printf の別名なので 1 回。 */
#define BOOT_SAY(color, ...) do { \
    console_printf(color, __VA_ARGS__); \
    if (kprintf != console_printf) kprintf(KLOG_ATTR, __VA_ARGS__); \
} while (0)

static void boot_stage(const char *name)
{
    BOOT_SAY(KLOG_ATTR, "[boot] %s\n", name);
}

void boot_stop(const char *why)
{
    BOOT_SAY(TATTR_RED, "FATAL: %s\n", why);
    if (interrupts_enabled)
        for (;;) idle_wait_step();
    for (;;) _stop();
}

static void boot_heap_init(void)
{
    u32 heap_pfn;
    if (PLATFORM_KHEAP_ARENA_BYTES &&
        pgalloc_alloc_n_owner(LEDGER_OWNER_BOOT, PLATFORM_KHEAP_ARENA_BYTES / PAGE_SIZE,
            MEM_POOL_BASE / PAGE_SIZE, pgalloc_limit_pfn(), LEDGER_TOP_DOWN, &heap_pfn))
        kmalloc_init(P2V(heap_pfn * PAGE_SIZE), PLATFORM_KHEAP_ARENA_BYTES);
    else
        kmalloc_init((void *)KHEAP_BASE, KHEAP_SIZE);
}

void kernel_start(u32 mem_kb)
{
    machcfg_begin(platform_machcfg_seed());
    /* 1 メモリ (割り込み禁止) */
    boot_stage("memory");
    if (!memory_boot_init(mem_kb)) boot_stop("memory setup failed");
    platform_boot_reserve();
    shm_init();
    exec_kapi_init();
    if (ring3_trampoline_init() || paging_boot_user_shared(exec_tramp_page_addr(), 2))
        boot_stop("shared user page failed");
    boot_heap_init();
    /* 2 割り込みと時計 */
    boot_stage("clock");
    platform_boot_irq_controller();
    irq_topology_check();
    if (platform_clock_init(TICK_IRQ_HZ)) boot_stop("clock failed");
    _enable();                           /* 割り込みを許可するのはここだけ */
    interrupts_enabled = 1;
    /* 3 装置と root → `/` が読める */
    boot_stage("devices");
    path_init();
    path_set_device_validator(dev_name_present);
    wall_time_start();
    int rc = platform_boot_devices();
    if (rc) {
        BOOT_SAY(KLOG_ATTR, "root: rc=%d\n", rc);
        boot_stop("root mount failed");
    }
    machcfg_load_root();
    /* 4 root の後 */
    boot_stage("root");
    legacy_init();
    kdebug_load();
    if (kdebug.state == KDEBUG_RUNNING) kdebug.ops.selftest_run();
    else kselftest_skipped();
    platform_boot_root_ready();
    kernel_mount_children(vfs_devname("/"));
    unicode_file_load();
    /* 5 画面と exec */
    boot_stage("display");
    fd_redirect_init();
    pipe_buffer_init();
    platform_boot_display();
    exec_init();
    /* 6 周辺 */
    boot_stage("peripherals");
    platform_boot_peripherals();
    soft_opna_register();
    /* 7 サービス */
    boot_stage("services");
    boot_root_check();
    boot_usr_mount();
    services_boot();
    platform_boot_finish();
    shlib_init();
    wall_time_rebase_rtc();
    idle_work_run();
    bootlog_save();
    /* 8 シェル (戻らない) */
    shell_loop_run(&platform_shell_ops);
    for (;;) _halt();
}
