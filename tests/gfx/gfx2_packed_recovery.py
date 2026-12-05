"""全面予約失敗の発行0、第2行の途中故障で成功行と矩形外raw画素を含む全面を復元."""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.gfx2_host import host_check


if __name__ == "__main__":
    host_check(
        "gfx2_packed_recovery", ["sys/hal/gfx/sync/sync_write.c"],
        {
            2: "reserve before store",
            4: "completed rows and raw pixels restored",
        }, gc_sections=True)
