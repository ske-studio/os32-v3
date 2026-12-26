#include "os32api.h"
#include "../lib/rt/diag_wait.h"
#include <string.h>

static int seconds;

static int check(KernelAPI *api, const char *command)
{
    int gone = !strcmp(command, "gone");
    if (api->mouse_available() != !gone) return 1;
    if (!strcmp(command, "present")) {
        IN2_Status before, after;
        if (api->in2_status(&before) || before.acquired ||
            api->in2_acquire(IN2_EXCL_KBD | IN2_EXCL_MOUSE) ||
            api->in2_status(&after) || !after.acquired || api->in2_unacquire() ||
            api->in2_status(&after) || after.acquired ||
            after.focus_owner != before.focus_owner || after.focus_gen != before.focus_gen + 2)
            return 8;
    }
    MouseInfo m;
    memset(&m, 0xa5, sizeof(m));
    api->mouse_poll(&m);
    if (m.mode != !gone) return 2;
    if (!strcmp(command, "edge"))
        return m.x == 799 && m.y == 599 ? 0 : 3;
    if (!strcmp(command, "motion"))
        return m.x == 88 && m.y == 153 && m.dx == 12 && m.dy == -7 &&
               m.buttons == 1 ? 0 : 4;
    if (!strcmp(command, "reattached")) {
        if (m.dx || m.dy) return 5;
        return m.buttons == 1 ? 8 : m.buttons ? 5 : 0;
    }
    if (gone || !strcmp(command, "present"))
        return m.dx || m.dy || m.buttons ? 5 : 0;
    if (!strcmp(command, "start")) {
        api->mouse_set_bounds(80, 160, 80, 160);
        api->mouse_set_bounds(72, 144, 88, 176);
        return 0;
    }
    if (!strcmp(command, "cursor")) {
        int key;

        /* Hold each frame until the host has sampled it, before RSH output. */
        /* A doubled or repeated key from the previous step is skipped. */
        if ((diag_wait_key(api, seconds) & 0xff) != 's') return 6;
        api->mouse_cursor_set_mode(MOUSE_CURSOR_TEXT);
        api->mouse_cursor_show();
        while (((key = diag_wait_key(api, seconds)) & 0xff) == 's') {}
        api->mouse_cursor_hide();
        api->mouse_cursor_set_mode(MOUSE_CURSOR_NONE);
        if ((key & 0xff) != 'h') return 6;
        while (((key = diag_wait_key(api, seconds)) & 0xff) == 'h') {}
        return (key & 0xff) == 'a' ? 0 : 6;
    }
    return 7;
}

int main(int argc, char **argv, KernelAPI *api)
{
    seconds = diag_option(api, &argc, argv, DIAG_PROBE_SECONDS, DIAG_MODES);
    if (seconds <= 0) return 1;
    int rc = argc == 2 ? check(api, argv[1]) : 7;
    api->shell_putchar('0' + rc, ATTR_WHITE);
    api->shell_putchar('\n', ATTR_WHITE);
    return rc;
}
