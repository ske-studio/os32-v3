/* Inspect the private logical image because the physical CLUT aliases two indices. */
#include "sys/dev/video/of_fb/backend_of_fb.c"
static u8 aperture[4] __attribute__((aligned(4)));
static u8 logical[4], client[4];
enum operation { OLD_STOP, NEW_START, NEW_STOP, OLD_RESTORE };
static enum operation trace[8];
static int events, grant, dirty;
static void record(enum operation event) { trace[events++]=event; }

int vram_scroll_y;
void *kmemcpy(void *dst,const void *src,u32 n)
{
    for (u32 i=0;i<n;i++) ((u8 *)dst)[i]=((const u8 *)src)[i];
    return dst;
}
static int trial(int stop_fault)
{
    const u8 indices[4]={3,7,7,3}, blank[4]={0};
    fb=(struct of_fb_desc){.display=aperture,.shadow=client,.width=4,.height=1,
                           .pitch=4,.shadow_pitch=4};
    live=1;
    saved=logical;
    remapped=2;
    scan_index[3]=scan_index[7]=5;
    dirty=2;
    events=grant=0;
    if (of_fb_replace(indices,4,4)) return 1;
    u8 backup[4];
    kmemcpy(backup,logical,sizeof(backup));
    record(OLD_STOP);
    if (of_fb_replace(blank,4,4)) return 1;
    if (!stop_fault) {
        record(NEW_START);
        /* Candidate rejected its first issue with OLD_FINAL. */
        record(NEW_STOP);
    }
    record(OLD_RESTORE);
    if (of_fb_replace(backup,4,4)) return 1;
    if (events!=(stop_fault ? 2 : 4) || trace[0]!=OLD_STOP ||
        trace[events-1]!=OLD_RESTORE || grant || dirty!=2) return 2;
    if (!stop_fault && (trace[1]!=NEW_START || trace[2]!=NEW_STOP)) return 2;
    for (u32 i=0;i<4;i++)
        if (logical[i]!=indices[i] || aperture[i]!=5) return 3;
    return 0;
}
void _start(void)
{
    int rc=trial(1);
    if (!rc) rc=trial(0);
    __asm__ volatile("int $0x80" :: "a"(1),"b"(rc));
    __builtin_unreachable();
}
