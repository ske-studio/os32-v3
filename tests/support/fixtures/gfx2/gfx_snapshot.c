/* Two short rows in the four discontiguous display planes. */
#include "io.h"
static void select_page(unsigned int port, unsigned int page);
static void drain(void);
#define _halt drain
#define outp select_page
#include "sys/platform/pc98/kdebug/gfx_snapshot.c"
static struct ledger_surface surfaces[5];
static u8 backing[5][PAGE_SIZE] __attribute__((aligned(4096)));
static u8 storage[PAGE_SIZE] __attribute__((aligned(4096)));
static int allocated, released, page_writes, bad_port;
static void select_page(unsigned int port, unsigned int page)
{
    page_writes++;
    bad_port |= port != GDC_ACCESS_PAGE;
    backing[1][1] = page ? 0 : 0x80;
}
struct ledger_surface *kdi_ptr_ledger_surfaces(void) { return surfaces; }
int gfx_surface_source(u32 role, struct surface_query_source *out)
{
    out->count = role == LEDGER_ROLE_DISPLAY ? 4 : 1;
    for (u32 p = 0; p < out->count; p++)
        out->refs[p] = (struct surface_ref){role == LEDGER_ROLE_CLIENT ? 0 : p + 1, 1};
    return 0;
}
/* Model a finite receiver that only gets serviced when the guest yields. */
static char ring[4200];
static u32 queued;
static int capture;
void serial_puts_polled(const char *s)
{
    if (capture)
        while (*s) {
            if (queued < sizeof(ring)) ring[queued++] = *s;
            s++;
        }
}
static void drain(void)
{
    if (queued) {
        int written;
        __asm__ volatile("int $0x80" : "=a"(written) : "0"(4), "b"(1), "c"(ring), "d"(queued) : "memory");
        if (written != (int)queued) __builtin_trap();
        queued = 0;
    }
}
void cpu_delay_us(u32 us) { (void)us; drain(); }

u32 pgalloc_alloc_phys(u32 owner, int n) { allocated++; return (u32)(uptr)storage; }
int pgalloc_free_n_owner(u32 owner, u32 pfn, int n) { released++; return 1; }
void _start(void)
{
    for (u32 i = 0; i < 5; i++) {
        surfaces[i] = (struct ledger_surface){.first = (u32)(uptr)backing[i] / PAGE_SIZE,
            .npages = 1, .width = 8, .height = 2, .pitch = 1, .gen = 1,
            .planes = i ? 1 : 4, .format = GFX_FMT_PLANAR4, .plane_offset = {0,2,4,6}};
    }
    backing[1][1] = 0x80;
    backing[2][1] = 0x40;
    backing[3][1] = 0x20;
    backing[4][1] = 0x10;
    backing[0][7] = 1;
    struct gfx_trace_event event = {.w = 8, .h = 2, .y = 1};
    int rc = gfx_snapshot_take(3, &event) || !head;
    if (!rc) {
        for (int x = 0; x < 16; x++)
            if (head->data[x] != (x < 4 ? 1 << x : 0) ||
                head->data[16 + x] != (x == 15 ? 8 : 0)) rc = 1;
        gfx_snapshot_emit(3);
        if (head || released != 1 || allocated != 1) rc = 1;
    }
    event.kind = GFX_S1_POST;
    event.detail = 0;
    backing[1][1] = 0;
    if (!rc && (gfx_snapshot_take(4, &event) || !head || head->data[0] != 1 ||
                backing[1][1] || page_writes != 2 || bad_port)) rc = 2;
    static struct {
        struct image header;
        u8 data[2 * 640 * 400];
    } large;
    large.header.pixels = 640 * 400;
    for (u32 i = 0; i < sizeof(large.data); i++)
        large.data[i] = (i + i / large.header.pixels) % 16;
    head = &large.header;
    capture = 1;
    gfx_snapshot_emit(0);
    drain();
    __asm__ volatile("int $0x80" :: "a"(1), "b"(rc));
    __builtin_unreachable();
}
