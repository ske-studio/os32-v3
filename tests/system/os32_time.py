"""Exercise resident wall time and the common shell date command."""
from pathlib import Path
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT))
from tests.support.messages import message_include
from tests.support.media import Failure, main
from tools.ops.kernel_includes import include_flags


def verify(config):
    with tempfile.TemporaryDirectory() as tmp:
        exe = Path(tmp) / "os32_time"
        fixture = "tests/support/fixtures/os32_time/"
        flags = ["cc", "-std=gnu11", "-ffreestanding", "-no-pie", "-O2", "-D__cdecl="]
        subprocess.run([*flags, *include_flags(ROOT), fixture + "kernel.c",
                        "sys/kern/time/wall_time.c", "sys/kern/time/time_sync.c",
                        "sys/hal/time/clock_service.c", "sys/fs/ext2/ext2_time.c", "lib/os_time.c",
                        "sys/kern/kstring_c.c", "-o", exe], check=True)
        rc = subprocess.run([exe]).returncode
        if rc:
            raise Failure(f"os32_time kernel failed at line {rc}")
        subprocess.run([*flags, "-ffunction-sections",
                        "-fdata-sections", "-Wl,--gc-sections", message_include(exe.parent), "-I.", "-Isys/include",
                        "-Isdk/include", "-Isdk/include/os32", "-Iuserland/lib",
                        "-Isys/platform/pc98", fixture + "shell.c", "-o", exe], check=True)
        rc = subprocess.run([exe]).returncode
        if rc:
            raise Failure(f"os32_time shell failed at line {rc}")


if __name__ == "__main__":
    main(lambda config: None, verify)
