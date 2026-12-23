#include "sys/platform/powermac/nic_gem.h"
#include "sys/net/nic.h"
#include "sys/fs/serialfs/serialfs.h"
#include "sys/kern/kstring.h"
#include "sys/kern/io_work.h"
#include "sys/kern/irq/tick_budget.h"

unsigned model_if = 1;
volatile u32 kctx_irq_depth;
u32 arch_tick_budget_cnt(u32 us) { return us; }
u32 arch_tick_budget_base(void) { return 0; }
u32 arch_tick_budget_elapsed(u32 base) { return 0; }
void link_init(const u8 *mac) {}
int link_dispatch_fg(u32 rx_limit) { return IO_WAIT; }
void console_printf(u8 a, const char *fmt, ...) {}

static int tx(const void *buf, u32 len) { return 0; }
static int rx(void *buf, u32 cap, u32 *len) { return OS32_ERR_AGAIN; }
static void mac(u8 *out) { kmemset(out, 0, 6); }
static u32 credit(void) { return 0; }
static const struct NetNicOps nic_ops = {
    .tx = tx, .rx = rx, .mac = mac, .rx_credit_bytes = credit
};

static void write_text(const char *s)
{
    __asm__ volatile("int $0x80" :: "a"(4), "b"(1), "c"(s), "d"(kstrlen(s)) : "memory");
}

static int check(const char *name, int ok)
{
    write_text(ok ? "OK " : "FAIL ");
    write_text(name);
    write_text("\n");
    return !ok;
}

u32 link_hello_ok;
u8 link_peer_mac[6];

static int model_acquire(const struct NetNicOps **ops)
{
    *ops = &nic_ops;
    return 0;
}
static void model_release(void) {}
static const struct NetAdapter model_adapter = {model_acquire, model_release};
#include "nic_fixture.inc"

static int name_matches(const char *expected)
{
    struct SfsTransportInfo info;
    int rc = sfs_link_describe(0, &info);
    return !rc && !kstrcmp(net_nic_name(), expected) && !kstrcmp(info.nic, expected);
}

int check_names(const char *expected)
{
    int gem = !kstrcmp(expected, "gem");
    int lgy = !kstrcmp(expected, "lgy98");
    int rc = gem ? register_gem() : lgy ? register_lgy() : register_intel();
    if (check("SerialFS NIC single", !rc && !net_start(NET_NIC_AUTO, 0) &&
              name_matches(expected))) return 1;
    net_unbind();
    if (check("SerialFS NIC unbound", name_matches("?"))) return 1;
    if (!lgy) return 0;
    rc = register_intel();
    return check("SerialFS NIC coexistence", !rc && !net_start(NET_NIC_AUTO, 0) &&
                 name_matches("82557"));
}

__asm__(".global _start\n_start:\n push 8(%esp)\n call check_names\n mov %eax,%ebx\n mov $1,%eax\n int $0x80");
