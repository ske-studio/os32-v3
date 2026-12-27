/* The GUI and FEP share an 80 x 25 grid. Anchor it to the last console row. */
#include "ime_render.h"
#include "ime_display_private.h"
#include "console.h"
#include "text_screen.h"
#include "utf8.h"
#ifdef OS32_FEP_MODULE
#include "fep_imports.h"
#endif

#define JIS_REPLACEMENT 0x2222
static u16 codes[IME_CANDLIST_SAVE_ROWS][IME_GRID_COLS];
static u8 attrs[IME_CANDLIST_SAVE_ROWS][IME_GRID_COLS];

int ime_display_cols(void) { return IME_GRID_COLS; }
int ime_display_preedit_row(void) { return IME_GRID_ROWS - 1; }

static int screen_row(int y)
{
    int rows;
    console_get_size(NULL, &rows);
    return rows - IME_GRID_ROWS + y;
}

static void put_ank(int x, int y, char c, u8 attr)
{
    tvram_putchar_at(x, screen_row(y), c, attr);
}

static int put_wide(int x, int y, u32 cp, u8 attr)
{
    u8 ank = unicode_to_ank(cp);
    if (ank) {
        tvram_putchar_at(x, screen_row(y), ank, attr);
        return 1;
    }
    if (x + 1 >= IME_GRID_COLS) return 0;
    u16 jis = unicode_to_jis(cp);
    tvram_putkanji_at(x, screen_row(y), jis ? jis : JIS_REPLACEMENT, attr);
    return 2;
}

static void clear_row(int y, u8 attr)
{
    int row = screen_row(y);
    for (int x = 0; x < IME_GRID_COLS; x++) tvram_putchar_at(x, row, ' ', attr);
}

static void noop(void) {}
const IME_Render g_ime_render_tvram = {put_ank, put_wide, clear_row, noop, noop};

void ime_display_save(int top, int rows)
{
    int row = screen_row(top);
    for (int y = 0; y < rows; y++)
        for (int x = 0; x < IME_GRID_COLS; x++)
            tvram_readchar_at(x, row + y, &codes[y][x], &attrs[y][x]);
}

void ime_display_restore(int top, int rows)
{
    int row = screen_row(top);
    for (int y = 0; y < rows; y++) {
        for (int x = 0; x < IME_GRID_COLS; x++) {
            if (codes[y][x] > 255) {
                tvram_putkanji_at(x, row + y, codes[y][x], attrs[y][x]);
                x++;
            } else {
                tvram_putchar_at(x, row + y, codes[y][x], attrs[y][x]);
            }
        }
    }
}
