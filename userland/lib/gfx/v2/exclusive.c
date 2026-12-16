#include "gx_internal.h"

int gx_exclusive(const GX *g)
{
    return g && g->owner && g->owner->pc98;
}

int gx_screen_busy(const GXSurface *s)
{
    return s && s->screen && gx_exclusive(s->gx);
}
