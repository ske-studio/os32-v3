"""Check that word output to BFDBh writes exactly its low byte."""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.fm_control import run
from tests.support.media import main


def verify(config):
    run("mouse_ports.c", ["sys/platform/pc98/legacy/v86_io.c",
                          "sys/platform/pc98/legacy/v86.c",
                          "sys/platform/pc98/legacy/v86_pic.c",
                          "-Wl,-e,probe_interval"], io_fixture=True)


if __name__ == "__main__":
    main(lambda config: None, verify)
