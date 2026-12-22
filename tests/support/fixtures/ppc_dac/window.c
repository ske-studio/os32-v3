#include "dac_window.h"
#include "hwb_window.h"

struct pm_bridge_state *pm_bridge_lookup(int id) { return 0; }
int pm_hwb_window_transfer(u32 pa, u32 width, int little, int store,
                           u32 count, u32 increment, u32 *value) { return 0; }

#define CHECK(x) do { if (!(x)) return __LINE__; } while (0)
int exercise(void)
{
    static struct pm_pci_capture c = {
        .bridges = 2, .functions = 2, .assigned = 2, .ranges = 2,
        .bridge = {{.id=41, .parent=-1}, {.id=42, .parent=0}},
        .range = {{0, 2, 0, 0x80000, 0xa0000000, 0x10000},
                  {1, 2, 2, 0x30000, 0x84000, 0x4000}},
        .function = {{.id=7, .bridge=1, .vendor=0x1234, .device=0x1111},
                     {.id=8, .bridge=1, .vendor=0x1234, .device=0x1111}},
        .assignment = {{0, 0x82021018, 0x31000, 4096},
                       {1, 0x82021918, 0x32000, 4096}}
    };
    u32 pa;
    CHECK(pm_dac_window(&c, 8, &pa) && pa == 0xa0006000);
    CHECK(!pm_dac_window(&c, 0, &pa));
    c.assignment[1].hi = 0x82021910;
    CHECK(!pm_dac_window(&c, 8, &pa));
    c.assignment[1].hi = 0x82021918;
    c.function[1].device++;
    CHECK(!pm_dac_window(&c, 8, &pa));
    c.function[1].device--;
    c.assignment[1].bytes = 2048;
    CHECK(!pm_dac_window(&c, 8, &pa));
    c.assignment[1].bytes = 4096;
    c.assignment[1].hi = 0x81021918;
    CHECK(!pm_dac_window(&c, 8, &pa));
    return 0;
}
__asm__(".global _start\n_start:\n call exercise\n mov %eax,%ebx\n mov $1,%eax\n int $0x80");
