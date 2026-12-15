"""Verify shape query agrees with execution choice."""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.gfx.gfx2_gf_channel import ERRORS, SOURCES
from tests.support.gfx2_host import run_host
from tests.support.media import main


def verify(config):
    run_host("gf_v2_ops", SOURCES, ERRORS, gc_sections=True)
    run_host("gfx2_submit", ["sys/hal/gfx/v2/layer_head.c", "sys/hal/gfx/v2/layer_direct.c", "sys/hal/gfx/v2/layer_present.c", "sys/hal/gfx/v2/format.c", "sys/hal/gfx/v2/submit.c", "sys/hal/gfx/v2/transfer_rows.c", "sys/hal/gfx/v2/extended_2d.c", "sys/hal/gfx/v2/plan_actual.c", "sys/hal/gfx/v2/session_palette.c", "sys/hal/gfx/v2/check_op.c",
                            "sys/hal/gfx/v2/sw_table.c"],
             {15: "shape query agrees with execution choice"}, gc_sections=True)


if __name__ == "__main__":
    main(lambda config: None, verify)
