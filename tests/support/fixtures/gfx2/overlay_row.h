/* D5 §5: a retained white YUY2 pixel over an already confirmed base. */
#include "overlay.h"
#include "layer_private.h"

static int white_overlay(struct layer_head *h, int x, int y, const u8 *pixel)
{
    static const u8 pair[] = {235, 128, 235, 128};
    GXRect box = {x,y,1,1};
    struct overlay_state s = {
        .image = {.fmt=1,.w=1,.h=1,.n=1,.snapshot={pair},.pitch={4}},
        .blit = {.src={0,0,1,1},.target=box,.op=3,.filter=1}
    };
    struct layer_colors colors = {.count=16,.logical={[7]=0xffffff}};
    u8 before[4];
    for (u32 i=0; i<h->cpp; ++i) before[i]=pixel[i];
    h->current[0] = (struct layer_candidate){.visible=1,.how=GFX2_HOW_SW,
        .box=box,.video=&s.image,.colors=&colors};
    int ok = !layer_repaint(h,&box);
    for (u32 i=0; i<h->cpp; ++i)
        if (i<3 && pixel[i] != (h->cpp==1 ? 7 : 255)) ok=0;
    h->current[0] = (struct layer_candidate){0};
    if (layer_repaint(h,&box)) return 0;
    for (u32 i=0; i<h->cpp; ++i) if (pixel[i]!=before[i]) return 0;
    return ok;
}
