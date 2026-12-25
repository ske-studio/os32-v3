"""Boot the ATA driver on a taskfile model, once per initial disk state."""
import os
from pathlib import Path
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT))
from tests.support.media import main
from tools.ops.kernel_includes import include_flags


def verify(config):
    fix = Path("tests/support/fixtures/ata_hpa")
    cc = Path(os.environ["CROSS_DIR"]) / "bin/i386-elf-gcc"
    with tempfile.TemporaryDirectory() as tmp:
        exe = Path(tmp) / "probe"
        for enabled in (1, 0):
            subprocess.run([cc, "-Os", "-nostdlib", "-ffreestanding", "-iquote", "tests/support/fixtures/cs4231_tick_ack", "-ffunction-sections",
                            "-fdata-sections", "-D__cdecl=", f"-DTEST_LIFT={enabled}",
                            "-I" + str(fix), *include_flags(ROOT), "-I.", fix / "model.c",
                            "tests/support/fixtures/input_policy/entry.S", "sys/hal/block/dev.c",
                            "sys/dev/ata/ide.c", "sys/dev/ata/ide_addr.c", "sys/dev/ata/ide_device.c",
                            "sys/kern/kstring.c", "sys/kern/kstring_c.c",
                            "-Wl,--gc-sections", "-o", exe], check=True)
            for case in range(1, 13) if enabled else (2,):
                subprocess.run(["qemu-i386", exe], input=bytes([case]), check=True)


if __name__ == "__main__":
    main(lambda config: None, verify)
