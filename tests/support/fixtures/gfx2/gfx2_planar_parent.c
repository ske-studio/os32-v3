#include "mode_endpoint.h"

struct image { u32 mode, color, dp, wp, saved, draw, dirty; };
struct session { struct image *held; };
static struct session parent, child;
static u32 restores, drops;
static void drop(struct session *s)
{
    if (s->held) { s->held=0; drops++; }
}
static int trial(void)
{
    struct image live={1,0x173,1,0,3,7,1}, snapshot=live;
    const u32 old_sid=scans[0].sid;
    if (gfx2_mode_set(0,0,1,1,old_sid)) return 3;
    struct session transaction={.held=&snapshot};
    parent.held=transaction.held;
    transaction.held=0;
    if (parent.held!=&snapshot || child.held) return 1;
    drop(&transaction);
    if (drops || parent.held!=&snapshot) return 2;
    if (gfx2_mode_set(0,0,1,2,12)) return 3;
    live=(struct image){2,0x842,0,1,9,4,0};
    drop(&child);
    if (drops || parent.held!=&snapshot) return 2;
    transaction.held=parent.held; /* leave borrows the same parent image */
    scans[0].sid=23;
    if (gfx2_mode_set(0,0,1,transaction.held->mode,scans[0].sid)) return 3;
    if (adapter.head[0].scan_sid==old_sid || adapter.head[0].scan_sid!=23) return 4;
    live=*transaction.held;
    restores++;
    transaction.held=0;
    drop(&parent);
    if (restores!=1 || drops!=1 || adapter.head[0].mode_id!=1 ||
        live.color!=0x173 || live.dp!=1 || live.wp || live.saved!=3 ||
        live.draw!=7 || live.dirty!=1) return 4;
    if (live.dirty) live.saved=live.draw;
    return live.saved!=7 ? 5 : 0;
}
void _start(void)
{
    int rc=trial();
    __asm__ volatile("int $0x80" :: "a"(1),"b"(rc));
    __builtin_unreachable();
}
