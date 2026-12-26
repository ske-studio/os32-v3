#include "os32_kapi_slots.h"
/* KAPI_CAPACITY_V89_DESIGN sections 1 and 4. Read the published wire offsets. */
#include "os32api.h"
#include "os32_gfx2_draw.h"
#include <stdio.h>

int main(int argc, char **argv, KernelAPI *api)
{
    volatile const u32 *table = (volatile const u32 *)api;
    char line[96];
    if (argc == 2 && argv[1][0] == 'l') {
        int (*last)(void) = (int (*)(void))table[KAPI_FN_TABLE_FIRST + KAPI_FUNC_COUNT - 1];
        /* The fixture returns a sentinel after the real range check. */
        return last() == 0x763839 ? 0 : 1;
    }
    if (argc == 2) {
        unsigned slot = argv[1][0] == 'a' ? KAPI_FUNC_COUNT : KAPI_FUNC_CAPACITY - 1;
        int (*reserved)(void) = (int (*)(void))table[KAPI_FN_TABLE_FIRST + slot];
        int result = reserved();
        snprintf(line, sizeof(line), "V89 slot=%u result=%d\n", slot, result);
        for (char *p = line; *p; ++p) api->shell_putchar(*p, ATTR_WHITE);
        return 1; /* The range check should terminate this child. */
    }
    u32 base = (u32)api;
    const char *error = 0;
    for (unsigned slot = 0; slot < KAPI_FUNC_CAPACITY; ++slot) {
        u32 entry = base + 0x1000 + 8 * slot;
        /* sys_ls publishes its private shim instead of the ordinary stub. */
        u32 target = slot == KAPI_SLOT_SYS_LS ? base + 0x1c00 : entry;
        if (table[KAPI_FN_TABLE_FIRST + slot] != target) { error = "stub entry"; break; }
        volatile const u32 *stub = (volatile const u32 *)entry;
        if (stub[0] != (0x38000000u | slot)) { error = "stub immediate"; break; }
        if (stub[1] != (0x48000000u | ((base + 0x1c08) - (entry + 4)))) {
            error = "stub branch";
            break;
        }
    }
    if (!error && table[0x1c08 / 4] != 0x44000002u) error = "common sc";
    if (error) {
        while (*error) api->shell_putchar(*error++, ATTR_WHITE);
        api->shell_putchar('\n', ATTR_WHITE);
        return 1;
    }
    GX *g;
    if (gfx2_draw_enter(0, &g)) return 1;
    int result = api->io_pump(0);
    snprintf(line, sizeof(line), "V89 return=%d heap=%u shm=%u\n",
             result, (unsigned)table[KAPI_DATA_IDX_SBRK_HEAP_LIMIT], (unsigned)table[KAPI_DATA_IDX_SHM_BASE]);
    for (char *p = line; *p; ++p) api->shell_putchar(*p, ATTR_WHITE);
    return gfx2_draw_close(g);
}
