"""Build the extension pixel probe for the selected ILP32 target."""
import os
from pathlib import Path
import subprocess
import tempfile

from tests.support.gfx2_host import BACKING_SOURCES, ROOT, run_host
from tests.support.media import Failure
from tools.ops.kernel_includes import include_flags


def verify_ext(config, fixture, errors, extra=()):
    units = [*BACKING_SOURCES, "sys/hal/gfx/palette.c", *extra,
             *[f"sys/hal/gfx/v2/{unit}.c" for unit in
               ("extended", "overlay", "video_snapshot", "video_caps", "video_ext", "video_plan", "video_upload", "video_blit", "video_sample", "reserved_caps",
                "session", "enum", "palette_state", "caps")],
             "tests/support/fixtures/input_policy/entry.S"]
    if config == "pc98":
        run_host(fixture, units, errors, gc_sections=True)
        return
    cc = Path(os.environ.get("PPC_CROSS_DIR", "/home/hight/opt/cross-ppc")) / "bin/powerpc-elf-gcc"
    with tempfile.TemporaryDirectory() as tmp:
        exe = Path(tmp) / "probe"
        subprocess.run([cc, "-mcpu=750", "-msdata=none", "-D__PPC__", "-D__cdecl=",
                        "-ffreestanding", "-O2", "-nostdlib", "-ffunction-sections",
                        "-fdata-sections", "-Wl,--gc-sections", "-I.", "-Isys/hal/gfx/v2",
                        "-Isys/platform/powermac", "-Isys/arch/ppc", *include_flags(ROOT),
                        f"tests/support/fixtures/gfx2/{fixture}.c", *units, "-lgcc", "-o", exe],
                       check=True)
        rc = subprocess.run(["qemu-ppc", exe], timeout=30).returncode
        if rc:
            raise Failure("FAIL " + errors.get(rc, f"probe exit {rc}"))
