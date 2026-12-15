"""成功prefixの次が故障なら停止後kick 0、健全な未発行拒否ならprefix kick 1."""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.gfx2_host import host_check


if __name__ == "__main__":
    host_check(
        "gfx2_packed_prefix", ["sys/hal/gfx/v2/layer_head.c", "sys/hal/gfx/v2/layer_direct.c", "sys/hal/gfx/v2/layer_present.c", "sys/hal/gfx/v2/format.c", "sys/hal/gfx/v2/submit.c", "sys/hal/gfx/v2/transfer_rows.c", "sys/hal/gfx/v2/extended_2d.c", "sys/hal/gfx/v2/plan_actual.c", "sys/hal/gfx/v2/session_palette.c", "sys/hal/gfx/v2/fence.c", "sys/hal/gfx/v2/a0_weak.c", "sys/dev/video/geforce/gf_v2_fence.c"],
        {
            4: "stopped batch skips final kick",
            36: "healthy prefix needs final kick",
        }, gc_sections=True)
