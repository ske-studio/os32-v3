/* RAGE128_PC98_DESIGN §2: PC-98 side of the Rage 128 driver. Build only. */
#include "sys/dev/video/rage128/rage128_module.h"
#include "os32_kapi_shared.h"

int pc98_rage128_load(void);

/* STUB(rage-attach): sys_time_now を µs で返す */
static u32 now_us(void) { return 0; }

/* STUB(rage-attach): now_us で us だけ待つ */
static void udelay(u32 us) { (void)us; }

/* STUB(rage-attach): PCI の command の bit 2 を書き、読み戻して確かめる */
static int bus_master(int on) { (void)on; return OS32_ERR_IO; }

static struct rage128_context ctx = {
    .now_us = now_us, .udelay = udelay, .bus_master = bus_master
};

/* STUB(rage-attach): カードを探して窓・輪・IRQ を ctx に入れ、rage128_module_load を呼ぶ */
int pc98_rage128_load(void) { (void)ctx; return -1; }
