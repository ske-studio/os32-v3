from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.fm_control import run
from tests.support.media import main


if __name__ == "__main__":
    main(lambda config: None, lambda config: run(
        "mouse_ports.c", ["sys/platform/pc98/legacy/v86_io.c", "sys/arch/x86/kernel/tss.c",
                          "sys/platform/pc98/legacy/v86.c", "sys/platform/pc98/legacy/v86_pic.c"],
        guest_sections=[(".guest_code", 0x30000)], io_fixture=True))
