"""Exercise packed display transitions in a fresh process per case."""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.gfx2_host import main, run_host


def verify(config):
    failures = []
    for case in range(1, 50):
        try:
            run_host("gfx2_packed_core", [
                "sys/hal/gfx/gfx_present.c", "sys/hal/gfx/gfx_dirty.c", "sys/hal/gfx/gfx_scroll.c",
                *[f"sys/hal/gfx/v2/{name}.c" for name in (
                    "session", "surface", "enum", "display", "session_palette", "draw_bind", "draw_dirty",
                    "owner_release", "modeset", "v1_bridge", "lock", "palette_state", "submit", "plan_actual", "format", "packed_sw", "extended", "window_copy")],
                "sys/kern/exec/appslot.c", "sys/kern/kstring_c.c",
            ], {1: "packed display transition" if case < 40 else {48: "raw parent palette", 49: "TrueColor parent palette"}.get(case, f"packed drawing case {case}")}, gc_sections=True, cflags=[
                "-DCASE=2", "-DOF_FIXTURE=0", "-D__cdecl=", "-fdata-sections",
                "-Itests/support/fixtures/input_policy", f"-DTEST={case}"])
        except SystemExit as exc:
            failures.append(f"case {case} {exc}")
    if failures:
        raise SystemExit("\n".join(failures))


if __name__ == "__main__":
    main(lambda config: None, verify)
