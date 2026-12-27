/* SDK として配らない、guiprob 専用。 */
#include "os32_gui_client.h"

static volatile OS32Import library __attribute__((section(".os32_imports"), aligned(4))) =
    {"libos32gui", GUI_PROTO_VERSION, 0};

#define E_WINDOW_SURFACE 81
#define E_SURFACE_COPY_SID 125
static const u32 *table;

int os32gui_shlib_init(KernelAPI *api)
{
    const OS32ShlibHeader *header = (const OS32ShlibHeader *)library.base;
    table = 0;
    if (header->magic != OS32_SHLIB_MAGIC || header->version != GUI_PROTO_VERSION ||
        header->_rsvd[0] != OS32_SHLIB_PROTOCOL || header->nfunc <= E_SURFACE_COPY_SID) return OS32_ERR_VERSION;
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

int os32gui_surface_copy_sid(u32 surface, int x, int y, u32 sid)
{
    if (!table) return -1;
    return ((int (*)(u32, int, int, u32))table[E_SURFACE_COPY_SID])(surface, x, y, sid);
}

int os32gui_win_destroy(u32 window)
{
    if (!table) return -1;
    return ((int (*)(u32))table[22])(window);
}
