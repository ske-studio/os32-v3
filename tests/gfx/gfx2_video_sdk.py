"""D4 acceptance through the public video SDK and real HAL."""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.gfx2_sdk import display_check
from tests.support.media import main
from tests.support.gfx2_host import BACKING_SOURCES, run_host


def wm_check():
    units = [*BACKING_SOURCES, "sys/kern/exec/shell_service.c",
             *[f"sys/hal/gfx/v2/{name}.c" for name in (
                 "cursor_layer", "a0_weak", "extended", "reserved_caps", "video_plan", "video_ext",
                 "video_caps", "video_upload", "video_blit", "video_sample", "video_snapshot")]]
    run_host("gfx2_video_sdk_wm", units, {}, gc_sections=True,
             cflags=("-Wl,--wrap=video_begin", "-Wl,--wrap=video_bytes"))


def verify(config):
    display_check(config, "gfx2_video_sdk", ("context", "exclusive", "surface", "queue", "video_frame", "video_draw"))
    if config == "pc98":
        wm_check()


if __name__ == "__main__":
    main(lambda config: None, verify)
