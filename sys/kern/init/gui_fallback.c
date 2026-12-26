#include "gui_fallback.h"
#include "sys/kern/mm/shlib.h"
#include "exec.h"

int gui_fallback_shlib(struct gui_fallback *out)
{
    switch (shlib_reject_reason()) {
    case SHLIB_REJECT_LAYOUT:
        *out = (struct gui_fallback){
            .warning = "GUI shlib: ABI or layout mismatch; rebuild required -> CUI shell",
        };
        return 1;
    case SHLIB_REJECT_MIN_API:
        *out = (struct gui_fallback){
            .warning = "GUI shlib: needs a newer kernel -> CUI shell",
            .help = "  update the kernel first (hsync boot / deploy-kernel)",
        };
        return 1;
    default:
        return 0;
    }
}

void gui_fallback_exec(int rc, int layout_rejected, struct gui_fallback *out)
{
    out->help = 0;
    out->warning = rc == EXEC_ERR_FAULT
                 ? "gshell crashed 3x -> CUI shell"
                 : layout_rejected == EXEC_REJECT_MIN_API
                 ? "gshell requires newer kernel -> CUI shell"
                 : layout_rejected
                 ? "gshell: ABI or layout mismatch; rebuild required -> CUI shell"
                 : "gshell load failed -> CUI shell";
}
