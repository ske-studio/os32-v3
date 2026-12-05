"""予約3箇所の失敗で旧token/PTEと3役が不変、物理変更前の失敗では同世代で再取得。仮切替中はsource取得とmapが0."""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.gfx2_host import host_check


if __name__ == "__main__":
    host_check(
        "gfx2_planar_reserve", ["sys/hal/gfx/v2/modeset.c", "sys/kern/exec/lease.c"],
        {
            2: "reservation preserves live lease",
            3: "unchanged roles reacquire",
            5: "mode round trip",
            4: "pending before source",
        }, gc_sections=True)
