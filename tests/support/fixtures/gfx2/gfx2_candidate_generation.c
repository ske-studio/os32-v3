/* Reuse the complete mock GF backend used by the registry ABI probe. */
#define _start registry_abi_probe
#include "gfx2_backend_reg.c"
#undef _start
#include "sys/hal/gfx/v2/backend_reg.c"

static int video_open=1, callbacks;
static void video_query(void) { if (video_open) callbacks++; }
/* Reuse the HAL's table validation before making the candidate visible. */
static int prepare(struct gfx_provider *next, int preparation_fault)
{
    video_open=0;
    video_query();
    if (be_check(next->v1->v2,next->v1->v2_mod)) return OS32_ERR_INVAL;
    if (preparation_fault) return OS32_ERR_NOSPC;
    return gfx2_adapter_register(next,0);
}
static int trial(void)
{
    GfxBackendV2 next_ops=ops;
    next_ops.ctx=&new_stops;
    GfxBackend next_v1={.v2=&next_ops};
    struct gfx_provider next=*display_provider_for(&v1[0]);
    next.v1=&next_v1;
    v1[0].v2=&ops;
    v1[0].shutdown=shutdown;
    if (gfx2_adapter_register(display_provider_for(&v1[0]),GFX2_AF_ACTIVE)) return 1;
    struct gfx2_adapter *old=gfx2_active();
    old->head[0].scan_sid=9;
    old->head[0].pend_sid=17;
    u32 previous;
    if (gfx2_adapter_gen(old->index,&previous)) return 1;
    GfxBackend saved_v1=*old->v1;
    GfxBackendV2 saved_v2=*old->be;
    if (prepare(&next,1)!=OS32_ERR_NOSPC || gfx2_adapter_get(1)) return 1;
    /* Preparation fails after candidate table validation. */
    if (gfx2_active()!=old || old->gen!=previous || callbacks || shutdowns ||
        stop_calls || old->head[0].scan_sid!=9 || old->head[0].pend_sid!=17 ||
        __builtin_memcmp(old->v1,&saved_v1,sizeof(saved_v1)) ||
        __builtin_memcmp(old->be,&saved_v2,sizeof(saved_v2))) return 2;
    if (prepare(&next,0)) return 1;
    struct gfx2_adapter *candidate=gfx2_adapter_get(1);
    if (!candidate || candidate->be!=&next_ops) return 1;
    candidate->gen=previous+1;
    if (gfx2_adapter_activate(candidate)) return 3;
    video_open=1;
    video_query();
    u32 published;
    if (gfx2_active()!=candidate || gfx2_adapter_gen(candidate->index,&published) ||
        published==previous || callbacks!=1 || shutdowns!=1) return 3;
    return 0;
}
int memcmp(const void *left, const void *right, unsigned int n)
{
    const u8 *a=left,*b=right;
    for (unsigned int i=0;i<n;i++) if (a[i]!=b[i]) return a[i]-b[i];
    return 0;
}
void _start(void)
{
    int rc=trial();
    __asm__ volatile("int $0x80" :: "a"(1),"b"(rc));
    __builtin_unreachable();
}
