/* Kernel-owned display state survives service stop and restart. */
#include "display/api.h"

static struct gf4_state display_state = {
    .version = GF4_STATE_VERSION,
    .size = sizeof(struct gf4_state)
};

i32 gf4_state_bind(struct gf4_state **state)
{
    if (!state) return GF4_EINVAL;
    if (*state) return GF4_EBUSY;
    if (display_state.version != GF4_STATE_VERSION ||
        display_state.size != sizeof(struct gf4_state)) return GF4_ESTATE;
    *state = &display_state;
    return GF4_OK;
}
