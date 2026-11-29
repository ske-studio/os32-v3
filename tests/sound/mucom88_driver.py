"""Compare the host Rust driver with the captured Timer B writes."""
from pathlib import Path
import sys

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT))
from tests.support.media import main, run


def verify(config):
    run("cargo", "test", "--locked", "--manifest-path", "lib/mucom88/Cargo.toml", "note_trace")


if __name__ == "__main__":
    main(lambda config: None, verify)
