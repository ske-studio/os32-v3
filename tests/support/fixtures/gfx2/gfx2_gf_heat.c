#include <stdbool.h>

enum { APP_STATE_FREE, RUNNING, NO_SLOT };
typedef struct { int state, abort_req; } AppSlot;
static AppSlot app;
static int gui, notifications, stops, lookups;

static int appslot_cur(void) { return 3; }
static AppSlot *appslot_get(int id)
{
    lookups++;
    return id == 3 && app.state != NO_SLOT ? &app : 0;
}
static void gfx_display_stopped(void) { stops++; }
static int con_sink_is_enabled(void) { return gui; }
static void gui_display_failed(void) { notifications++; }

#include HEAT_BODY

static int tests(void)
{
    for (int active = 0; active <= 1; active++)
        for (gui = 0; gui <= 1; gui++)
            for (int state = APP_STATE_FREE; state <= NO_SLOT; state++) {
                app = (AppSlot){ .state = state };
                stops = lookups = notifications = 0;
                gfx_display_heat_stopped(active);
                if (stops != active || lookups != active || notifications != gui ||
                    app.abort_req != (active && state == RUNNING)) return 1;
            }
    return 0;
}

void _start(void)
{
    __asm__ volatile("int $0x80" : : "a"(1), "b"(tests()));
    __builtin_unreachable();
}
