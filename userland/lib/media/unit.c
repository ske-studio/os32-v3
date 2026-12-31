#include "media_int.h"

int media_unit(MStream *s, MUnit *u)
{
    MQueue *q = &s->q;
    if (q->r == q->w) return q->eof ? 2 : 0;
    *u = (MUnit){.p = q->base + q->r, .n = q->w - q->r, .pts = q->mk[q->mr].pts};
    return 1;
}
