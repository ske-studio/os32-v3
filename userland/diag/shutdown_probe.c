/* Run in GUI while another app owns the display. Do not claim/init graphics. */
#include "os32api.h"
#include <string.h>

int main(int argc, char **argv, KernelAPI *api)
{
    OS32_SurfaceQueryResult before, after;
    u32 app, owner, generation;
    int screen_owner, fails;
    (void)argc; (void)argv;
    if (api->caller_identity(&app, &owner, &generation) != 0) {
        api->kprintf(ATTR_RED, "shutdown_probe: FAIL (precondition caller_identity)\n");
        return 1;
    }
    GFX2_AdapterInfo info;
    GFX2_SessionInfo session;
    int a, count = api->gfx2_adapter_count();
    for (a = 0; a < count; ++a)
        if (!api->gfx2_adapter_info(a, &info) && (info.flags & GFX2_AF_ACTIVE)) break;
    if (a >= count || api->gfx2_session_info(a, &session)) return 1;
    screen_owner = (int)session.owner_app;
    if (screen_owner == (int)app || screen_owner < 0) {
        api->kprintf(ATTR_RED, "shutdown_probe: FAIL (precondition requires another screen owner)\n");
        return 1;
    }
    memset(&before, 0, sizeof(before));
    memset(&after, 0, sizeof(after));
    if (api->surface_query(OS32_SURFACE_CLIENT, &before) != 0) {
        api->kprintf(ATTR_RED, "shutdown_probe: FAIL (precondition surface_query)\n");
        return 1;
    }
    if (!before.count) {
        api->kprintf(ATTR_RED, "shutdown_probe: FAIL (precondition count 0)\n");
        return 1;
    }
    int rc = api->gfx2_display_leave(a);
    fails = rc != OS32_ERR_INVAL ||
            api->gfx2_session_info(a, &session) != 0 ||
            (int)session.owner_app != screen_owner ||
            api->surface_query(OS32_SURFACE_CLIENT, &after) != 0 ||
            memcmp(&before, &after, sizeof(before)) != 0;
    api->kprintf(fails ? ATTR_RED : ATTR_GREEN, "shutdown_probe: %s\n",
                 fails ? "FAIL" : "PASS");
    return fails ? 1 : 0;
}
