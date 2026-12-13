"""D4 frame resolution and upload planning and snapshots on product surfaces."""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.gfx2_host import BACKING_SOURCES, host_check


if __name__ == "__main__":
    host_check(
        "gfx2_upload_copy", (*BACKING_SOURCES, "sys/hal/gfx/v2/video_plan.c", "sys/hal/gfx/v2/extended.c",
                             "sys/hal/gfx/v2/video_ext.c", "sys/hal/gfx/v2/video_upload.c",
                             "sys/hal/gfx/v2/video_blit.c", "sys/hal/gfx/v2/video_sample.c",
                             "sys/hal/gfx/v2/video_snapshot.c", "sys/kern/mm/physmem.c"),
        {1: "upload setup or snapshot", 2: "upload wait", 3: "upload pixels",
         4: "upload snapshot", 5: "upload status", 6: "upload premature probe"},
        gc_sections=True, cflags=(
            "-Wl,--wrap=caller_access_get_user", "-Wl,--wrap=video_begin",
            "-Wl,--defsym=__kernel_resident_end=0x375000",
            "-Wl,--defsym=__ledger_fixed_start=0x17d000",
            "-Wl,--defsym=__ledger_fixed_end=0x180000",
        ),
    )
