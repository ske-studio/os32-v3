/* Poll even while a command is being typed. */
#include "os32api.h"
#include "../lib/rt/diag_wait.h"
#include "utf8.h"

static void gamepad(KernelAPI *api, const IN2_Gamepad *g)
{
    api->kprintf(ATTR_WHITE, " buttons=%04X lt=%d rt=%d lx=%d ly=%d rx=%d ry=%d\n",
                 g->buttons, g->lt, g->rt, g->lx, g->ly, g->rx, g->ry);
}

struct snapshot {
    int caps, state;
    IN2_PadCaps info;
    u32 packet;
};

static int poll_input(KernelAPI *api, struct snapshot *prev, int first, char *line)
{
    int changed = 0, active = 0;
    for (int slot = 0; slot < 4; ++slot) {
        IN2_PadCaps c;
        IN2_PadState s;
        int caps = api->in2_pad_caps(slot, &c);
        int state = api->in2_pad_state(slot, &s);
        struct snapshot *old = &prev[slot];
        if (!first && caps == old->caps && state == old->state &&
            (state || s.packet == old->packet) &&
            (caps || !__builtin_memcmp(&c, &old->info, sizeof(c)))) continue;
        if (!first && (caps != old->caps || state != old->state ||
                       (!state && s.packet != old->packet))) active = 1;
        old->caps = caps;
        old->state = state;
        if (!caps) old->info = c;
        if (!state) old->packet = s.packet;
        if (!changed && *line) api->kprintf(ATTR_WHITE, "\n");
        changed = 1;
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
    if (n > 0 && !changed && *line) api->kprintf(ATTR_WHITE, "\n");
    if (n > 0) api->kprintf(ATTR_WHITE, "in2_read=%d\n", n);
    for (int i = 0; i < n; ++i) {
        IN2_Event *e = &events[i];
        api->kprintf(ATTR_WHITE, "dev=%d type=%d time=%u", e->dev, e->type, e->time_ms);
        if (e->type == IN2_EV_MOVE || e->type == IN2_EV_BUTTON ||
            e->type == IN2_EV_WHEEL || e->type == IN2_EV_PADBTN) active = 1;
        if (e->type == IN2_EV_WHEEL)
            api->kprintf(ATTR_WHITE, " WHEEL delta=%d", e->u.wheel.delta);
        if (e->type == IN2_EV_BUTTON)
            api->kprintf(ATTR_WHITE, " BUTTON down=%02X changed=%02X",
                         e->u.btn.down, e->u.btn.changed);
        if (e->type == IN2_EV_PADBTN)
            api->kprintf(ATTR_WHITE, " PADBTN buttons=%04X changed=%04X",
                         e->u.pad.buttons, e->u.pad.changed);
        api->kprintf(ATTR_WHITE, "\n");
    }
    if ((changed || n > 0) && *line) api->kprintf(ATTR_WHITE, "%s", line);
    return active;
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

static int command(KernelAPI *api, char *line)
{
    char *op = word(&line);
    if (!*op || op[1]) return -1;
    if (*op == 'c') {
        char *path = word(&line);
        if (!*path || *word(&line)) return -1;
        api->kprintf(ATTR_WHITE, "c rc=%d\n", api->exec_run(path));
        return 0;
    }
    if (*op == 'v') {
        int slot = diag_decimal(word(&line), 3);
        int left = diag_decimal(word(&line), 65535);
        int right = diag_decimal(word(&line), 65535);
        if (slot < 0 || left < 0 || right < 0 || *word(&line)) return -1;
        IN2_Vibration v = {left, right};
        api->kprintf(ATTR_WHITE, "v rc=%d\n", api->in2_pad_vibrate(slot, &v));
        return 0;
    }
    return -1;
}

int main(int argc, char **argv, KernelAPI *api)
{
    int seconds = diag_option(api, &argc, argv, DIAG_SECONDS, DIAG_POSITIONAL);
    if (seconds <= 0) return 1;
    struct snapshot prev[4];
    char line[128] = "";
    unsigned used = 0, excess = 0;
    u8 key[UTF8_MAX_BYTES + 1];
    int bytes = 0;
    int first = 1;
    u32 last = api->get_tick();
    api->kprintf(ATTR_WHITE, "v slot left right | c path | q/ESC to quit | idle %d s\n", seconds);
    for (;;) {
        int active = poll_input(api, prev, first, line);
        first = 0;
        int ch = api->kbd_trygetchar();
        if (!used && (ch == 'q' || ch == 27)) {
            api->kprintf(ATTR_WHITE, "%s", ch == 'q' ? "q\n" : "\n");
            return 0;
        }
        if (ch == '\n' || ch == '\r' || ch == 27) {
            api->kprintf(ATTR_WHITE, "\n");
            if (ch != 27 && (excess || bytes || command(api, line) < 0))
                api->kprintf(ATTR_WHITE, "invalid command\n");
            used = excess = bytes = 0;
        } else if (ch == '\b' && excess) {
            --excess;
        } else if (ch == '\b' && used) {
            do { --used; } while (used && UTF8_IS_CONT(line[used]));
            u32 cp = utf8_decode((u8 *)line + used).codepoint;
            if (!unicode_to_ank(cp)) api->shell_putchar('\b', ATTR_WHITE);
            api->shell_putchar('\b', ATTR_WHITE);
        } else if (ch == '\t' || (ch >= ' ' && ch != 127)) {
            key[bytes++] = ch == '\t' ? ' ' : ch;
            if (bytes == utf8_char_bytes(key)) {
                if (excess || used + bytes >= sizeof(line)) {
                    ++excess;
                } else {
                    key[bytes] = 0;
                    for (int i = 0; i < bytes; ++i) line[used++] = key[i];
                    api->shell_print_utf8((char *)key, ATTR_WHITE);
                }
                bytes = 0;
            }
        }
        line[used] = 0;
        u32 start = api->get_tick();
        if (diag_idle(api, &last, start, seconds, ch >= 0 || active)) return 0;
        while (api->get_tick() - start < 5) api->sys_yield();
    }
}
