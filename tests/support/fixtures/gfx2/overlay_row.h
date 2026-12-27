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
static int (*power_ready)(unsigned);
static int power_order;
static struct layer_head *reevaluated;
int __real_layer_reeval(struct layer_head *, u32);
int __wrap_layer_reeval(struct layer_head *h, u32 dl)
{
    if (power_ready && !power_ready(reevaluations)) power_order = 0;
    ++reevaluations;
    reevaluated = h;
    return __real_layer_reeval(h, dl);
}

#include "extended.h"
#include "paging.h"
#include "kstring.h"

#if defined(GF_PRODUCTION_MODULE) || defined(OF_ROW)
int check_caller_read_range(const struct caller_access *c, const void *src, u32 len)
{
    return c->origin == CALLER_TRUSTED && src != NULL;
}
#endif

/* D5 §5. Use one nearly opaque red texel and a white YUY2 pair. The two
 * nearest colors exchange indices, even though both RGBs stay fixed. */
static int send_overlay(struct gfx2_adapter *dev, const GFX2_ExtHeader *cmd)
{
    struct gfx2_ext_caller caller = {0};
    struct gfx2_caller c;
    if (gfx2_caller_get(&c)) return -1;
#if defined(GF_PRODUCTION_MODULE) || defined(OF_ROW)
    caller.access.origin = CALLER_TRUSTED;
    caller.access.app_id = c.app_id;
    caller.access.owner = c.owner;
    caller.access.as = c.as;
#else
    caller.access = (struct caller_access){CALLER_TRUSTED, c.app_id, NULL,
                                           paging_kernel_pd_phys(), LEDGER_OWNER_GSHELL, 0};
#endif
    return gfx2_extended_for(&caller, dev->index, dev->gen, cmd);
}

typedef unsigned (*row_pixel)(void *, int);
static unsigned packed_pixel(void *row, int x) { return ((u8 *)row)[x]; }

static int base_pair(struct layer_head *h, int x, int y, unsigned left, unsigned right)
{
    u8 pixels[2];
    if (h->bind->alias->fmt) {
        struct gfx2_rect r = {x,y,2,1};
        if (h->bind->ops->rows(h->bind_ctx,0,&r,pixels,2)) return 0;
    }
    else if (h->bind->ops->base_row(h->bind_ctx,x,y,2,pixels)) return 0;
    return pixels[0] == left && pixels[1] == right;
}

#ifdef GF_PRODUCTION_MODULE
static u8 *second_row;
#endif

static int exchange_row(u32 id, u32 scan_sid, int x, int y, void *row, row_pixel read,
                        unsigned background, unsigned neighbor)
{
    struct gfx2_adapter *dev = gfx2_active();
    struct layer_head *h = dev->head[0].binding.layers;
    u32 old[256], colors[256] = {[6]=0xffffff, [7]=0xff0000};
    int n = gfx2_palette_get(id,0,0,NULL);
    u32 arrow, pair;
    if ((n != 16 && n != 256) || gfx2_palette_get(id,0,n,old) ||
        gfx2_palette(id,0,n,colors) ||
        gfx2_surface_create(id,1,1,GFX2_FMT_ARGB8888,GFX2_POOL_SYSMEM,GFX2_USE_RENDER2D,&arrow) ||
        gfx2_surface_create(id,1,1,GFX2_FMT_XRGB8888,GFX2_POOL_SYSMEM,GFX2_USE_RENDER2D,&pair))
        return 0;
    struct gfx2_surf *p = &gfx2_surfs[pair % GFX2_MAX_SURFACES];
    kmemcpy(p->kva,(u8[]){235,128,235,128},4);
    *(u32 *)gfx2_surfs[arrow % GFX2_MAX_SURFACES].kva = 0xfefe0000;
    GFX2_VideoOverlaySet set = {.h={GFX2_EXT_OVERLAY_SET,sizeof(set)},
        .f={.fmt=1,.w=2,.h=1,.p={{pair,p->gen}}},.src={0,0,2,1},
        .target={x,y,1,1},.filter=1};
    GFX2_VideoOverlayOff off = {.h={GFX2_EXT_OVERLAY_OFF,sizeof(off)}};
    if (!base_pair(h,x,y,background,neighbor) || read(row,x)!=background ||
        send_overlay(dev,&set.h) || read(row,x)!=6 ||
        gfx2_cursor_image(id,0,arrow) || gfx2_cursor_move(id,0,x,y) ||
        gfx2_cursor_show(id,0,1) || read(row,x)!=7) return 0;
    struct layer_candidate before[2];
    kmemcpy(before,h->current,sizeof(before));
    reevaluations = 0;
    if (gfx2_mode_set(id,0,1,~0u,scan_sid)!=OS32_ERR_INVAL || reevaluations ||
        dev->head[0].binding.layers!=h || memcmp(before,h->current,sizeof(before)) ||
        !base_pair(h,x,y,background,neighbor) || read(row,x)!=7) return 0;
    ++set.target.x;
    if (send_overlay(dev,&set.h) || read(row,x)!=7 || read(row,x+1)!=6 ||
        gfx2_cursor_move(id,0,x+1,y) || read(row,x)!=background || read(row,x+1)!=7)
        return 0;
#ifdef GF_PRODUCTION_MODULE
    GFX2_VideoOverlaySet second = set;
    second.head = 1;
    second.target = (GXRect){0,0,2,1};
    if (send_overlay(dev,&second.h) || gfx2_cursor_image(id,1,arrow) ||
        gfx2_cursor_move(id,1,1,0) || gfx2_cursor_show(id,1,1) ||
        second_row[0]!=6 || second_row[1]!=7) return 0;
#endif
    colors[6]=0xff0000;
    colors[7]=0xffffff;
    if (gfx2_palette(id,6,2,colors+6) || read(row,x+1)!=6) return 0;
#ifdef GF_PRODUCTION_MODULE
    GFX2_VideoOverlayOff clear = off;
    clear.head = 1;
    if (second_row[0]!=7 || second_row[1]!=6 || gfx2_cursor_show(id,1,0) ||
        second_row[1]!=7 || send_overlay(dev,&clear.h) || second_row[0] || second_row[1])
        return 0;
#endif
    return !gfx2_cursor_show(id,0,0) && read(row,x+1)==7 &&
           !send_overlay(dev,&off.h) && read(row,x+1)==neighbor &&
           base_pair(h,x,y,background,neighbor) &&
           !gfx2_surface_free(pair) && !gfx2_surface_free(arrow) && !gfx2_palette(id,0,n,old);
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
    power_order = 1;
    int ok = !gfx2_dpms(a, 0, GFX2_DPMS_OFF) && reevaluations == 1 && reevaluated == old &&
           !gfx2_dpms(a, 0, GFX2_DPMS_ON) && reevaluations == 2 && reevaluated == old;
    power_ready = NULL;
    return ok && power_order;
}

static int edge_video(struct layer_head *h, GXRect target)
{
    static const u8 pair[] = {235,128,235,128};
    static struct overlay_state video;
    video = (struct overlay_state){
        .image={.fmt=1,.w=1,.h=1,.n=1,.snapshot={pair},.pitch={4}},
        .blit={.src={0,0,1,1},.target=target,.op=3,.filter=1}
    };
    struct layer_candidate c = {.visible=1,.how=GFX2_HOW_SW,.box=target,.params.target=target,.video=&video.image};
    return layer_set(h, 0, &c, GFX2_MODESET_DL);
}
#endif
