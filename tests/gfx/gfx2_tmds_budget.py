"""GFの発行・復元の期限でscript後のMMIOとowner復帰を個別に停止."""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.gfx2_host import host_check


if __name__ == "__main__":
    host_check(
        "gfx2_tmds_budget", ["sys/dev/video/geforce/display/tmds.c"],
        {
            3: "late post-script MMIO",
            4: "late owner restore",
        }, gc_sections=True)
