#include "mode_endpoint.h"
#include "exec_surface.h"

/* Final DISPLAY lease is retired by the switching transaction. A normal
 * release would issue another mode through the legacy restore hook. */
static int restores;
struct gfx2_adapter *gfx2_active(void) { return &adapter; }
int gfx2_head_restore_v1(struct gfx2_adapter *a, u32 head)
{
    restores++;
    return gfx2_mode_set(a->index,head,1,1,11);
}
static int leases=1, releases;
static int change(int reserve_rc)
{
    if (reserve_rc) return reserve_rc;
    if (gfx2_mode_set(0,0,1,2,12)) return 1;
    if (issues!=1 || publications!=1 || adapter.head[0].scan_sid!=12)
        return 2;
    --leases;
    releases++;
    adapter.restore_on_leave=0;
    if (!leases) exec_surface_restore_on_leave();
    return 0;
}
static int trial(void)
{
    adapter.restore_on_leave=1;
    if (change(OS32_ERR_NOSPC)!=OS32_ERR_NOSPC || issues || publications ||
        releases || leases!=1 || !adapter.restore_on_leave) return 2;
    if (change(0)) return 2;
    return restores || leases || releases!=1 || issues!=1 || publications!=1 ? 3 : 0;
}
void _start(void)
{
    int rc=trial();
    __asm__ volatile("int $0x80" :: "a"(1),"b"(rc));
    __builtin_unreachable();
}
