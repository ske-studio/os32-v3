#include "ext2_priv.h"
#include "wall_time.h"

u32 ext2_current_time(void)
{
    return wall_time_now();
}
