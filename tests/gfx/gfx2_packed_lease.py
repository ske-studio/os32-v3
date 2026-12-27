"""最終DISPLAY leaseの切替でmode発行と公開各1、通常復元0."""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.gfx2_host import host_check


if __name__ == "__main__":
    host_check(
        "gfx2_packed_lease", ["tests/support/fixtures/gfx2/layer_unused.c", "sys/hal/gfx/v2/format.c",
                              "sys/hal/gfx/v2/enum.c", "sys/hal/gfx/v2/layer_head.c", "sys/hal/gfx/v2/modeset.c", "sys/hal/gfx/v2/surface.c", "sys/hal/gfx/v2/display.c", "sys/kern/exec/lease.c"],
        {}, gc_sections=True,
        cflags=("-Wl,--wrap=gfx2_bind_draw", "-include", "tests/support/fixtures/gfx2/host_irq.h"))
