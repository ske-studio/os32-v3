/* ======================================================================== */
/*  HELLO.C — OS32 最初の外部プログラム                                     */
/*                                                                          */
/*  KernelAPIを通じてカーネル関数を呼び出すテスト。                          */
/*                                                                          */
/* ======================================================================== */

#include "os32api.h"

int main(int argc, char **argv, KernelAPI *api)
{
    /* コンソールにメッセージ表示 */
    api->kprintf(0xA1, "%s", "=== Hello from external program! ===\n");
    api->kprintf(0xE1, "%s", "  KernelAPI magic: ");
    if (api->magic == 0x4B415049UL) {
        api->kprintf(0xC1, "%s", "KAPI OK\n");
    } else {
        api->kprintf(0x41, "%s", "INVALID!\n");
    }
    api->kprintf(0xE1, "%s", "  API version: ");
    if (api->version >= 1) {
        api->kprintf(0xC1, "%d\n", api->version);
    } else {
        api->kprintf(0x41, "%s", "INVALID!\n");
    }
    api->kprintf(0xA1, "%s", "=== Program done. ===\n");
    return 0;
}
