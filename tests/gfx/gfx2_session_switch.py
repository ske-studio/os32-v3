"""Exercise the real display entry points with modeled hardware."""
from pathlib import Path
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT))
from tests.support.gfx2_host import main, run_host

CASES = {
    1: "300 KiB parent snapshot",
    2: "parent scan, draw and grant restoration",
    3: "CUI scanout survives shell exit",
    4: "child grant closed at leave",
    7: "failed session releases detached snapshot",
    22: "OF parent grant on current adapter generation",
    23: "restore bind failure",
    24: "OF restore grant failure",
    25: "physical restore failure",
    27: "child start rollback",
    28: "failed child start rollback",
    29: "legacy init consumes reservation once",
    30: "new enter consumes reservation once",
    31: "OF console fallback runs once",
    32: "rebind failure clears active state",
    33: "declared child reports missing reservation",
    34: "planar parent banks and dirty history",
    35: "failed DRAW capture preserves parent binding",
    36: "bound DRAW mode_set preserves or retires resources",
}


def verify(config):
    failures = []
    for case, observation in CASES.items():
        modes = ((400, 0), (400, 399), (400, 137), (200, 137)) if case == 34 else ((0, 0),)
        for height, origin in modes:
            try:
                run_case(case, observation, origin, height)
            except SystemExit as exc:
                failures.append(str(exc))
    if failures:
        raise SystemExit("\n".join(failures))


def run_case(case, observation, origin, height):
    flags = [f"-DCASE={case}", "-D__cdecl=", "-fdata-sections",
             "-Itests/support/fixtures/input_policy"]
    platform_sources = []
    if case in (34, 35, 36):
        platform_sources.append("sys/platform/pc98/video/gfx_vram.c")
        flags += [f"-DPARENT_ORIGIN={origin}", f"-DPARENT_HEIGHT={height}"]
    if case == 36:
        platform_sources.append("sys/hal/gfx/v2/palette_state.c")
    with tempfile.TemporaryDirectory() as temporary:
        if case in (3, 22, 24, 31):
            # Exercise the real OF grant and palette policy, with the same
            # graphics core and a test provider replacing device operations.
            source = (ROOT / "sys/platform/powermac/display_provider.c").read_text()
            palette = source[source.index("int display_provider_set_palette("):
                             source.index("static struct of_fb_desc saved;")]
            grant = source[source.index("static int present_owner;"):
                           source.index("/* The selected mode's width")]
            body = Path(temporary) / "provider.inc"
            body.write_text(palette + grant)
            flags += ["-DOF_FIXTURE=1", "-include", "gfx_hal.h",
                      "-include", "sys/platform/powermac/platform_display_fallback.h",
                      f'-DGFX2_PROVIDER_BODY="{body}"']
        else:
            flags += ["-DOF_FIXTURE=0"]
        run_host("gfx2_session_switch", [
            "sys/hal/gfx/gfx_present.c", "sys/hal/gfx/gfx_dirty.c", "sys/hal/gfx/gfx_scroll.c",
            "sys/hal/gfx/v2/session.c", "sys/hal/gfx/v2/surface.c",
            "sys/hal/gfx/v2/enum.c", "sys/hal/gfx/v2/display.c",
            "sys/hal/gfx/v2/session_palette.c", "sys/hal/gfx/v2/draw_bind.c", "sys/hal/gfx/v2/draw_dirty.c",
            "sys/hal/gfx/v2/modeset.c", "sys/hal/gfx/v2/v1_bridge.c",
            "sys/hal/gfx/v2/lock.c", "sys/kern/exec/appslot.c", "sys/kern/kstring_c.c",
            *platform_sources,
        ], {1: observation}, gc_sections=True, cflags=flags)


if __name__ == "__main__":
    main(lambda config: None, verify)
