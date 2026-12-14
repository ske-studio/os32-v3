"""GF の f1 完了と f2 故障を同じ実 refresh に投入し、DRAW の生存、scan の閉鎖、失敗下限と停止回数を照合する。"""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.gfx2_host import host_check


if __name__ == "__main__":
    host_check(
        "gfx2_layer_completion",
        [
            "sys/hal/gfx/v2/fence.c", "sys/hal/gfx/v2/a0_weak.c",
            "sys/hal/gfx/v2/surface.c",
            "sys/dev/video/geforce/gf_v2_fence.c",
        ],
        {
            1: "GF fault observation",
            2: "confirmed DRAW precedes scan failure",
        },
        gc_sections=True,
        cflags=("-Wl,--wrap=gfx2_surf_state_set", "-Wl,--wrap=gfx2_closing_sweep",
                "-Wl,--wrap=gfx2_dirty_add"),
    )
