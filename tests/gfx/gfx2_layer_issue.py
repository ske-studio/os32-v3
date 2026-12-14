"""同一の先頭命令と IO で、装置端の時計直後と最初の設定書込直後を区別する。"""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.gfx2_host import BACKING_SOURCES, host_check


if __name__ == "__main__":
    host_check(
        "gfx2_layer_issue",
        [
            *BACKING_SOURCES,
            "sys/dev/video/geforce/gf_draw_transfer.c",
            "sys/dev/video/geforce/accel_copy.c",
            "sys/dev/video/geforce/accel_scale.c",
            "sys/dev/video/geforce/gf_v2_ops.c", "sys/dev/video/geforce/gf_v2_preflight.c", "sys/dev/video/geforce/gf_v2_tables.c",
            "sys/dev/video/geforce/gf_v2_weak.c",
            "sys/dev/video/geforce/gf_v2_life.c",
            "sys/dev/video/geforce/gf_v2_fence.c",
            "sys/dev/video/geforce/accel_fill.c",
            "sys/dev/video/geforce/accel_rop.c",
            "sys/dev/video/geforce/accel_surface.c",
        ],
        {
            1: "emit IO or progress",
            2: "failed issue fence",
            3: "unissued packet replaced prefix fence",
            4: "completed prefix lost",
        },
        gc_sections=True,
        cflags=("-Wl,-e,issue_start",),
    )
