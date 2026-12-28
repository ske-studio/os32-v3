/* Run the platform start routine with two pages of modeled planar VRAM. */
#include "pc98.h"
#include "gfx_internal.h"
#include "kstring.h"
static u8 ram[4][GFX_PLANE_SZ], vram[2][4][GFX_PLANE_SZ];
static u16 chars[TVRAM_COLS * TVRAM_ROWS], attrs[TVRAM_COLS * TVRAM_ROWS];
static unsigned page, writes, callbacks, invalid;
static int legacy, partial;
static const u32 addresses[] = {VRAM_PLANE_B, VRAM_PLANE_R, VRAM_PLANE_G, VRAM_PLANE_I};

static void *plane(u32 address)
{
    for (unsigned i = 0; i < 4; i++)
        if (address == addresses[i]) return vram[page][i];
    __builtin_trap();
}
static void port(unsigned reg, unsigned value)
{
    struct { unsigned reg, value; } expected[] = {
        {MODE_FF2_PORT, MFF2_16COLOR}, {GDC_ACCESS_PAGE, GDC_PAGE_0},
        {GDC_ACCESS_PAGE, GDC_PAGE_1}, {GDC_GFX_CMD, GDC_GFX_400LINE},
        {GDC_GFX_PARAM, legacy ? 1 : 0}, {MODE_FF1_PORT, legacy ? MFF1_200LINE : MFF1_HIRES},
        {GDC_GFX_CMD, GDC_CMD_START}, {GDC_DISP_PAGE, GDC_PAGE_0},
        {GDC_ACCESS_PAGE, GDC_PAGE_1}
    };
    if (writes >= sizeof(expected)/sizeof(expected[0]) ||
        expected[writes].reg != reg || expected[writes].value != value) invalid++;
    if (!writes && (chars[0] != ' ' || (attrs[0] & 255) != TATTR_WHITE || ram[3][0] || callbacks != 1)) invalid++;
    if (writes == 2 && vram[0][3][0]) invalid++;
    if (writes == 3 && vram[1][3][0]) invalid++;
    if (reg == GDC_ACCESS_PAGE) page = value == GDC_PAGE_1;
    writes++;
}
#undef _out
#define _out(reg, value) port(reg, value)
#define P2V(address) plane(address)
#define P2V_IO(address) ((address) == TVRAM_CHAR_BASE ? chars : attrs)
#include "sys/platform/pc98/gfx_init.c"

void *kmemset(void *dst, int value, u32 bytes)
{
    for (u32 i = 0; i < bytes; i++) ((u8 *)dst)[i] = value;
    return dst;
}
void gfx_reset_dirty(void) { if (callbacks++ || writes || chars[0] == ' ') invalid++; }
void gfx_set_flip_enabled(int enabled)
{
    if (writes != 9 || !enabled || callbacks++ != !partial) invalid++;
}
void gfx_reset_page_history(void) { if (!legacy || callbacks++ != 1u + !partial) invalid++; }
void palette_init(void) { if (callbacks++ != 1u + !partial + legacy) invalid++; }
void gfx_scroll_init(void) { if (callbacks++ != 2u + !partial + legacy) invalid++; }

static int run(void)
{
    for (int test = 0; test < 3; test++) {
        legacy = test == 1;
        partial = test == 2;
        callbacks = page = 0;
        writes = partial; /* Four-plane preparation is skipped. GDC start still runs. */
        u32 bytes = legacy ? GFX_PLANE_SZ_200 : GFX_PLANE_SZ;
        u8 *planes[] = {ram[0], ram[1], partial ? NULL : ram[2], ram[3]};
        kmemset(chars, 1, sizeof(chars));
        kmemset(attrs, 1, sizeof(attrs));
        kmemset(ram, 1, sizeof(ram));
        kmemset(vram, 1, sizeof(vram));
        if (pc98_start_selected_mode(legacy, planes, bytes) || invalid || writes != 9 ||
            callbacks != 3u + !partial + legacy) return 1;
        for (unsigned i = 0; i < 4; i++) {
            for (unsigned j = 0; j < GFX_PLANE_SZ; j++) {
                if (ram[i][j] != (partial || j >= bytes) ||
                    vram[0][i][j] != (j >= bytes) || vram[1][i][j] != (j >= bytes)) return 2;
            }
        }
    }
    return 0;
}
void _start(void)
{
    __asm__ volatile("int $0x80" :: "a"(1), "b"(run()));
    __builtin_unreachable();
}
