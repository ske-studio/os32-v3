#include "../fail.h"
#include "memmap.h"
#include "endian_le.h"
#include "os32_kapi_shared.h"
#include "os32_gui_shared.h"
#include "os32_gfx2_draw.h"
#include "expected_red.h"

extern const u8 packaged[], packaged_end[], product_image[], product_end[];
extern int mpeg_bind(u32 base, u32 version, u32 count, u32 protocol,
                     KernelAPI *api, const u32 **entries);

static unsigned attached;
static u8 heap[1024 * 1024] __attribute__((aligned(16)));
static u32 heap_used;

static void *allocate(u32 bytes)
{
    u32 aligned = (bytes + 15) & ~15u;
    if (aligned > sizeof(heap) - heap_used) __builtin_trap();
    void *p = heap + heap_used;
    heap_used += aligned;
    return p;
}

static u32 gui_base;
extern u32 load_original(const u8 *, const u8 *, int, u8 *);

static const u32 *load(const u8 *image, const u8 *end)
{
    u32 bytes = le32_rd(image + 20) + le32_rd(image + 24);
    const u32 base = (MEM_APP_STACK_TOP - bytes) & ~0xffffU;
    u32 args[] = {base, MEM_APP_STACK_TOP - base, 7, 0x32, U32_MAX, 0}, result;
    __asm__ volatile("int $0x80" : "=a"(result) : "0"(90), "b"(args) : "memory");
    if (result != base) return NULL;
    gui_base = load_original(image, end, 0, (u8 *)base);
    return (const u32 *)base;
}

static u8 slot[GUI_SLOT_SIZE];
static unsigned frees, leaves, fills;
static int submit_error;

static void release(void *p) { frees++; }
static int identity(u32 *app, u32 *ledger, u32 *gen)
{
    *app = *ledger = *gen = 1;
    return 0;
}
static int init(u32 op, u32 arg) { return op == GUI_OP_INIT ? 0 : OS32_ERR_INVAL; }
static int no_config(const char *key, char *out, u32 cap) { return 0; }
static int generation(u32 a, u32 *gen) { *gen = 1; return 0; }
static int enter(u32 mode, u32 *a, u32 *gen) { *a = 0; *gen = 1; return 0; }
static int leave(u32 a) { leaves++; return 0; }
static int caps(u32 a, GFX2_Caps *c, u32 n) { *c = (GFX2_Caps){.heads=1}; return 0; }
static int head(u32 a, u32 h, GFX2_HeadInfo *out)
{
    *out = (GFX2_HeadInfo){.attached=1, .w=8, .h=6};
    return 0;
}
static int session(u32 a, GFX2_SessionInfo *out)
{
    attached++;
    *out = (GFX2_SessionInfo){.adapter_gen=1, .transfer_fmt=GFX2_FMT_INDEX8};
    return 0;
}
static int draw(u32 a, u32 h, u32 role, u32 *sid) { *sid = 7; return 0; }
static int desc(u32 sid, GFX2_SurfaceDesc *out)
{
    *out = (GFX2_SurfaceDesc){.sid=sid, .gen=1, .w=8, .h=6, .fmt=GFX2_FMT_INDEX8};
    return 0;
}
static int palette(u32 a, u32 start, u32 count, u32 *rgb) { return 0; }
static int submit(u32 a, const GFX2_Op *op, u32 n, u32 gen, u32 *done, u32 *fence)
{
    if (n != 1 || op->op != GFX2_OP_FILL || op->dst != 7 || op->fg.v != 3 ||
        op->dx || op->dy || op->dw != 8 || op->dh != 6) return OS32_ERR_INVAL;
    fills++;
    *done = !submit_error;
    *fence = 0;
    return submit_error;
}

/* Owner entry points in the loaded product ELF. The GUI uses the public table. */
extern const u32 offset_enter;
#define owner_enter ((int (*)(u32, GX **))(gui_base + offset_enter))
extern const u32 offset_screen;
#define owner_screen ((int (*)(GX *, GXSurface **))(gui_base + offset_screen))
extern const u32 offset_close;
#define owner_close ((int (*)(GX *))(gui_base + offset_close))

static int borrow_screen(const u32 *table)
{
    int (*client)(void) = (void *)table[1];
    void (*fill)(u32, GuiRect16, u32) = (void *)table[38];
    void (*info)(GFX_ScreenInfo *) = (void *)table[46];
    int (*destroy)(u32) = (void *)table[50];
    u32 (*screen)(void) = (void *)table[52];
    void (*size)(u32, int *, int *) = (void *)table[53];
    void (*detach)(void) = (void *)table[119];
    int (*borrow)(GX *) = (void *)table[124];
    GX *owner;
    GXSurface *before, *after;
    GFX_ScreenInfo current;
    int w, h;
    if (owner_enter(0, &owner) || owner_screen(owner, &before) || borrow(owner)) FAIL("borrow display");
    if (client() != OS32_ERR_BUSY) FAIL("client during borrow");
    u32 id = screen();
    if (!id || destroy(id) != OS32_ERR_INVAL) FAIL("destroy borrowed screen (destroy)");
    size(id, &w, &h);
    if (w != 8 || h != 6) FAIL("destroy borrowed screen");
    fill(id, (GuiRect16){-1, -1, 10, 8}, 3 << 8);
    submit_error = OS32_ERR_NOSPC;
    detach();
    if (fills != 1) FAIL("default screen clip");
    size(id, &w, &h);
    if (frees || screen() != id || w != 8 || h != 6 || client() != OS32_ERR_BUSY) FAIL("retain borrow after NOSPC");
    submit_error = 0;
    fill(id, (GuiRect16){0, 0, 8, 6}, 3 << 8);
    detach();
    if (fills != 2 || frees != 1 || screen()) FAIL("retry detach");
    if (leaves || owner_screen(owner, &after) || after != before) FAIL("owner survives detach");

    if (borrow(owner)) FAIL("borrow display (borrow again)");
    info(&current);
    if (current.width != 8 || current.height != 6 || owner_close(owner)) FAIL("expired screen info (close)");
    info(&current);
    if (current.width || current.height) FAIL("expired screen info");
    detach();
    if (owner_enter(0, &owner) || client() || borrow(owner) != OS32_ERR_BUSY) FAIL("borrow during client");
    detach();
    if (owner_close(owner)) FAIL("owner survives detach (final close)");
    return 0;
}

static int child(void)
{
    static KernelAPI api = {.version = KAPI_VERSION, .mem_alloc = allocate,
        .mem_free = release, .caller_identity = identity, .bootcfg_get = no_config,
        .gui_call = init, .gfx2_adapter_gen = generation, .gfx2_display_enter = enter,
        .gfx2_display_leave = leave, .gfx2_caps = caps, .gfx2_head_info = head,
        .gfx2_session_info = session, .gfx2_screen_surface = draw, .gfx2_surface_desc = desc,
        .gfx2_palette_get = palette, .gfx2_submit = submit};
    api.shm_base = (u32)slot - GUI_SHM_OFFSET;
    const u32 *header = load(packaged, packaged_end);
    const u32 *entries = NULL;
    if (!header || mpeg_bind(gui_base, 4, 126, OS32_SHLIB_PROTOCOL, &api, &entries) ||
        entries != header + 8) FAIL("MPEG child bind or slot 0 init");
    u32 (*slot125)(u32, u32) = (void *)entries[125];
    if (slot125(0x1357, 0x1234) != 0x0163) FAIL("MPEG probe slot 125 call");

    header = load(product_image, product_end);
    entries = NULL;
    if (!header || header[1] != PRODUCT_EXPORT_VERSION || header[2] != PRODUCT_EXPORT_COUNT) FAIL("MPEG child bind or slot 0 init (header)");
    /* Slot 37 (current_clip) is gated and reads no device state. */
    void (*current_clip)(void *) = (void *)header[8 + 37];
    u32 clip[] = {1, ~0u, ~0u, 2};
    current_clip(clip + 1);
    if (clip[0] != 1 || clip[1] != ~0u || clip[2] != ~0u || clip[3] != 2 ||
        mpeg_bind(gui_base, PRODUCT_EXPORT_VERSION, PRODUCT_EXPORT_COUNT,
                  OS32_SHLIB_PROTOCOL, &api, &entries) || entries != header + 8 || attached != 0 || heap_used != 0)
        FAIL("MPEG child bind or slot 0 init (bind)");
    current_clip(clip + 1);
    if (clip[0] != 1 || clip[1] || clip[2] || clip[3] != 2 || attached || heap_used) FAIL("slot 0 side effects");
    /* 6f: the product child must bind v4/126, initialize through slot 0,
     * execute the real slot 125 after retiring the prefix and read back the
     * destination plane (93, with the untouched bytes preserving sentinels). */
    entries = NULL;
    if (mpeg_bind(gui_base, 4, 126, OS32_SHLIB_PROTOCOL, &api, &entries) != -1 ||
        entries || attached != 0 || heap_used != 0 || header[2] != PRODUCT_EXPORT_COUNT) FAIL("unexpected product MPEG bind outcome");
    int rc = borrow_screen(header + 8);
    if (rc) return rc;
    EXPECTED_RED("6f: product slot 0 initialized but MPEG bind rejected the old product export table");
    return 0;
}

void child_start(void)
{
    __asm__ volatile("int $0x80" :: "a"(1), "b"(child()));
    __builtin_unreachable();
}
