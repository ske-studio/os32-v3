/* 期待の出所: sys/kern/mm/kmalloc.c の不変条件 2 (アロケータは再入不可)。
 * 確保・返却の途中に tick を入れ、USB の処理が見送られて次の回で走る事を見る。 */
#include "sys/kern/mm/kmalloc.h"
static void in_heap(void);
#undef BLK_MAGIC_USED
#define BLK_MAGIC_USED (in_heap(), 0xA110CA7EUL)
#include "sys/kern/mm/kmalloc.c"
#include "sys/platform/pc98/usb_resident.c"

unsigned input_test_irq;
static tick_fn tick;
static void (*idle)(void);
static int inject, hits, runs, inside;
static u32 arena[256];

static void service(void)
{
    if (inside) runs = 1000;
    runs++;
}
static void in_heap(void)
{
    if (!inject) return;
    inject = 0;
    hits++;
    inside = 1;
    tick();
    inside = 0;
}
void kprintf(u8 attr, const char *fmt, ...) {}
int bootlog_is_active(void) { return 0; }
void pc98_usb_tick_vprintf(u8 attr, const char *fmt, const u32 *args) {}
int tick_register(unsigned int slot, tick_fn fn) { tick = fn; return 0; }
int idle_work_register(void (*fn)(void)) { idle = fn; return 0; }
u32 arch_tick_budget_cnt(u32 us) { return 1; }
u32 tick_budget_cnt(u32 us) { return 1; }
int tick_budget_peek(u32 slot, u32 need) { return 1; }

int probe(void)
{
    kmalloc_init(arena, sizeof(arena));
    if (usb_resident_tick_set(service)) return 1;
    tick();
    if (runs != 1) return 2;
    inject = 1;
    void *p = kmalloc(24);
    if (!p || hits != 1 || runs != 1) return 3;
    tick();
    if (runs != 2) return 4;
    inject = 1;
    kfree(p);
    if (hits != 2 || runs != 2) return 5;
    idle();
    if (runs != 3) return 6;
    tick();
    if (runs != 4 || tick_deny || kmalloc_used()) return 7;
    return 0;
}
