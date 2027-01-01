/* Cooperative early LAN service; all wire fields are encoded as bytes. */
#include "lan_boot.h"
#include "sys/dev/net/gem/gem.h"
#include "sys/arch/ppc/kernel_boot.h"
#include <stdarg.h>
#include "bootlog.h"
#include "console.h"
#include "kstring.h"
#include "port_service.h"
#include "kprintf.h"
#include "hostfs.h"

#include "sys/net/nic.h"
#include "sys/net/link.h"
#include "sys/net/host_mailbox.h"
#include "rh_observe.h"
#include "kmalloc.h"
#include "os32/os32_kapi_shared.h"
static int link_bound;
static i32 time_handle = -1;
u32 pm_link_time_bytes, pm_link_time_ok;
static void link_diagnostic(void)
{
    const u8 *data;
    if (!link_hello_ok || pm_link_time_ok) return;
    if (time_handle < 0) {
        time_handle = link_host_open("TIME", 4, 0);
        return;
    }
    u32 status;
    i32 rc = link_host_status(time_handle, &status, 0, 0);
    if (rc == OS32_ERR_AGAIN) return;
    i32 n = rc ? rc : status == 200 ?
        link_host_read_stage(time_handle, 64, &data, 0) : OS32_ERR_IO;
    if (n > 0) pm_link_time_bytes += (u32)n;
    if (n <= 0 && n != OS32_ERR_AGAIN) {
        pm_link_time_ok = !n && pm_link_time_bytes != 0;
        (void)link_host_close(time_handle, 0);
        time_handle = -1;
        if (!pm_link_time_ok) pm_link_time_bytes = 0;
    }
}

enum service_state { OFF = 0, RESETTING = 1, PREPARE = 2, PUBLISH = 3,
                     PHY_WAIT = 4, RUNNING = 5, QUARANTINED = 6 };
static struct {
    enum service_state state;
    struct gem g;
    const struct pm_gmac_boot *boot;
    u8 enabling;
    u64 poll_at, phy_retry_at;
} s;
static struct GemWhere where = { pm_lan_running_gem };
static const struct NicDriver *drv;
static const struct GemOps *gem;

static void (*phy_notify)(const struct gem_phy_sample *, int);
static struct gem_phy_sample phy_sample;
static int phy_rc;
static u8 rh_logged;
static u32 phy_waits;
void pm_lan_phy_observer(void (*notify)(const struct gem_phy_sample *, int))
{ phy_notify = notify; }
/* 画面に出すのは起動の間だけ。後から線がつながっても、打っている行に割り込まない。
 * 失敗は、打つ行の無いリモートシェルの待ち受け中にも出す。 */
static int failed;
static void progress_write(const char *buf, u32 len, u8 attr)
{
    int booting = bootlog_is_active();
    if (!booting) pm_link_log_append(buf, len);
    if (booting || (failed && rshell_active)) console_write(buf, len, attr);
    else if (rshell_active || boot_serial_mirror) while (len--) port_putchar(*buf++);
}
#define KPRINTF_WRITE progress_write
#define KPRINTF_PRINT(str, attr) progress_write(str, kstrlen(str), attr)
#define KPRINTF_PRINT_UTF8 KPRINTF_PRINT
#define KPRINTF_VNAME lan_progress_vprintf
#define KPRINTF_NAME lan_progress
#include "sys/kern/kprintf_format.inc"
#define lan_failure(...) do { failed = 1; lan_progress(__VA_ARGS__); failed = 0; } while (0)

static void rh_log(void)
{
    if (rh_logged) return;
    rh_logged = 1;
    const struct pm_gmac_rh_sample *q = pm_gmac_rh_sample();
    if (q->valid)
        lan_progress(KLOG_ATTR, "[gem] quiesce command=%x tx=%u rx=%u\n", q->command, q->tx_enable, q->rx_enable);
    lan_progress(KLOG_ATTR, "[gem] phy port=%u addr=%u id1=%x id2=%x bmsr=%x rc=%d\n",
            phy_sample.port, phy_sample.addr, phy_sample.id1, phy_sample.id2, phy_sample.bmsr, phy_rc);
}
/* Once per start: a cable that stays out must not fill the log. */
static void phy_wait_log(int code)
{
    if (phy_waits++) return;
    struct gem_phy_sample p;
    int rc = gem->phy_sample(&s.g, &p);
    if (rc != GEM_EUNSUPPORTED)
        lan_failure(KLOG_ATTR, "[lan] phy wait code=%d seen=%u bmcr=%x bmsr=%x anar=%x anlpar=%x gtcr=%x gtsr=%x rc=%d\n",
                code, s.g.phy_partner, p.bmcr, p.bmsr, p.anar, p.anlpar, p.gtcr, p.gtsr, rc);
}
static void off(int code)
{
    s.state = OFF;
    lan_failure(KLOG_ATTR, "[lan] off code=%d\n", code);
}
static void reset(void)
{
    if (s.g.state != GEM_STATE_RESETTING) gem->enter_reset(&s.g);
    s.state = RESETTING;
}
int pm_lan_start(const struct pm_gmac_boot *boot)
{
    const struct pm_gmac_rh_sample *q = pm_gmac_rh_sample();
    if (q->clock_rc) {
        kprintf(KLOG_ATTR, "[gem] clock rc=%d\n", q->clock_rc);
        off(q->clock_rc); return q->clock_rc;
    }
    struct pm_pci pci = {boot->bus_first, boot->bus_last, boot->bdf,
                         pm_bridge_lookup(boot->root_node)};
    u32 id, command;
    int r;
    if (boot->vendor_device != 0x0021106bu ||
        pm_pci_read32(&pci, boot->bdf, 0, &id) || id != boot->vendor_device ||
        pm_pci_access(&pci, boot->bdf, 4, 2, 0, &command) || (command & 4)) {
        off(LAN_ENODEV); return LAN_ENODEV;
    }
    rh_logged = phy_waits = 0;
    s.boot = boot;
    pm_hfs_bind_peer(boot->peer_mac);
    r = pm_lan_gem_io(boot, &s.g.io);
    if (r != LAN_OK) { off(r); return r; }
    drv = gem_driver_get(&where);
    if (!drv) { off(LAN_ENODEV); return LAN_ENODEV; }
    gem = drv->dev;
    gem->enter_reset(&s.g); s.state = RESETTING;
    lan_progress(KLOG_ATTR, "[lan] state=%u link=%u\n", (u32)s.state, 0u);
    return LAN_OK;
}
void pm_lan_poll(u64 now)
{
    enum service_state before = s.state;
    struct gem_dma dma;
    int r = GEM_AGAIN;
    if (s.state == OFF || s.state == QUARANTINED) return;
    if (s.poll_at && now < s.poll_at) return;
    s.poll_at = now + s.g.io.tb_hz / 1000u + (s.g.io.tb_hz % 1000u != 0);
    switch (s.state) {
    case RESETTING:
        r = gem->reset_step(&s.g, now);
        if (r == GEM_OK) {
            s.g.ring_prepare_step = s.g.ring_cursor = s.g.ring_publish_step = s.g.rx_head = 0;
            r = gem->mif_init(&s.g);
            phy_sample = (struct gem_phy_sample){.port=s.g.phy_port, .addr=s.g.phy_addr,
                                                .id1=s.g.phy_id1, .id2=s.g.phy_id2};
            phy_rc = r;
            if (r == GEM_OK) phy_rc = gem->phy_sample(&s.g, &phy_sample);
            if (phy_notify) phy_notify(&phy_sample, phy_rc);
            rh_log();
            if (r == GEM_OK) s.state = PREPARE;
        }
        break;
    case PREPARE:
        r = pm_gmac_dma_init(s.boot, &dma);
        if (r == GEM_OK) r = gem->ring_prepare(&s.g, &dma);
        if (r == GEM_OK) r = gem->mac_init(&s.g, s.boot->mac);
        if (r == GEM_OK) s.state = PUBLISH;
        break;
    case PUBLISH:
        r = gem->ring_publish(&s.g);
        if (r == GEM_OK) { s.g.step = 0; s.enabling = 0; s.phy_retry_at = 0; s.state = PHY_WAIT; }
        break;
    case PHY_WAIT:
        if (!s.enabling && now >= s.phy_retry_at) {
            r = gem->phy_step(&s.g, now);
            if (r == GEM_OK) s.enabling = 1;
            else if (r < 0 && r != GEM_EUNSUPPORTED) {
                phy_wait_log(r);
                s.phy_retry_at = now + s.g.io.tb_hz; r = GEM_AGAIN;
            }
        }
        if (s.enabling) {
            r = gem->mac_enable_step(&s.g, now);
            if (r == GEM_OK) {
                lan_progress(KLOG_ATTR, "[gem] link speed=%u duplex=%s anlpar=%x gtsr=%x waits=%u\n",
                             s.g.link_speed, s.g.link_fdx ? "full" : "half",
                             s.g.phy_sample.anlpar, s.g.phy_sample.gtsr, phy_waits);
                phy_waits = 0;
                s.state = RUNNING; s.phy_retry_at = now + s.g.io.tb_hz;
            }
        }
        break;
    case RUNNING:
        if (!pm_lan_running_gem(0)) {
            if (link_bound) net_unbind();
            link_bound = 0;
            gem_record_gigabit_result(&s.g, now);
            reset();
            break;
        }
        if (now >= s.phy_retry_at) {
            s.phy_retry_at = now + s.g.io.tb_hz;
            if (gem->phy_step(&s.g, now) < 0) {
                s.g.step = 0;
                (void)gem->mac_enable_step(&s.g, now);
                s.enabling = 0;
                s.phy_retry_at = 0;
                s.state = PHY_WAIT;
                break;
            }
        }
        if (!link_bound) {
            r = host_mailbox_init();
            if (!r) r = net_adapter_register_named(drv->name, drv->priority, drv->adapter, 0);
            if (!r) r = net_start(drv->name, pm_hfs_link_allowed_peer());
            if (r) { off(r); return; }
            link_bound = 1;
            lan_progress(KLOG_ATTR, "[link] heap used=%u\n", kmalloc_used());
        }
        if (link_hello_ok) pm_rh_stage(PM_RH_LINK_HELLO_ESTABLISHED);
        link_diagnostic();
        pm_link_log_poll();
        r = GEM_AGAIN;
        break;
    default: break;
    }
    if (r < 0) {
        if (s.g.state == GEM_STATE_QUARANTINED) s.state = QUARANTINED;
        else { off(r); return; }
    }
    if (s.state != before)
        lan_progress(KLOG_ATTR, "[lan] state=%u link=%u\n", (u32)s.state, (u32)(s.state == RUNNING));
}

/* This query never advances the service. */
struct gem *pm_lan_running_gem(u8 mac[6])
{
    if (s.state != RUNNING || s.g.state != GEM_STATE_READY) return 0;
    if (mac) for (u32 i = 0; i < 6; i++) mac[i] = s.boot->mac[i];
    return &s.g;
}
