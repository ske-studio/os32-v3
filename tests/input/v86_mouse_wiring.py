from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.fm_control import run
from tests.support.media import main


def verify(config):
    run("mouse_np2.c", [])
    run("mouse_wiring.c", ["-include", "tests/support/fixtures/fm_probe/io.h",
        "sys/hal/input/pointer_state.c", "sys/hal/input/mouse_ext.c",
        "sys/platform/pc98/input/mouse_hal.c", "sys/hal/input/in2_state.c", "sys/platform/pc98/legacy/guest.c",
        "sys/platform/pc98/legacy/v86_pic.c", "sys/platform/pc98/legacy/v86_mouse.c"],
        guest_sections=[(".ivt", 0), (".guest_stack", 0x20000), (".guest_code", 0x30000)])


if __name__ == "__main__":
    main(lambda config: None, verify)
