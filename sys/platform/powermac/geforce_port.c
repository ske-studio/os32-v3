#include "platform_gf.h"

/* STUB(gf-attach): 表示をカードへ切り替える */
int gfp_route_to_card(void)
{
    return -1;
}

/* STUB(gf-attach): 表示を本体へ戻す */
int gfp_route_to_host(void)
{
    return -1;
}

/* STUB(gf-attach): 表示経路を確認する */
int gfp_route_check(void)
{
    return -1;
}

/* STUB(gf-attach): 本体の表示経路を選ぶ */
int gfp_route_select_host(void)
{
    return -1;
}

/* STUB(gf-attach): コンソールの安全状態を設定する */
void gfp_console_safe(int on)
{
}

/* STUB(gf-attach): 本体への復帰を確認する */
int gfp_route_safe(void)
{
    return 0;
}

/* STUB(gf-attach): BAR をマップする */
int gfp_map(u32 phys, u32 bytes, volatile u8 **va)
{
    return -1;
}

/* STUB(gf-attach): BAR のマップを解除する */
int gfp_unmap(volatile u8 *va, u32 bytes)
{
    return -1;
}

/* STUB(gf-attach): 起動時に表示資源を予約する */
int pm_geforce_reserve(int pref)
{
    return -1;
}
