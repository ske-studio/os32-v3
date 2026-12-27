/* Internal display resources; outside the FEP import/export contracts. */
#ifndef OS32_IME_DISPLAY_PRIVATE_H
#define OS32_IME_DISPLAY_PRIVATE_H
#define IME_GRID_COLS 80
#define IME_GRID_ROWS 25
#define IME_DEFAULT_RENDER (&g_ime_render_tvram)
#define IME_CANDLIST_SAVE_ROWS 3
int ime_display_cols(void);
int ime_display_preedit_row(void);
void ime_display_save(int top, int rows);
void ime_display_restore(int top, int rows);
#endif
