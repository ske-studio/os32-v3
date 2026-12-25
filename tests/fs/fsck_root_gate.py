"""Check fsck raw access on a model disk."""
import os
from pathlib import Path
import subprocess
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.media import main
from tests.support.product import recipes


def verify(config):
    cc, *args = next(cmd for source, cmd in recipes(config)[0].values()
                     if source == "sys/fs/vfs.c")
    flags = [arg for arg in args if arg.startswith(("-I", "-D", "-m"))]
    runner = "qemu-i386" if config == "pc98" else "qemu-ppc"
    exe = Path(os.environ["OS32_VERIFY_OUT"]) / "gate"
    subprocess.run([cc, *flags, "-O2", "-ffreestanding", "-ffunction-sections", "-fdata-sections",
                    "-I.", "-Isys/kern/exec", "-Isys/hal/input", "-D__cdecl=", "-nostdlib",
                    "tests/support/fixtures/fsck_root_gate/gate.c",
                    "tests/support/fixtures/input_policy/entry.S",
                    "sys/fs/ext2/ext2_raw.c", "sys/fs/ext2/ext2_super.c",
                    "sys/kern/init/boot_fsck.c", "sys/fs/vfs.c",
                    "sys/kern/kstring.c", "sys/kern/kstring_c.c",
                    "-Wl,--gc-sections", "-lc", "-lgcc", "-o", exe], check=True)
    subprocess.run([runner, exe], check=True, timeout=30)


if __name__ == "__main__":
    main(lambda config: None, verify)
