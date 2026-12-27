"""予約3箇所の失敗で旧token/PTEと3役が不変、物理変更前の失敗では同世代で再取得。仮切替中はsource取得とmapが0."""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.gfx2_host import host_check


if __name__ == "__main__":
    host_check(
        "gfx2_planar_reserve", ["tests/support/fixtures/gfx2/layer_unused.c", "sys/hal/gfx/v2/format.c",
                                "sys/hal/gfx/v2/enum.c", "sys/hal/gfx/v2/layer_head.c", "sys/hal/gfx/v2/modeset.c", "sys/hal/gfx/v2/surface.c", "sys/hal/gfx/v2/display.c",
                                "sys/hal/gfx/gfx_policy.c", "sys/kern/exec/lease.c",
                                "sys/kern/exec/surface_query.c", "sys/hal/gfx/provider.c"],
        {2: "reservation preserves live lease", 3: "unchanged roles reacquire",
         4: "pending public entries", 5: "mode round trip"}, gc_sections=True,
        cflags=("-Wl,--wrap=gfx2_bind_draw", "-Wl,--wrap=gfx_policy_scan_changed", "-include", "tests/support/fixtures/gfx2/host_irq.h"))
