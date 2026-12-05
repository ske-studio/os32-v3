"""同一の先頭命令と IO で、装置端の時計直後と最初の設定書込直後を区別する。"""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.gfx2_host import host_check


if __name__ == "__main__":
    host_check(
        "gfx2_layer_issue",
        [
            "sys/hal/gfx/v2/submit.c",
            "sys/hal/gfx/v2/check_op.c",
            "sys/hal/gfx/v2/sw_table.c",
        ],
        {
            1: "emit IO or progress",
            2: "failed issue fence",
            3: "unissued packet replaced prefix fence",
        },
        gc_sections=True,
        cflags=("-Wl,-e,issue_start",),
    )
