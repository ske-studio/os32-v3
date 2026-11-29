#include "../../../lib/mucom88/mucom.h"

int32_t mucom_play_empty(void *state, uint32_t size)
{
    int32_t result = mucom_init(state, size, NULL, 0);
    if (result < 0)
        return result;
    return mucom_next(state, 0, NULL, 0);
}
