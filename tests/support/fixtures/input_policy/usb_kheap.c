/* 期待の出所: sys/kern/mm/kmalloc.c の不変条件 2 (アロケータは再入不可)。
 * 確保・返却の途中に tick を入れ、USB の処理が見送られて次の回で走る事を見る。 */
#include "sys/kern/mm/kmalloc.h"
static void in_heap(void);
#undef BLK_MAGIC_USED
#define BLK_MAGIC_USED (in_heap(), 0xA110CA7EUL)
#include "sys/kern/mm/kmalloc.c"
#include "sys/dev/usb/usb_shell.c"

unsigned input_test_irq;
static void (*tick)(void);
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
static inline int _irq_enabled(void) { return !input_test_irq; }
int bootlog_is_active(void) { return 1; }
u8 kprintf_attr_to_pc98(u8 attr) { return attr; }
void console_keep(const char *buf, u32 len, u8 color) {}
void console_write(const char *buf, u32 len, u8 color) {}
void shell_print(const char *str, u8 color) {}
void shell_print_utf8(const char *str, u8 color) {}
int usbp_tick_attach(void (*fn)(void)) { tick = fn; return 0; }
int idle_work_register(void (*fn)(void)) { idle = fn; return 0; }
u32 arch_tick_budget_cnt(u32 us) { return 1; }
u32 tick_budget_cnt(u32 us) { return 1; }
int tick_budget_peek(u32 slot, u32 need) { return 1; }

int probe(void)
{
    kmalloc_init(arena, sizeof(arena));
    if (shell_tick_set(service)) return 1;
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
