"""Exercise mode entry, binding, palette and route with the PC-98 provider and modeled VRAM and DAC."""
from pathlib import Path
import sys

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT))
from tests.support.gfx2_host import main, run_host

SOURCES = [
    *sorted(p.relative_to(ROOT) for p in (ROOT / "sys/hal/gfx/v2").glob("*.c")),
    "sys/hal/gfx/gfx_core.c", "sys/hal/gfx/gfx_dirty.c", "sys/hal/gfx/gfx_policy.c",
    "sys/hal/gfx/gfx_present.c", "sys/hal/gfx/gfx_scroll.c", "sys/hal/gfx/palette.c",
    "sys/platform/pc98/video/planar_mode.c",
    "sys/platform/pc98/video/planar_present.c",
    "sys/platform/pc98/video/planar_rows.c",
    "sys/platform/pc98/video/planar_draw.c",
    "sys/platform/pc98/video/backend_pc98.c", "sys/platform/pc98/video/gfx_vram.c",
    "sys/platform/pc98/gfx_selector.c", "sys/platform/pc98/gfx_init.c",
    "sys/platform/pc98/gfx_scroll.c", "sys/platform/pc98/display.c",
    "lib/divdi3.c", "sys/kern/exec/ring3_str.c", "sys/kern/exec/appslot.c", "sys/kern/kstring_c.c",
]
FLAGS = ["-D__cdecl=", "-fdata-sections", "-Itests/support/fixtures/input_policy",
         "-include", "tests/support/fixtures/gfx2/gfx2_pc98_base.inc",
         "-Wl,--wrap=display_restore_98"]

def verify(config):
    for case in range(10):
        run_host("gfx2_pc98_bind", [*SOURCES, "sys/platform/pc98/video/pc98_route.c",
                 "sys/kern/exec/shell_service.c", "sys/kern/exec/surface_query.c",
                 "sys/kern/exec/lease.c", "sys/platform/pc98/display_bundle.c"],
                 {1: "PC-98 raw mode entry", 2: "PC-98 default DAC palette",
                  3: "unexpected PC-98 fixture access", 4: "PC-98 startup scroll retrace",
                  5: "PC-98 native modes", 6: "PC-98 DRAW binding",
                  7: "PC-98 raster palette at bind", 8: "PC-98 effective palette",
                  9: "PC-98 route restoration", 10: "PC-98 shutdown pages",
                  13: "PC-98 parent lease", 11: "PC-98 parent restoration"},
                 gc_sections=True, cflags=[*FLAGS, f"-DPARENT_CASE={case}"])


if __name__ == "__main__":
    main(lambda config: None, verify)
