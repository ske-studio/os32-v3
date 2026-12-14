"""DP前停止は旧画面不変、DP後復元は新sid・親DRAW/dirty保持、残り5msのalias待ち失敗では公開0."""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.gfx2_host import host_check


if __name__ == "__main__":
    host_check(
        "gfx2_planar_landing", ["sys/hal/gfx/v2/modeset.c", "sys/hal/gfx/v2/surface.c", "sys/hal/gfx/v2/display.c",
                                "sys/hal/gfx/gfx_policy.c", "sys/hal/gfx/v2/enum.c", "sys/hal/gfx/v2/draw_bind.c", "sys/hal/gfx/v2/layer_head.c", "sys/hal/gfx/v2/layer_present.c", "sys/hal/gfx/v2/cursor_blend.c", "sys/hal/gfx/v2/format.c",
                                "sys/hal/gfx/v2/draw_dirty.c", "sys/hal/gfx/v2/session.c",
                                "sys/kern/exec/surface_query.c", "sys/kern/exec/lease.c",
                                "sys/platform/pc98/display_bundle.c"],
        {2: "pre-issue rejection preserves head", 4: "parent dirty", 5: "alias failure publication",
         6: "session and unbound DRAW", 7: "bound DISPLAY bundle is BUSY without a lease"},
        gc_sections=True,
        cflags=("-Wl,--wrap=gfx2_bind_draw", "-Wl,--wrap=gfx_policy_scan_changed", "-include", "tests/support/fixtures/gfx2/host_irq.h"))
