#include "gui_fallback.h"
#include "sys/kern/mm/shlib.h"
#include "exec.h"
#include "fixtures/fail.h"

static int reason;
int shlib_reject_reason(void) { return reason; }

int main(void)
{
    struct gui_fallback msg = {0};
    FAIL_IF(gui_fallback_shlib(&msg), "unloaded");
    reason = SHLIB_REJECT_MIN_API;
    FAIL_IF(!gui_fallback_shlib(&msg) || !msg.help ||
            __builtin_strcmp(msg.warning, "GUI shlib: needs a newer kernel -> CUI shell") ||
            __builtin_strcmp(msg.help, "  update the kernel first (hsync boot / deploy-kernel)"),
            "kernel update");
    reason = SHLIB_REJECT_LAYOUT;
    FAIL_IF(!gui_fallback_shlib(&msg) || msg.help ||
            __builtin_strcmp(msg.warning, "GUI shlib: ABI or layout mismatch; rebuild required -> CUI shell"),
            "layout");
    static const struct { int rc, rejected; const char *warning; } cases[] = {
        { EXEC_ERR_FAULT, 0, "gshell crashed 3x -> CUI shell" },
        { -1, EXEC_REJECT_MIN_API, "gshell requires newer kernel -> CUI shell" },
        { -1, 1, "gshell: ABI or layout mismatch; rebuild required -> CUI shell" },
        { -1, 0, "gshell load failed -> CUI shell" },
    };
    for (unsigned i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        gui_fallback_exec(cases[i].rc, cases[i].rejected, &msg);
        FAIL_IF(msg.help || __builtin_strcmp(msg.warning, cases[i].warning), "exec warning");
    }
    return 0;
}
