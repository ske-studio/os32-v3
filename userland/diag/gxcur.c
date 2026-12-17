/* GFX_LIB2_D5 §5. The WM restores the stationary pointer on normal exit. */
#include "os32_gui_client.h"
#include "../lib/rt/diag_wait.h"

extern int os32gui_set_base_clip(u32 surface, GuiRect16 rect);
extern void os32gui_clear_base_clip(void);

int main(int argc, char **argv, KernelAPI *api)
{
    int seconds = diag_option(api, &argc, argv, DIAG_SECONDS, DIAG_NONE);
    if (seconds <= 0) return 1;
    if (os32gui_shlib_init(api) < 0) return 1;
    int slot = os32gui_client_init();
    if (slot < 0 || slot >= GUI_SLOT_MAX) return 2;
    volatile GuiReqInvalidate *req = (void *)(api->shm_base + GUI_SHM_OFFSET +
        (u32)slot * GUI_SLOT_SIZE + GUI_SLOT_REQ_OFF);
    /* Two 2-pixel borders and an 18-pixel title bar. */
    GuiWinSpec spec = {.rect = {180, 120, 164, 118}, .flags = GUI_WF_DEFAULT, .title = "gxcur"};
    u32 id;
    GuiRect16 client;
    if (os32gui_win_create(&spec, &id) < 0 || os32gui_win_client_rect(id, &client) < 0 ||
        client.w != 160 || client.h != 96) return 3;

    int swapped = 0, acquired = 0;
    u32 last = api->get_tick();
    for (;;) {
        GuiEvent events[GUI_RING_CAPACITY];
        if (os32gui_wait(1) < 0) return 4;
        int n = os32gui_poll(events, GUI_RING_CAPACITY, NULL, NULL);
        if (n < 0) return 5;
        int paint = 0, active = 0;
        for (int i = 0; i < n; i++) {
            GuiEvent *e = &events[i];
            if (e->kind == GUI_EV_QUIT) return 0;
            if (e->window != id) continue;
            if (e->kind == GUI_EV_KEY || e->kind == GUI_EV_BUTTON || e->kind == GUI_EV_POINTER) active = 1;
            if (e->kind == GUI_EV_CLOSE) return 0;
            if (e->kind == GUI_EV_PAINT) paint = 1;
            if (e->kind != GUI_EV_KEY || !e->sub) continue;
            switch (e->payload.key.scan) {
            case 0x00: /* Esc */
                return 0;
            case 0x34: /* Space */
                swapped ^= 1;
                *req = (GuiReqInvalidate){id, {0, 0, 160, 96}};
                if (api->gui_call(GUI_OP_INVALIDATE, 0) < 0) return 6;
                break;
            case 0x1c: /* Return */
                if (!acquired) {
                    if (api->in2_acquire(IN2_EXCL_MOUSE)) return 7;
                    acquired = 1;
                    api->serial_puts("gxcur mouse acquired\n");
                }
                break;
            }
        }
        if (diag_idle(api, &last, api->get_tick(), seconds, active)) return 0;
        if (paint) {
            u32 s = os32gui_window_surface(id);
            if (!s) return 8;
            for (int i = 0; i < n; i++) {
                GuiEvent *e = &events[i];
                if (e->window != id || e->kind != GUI_EV_PAINT) continue;
                if (os32gui_set_base_clip(s, e->payload.rect)) return 10;
                for (int half = 0; half < 2; half++) {
                    GuiRect16 r = {half * 80, 0, 80, 96};
                    u32 color = half ^ swapped ? GUI_COLOR_TEXT : GUI_COLOR_WINDOW;
                    os32gui_fill_rect(s, r, color << 8);
                }
                os32gui_clear_base_clip();
            }
            if (os32gui_commit(id) < 0) return 9;
        }
    }
}
