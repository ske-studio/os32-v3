/* The GUI and FEP share an 80 x 25 grid. Anchor it to the last console row. */
#include "platform_ime_render.h"
#include "sys/kern/ime/ime_display_private.h"
#include "console.h"
#include "text_screen.h"
#include "utf8.h"
#ifdef OS32_FEP_MODULE
#include "fep_imports.h"
#endif

#define GRID_COLS 80
#define GRID_ROWS 25
#define JIS_REPLACEMENT 0x2222
static u16 codes[IME_CANDLIST_SAVE_ROWS][GRID_COLS];
static u8 attrs[IME_CANDLIST_SAVE_ROWS][GRID_COLS];

int ime_display_cols(void) { return GRID_COLS; }
int ime_display_preedit_row(void) { return GRID_ROWS - 1; }
int ime_display_boot(u32 fault) { (void)fault; return 0; }
u32 ime_display_bytes(void) { return 0; }
void ime_display_abort(void) { }

static int screen_row(int y)
{
    int rows;
    console_get_size(NULL, &rows);
    return rows - GRID_ROWS + y;
}

static void put_ank(int x, int y, char c, u8 attr)
{
    tvram_putchar_at(x, screen_row(y), c, attr);
}

static int put_wide(int x, int y, u32 cp, u8 attr)
{
    u8 ank = unicode_to_ank(cp);
    if (ank) {
        put_ank(x, y, ank, attr);
        return 1;
    }
    if (x + 1 >= GRID_COLS) return 0;
    u16 jis = unicode_to_jis(cp);
    tvram_putkanji_at(x, screen_row(y), jis ? jis : JIS_REPLACEMENT, attr);
    return 2;
}

static void clear_row(int y, u8 attr)
{
    int row = screen_row(y);
    for (int x = 0; x < GRID_COLS; x++) tvram_putchar_at(x, row, ' ', attr);
}

static void noop(void) {}
const IME_Render pm_ime_render = {put_ank, put_wide, clear_row, noop, noop};

int ime_display_save(int top, int rows)
{
    int row = screen_row(top);
    for (int y = 0; y < rows; y++)
        for (int x = 0; x < GRID_COLS; x++)
            tvram_readchar_at(x, row + y, &codes[y][x], &attrs[y][x]);
    return 1;
}

int ime_display_restore(int top, int rows)
{
    int row = screen_row(top);
    for (int y = 0; y < rows; y++) {
        for (int x = 0; x < GRID_COLS; x++) {
            if (codes[y][x] > 255) {
                tvram_putkanji_at(x, row + y, codes[y][x], attrs[y][x]);
                x++;
            } else {
                tvram_putchar_at(x, row + y, codes[y][x], attrs[y][x]);
            }
        }
    }
    return 1;
}
