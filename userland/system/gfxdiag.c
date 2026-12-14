/* GFX_LIB2_D8 §5. Both machines use INDEX8 transfers and head zero. */
#include "os32api.h"
#include "os32_gfx2_draw.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static KernelAPI *api;

static void print(const char *s)
{
    while (*s) api->shell_putchar(*s++, ATTR_WHITE);
}

static int child(char **args)
{
    int a = atoi(args[0]), head = atoi(args[1]);
    int x = atoi(args[2]), y = atoi(args[3]), w = atoi(args[4]), h = atoi(args[5]);
    int raw = api->gfx2_present(a, head, x, y, w, h);
    int draw = api->gfx2_present_draw(a, head, x, y, w, h);
    return (raw && raw != OS32_ERR_BUSY) || draw != OS32_ERR_BUSY;
}

static int display(GX *g, u32 a, GFX2_HeadInfo *head, int owner)
{
    GXSurface *screen;
    GXRect r = {head->w / 2 - 1, head->h / 2 - 1, 2, 2};
    GXRect around = {r.x - 1, r.y - 1, 4, 4};
    int rc = gfx2_draw_screen(g, &screen);
    if (!rc) rc = gfx2_draw_fill(screen, around, (GXColor){GX_COLOR_INDEX, owner ? 0 : 15});
    if (!rc) rc = gfx2_draw_present(g, &around);
    if (rc || !owner) return rc;

    rc = gfx2_draw_fill(screen, r, (GXColor){GX_COLOR_INDEX, 15});
    if (!rc)
        rc = gfx2_draw_fill(screen, (GXRect){r.x - 1, r.y, 1, 1}, (GXColor){GX_COLOR_INDEX, 15});
    if (!rc) rc = gfx2_draw_flush(g);
    if (rc) return rc;

    char command[96];
    snprintf(command, sizeof(command), "/bin/gfxdiag.bin child %u %u %d %d %d %d",
             (unsigned)a, (unsigned)head->head, r.x, r.y, r.w, r.h);
    int kind, code;
    rc = api->exec_run(command);
    if (!rc) rc = api->exec_last_result(&kind, &code);
    if (rc) return rc;
    if (kind != EXEC_KIND_EXITED || code) return 1;
    api->kbd_getkey(); /* Capture A, including the neighbour. */
    rc = gfx2_draw_present(g, &r); /* GX waits for queued work before present_draw. */
    if (!rc) api->kbd_getkey(); /* Capture B inside R only. */
    return rc;
}

static int surface(GX *g, int rotate)
{
    GXSurface *src, *screen;
    GXRect local = {0, 0, 3, 3}, area = {16, 80, 3, 3};
    u8 pixels[] = {1, 2, 3, 4, 0, 6, 7, 8, 9}, got[9];
    int rc = gfx2_draw_create(g, 3, 3, GFX2_FMT_INDEX8, GX_USAGE_CPU, &src);
    if (rc) return rc;
    rc = gfx2_draw_put(src, local, pixels, 3);
    if (!rc) rc = gfx2_draw_get(src, local, got, 3);
    if (!rc && memcmp(pixels, got, sizeof(got))) rc = 1;
    if (!rc && rotate) {
        /* Quarter turn, fixed-point step 255/256. Key zero preserves 15. */
        const u8 expected[] = {2, 15, 15, 2, 15, 15, 1, 4, 4};
        rc = gfx2_draw_screen(g, &screen);
        if (!rc) rc = gfx2_draw_fill(screen, area, (GXColor){GX_COLOR_INDEX, 15});
        if (!rc) rc = gfx2_draw_rotated(screen, 17, 81, src, 128);
        if (!rc) rc = gfx2_draw_get(screen, area, got, 3);
        if (!rc && memcmp(expected, got, sizeof(got))) rc = 1;
        if (!rc) rc = gfx2_draw_present(g, &area);
    }
    int release = gfx2_draw_free(src);
    return rc ? rc : release;
}

static int mode(GX *g, u32 a, u32 fmt, u32 home)
{
    int n = api->gfx2_mode_count(a, 0, fmt);
    if (n <= 0) return n ? n : 1;
    u32 target = home;
    int found = 0;
    for (int i = 0; i < n; i++) {
        GFX2_ModeInfo m;
        int rc = api->gfx2_mode_get(a, 0, fmt, i, &m);
        if (rc) return rc;
        if (m.id == home) found = 1;
        else target = m.id;
    }
    if (!found) return 1;
    u32 ids[] = {target, home};
    for (int i = 0; i < 2; i++) {
        GFX2_HeadInfo head;
        int rc = gfx2_draw_mode(g, ids[i]);
        if (!rc) rc = api->gfx2_head_info(a, 0, &head);
        if (rc) return rc;
        if (head.mode_id != ids[i]) return 1;
    }
    return 0;
}

static int run(GX *g, const char *item)
{
    int count = api->gfx2_adapter_count();
    for (int a = 0; a < count; a++) {
        GFX2_AdapterInfo info;
        GFX2_SessionInfo session;
        GFX2_HeadInfo head;
        int rc = api->gfx2_adapter_info(a, &info);
        if (rc) return rc;
        if (!(info.flags & GFX2_AF_ACTIVE)) continue;
        rc = api->gfx2_session_info(a, &session);
        if (!rc) rc = api->gfx2_head_info(a, 0, &head);
        if (rc) return rc;
        if (session.transfer_fmt != GFX2_FMT_INDEX8) return 1;
        if (!strcmp(item, "mode")) return mode(g, a, session.display_fmt, head.mode_id);
        if (!strcmp(item, "surface") || !strcmp(item, "rotate"))
            return surface(g, !strcmp(item, "rotate"));
        return display(g, a, &head, !strcmp(item, "owner"));
    }
    return count < 0 ? count : 1;
}

int main(int argc, char **argv, KernelAPI *kernel)
{
    api = kernel;
    const char *item = argc > 1 ? argv[1] : "display";
    if (argc == 8 && !strcmp(item, "child")) return child(argv + 2);
    if (argc > 2 || (strcmp(item, "display") && strcmp(item, "owner") &&
                     strcmp(item, "surface") && strcmp(item, "mode") && strcmp(item, "rotate"))) {
        print("usage: gfxdiag [display|owner|surface|mode|rotate]\n");
        return 2;
    }
    GX *g;
    int rc = gfx2_draw_enter(0, &g);
    if (!rc) {
        rc = run(g, item);
        int close_rc = gfx2_draw_close(g);
        if (!rc) rc = close_rc;
    }
    char line[64];
    if (rc) snprintf(line, sizeof(line), "gfxdiag %s FAIL rc=%d\n", item, rc);
    else snprintf(line, sizeof(line), "gfxdiag %s OK\n", item);
    print(line);
    return !!rc;
}
