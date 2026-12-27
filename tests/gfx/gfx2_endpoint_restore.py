"""旧停止故障と新未発行拒否で旧側を1回復元し、同じ物理色の2論理番号を保持."""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.gfx2_host import host_check


if __name__ == "__main__":
    host_check(
        "gfx2_endpoint_restore", ["tests/support/fixtures/gfx2/layer_unused.c", "sys/hal/gfx/v2/format.c",
                                  "sys/hal/gfx/v2/backend_reg.c", "sys/hal/gfx/v2/enum.c", "sys/hal/gfx/v2/layer_head.c", "sys/hal/gfx/v2/modeset.c",
                                  "sys/hal/gfx/v2/display.c", "sys/hal/gfx/v2/surface.c"],
        {
            2: "endpoint restoration order",
            3: "logical indices restored",
        }, gc_sections=True, cflags=("-fdata-sections",))
