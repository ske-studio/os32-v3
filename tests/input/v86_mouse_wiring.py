from pathlib import Path
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.fm_control import run
from tests.support.media import main
from tests.sound.irq12_delivery import ROOT, verify_foreground


def verify(config):
    with tempfile.TemporaryDirectory() as tmp:
        verify_foreground(tmp, ROOT / "tests/support/fixtures/irq12_delivery")
    run("mouse_np2.c", [])
    run("mouse_wiring.c", ["-include", "tests/support/fixtures/fm_probe/io.h"])


if __name__ == "__main__":
    main(lambda config: None, verify)
