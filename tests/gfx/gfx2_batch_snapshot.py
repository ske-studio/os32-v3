"""Verify execution uses the captured operation."""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.gfx2_host import host_check


if __name__ == "__main__":
    host_check("gfx2_submit", ["sys/hal/gfx/v2/layer_head.c", "sys/hal/gfx/v2/layer_direct.c", "sys/hal/gfx/v2/layer_present.c", "sys/hal/gfx/v2/format.c", "sys/hal/gfx/v2/submit.c", "sys/hal/gfx/v2/transfer_rows.c", "sys/hal/gfx/v2/extended_2d.c", "sys/hal/gfx/v2/plan_actual.c", "sys/hal/gfx/v2/session_palette.c", "sys/hal/gfx/v2/check_op.c", "sys/hal/gfx/v2/sw_table.c"],
               {4: "stopped batch skips the final kick", 6: "execution uses the captured operation",
                54: "private readback row and padding"}, gc_sections=True)
