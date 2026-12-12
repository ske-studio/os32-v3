"""D4 frame resolution and upload planning and snapshots on product surfaces."""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.gfx2_host import BACKING_SOURCES, host_check


if __name__ == "__main__":
    host_check(
        "gfx2_video_order", (*BACKING_SOURCES, "sys/hal/gfx/v2/video_plan.c",
                             "sys/hal/gfx/v2/video_snapshot.c", "sys/kern/mm/physmem.c"),
        {10: "plane setup", 11: "frame resolution", 12: "plane generation",
         13: "plane owner", 14: "plane state", 15: "alias or duplicate",
         16: "scan reference", 17: "map overlap", 18: "CPU path",
         19: "input extent", 20: "row probes", 21: "upload grammar",
         22: "planner side effects", 23: "snapshot grammar", 24: "snapshot wait",
         25: "snapshot fill", 26: "snapshot exhaustion", 27: "snapshot lifetime",
         28: "snapshot drop", 29: "snapshot path"},
        gc_sections=True, cflags=(
            "-Wl,--wrap=pgalloc_alloc_n_owner", "-Wl,--wrap=pgalloc_free_n_owner",
            "-Wl,--wrap=video_begin", "-Wl,--wrap=video_plan_input",
            "-Wl,--defsym=__kernel_resident_end=0x375000",
            "-Wl,--defsym=__ledger_fixed_start=0x17d000",
            "-Wl,--defsym=__ledger_fixed_end=0x180000",
        ),
    )
