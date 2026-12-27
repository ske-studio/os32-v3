/* C-GUI acceptance client. Advance only on actual foreground and WM events. */
#include <stdio.h>
#include "../lib/rt/diag_wait.h"
#ifdef C_GUI_ACCEPT
#include <string.h>
#endif
#include "os32/os32_gui_client.h"

static int seconds = DIAG_PROBE_SECONDS;
static KernelAPI *api;
#ifdef C_GUI_ACCEPT
static volatile GuiRespRect *response;
#endif

static int failed(const char *call, int value, int stage)
{
    char line[96];
    snprintf(line, sizeof(line), "C-GUI %s=%d\n", call, value);
    api->serial_puts(line);
    return stage;
}

/* USB discovery continues after the resident shell starts. */
static int wait_devices(int *kb, int *mouse)
{
    u32 start = api->get_tick();
    for (;;) {
        *kb = *mouse = 0;
        int count = api->in2_dev_count();
        if (count < 0) return failed("in2_dev_count", count, 3);
        for (int i = 0; i < count; i++) {
            IN2_DevInfo dev;
            int rc = api->in2_dev_info(i, &dev);
            if (rc) return failed("in2_dev_info", rc, 3);
            if (dev.kind == IN2_DEV_KBD) *kb = dev.dev;
            if (dev.kind == IN2_DEV_MOUSE) *mouse = dev.dev;
        }
        if (*kb && *mouse) return 0;
        if (api->get_tick() - start >= 1000)
            return failed(*kb ? "missing mouse, in2_dev_count" :
                                "missing keyboard, in2_dev_count", count, 4);
        api->sys_halt();
    }
}

#ifdef C_GUI_ACCEPT
static int probe_owner, probe_window;
static const char *trial_name;
static int seamless_dev;

static int seamless_sample(const IN2_Event *e)
{
    return seamless_dev && e->dev == seamless_dev &&
        (e->type == IN2_EV_ABS ||
         (e->type == IN2_EV_MOVE && !e->u.move.dx && !e->u.move.dy));
}

#endif

/* Keep WM input in delivery order until the foreground read is checked. */
static GuiEvent pending[GUI_RING_CAPACITY];
static int pending_count;

static int poll_wm(void)
{
    GuiEvent batch[GUI_RING_CAPACITY];
    int n = os32gui_poll(batch, GUI_RING_CAPACITY, NULL, NULL);
    if (n < 0) return 0;
    int painted = 0;
    for (int i = 0; i < n; i++) {
        GuiEvent *e = &batch[i];
        if (e->kind == GUI_EV_PAINT) {
            u32 surface = os32gui_window_surface(e->window);
            if (!surface) return 0;
            os32gui_fill_rect(surface, e->payload.rect, GUI_COLOR_WINDOW << 8);
            painted = 1;
        } else if (e->kind == GUI_EV_KEY || e->kind == GUI_EV_FOCUS) {
            if (pending_count == GUI_RING_CAPACITY) return 0;
            pending[pending_count++] = *e;
        }
    }
    /* COMMIT(0) covers every window issued by this POLL. */
    return !painted || os32gui_commit(0) >= 0;
}

static int next_input(int step, int kind, int dev, int a, int b)
{
#ifdef C_GUI_ACCEPT
    u32 last_empty = api->get_tick();
#endif
    u32 last = api->get_tick();
    for (;;) {
        if (diag_expired(api, last, seconds)) return 0;
        IN2_Event e;
        int n = api->in2_read(&e, 1);
        if (n < 0) return 0;
        if (!n) {
#ifdef C_GUI_ACCEPT
            u32 now = api->get_tick();
            if ((step == 2 || step == 6) && now - last_empty >= 25) {
                last_empty = now;
                api->serial_puts(step == 2 ? "C-GUI empty op=2\n" : "C-GUI empty op=6\n");
            }
#endif
            if (!poll_wm() || os32gui_wait(1) < 0) return 0;
            continue;
        }
#ifdef C_GUI_ACCEPT
        if (seamless_sample(&e)) continue;
        char line[128];
        snprintf(line, sizeof(line), "C-GUI %s op=%d owner=%d window=%d dev=%u type=%u\n",
                 trial_name, step, probe_owner, probe_window, (unsigned)e.dev, (unsigned)e.type);
        api->serial_puts(line);
#else
        (void)step;
#endif
        if (e.dev != dev || e.type != kind) return 0;
        if (kind == IN2_EV_KEY) return e.u.key.sc == a && e.u.key.down == b;
        if (kind == IN2_EV_MOVE) return e.u.move.dx == a && e.u.move.dy == b;
        return e.u.btn.down == a && e.u.btn.changed == b;
    }
}

static int wm_event(int kind, int down, u32 id)
{
    u32 last = api->get_tick();
    for (;;) {
        if (diag_expired(api, last, seconds)) return 0;
        for (int i = 0; i < pending_count; i++) {
            GuiEvent e = pending[i];
            if (e.kind != kind || e.sub != down) continue;
            pending_count -= i + 1;
            for (int j = 0; j < pending_count; j++)
                pending[j] = pending[i + 1 + j];
            return e.window == id && (kind != GUI_EV_KEY || e.payload.key.scan == 0x1d);
        }
        pending_count = 0;
        if (os32gui_wait(1) < 0 || !poll_wm()) return 0;
    }
}

static int window(const char *name, int x, int y)
{
    GuiWinSpec spec = {.rect = {x, y, 180, 96}, .flags = GUI_WF_DEFAULT};
    for (int i = 0; name[i]; i++) spec.title[i] = name[i];
    u32 id;
    int rc = os32gui_win_create(&spec, &id);
    return rc < 0 ? rc : (int)id;
}

#ifdef C_GUI_ACCEPT
static int run_trial(const char *role)
{
    char command[80];
    snprintf(command, sizeof(command), "/bin/guiprob.bin %s -t %d", role, seconds);
    return api->exec_run(command);
}

#include "guiprob_exclusive.h"

#ifdef __PPC__
#include "os32/os32_gfx2_draw.h"

/* Existing static client entries outside the small C header. */
extern int os32gui_set_base_clip(u32 surface, GuiRect16 rect);
extern void os32gui_clear_base_clip(void);
extern int os32gui_invalidate(u32 window, GuiRect16 rect);
extern int os32gui_win_resize(u32 window, int w, int h);

static int paint(u32 id, GuiRect16 area, GuiRect16 clip, GuiRect16 fill,
                 int color, const GuiRect16 *resize)
{
    GuiEvent events[GUI_RING_CAPACITY];
    int configured = !resize;
    u32 last = api->get_tick();
    for (;;) {
        if (diag_expired(api, last, seconds)) return 0;
        if (os32gui_wait(1) < 0) return 0;
        int n = os32gui_poll(events, GUI_RING_CAPACITY, NULL, NULL);
        if (n < 0) return 0;
        for (int i = 0; i < n; i++) {
            GuiEvent *e = &events[i];
            if (e->window != id) continue;
            GuiRect16 r = e->payload.rect;
            if (resize && e->kind == GUI_EV_CONFIGURE && !e->sub) {
                if (memcmp(&r, resize, sizeof(r))) return 0;
                configured = 1;
            }
            if (e->kind != GUI_EV_PAINT) continue;
            if (!configured || memcmp(&r, &area, sizeof(r))) return 0;
            u32 surface = os32gui_window_surface(id);
            if (!surface) return 0;
            if (os32gui_set_base_clip(surface, clip)) return 0;
            os32gui_fill_rect(surface, fill, color << 8);
            os32gui_clear_base_clip();
            return os32gui_commit(id) == 0;
        }
    }
}

static int wait_key_state(int down)
{
    u32 last = api->get_tick();
    while (!!api->kbd_is_pressed(0x1d) != down)
        if (diag_expired(api, last, seconds) || os32gui_wait(1) < 0) return 0;
    return 1;
}

static int window_trial(void)
{
    int kb, mouse;
    if (wait_devices(&kb, &mouse)) return 40;
    int id = window("M2", 230, 150);
    GuiRect16 r;
    if (id <= 0 || os32gui_win_client_rect(id, &r)) return failed("create", id, 41);
    char line[96];
    snprintf(line, sizeof(line), "M2 CREATE %d %d %d %d\n", r.x, r.y, r.w, r.h);
    api->serial_puts(line);
    GuiRect16 all = {0, 0, r.w, r.h};
    GuiRect16 part = {32, 32, 32, 32};
    if (!paint(id, all, all, all, GUI_COLOR_WINDOW, NULL)) return 42;
    api->serial_puts("M2 PAINT\n");
    if (!wait_key_state(1)) return 43;

    /* Issue the whole client so COMMIT cannot hide a leaking clip. */
    if (os32gui_invalidate(id, all) ||
        !paint(id, all, part, all, GUI_COLOR_TITLE_ACTIVE, NULL)) return 44;
    api->serial_puts("M2 CLIP\n");
    if (!wait_key_state(0)) return 45;

    /* Deliberately blacken even the unissued area on the private surface.
     * Only the blue square may turn black on screen. */
    if (os32gui_invalidate(id, part) ||
        !paint(id, part, all, all, GUI_COLOR_TEXT, NULL)) return 44;
    api->serial_puts("M2 PARTIAL COMMIT\n");
    if (!wait_key_state(1)) return 45;

    all = (GuiRect16){0, 0, 240, 120};
    int rc = os32gui_win_resize(id, all.w, all.h);
    if (rc || os32gui_win_client_rect(id, &r) || r.w != all.w || r.h != all.h ||
        !paint(id, all, all, all, GUI_COLOR_WINDOW, &r)) return failed("resize", rc, 46);
    snprintf(line, sizeof(line), "M2 RESIZE %d %d %d %d\n", r.x, r.y, r.w, r.h);
    api->serial_puts(line);
    IN2_MouseState state;
    u32 last = api->get_tick();
    do {
        if (diag_expired(api, last, seconds)) return 47;
        if (os32gui_wait(1) < 0 || api->in2_mouse_state(&state)) return 47;
    } while (state.buttons != 1);
    api->serial_puts("M2 HELD\n");
    int redrawn = 0;
    last = api->get_tick();
    while (api->mouse_available()) {
        if (diag_expired(api, last, seconds)) return 49;
        if (!redrawn) {
            if (os32gui_invalidate(id, part) || !paint(id, part, part, part, GUI_COLOR_TEXT, NULL))
                return 48;
            api->serial_puts("M2 REDRAW\n");
            redrawn = 1;
        }
        if (!poll_wm() || os32gui_wait(1) < 0) return 49;
    }
    IN2_DevInfo dev;
    if (!redrawn || api->in2_dev_count() != 1 || api->in2_dev_info(0, &dev) ||
        dev.dev != kb || api->in2_mouse_state(&state) || state.buttons) return 50;
    api->serial_puts("M2 GONE\n");
    last = api->get_tick();
    for (;;) {
        if (diag_expired(api, last, seconds)) return 51;
        if (!poll_wm() || os32gui_wait(10) < 0) return 51;
    }
}

static int stop_trial(void)
{
    int kind, code;
    int rc = run_trial("window");
    if (api->exec_last_result(&kind, &code) || kind != EXEC_KIND_ABORTED)
        return failed("window exit", rc, 52);
    api->serial_puts("M2 STOP ABORTED\n");
    /* Let the WM present the vacated desktop before gshell switches to CUI. */
    if (os32gui_shlib_init(api) < 0 || os32gui_client_init() < 0) return 55;
    /* Only the family of the front window runs, so own one while waiting. */
    GuiRect16 r;
    int id = window("Stop", 500, 350);
    if (id <= 0 || os32gui_win_client_rect(id, &r)) return 55;
    r.x = r.y = 0;
    if (!paint(id, r, r, r, GUI_COLOR_WINDOW, NULL)) return 55;
    if (!wait_key_state(1)) return 55;
    api->serial_puts("M2 DESKTOP ACK\n");
    if (!wait_key_state(0)) return 55;
    return 0;
}

static int fullscreen_trial(void)
{
    GX *g;
    GXSurface *screen;
    int rc = gfx2_draw_enter(0, &g);
    if (rc) return failed("enter", rc, 53);
    rc = gfx2_draw_screen(g, &screen);
    if (!rc) rc = gfx2_draw_fill(screen, (GXRect){0, 0, 800, 600},
                                (GXColor){GX_COLOR_ARGB, 0xffffffff});
    if (!rc) rc = gfx2_draw_fill(screen, (GXRect){200, 150, 400, 300},
                                (GXColor){GX_COLOR_ARGB, 0xff000000});
    if (!rc) rc = gfx2_draw_present(g, NULL);
    if (!rc) {
        api->serial_puts("M2 FULLSCREEN\n");
        if (diag_wait(api, seconds, api->kbd_trygetchar, 'x') < 0) rc = 1;
    }
    int close_rc = gfx2_draw_close(g);
    if (rc || close_rc) return failed("fullscreen", rc ? rc : close_rc, 54);
    api->serial_puts("M2 CLOSED\n");
    /* Keep exec teardown out of the close observation. */
    if (diag_wait(api, seconds, api->kbd_trygetchar, 'z') < 0) return 54;
    api->serial_puts("M2 LEAVING\n");
    return 0;
}
#endif
#endif

int main(int argc, char **argv, KernelAPI *kernel)
{
    seconds = diag_option(kernel, &argc, argv, DIAG_PROBE_SECONDS, DIAG_MODES);
    if (seconds <= 0) return 1;
#ifdef C_GUI_ACCEPT
    if (argc != 2) return 1;
    trial_name = strcmp(argv[1], "d-input") ? argv[1] : "normal";
#endif
    api = kernel;
#if defined(C_GUI_ACCEPT) && defined(__PPC__)
    if (!strcmp(argv[1], "m2")) return stop_trial();
    if (!strcmp(argv[1], "full")) return fullscreen_trial();
    if (!strcmp(argv[1], "cui")) {
        api->serial_puts("M2 CUI\n");
        return 0;
    }
#endif
    int init = os32gui_shlib_init(api);
    if (init < 0) return failed("shlib_init", init, 1);
    int slot = os32gui_client_init();
    if (slot == OS32_ERR_NOSYS) api->serial_puts("C-GUI INIT NOSYS\n");
    if (slot < 0 || slot >= GUI_SLOT_MAX) return failed("INIT", slot, 1);
#ifdef C_GUI_ACCEPT
    response = (void *)((u8 *)api->shm_base + GUI_SHM_OFFSET +
                        slot * GUI_SLOT_SIZE + GUI_SLOT_RESP_OFF);
#ifdef __PPC__
    if (!strcmp(argv[1], "window")) return window_trial();
#endif
    if (strcmp(argv[1], "d-input")) return exclusive_trial(argv[1]);
#endif
    int kb, mouse;
    int rc = wait_devices(&kb, &mouse);
    if (rc) return rc;
    MouseInfo pos;
    api->mouse_poll(&pos);
    int left = window("First", pos.x - 30, pos.y - 16);
    if (left < 0) return failed("WIN_CREATE First", left, 2);
    int right = window("Second", pos.x + 160, pos.y + 40);
    if (right < 0 || right == left) return failed("WIN_CREATE Second", right, 2);
    /* WAIT runs the registered WM cycle, including focus selection and input settling. */
    for (int i = 0; i < 2; i++) {
        rc = os32gui_wait(1);
        if (rc < 0) return failed("WAIT", rc, 3);
    }
    GuiRect16 original, released, current;
    rc = os32gui_win_client_rect(left, &original);
    if (rc) return failed("WIN_CLIENT_RECT", rc, 3);
    IN2_Status before, after;
    rc = api->in2_status(&before);
    if (rc) return failed("in2_status before", rc, 4);
    if (before.acquired) return failed("before.acquired", before.acquired, 4);
#ifdef C_GUI_ACCEPT
    api->serial_puts("C-GUI acquire before\n");
    rc = os32gui_wait(2);
    if (rc < 0) return failed("WAIT before acquire", rc, 4);
#endif
    IN2_Event queued[8];
    int count;
    do { count = api->in2_read(queued, 8); } while (count > 0);
    if (count < 0) return failed("in2_read", count, 4);
    rc = api->in2_acquire(3);
    if (rc) return failed("in2_acquire", rc, 4);
    if (api->in2_read(queued, 1) != 1 || queued[0].type != IN2_EV_LOST ||
        queued[0].u.lost.reason != IN2_LOST_EXCL) return failed("acquire LOST", 0, 4);
#ifdef C_GUI_ACCEPT
    api->serial_puts("C-GUI acquire after\n");
    rc = os32gui_wait(2);
    if (rc < 0) return failed("WAIT after acquire", rc, 4);
#endif
    rc = api->in2_unacquire();
    if (rc) return failed("in2_unacquire", rc, 4);
    if (api->in2_read(queued, 1) != 1 || queued[0].type != IN2_EV_LOST ||
        queued[0].u.lost.reason != IN2_LOST_EXCL) return failed("release LOST", 0, 4);
#ifdef C_GUI_ACCEPT
    api->serial_puts("C-GUI acquire released\n");
    rc = os32gui_wait(2);
    if (rc < 0) return failed("WAIT after release", rc, 4);
#endif
    rc = api->in2_status(&after);
    if (rc) return failed("in2_status after", rc, 4);
    if (after.acquired) return failed("after.acquired", after.acquired, 4);
    if (!before.focus_owner || before.focus_owner != after.focus_owner)
        return failed("focus_owner", after.focus_owner, 4);
    if (before.focus_gen + 2 != after.focus_gen) return failed("focus_gen", after.focus_gen, 4);
#ifdef C_GUI_ACCEPT
    probe_owner = before.focus_owner;
    probe_window = right;
    char ids[100];
    snprintf(ids, sizeof(ids), "C-GUI normal P=%u Q=%u owner=%u kb=%d mouse=%d\n",
             (unsigned)right, (unsigned)left, (unsigned)before.focus_owner, kb, mouse);
    api->serial_puts(ids);
#endif
    api->serial_puts("C-GUI READY\n");
    if (!next_input(2, IN2_EV_KEY, kb, 0x1d, 1) || !api->kbd_is_pressed(0x1d) ||
        !wm_event(GUI_EV_KEY, 1, right)) return 5;
    api->serial_puts("C-GUI MAKE\n");
    if (!next_input(4, IN2_EV_KEY, kb, 0x1d, 0) || api->kbd_is_pressed(0x1d) ||
        !wm_event(GUI_EV_KEY, 0, right)) return 6;
    api->serial_puts("C-GUI BREAK\n");
    if (!next_input(5, IN2_EV_MOVE, mouse, 12, -7)) return 7;
    os32gui_wait(1);
    api->serial_puts("C-GUI MOVE\n");
#ifdef C_GUI_ACCEPT
    /* Give the foreground reader its turn before a WAIT can process the focus click. */
    IN2_MouseState state;
    u32 last = api->get_tick();
    do {
        if (diag_expired(api, last, seconds)) return 8;
        if (api->in2_mouse_state(&state)) return 8;
        if (!state.buttons) api->sys_halt();
    } while (!state.buttons);
#endif
    if (!next_input(6, IN2_EV_BUTTON, mouse, 1, 1)) return 8;
#ifdef C_GUI_ACCEPT
    api->serial_puts("C-GUI BUTTON DOWN\n");
#endif
    if (!wm_event(GUI_EV_FOCUS, 1, left)) return 8;
#ifdef C_GUI_ACCEPT
    probe_window = left;
#endif
    api->serial_puts("C-GUI FOCUS\n");
    if (!next_input(8, IN2_EV_BUTTON, mouse, 0, 1)) return 9;
    os32gui_wait(1);
    api->serial_puts("C-GUI CLICK UP\n");
    if (!next_input(9, IN2_EV_BUTTON, mouse, 1, 1)) return 9;
    os32gui_wait(1);
    api->serial_puts("C-GUI DRAG START\n");
    if (!next_input(10, IN2_EV_MOVE, mouse, 10, 3)) return 9;
    os32gui_wait(1);
#ifdef C_GUI_ACCEPT
    if (os32gui_win_client_rect(left, &current) ||
        current.x != original.x || current.y != original.y) return 9;
#endif
    api->serial_puts("C-GUI DRAG\n");
    if (!next_input(11, IN2_EV_BUTTON, mouse, 0, 1)) return 10;
    os32gui_wait(1);
    if (os32gui_win_client_rect(left, &released)) return 11;
    if (released.x != original.x + 10 || released.y != original.y + 3) {
#ifdef C_GUI_ACCEPT
        snprintf(ids, sizeof(ids), "C-GUI unexpected released rect dx=%d dy=%d\n",
                 released.x - original.x, released.y - original.y);
        api->serial_puts(ids);
#endif
        return 11;
    }
    api->serial_puts("C-GUI UP\n");
    if (!next_input(12, IN2_EV_MOVE, mouse, 12, -7)) return 12;
    os32gui_wait(1);
    if (os32gui_win_client_rect(left, &current) ||
        released.x != current.x || released.y != current.y) return 13;
    api->serial_puts("C-GUI STABLE\n");
    if (!next_input(13, IN2_EV_KEY, kb, 0x1d, 1) || !wm_event(GUI_EV_KEY, 1, left)) return 14;
    api->serial_puts("C-GUI FRONT KEY\n");
    if (!next_input(13, IN2_EV_KEY, kb, 0x1d, 0) || !wm_event(GUI_EV_KEY, 0, left)) return 15;
#ifdef C_GUI_ACCEPT
    api->serial_puts("C-GUI FRONT BREAK\n");
    if (!next_input(13, IN2_EV_BUTTON, mouse, 1, 1)) return 16;
    os32gui_wait(1);
    api->serial_puts("C-GUI HELD\n");
    last = api->get_tick();
    while (api->mouse_available()) {
        if (diag_expired(api, last, seconds)) return 17;
        if (!poll_wm() || os32gui_wait(1) < 0) return 17;
    }
    IN2_DevInfo remaining;
    if (api->in2_dev_count() != 1 || api->in2_dev_info(0, &remaining) ||
        remaining.kind != IN2_DEV_KBD || remaining.dev != kb) return 17;
    if (api->in2_mouse_state(&state)) return 17;
    if (state.buttons) {
        os32gui_wait(1);
        failed("detach buttons", state.buttons, 17);
        last = api->get_tick();
        do {
            if (diag_expired(api, last, seconds)) return 17;
            if (!poll_wm() || os32gui_wait(1) < 0) return 17;
            if (api->in2_mouse_state(&state)) return 17;
        } while (state.buttons);
        return 17;
    }
    if (!next_input(13, IN2_EV_BUTTON, mouse, 0, 1)) return 17;
    os32gui_wait(1);
    api->serial_puts("C-GUI GONE\n");
    if (wait_devices(&kb, &mouse) || api->in2_dev_count() != 2) return 18;
    snprintf(ids, sizeof(ids), "C-GUI re-enumerated kb=%d mouse=%d\n", kb, mouse);
    api->serial_puts(ids);
    api->serial_puts("C-GUI REATTACHED\n");
    if (!next_input(13, IN2_EV_MOVE, mouse, 12, -7)) return 19;
    os32gui_wait(1);
    api->serial_puts("C-GUI FINAL MOVE\n");
#endif
    api->serial_puts("C-GUI DONE\n");
    return 0;
}
