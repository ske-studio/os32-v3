"""Check G7 query availability and real Trident command accounting in both images."""
from pathlib import Path
import re
import subprocess
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.input.input_kbd_diag import verify as verify_keyboard
from tests.support.gfx2_host import run_host
from tests.support.media import Failure, main
from tools.ops.kernel_includes import include_flags


def verify_probe_build(measure):
    flags = ["gcc", "-E", "-P", "-I.", "-Isdk/include/os32"]
    if measure:
        flags.append("-DKDEBUG_MEASURE")
    probe = subprocess.check_output([*flags, "userland/ppc/dispprb.c"], text=True)
    if len(re.findall(r"->\s*get_tick\s*\(", probe)) != (2 if measure else 0):
        raise Failure("scroll probe clock reads")
    module = subprocess.check_output([*flags, "-DOS32_GEFORCE_MODULE",
                                      *include_flags(Path.cwd()),
                                      "sys/dev/video/geforce/backend_geforce.c"], text=True)
    for stage in ("poll", "transfer"):
        if (f"[gf4] present fail stage={stage}" in module) != measure:
            raise Failure(f"GeForce {stage} observation")


def verify(config):
    for measure in (False, True):
        verify_probe_build(measure)
    verify_keyboard(config)
    sources = ["sys/hal/gfx/gfx_core.c", "sys/dev/video/trident/accel.c",
               "sys/dev/video/trident/regs.c", "tests/support/fixtures/gfx2/trident_device_fake.c"]
    errors = {1: "NULL display query", 2: "diagnostic display snapshot",
              3: "unavailable display snapshot", 4: "Trident MMIO sequence",
              5: "Trident accounting", 6: "PowerMac loader state"}
    for measure, loader in ((0, 0), (0, 1), (1, 1)):
        flags = ["-D__cdecl=", f"-DEXPECT_MEASURE={measure}", f"-DPM_LOAD_KDEBUG={loader}"]
        if measure:
            flags.append("-DKDEBUG_MEASURE")
        run_host("kdebug_display", sources, errors, gc_sections=True, cflags=flags)


if __name__ == "__main__":
    main(lambda config: None, verify)
