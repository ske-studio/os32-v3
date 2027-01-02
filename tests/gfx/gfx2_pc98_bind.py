"""Exercise mode entry, binding, palette and route with the PC-98 provider and modeled VRAM and DAC."""
import os
from pathlib import Path
import sys

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT))
from tests.support.gfx2_host import main, run_cases, settle

SOURCES = [
    *sorted(p.relative_to(ROOT) for p in (ROOT / "sys/hal/gfx/v2").glob("*.c")),
    "sys/hal/gfx/gfx_core.c", "sys/hal/gfx/gfx_dirty.c", "sys/hal/gfx/gfx_policy.c",
    "sys/hal/gfx/gfx_present.c", "sys/hal/gfx/gfx_scroll.c", "sys/hal/gfx/palette.c",
    "sys/platform/pc98/video/planar_mode.c",
    "sys/platform/pc98/video/planar_present.c",
    "sys/platform/pc98/video/planar_rows.c",
    "sys/platform/pc98/video/planar_draw.c",
    "sys/platform/pc98/video/backend_pc98.c", "sys/platform/pc98/video/gfx_vram.c",
    "sys/hal/gfx/provider.c", "sys/platform/pc98/gfx_selector.c", "sys/platform/pc98/gfx_init.c",
    "sys/platform/pc98/gfx_scroll.c", "sys/platform/pc98/display.c",
    "lib/divdi3.c", "sys/kern/exec/ring3_str.c", "sys/kern/exec/appslot.c", "sys/kern/kstring.c", "sys/kern/kstring_c.c",
]
FLAGS = ["-D__cdecl=", "-fdata-sections", "-Itests/support/fixtures/input_policy",
         "-include", "tests/support/fixtures/gfx2/gfx2_pc98_base.inc",
         "-Wl,--wrap=display_restore_98"]

UNITS = [*SOURCES, "sys/platform/pc98/video/pc98_route.c",
         "sys/kern/exec/shell_service.c", "sys/kern/exec/surface_query.c",
         "sys/kern/exec/lease.c"]


def settle_case(case, result):
    shutdown = "gfx_shutdown" if case == 4 else "gfx_leave_for"
    settle(result, {
        1: "PC-98 raw mode entry", 2: "PC-98 default DAC palette",
        3: "unexpected PC-98 fixture access", 4: "PC-98 startup scroll retrace",
        5: "PC-98 native modes", 6: "PC-98 DRAW binding",
        7: "PC-98 raster palette at bind", 8: "PC-98 effective palette",
        9: "PC-98 route restoration", 10: f"PC-98 shutdown pages: {shutdown}",
        13: "PC-98 parent lease", 11: "PC-98 parent restoration",
        14: "PC-98 parent restoration: display or grant active after leave",
        15: "PC-98 parent restoration: unexpected page, STOP or child pixels",
        16: "PC-98 parent restoration: undrawn pixel after resume",
        17: "PC-98 DRAW binding: NOSYS with zero allocations and unchanged display",
        18: "PC-98 DRAW binding: same-mode bind OUT sequence",
        19: "PC-98 DRAW binding: plane mismatch after first partial present",
        21: "PC-98 layer allocation failure changed mode or palette",
        20: "PC-98 DRAW binding: first bind NOSPC changed the display",
    })


def verify(config):
    # Check DRAW before native mode enumeration can reject a missing native table.
    remaining = (2, 1, 3, 5, 6, 7, 8, 9, 11)
    order = (10, 0, 4, *remaining)
    units = [*UNITS, *(f"userland/lib/gfx/v2/{name}.c" for name in ("context", "modekey", "exclusive", "surface"))]
    headers = Path(os.environ.get("CROSS_DIR", "/home/hight/opt/cross")) / "i386-elf/include"
    flags = [*FLAGS, "-DGX_SHLIB", "-isystem", str(headers)]
    cases = [(units, flags, [f"-DPARENT_CASE={case}"]) for case in order]
    results = dict(zip(order, run_cases("gfx2_pc98_bind", cases, gc_sections=True)))
    settle_case(10, results[10])
    shutdown_failures = []
    for case in (0, 4):
        try:
            settle_case(case, results[case])
        except SystemExit as failure:
            shutdown_failures.append(str(failure))
    if shutdown_failures:
        raise SystemExit("\n".join(shutdown_failures))
    # The partial parent exposes use of front pixels even when capture also does I/O.
    for case in remaining:
        settle_case(case, results[case])


if __name__ == "__main__":
    main(lambda config: None, verify)
