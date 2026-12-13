"""D4 §5 integer sampling through video_sample_row."""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.gfx2_host import host_check


if __name__ == "__main__":
    host_check(
        "gfx2_video_sample", ("sys/hal/gfx/v2/video_sample.c", "sys/hal/gfx/v2/video_plan.c",
                              "sys/hal/gfx/v2/format.c"),
        {1: "packed chroma", 2: "planar chroma", 3: "channel swap",
         4: "filter weights", 5: "clip origin", 6: "matrix order", 7: "signed intermediate",
         8: "RGB interpolation"},
        gc_sections=True,
    )
