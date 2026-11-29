"""Rebuild the host compiler and compare its DATA to original 1.7 captures."""
from pathlib import Path
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.media import main, run


def verify(config):
    with tempfile.TemporaryDirectory() as tmp:
        run("cargo", "test", "--locked", "--manifest-path", "lib/mucom88/Cargo.toml",
            "--target-dir", tmp)


if __name__ == "__main__":
    main(lambda config: None, verify)
