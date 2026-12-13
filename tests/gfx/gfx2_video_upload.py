"""D4 USER upload paths, pixels and failure ordering."""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.gfx2_host import BACKING_SOURCES, host_check


if __name__ == "__main__":
    host_check(
        "gfx2_video_upload", (*BACKING_SOURCES, "sys/hal/gfx/v2/video_plan.c", "sys/hal/gfx/v2/extended.c",
                             "sys/hal/gfx/v2/video_ext.c", "sys/hal/gfx/v2/video_upload.c",
                             "sys/hal/gfx/v2/video_blit.c", "sys/hal/gfx/v2/video_sample.c",
                             "sys/hal/gfx/v2/video_snapshot.c"),
        {1: "upload setup", 2: "upload status", 3: "upload begins", 4: "upload pixels",
         5: "upload transfers", 6: "upload fence", 7: "upload free", 8: "upload probes"},
        gc_sections=True, cflags=(
            "-Wl,--wrap=caller_access_get_user", "-Wl,--wrap=video_begin",
            "-Wl,--wrap=video_bytes",
        ),
    )
