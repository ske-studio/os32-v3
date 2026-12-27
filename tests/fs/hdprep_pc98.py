"""Round-trip the PC-98 hdprep table through the mount partition reader."""
from pathlib import Path
import os
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT))
from tests.support.messages import message_include
from tests.support.media import Failure, main


def verify(config):
    includes = (".", "tests/support/fixtures/input_policy/include", "sdk/include/os32", "sys/platform/pc98", "sys/include", "sys/hal/block",
                "sys/fs", "sys/fs/ext2", "sys/kern", "lib")
    sources = ("tests/fs/hdprep_pc98.c", "userland/shell/cmd_hdprep.c", "tests/support/fixtures/input_policy/entry.S", "sys/platform/pc98/install_hdprep.c",
               "sys/platform/pc98/hd_drive.c", "sys/platform/pc98/install_plan.c", "userland/shell/hdprep_plan.c",
               "sys/fs/pc98pt.c", "sys/dev/block/ext2_medium_ide.c", "sys/platform/pc98/storage/pc98_part.c")
    with tempfile.TemporaryDirectory() as tmp:
        exe = Path(tmp) / "hdprep"
        cc = Path(os.environ["CROSS_DIR"]) / "bin/i386-elf-gcc"
        subprocess.run([cc, "-Os", "-nostdlib", "-ffreestanding", "-ffunction-sections",
                        "-Wl,--gc-sections", message_include(exe.parent), *["-I" + i for i in includes], *sources,
                        "-o", exe], cwd=ROOT, check=True)
        rc = subprocess.run(["qemu-i386", exe]).returncode
        if rc:
            raise Failure(f"PC-98 table round trip mismatch (case {rc})")

        from tools.ops.kernel_includes import include_flags
        raw = Path("tests/support/fixtures/raw_disk")
        subprocess.run([cc, "-Os", "-nostdlib", "-ffreestanding", "-iquote", "tests/support/fixtures/cs4231_tick_ack", "-ffunction-sections",
                        "-fdata-sections", "-D__cdecl=", "-I" + str(raw), *include_flags(ROOT),
                        "-I.", raw / "pc98.c", "tests/support/fixtures/input_policy/entry.S",
                        "sys/hal/block/dev.c", "sys/dev/ide/device_ide.c", "sys/dev/ata/ide.c",
                        "sys/dev/ata/ide_addr.c", "sys/dev/ata/ide_device.c",
                        "sys/platform/pc98/boot_disk.c", "sys/kern/kstring.c",
                        "sys/kern/kstring_c.c", "-Wl,--gc-sections", "-o", exe], cwd=ROOT, check=True)
        rc = subprocess.run(["qemu-i386", exe]).returncode
        if rc:
            raise Failure(f"physical ATA contract (case {rc})")


if __name__ == "__main__":
    main(lambda config: None, verify)
