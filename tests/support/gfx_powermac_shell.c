#include "shell_loop_ops.h"
#include "sys/dev/video/of_fb/backend_of_fb.h"
#include "rh_observe.h"

static int sink, ready = 1;
int rshell_active;
GfxBackend gfx_backend_of_fb;
GfxBackend *g_backend = &gfx_backend_of_fb;

const struct pm_rh_colors *pm_rh_full_colors(void)
{
    static const u8 clut[256][3];
    static const struct pm_rh_colors colors = { .clut = clut };
    return &colors;
}

int kcg_file_ready(void) { return 1; }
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
void shell_print(const char *str, u8 color) {}
void idle_wait_step(void) {}

int main(void)
{
    const struct shell_loop_ops *ops = &pm_shell_loop_ops;
    if (ops->prepare(1) || !sink) return 1;
    if (!held) return 5;
    ops->result("gshell", -1, 1, 0);
    if (held) return 6;
    if (ops->prepare(0) || sink) return 2;
    if (ops->prepare(1) || !sink) return 3;
    ready = 0;
    if (!ops->prepare(1) || sink) return 4;
    return 0;
}
