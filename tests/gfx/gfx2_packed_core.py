"""Exercise packed display transitions in a fresh process per case."""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.gfx2_host import main, run_cases, settle


UNITS = [
    "sys/hal/gfx/gfx_present.c", "sys/hal/gfx/gfx_dirty.c", "sys/hal/gfx/gfx_scroll.c",
    *[f"sys/hal/gfx/v2/{name}.c" for name in (
        "session", "surface", "enum", "display", "session_palette", "draw_bind", "layer_head", "layer_present", "cursor_blend", "draw_dirty",
        "owner_release", "modeset", "v1_bridge", "lock", "palette_state", "submit", "transfer_rows", "extended_2d", "plan_actual", "format", "sw_fill", "sw_copy", "sw_mono", "sw_ckey", "sw_rop", "sw_readback", "sw_hostdata",
        "sw_table", "sw_line", "sw_stretch", "sw_alpha", "sw_rop4", "extended", "video_caps", "video_ext", "video_plan", "video_upload", "video_blit", "video_sample", "window_copy")],
    "lib/divdi3.c", "sys/kern/exec/appslot.c", "sys/kern/kstring.c", "sys/kern/kstring_c.c",
]
FLAGS = ["-DCASE=2", "-DOF_FIXTURE=0", "-Wl,--wrap=layer_head_new,--wrap=gfx2_dirty_alloc", "-D__cdecl=", "-fdata-sections",
         "-Itests/support/fixtures/input_policy"]


def verify(config):
    cases = [(UNITS, FLAGS, [f"-DTEST={case}"]) for case in range(1, 55)]
    failures = []
    for case, result in enumerate(run_cases("gfx2_packed_core", cases, gc_sections=True), 1):
        reason = "packed display transition" if case < 40 or case == 54 else {
            48: "INDEX8 parent palette", 49: "TrueColor parent palette",
        }.get(case, f"packed drawing case {case}")
        try:
            settle(result, {1: reason})
        except SystemExit as exc:
            failures.append(f"case {case} {exc}")
    if failures:
        raise SystemExit("\n".join(failures))


if __name__ == "__main__":
    main(lambda config: None, verify)
