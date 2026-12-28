#include "shell_loop.h"
#include "gui_fallback.h"
#include "sys/dev/video/of_fb/backend_of_fb.h"
#include "rh_observe.h"

#include "fixtures/fail.h"
#include "sys/kern/mm/shlib.h"

static int reason, cfg, font = 1;
static char output[512];
int shlib_reject_reason(void) { return reason; }
int exec_layout_rejected(void) { return 0; }
int sysconfig_get_int(const char *path, const char *key, int def) { return cfg; }
void console_session_clear(void) { output[0] = 0; }

static int sink, ready = 1;
int rshell_active;
GfxBackend gfx_backend_of_fb = {.probe = of_fb_ready};
GfxBackend *display_provider_fallback(void) { return &gfx_backend_of_fb; }
GfxBackend *g_backend = &gfx_backend_of_fb;

const struct pm_rh_colors *pm_rh_full_colors(void)
{
    static const u8 clut[256][3];
    static const struct pm_rh_colors colors = { .clut = clut };
    return &colors;
}

int kcg_file_ready(void) { return font; }
int of_fb_ready(void) { return ready; }
static u32 held;
u32 devres_current(void) { return held; }
u32 display_provider_key(const GfxBackend *be) { return 1; }
int gfx_is_started(void) { return 0; }
int shutdown_display(bool started) { if (!started) held = 0; return 0; }
void gfx_prepare_backend(void) { held = ready; }
void gfx_client_to_gshell(void) {}
void console_text_gdc_stop(void) { sink = 1; }
void console_text_gdc_start(void) { sink = 0; }
int exec_run_shell(const char *cmdline, int line_edit) { return 0; }
void kprintf(u8 attr, const char *fmt, ...) {}
/* 止めた後の行は画面に出ない。0x04 は反転。 */
void shell_print(const char *str, u8 color)
{
    if (!sink && !(color & 4)) __builtin_strcat(output, str);
}
void idle_wait_step(void) {}

#include "release.inc"

int main(void)
{
    struct gui_fallback notice = {0};
    const struct shell_loop_ops *ops = &platform_shell_ops;
    if (ops->prepare(1, &notice) || !sink) return 1;
    ops->loading("gshell", 1, &notice);
    FAIL_IF(__builtin_strcmp(output, "Loading gshell...\n"), "gshell line");
    if (!held) return 5;
    shell_display_release(1);
    ops->result("gshell", -1, 1, 0);
    if (held) return 6;
    if (ops->prepare(0, &notice) || sink) return 2;
    if (ops->prepare(1, &notice) || !sink) return 3;
    output[0] = 0;
    ready = 0;
    if (!ops->prepare(1, &notice) || sink) return 4;
    ops->loading("shell", 0, &notice);
    FAIL_IF(__builtin_strcmp(output, "GUI: display mode not supported -> CUI shell\nLoading shell...\n"), "display");
    console_session_clear();
    ready = 1;
    sink = 1;
    reason = SHLIB_REJECT_MIN_API;
    FAIL_IF(ops->prepare(1, &notice) != 2 || sink, "shlib");
    ops->loading("shell", 0, &notice);
    notice = (struct gui_fallback){0};
    ops->loading("shell", 0, &notice);
    FAIL_IF(__builtin_strcmp(output, "GUI shlib: needs a newer kernel -> CUI shell\n"
             "  update the kernel first (hsync boot / deploy-kernel)\nLoading shell...\nLoading shell...\n"),
             "one warning");
    console_session_clear();
    font = 0;
    sink = 1;
    FAIL_IF(ops->prepare(1, &notice) != 1 || sink, "KCG");
    gui_fallback_exec(-1, 0, &notice);
    ops->loading("shell", 0, &notice);
    FAIL_IF(__builtin_strcmp(output, "gshell load failed -> CUI shell\nLoading shell...\n"), "load");
    return 0;
}
