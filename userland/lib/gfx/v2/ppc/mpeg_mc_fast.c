#include "../mpeg_int.h"

int mpeg_fast_have(void)
{
    return 0;
}

int mpeg_mc_fast(u8 *d, u32 ds, const u8 *s, u32 ss, u32 w, u32 h, u32 mode, u32 step)
{
    (void)d; (void)ds; (void)s; (void)ss;
    (void)w; (void)h; (void)mode; (void)step;
    return 0;
}

int mpeg_add_fast(u8 *d, u32 ds, const short res[64], u32 pred)
{
    (void)d; (void)ds; (void)res; (void)pred;
    return 0;
}
