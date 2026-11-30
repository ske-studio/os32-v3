"""Compare the i386 block kernels with the single-sample Rust path."""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.sound.sndl_frames import ARCHIVE, probe
from tests.support.media import main, make


def verify(config):
    make("opna-staticlib")
    probe("fm_routes", ARCHIVE, "-lgcc")


if __name__ == "__main__":
    main(lambda config: None, verify)
