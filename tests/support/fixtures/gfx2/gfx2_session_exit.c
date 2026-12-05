#define _start original_start
#include "tests/support/fixtures/gfx2/gfx2_owner_release.c"
#undef _start
#include "tests/support/fixtures/fm_control/check.h"

void _start(void)
{
    reset();
    struct gfx2_surf *s = surface(2, GFX2_POOL_VRAM);
    s->owner = GFX2_OWNER_SCREEN;
    s->flags = GFX2_SF_ALIAS;
    s->staging = (u8 *)1;
    staging_pages = 2;
    fail_unmap = 1;
    check(gfx2_owner_release(&as) == OS32_ERR_IO, "failed staging unmap must report IO");
    check(s->map_as == &as && s->map_npages == 3 && s->staging && !drops,
          "failed staging unmap lost map/AS or staging");
    fail_unmap = 0;
    check(!gfx2_owner_release(&as) && unmaps == 2 && !s->map_as && !s->held_as &&
          !s->staging && !staging_pages && !kept_staging && drops == 1,
          "master retry releases the original alias backing");
    check(!gfx2_owner_release(&as) && unmaps == 2,
          "master retry does not unmap twice");
    for (u32 issued = 0; issued <= 1; issued++) {
        reset();
        s = surface(1, GFX2_POOL_GART);
        struct gfx2_adapter *a = &gfx2_adapters[0];
        a->fence.issued = issued;
        a->fence.completed = issued;
        a->fence.failed_after = issued;
        s->last_read = a->fence.failed_upto = issued + 1;
        a->state = GFX2_AD_LOST_HELD;
        wait_rc = OS32_ERR_STALE;
        check(gfx2_owner_release(&as) == OS32_ERR_IO,
              "failed internal GART reference retains AS");
        gfx2_quarantine_drain(a);
        check(!destroys && owner_pages == 3 && !drops && s->held_as == &as,
              "failed internal GART reference retains PFNs");
        a->state = GFX2_AD_LOST; /* Provider has now confirmed stop. */
        check(!gfx2_owner_release(&as) && s->state == GFX2_ST_FREE &&
              !owner_pages && !s->held_as && destroys == 1, "retire confirmed GART");
    }
    reset();
    s = surface(1, GFX2_POOL_GART);
    s->last_write = 2;
    gfx2_adapters[0].state = GFX2_AD_LOST; /* Failed wait, device confirmed stopped. */
    wait_rc = OS32_ERR_STALE;
    check(!gfx2_owner_release(&as) && !owner_pages && drops == 1 && !restores,
          "confirmed stop retires GART and leaves parent scan alone");
    passed();
}
