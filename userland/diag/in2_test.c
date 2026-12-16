/* Poll even while a command is being typed. */
#include "os32api.h"

static void gamepad(KernelAPI *api, const IN2_Gamepad *g)
{
    api->kprintf(ATTR_WHITE, " buttons=%04X lt=%d rt=%d lx=%d ly=%d rx=%d ry=%d\n",
                 g->buttons, g->lt, g->rt, g->lx, g->ly, g->rx, g->ry);
}

static void poll_input(KernelAPI *api)
{
    for (int slot = 0; slot < 4; ++slot) {
        IN2_PadCaps c;
        IN2_PadState s;
        int caps = api->in2_pad_caps(slot, &c);
        int state = api->in2_pad_state(slot, &s);
        api->kprintf(ATTR_WHITE, "slot=%d caps=%d state=%d\n", slot, caps, state);
        if (!caps) {
            api->kprintf(ATTR_WHITE, "%s vid=%04X pid=%04X type=%d subtype=%d flags=%04X\n",
                         c.name, c.vid, c.pid, c.type, c.subtype, c.flags);
            api->kprintf(ATTR_WHITE, "size=%u source=%d map_src=%d vib=%d,%d\n",
                         c.size, c.source, c.map_src, c.vib.left, c.vib.right);
            gamepad(api, &c.caps);
        }
        if (!state) {
            api->kprintf(ATTR_WHITE, "packet=%u time=%u", s.packet, s.time_ms);
            gamepad(api, &s.pad);
        }
    }

    IN2_Event events[16];
    int n = api->in2_read(events, 16);
    api->kprintf(ATTR_WHITE, "in2_read=%d\n", n);
    for (int i = 0; i < n; ++i) {
        IN2_Event *e = &events[i];
        api->kprintf(ATTR_WHITE, "dev=%d type=%d time=%u", e->dev, e->type, e->time_ms);
        if (e->type == IN2_EV_PADBTN)
            api->kprintf(ATTR_WHITE, " PADBTN buttons=%04X changed=%04X",
                         e->u.pad.buttons, e->u.pad.changed);
        api->kprintf(ATTR_WHITE, "\n");
    }
}

static char *word(char **line)
{
    char *p = *line;
    while (*p == ' ' || *p == '\t') ++p;
    char *start = p;
    while (*p && *p != ' ' && *p != '\t') ++p;
    if (*p) *p++ = 0;
    *line = p;
    return start;
}

static int decimal(char *s, int max)
{
    int value = 0;
    if (!*s) return -1;
    while (*s) {
        if (*s < '0' || *s > '9') return -1;
        value = value * 10 + (*s++ - '0');
        if (value > max) return -1;
    }
    return value;
}

static int command(KernelAPI *api, char *line)
{
    char *op = word(&line);
    if (!*op || op[1]) return -1;
    if (*op == 'q' && !*word(&line)) return 1;
    if (*op == 'c') {
        char *path = word(&line);
        if (!*path || *word(&line)) return -1;
        api->kprintf(ATTR_WHITE, "c rc=%d\n", api->exec_run(path));
        return 0;
    }
    if (*op == 'v') {
        int slot = decimal(word(&line), 3);
        int left = decimal(word(&line), 65535);
        int right = decimal(word(&line), 65535);
        if (slot < 0 || left < 0 || right < 0 || *word(&line)) return -1;
        IN2_Vibration v = {left, right};
        api->kprintf(ATTR_WHITE, "v rc=%d\n", api->in2_pad_vibrate(slot, &v));
        return 0;
    }
    return -1;
}

int main(int argc, char **argv, KernelAPI *api)
{
    char line[128];
    unsigned used = 0;
    api->kprintf(ATTR_WHITE, "v slot left right | c path | q\n");
    for (;;) {
        poll_input(api);
        int ch = api->kbd_trygetchar();
        if (ch == '\n' || ch == '\r') {
            int rc = -1;
            if (used < sizeof(line)) {
                line[used] = 0;
                rc = command(api, line);
            }
            if (rc > 0) return 0;
            if (rc < 0) api->kprintf(ATTR_WHITE, "invalid command\n");
            used = 0;
        } else if (ch >= 0 && used < sizeof(line)) {
            if (ch < ' ' && ch != '\t') used = sizeof(line);
            else line[used++] = ch;
        }
        u32 start = api->get_tick();
        while (api->get_tick() - start < 5) api->sys_yield();
    }
}
