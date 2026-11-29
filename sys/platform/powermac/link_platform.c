/* PowerMac link boundary: DEC and FG1 idle_work_run points drive the shared NIC/link
 * (waits, syscall entry, after net_tx; foreground link progress at most once/ms, RX-active poll every pass). */
#include "sys/hal/net/link_platform.h"
#include "kernel_tick.h"
#include "sys/kern/idle_work.h"
#include "sys/kern/irq/tick.h"
#include "arch_io.h"

/* Same position as PC98_TICK_LINK; USB occupies slot zero on PowerMac.
 * tick_dispatch owns the shared budget; link_tick keeps its bounded TX loop. */
enum { PM_TICK_LINK = 4 };
static int idle_running;

/* tick_clock_config が DEC を論理 100Hz の jiffy (10ms) に変換する。 */
u32 link_platform_now(void) { return tick_count; }
u32 link_platform_lock(void) { return ppc_irq_save(); }
void link_platform_unlock(u32 saved) { ppc_irq_restore(saved); }

void link_platform_idle(void)
{
    if (idle_running) return;
    /* Boot-time link selftests may enter with interrupts disabled. */
    if (!_irq_enabled()) {
        _idle();
        return;
    }
    idle_running = 1;
    idle_wait_step();
    idle_running = 0;
}

/* The NIC owns registration lifetime and supplies net_jiffy at bind. */
int link_platform_tick_register(void (*fn)(void))
{
    return tick_register(PM_TICK_LINK, fn);
}

#if KBOOT_SH
#include "sys/platform/powermac/link_platform.h"
#include "lan_boot.h"
#include "ppc_oea.h"
#include <stdbool.h>
#include "usb_boot.h"
#include "platform_hwb_session.h"
#if PLATFORM_HWB_SESSION
#include "remote_control.h"
void ring3_abort_request(void);

/* Link-SH owns the PPC control mailbox. Link NOTIFY validates the peer,
 * generation and sequence before queueing a terminal notification. */
static u32 terminal_generation;

void link_platform_session(u32 generation)
{
    HostNotice notice;
    terminal_generation = generation;
    /* A reconnect may reuse the generation. Drain its old control queue
     * before NOTIFY reception resumes in the newly established session. */
    while (generation && !host_mailbox_stage(generation, REMOTE_SVC_PPC_DIAG, &notice))
        host_mailbox_commit(generation, notice.serial);
}

static void terminal_receive(void)
{
    struct HostAlive alive;
    HostNotice notice;
    host_alive_snapshot(&alive);
    if (!link_hello_ok || !alive.valid || alive.host_generation != terminal_generation ||
        host_mailbox_stage(alive.host_generation, REMOTE_SVC_PPC_DIAG, &notice))
        return;
    host_mailbox_commit(alive.host_generation, notice.serial);
    if (notice.kind == REMOTE_NOTIFY_HW_STOP && notice.length == 1 &&
        notice.data[0] == 3 && resident_cui_hw_active())
        ring3_abort_request();
}
#endif

static bool lan_enabled, usb_enabled;

void pm_link_enable_lan(void) { lan_enabled = true; }
void pm_link_enable_usb(void) { usb_enabled = true; }

void pm_link_service_once(void)
{
    static int running;

    if (running) return;
    running = 1;
    if (usb_enabled) pm_usb_poll();
    if (lan_enabled) {
        pm_lan_poll(ppc_read_tb64());
#if PLATFORM_HWB_SESSION
        u32 saved = link_platform_lock();
        terminal_receive();
        link_platform_unlock(saved);
#endif
    }
    running = 0;
}
#endif
