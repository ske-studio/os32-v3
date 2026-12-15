/* SDK として配らない、guiprob・gxcur 専用。 */
#include "os32_gui_client.h"

__asm__(".globl __os32_shlib_dependency\n.set __os32_shlib_dependency, 1");

/* MEM_SHLIB_BASE and entry numbers from sdk/rust/os32api/src/gui/stub.rs. */
#define GUI_BASE 0x80000000UL
#define E_WINDOW_SURFACE 81
static const u32 *table;

int os32gui_shlib_init(KernelAPI *api)
{
    const OS32ShlibHeader *header = (const OS32ShlibHeader *)GUI_BASE;
    table = 0;
    if (header->magic != OS32_SHLIB_MAGIC || header->version != GUI_PROTO_VERSION ||
        header->_rsvd[0] != OS32_SHLIB_PROTOCOL || header->nfunc <= E_WINDOW_SURFACE) return OS32_ERR_VERSION;
    const u32 *entries = (const u32 *)(header + 1);
    int rc = ((int (*)(KernelAPI *))entries[0])(api);
    if (!rc) table = entries;
    return rc;
}

int os32gui_client_init(void)
{
    if (!table) return -1;
    return ((int (*)(void))table[1])();
}

int os32gui_poll(GuiEvent *out, u32 cap, u16 *dropped, u8 *overflow)
{
    if (!table) return -1;
    return ((int (*)(GuiEvent *, u32, u16 *, u8 *))table[10])(out, cap, dropped, overflow);
}

int os32gui_wait(u32 timeout_ticks)
{
    if (!table) return -1;
    return ((int (*)(u32))table[11])(timeout_ticks);
}

int os32gui_commit(u32 window)
{
    if (!table) return -1;
    return ((int (*)(u32))table[14])(window);
}

int os32gui_win_create(const GuiWinSpec *spec, u32 *out)
{
    if (!table) return -1;
    return ((int (*)(const GuiWinSpec *, u32 *))table[21])(spec, out);
}

int os32gui_win_client_rect(u32 window, GuiRect16 *out)
{
    if (!table) return -1;
    return ((int (*)(u32, GuiRect16 *))table[25])(window, out);
}

int os32gui_set_base_clip(u32 surface, GuiRect16 rect)
{
    if (!table) return -1;
    return ((int (*)(u32, GuiRect16))table[33])(surface, rect);
}

void os32gui_clear_base_clip(void)
{
    if (!table) return;
    ((void (*)(void))table[34])();
}

void os32gui_fill_rect(u32 surface, GuiRect16 rect, u32 style)
{
    if (!table) return;
    ((void (*)(u32, GuiRect16, u32))table[38])(surface, rect, style);
}

u32 os32gui_window_surface(u32 window)
{
    if (!table) return 0;
    return ((u32 (*)(u32))table[E_WINDOW_SURFACE])(window);
}
