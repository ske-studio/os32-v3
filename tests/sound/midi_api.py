"""Exercise MIDI state."""
from pathlib import Path
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.sound.midi_host import build, run, main


def verify(config):
    with tempfile.TemporaryDirectory() as tmp:
        exe = Path(tmp) / "api"
        build(exe, "api.c")
        run(exe, "MIDI API contract")


if __name__ == "__main__":
    main(lambda config: None, verify)
