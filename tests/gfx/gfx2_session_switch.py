"""Exercise the real display entry points with modeled hardware."""
from pathlib import Path
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT))
from tests.support.gfx2_host import main, run_cases, settle

CASES = {
    1: "one page parent header",
    2: "parent binding and grant restoration",
    3: "CUI scanout survives shell exit",
    4: "child grant closed at leave",
    5: "builtin rollback",
    6: "CUI builtin restoration",
    7: "failed session releases detached snapshot",
    8: "child publication rollback",
    9: "partial exchange rollback",
    10: "CUI child interrupt stops display",
    22: "OF parent grant on current adapter generation",
    23: "restore bind failure",
    24: "OF restore grant failure",
    25: "restore allocation failure",
    27: "child start rollback",
    28: "failed child start rollback",
    29: "legacy init consumes reservation once",
    30: "new enter consumes reservation once",
    31: "OF console fallback runs once",
    32: "rebind failure clears active state",
    33: "declared child reports missing reservation",
    34: "same adapter handoff",
    37: "400 to 200 and back",
    38: "200 to 400 and back",
    39: "child mode change",
    35: "header allocation failure preserves parent binding",
    36: "bound DRAW mode_set preserves or retires resources",
}


UNITS = [
    "sys/hal/gfx/gfx_present.c", "sys/hal/gfx/gfx_dirty.c", "sys/hal/gfx/gfx_scroll.c",
    "sys/hal/gfx/v2/session.c", "sys/hal/gfx/v2/surface.c",
    "sys/hal/gfx/v2/enum.c", "sys/hal/gfx/v2/display.c",
    "sys/hal/gfx/v2/session_palette.c", "sys/hal/gfx/v2/draw_bind.c", "sys/hal/gfx/v2/layer_head.c", "sys/hal/gfx/v2/layer_present.c", "sys/hal/gfx/v2/cursor_blend.c", "sys/hal/gfx/v2/format.c", "sys/hal/gfx/v2/draw_dirty.c",
    "sys/hal/gfx/v2/modeset.c", "sys/hal/gfx/v2/v1_bridge.c",
    "sys/hal/gfx/v2/lock.c", "sys/kern/exec/appslot.c", "sys/kern/kstring_c.c",
]
FLAGS = ["-DOBSERVE_PARENT", "-Wl,--wrap=gfx2_layer_unpark", "-Wl,--wrap=layer_head_new,--wrap=gfx2_dirty_alloc", "-D__cdecl=", "-fdata-sections", "-Itests/support/fixtures/input_policy"]


def verify(config):
    with tempfile.TemporaryDirectory() as temporary:
        # Exercise the real OF grant and palette policy, with the same
        # graphics core and a test provider replacing device operations.
        source = (ROOT / "sys/platform/powermac/display_provider.c").read_text()
        palette = source[source.index("int display_provider_set_palette("):
                         source.index("static struct of_fb_desc saved;")]
        grant = source[source.index("static int present_owner;"):
                       source.index("/* The selected mode's width")]
        body = Path(temporary) / "provider.inc"
        body.write_text(palette + grant)

        cases = []
        observations = []
        for case, observation in CASES.items():
            flags = FLAGS
            marks = [f"-DCASE={case}"]
            if case in (3, 8, 22, 24, 31):
                flags = [*FLAGS, "-include", "gfx_hal.h",
                         "-include", "sys/platform/powermac/platform_display_fallback.h"]
                marks += ["-DOF_FIXTURE=1", f'-DGFX2_PROVIDER_BODY="{body}"']
            else:
                marks.append("-DOF_FIXTURE=0")
            sources = ["tests/support/fixtures/gfx2/layer_unused.c",
                       *UNITS, "sys/hal/gfx/v2/palette_state.c"]
            if case == 10:
                sources.append("sys/input/input_interrupt.c")
                flags = [*flags, "-include", "tests/support/fixtures/gfx2/interrupt_irq.h"]
            cases.append((sources, flags, marks))
            observations.append({1: observation})

        failures = []
        for result, reasons in zip(run_cases("gfx2_session_switch", cases, gc_sections=True), observations):
            try:
                settle(result, reasons)
            except SystemExit as exc:
                failures.append(str(exc))
        if failures:
            raise SystemExit("\n".join(failures))


if __name__ == "__main__":
    main(lambda config: None, verify)
