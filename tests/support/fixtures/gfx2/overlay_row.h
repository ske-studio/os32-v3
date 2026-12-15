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
    struct layer_candidate previous = h->current[0];
    h->current[0] = (struct layer_candidate){.visible=1,.how=GFX2_HOW_SW,
        .box=box,.video=&s.image,.colors=&colors};
    int ok = !layer_repaint(h,&box);
    for (u32 i=0; i<h->cpp; ++i)
        if (i<3 && pixel[i] != (h->cpp==1 ? 7 : 255)) ok=0;
    h->current[0] = previous;
    if (layer_repaint(h,&box)) return 0;
    for (u32 i=0; i<h->cpp; ++i) if (pixel[i]!=before[i]) return 0;
    return ok;
}

#ifdef MODE_LAYERS
/* D5 §2.2. Count calls across the HAL boundary, including empty heads. */
static unsigned reevaluations;
static struct layer_head *reevaluated;
int __real_layer_reeval(struct layer_head *, u32);
int __wrap_layer_reeval(struct layer_head *h, u32 dl)
{
    ++reevaluations;
    reevaluated = h;
    return __real_layer_reeval(h, dl);
}

static int mode_entry(u32 a, u32 sid, int power)
{
    struct gfx2_binding *b = &gfx2_active()->head[0].binding;
    struct layer_head *old = b->layers;
    if (!old || !b->alias) return 0;
    reevaluations = 0;
    if (gfx2_mode_set(a, 0, 1, ~0u, sid) != OS32_ERR_INVAL ||
        reevaluations || old != b->layers) return 0;
    if (!power)
        return gfx2_dpms(a, 0, GFX2_DPMS_OFF) == OS32_ERR_NOSYS && !reevaluations;
    return !gfx2_dpms(a, 0, GFX2_DPMS_OFF) && reevaluations == 1 && reevaluated == old &&
           !gfx2_dpms(a, 0, GFX2_DPMS_ON) && reevaluations == 2 && reevaluated == old;
}

static int edge_video(struct layer_head *h, GXRect target)
{
    static const u8 pair[] = {235,128,235,128};
    static struct overlay_state video;
    video = (struct overlay_state){
        .image={.fmt=1,.w=1,.h=1,.n=1,.snapshot={pair},.pitch={4}},
        .blit={.src={0,0,1,1},.target=target,.op=3,.filter=1}
    };
    struct layer_candidate c = {.visible=1,.box=target,.params.target=target,.video=&video.image};
    return layer_set(h, 0, &c, GFX2_MODESET_DL);
}
#endif
