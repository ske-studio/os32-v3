"""DP前停止は旧画面不変、DP後復元は新sid・親DRAW/dirty保持、残り5msのalias待ち失敗では公開0."""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.gfx2_host import host_check


if __name__ == "__main__":
    host_check(
        "gfx2_planar_landing", ["sys/hal/gfx/v2/modeset.c"],
        {
            2: "present stop deadline",
            4: "post DP recovery",
            5: "alias remaining deadline",
        }, gc_sections=True)
