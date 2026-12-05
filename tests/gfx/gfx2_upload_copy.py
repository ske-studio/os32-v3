"""Count header and tail reads at the USER and fixed WM dispatcher boundary."""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.gfx2_host import run_host
from tests.support.media import main

def verify(config):
    try:
        run_host("gfx2_upload_copy", ["sys/hal/gfx/v2/extended.c"],
                 {1: "header read range or count", 2: "wrong length consumed",
                  3: "unexpected upload dispatch", 4: "4c upload handler missing",
                  5: "upload tail range or count"}, gc_sections=True)
    except SystemExit as exc:
        if str(exc) != "FAIL 4c upload handler missing":
            raise
        print("EXPECTED RED: 4c upload handler missing, 96-byte command rejected before tail copy")

if __name__ == "__main__":
    main(lambda config: None, verify)
