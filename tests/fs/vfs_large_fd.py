"""Check large offsets and metadata with a sparse file model."""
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
    exe = Path(os.environ["OS32_VERIFY_OUT"]) / "large-fd"
    subprocess.run([cc, *flags, "-O2", "-ffreestanding", "-ffunction-sections", "-fdata-sections",
                    "-I.", "-D__cdecl=", "-nostdlib",
                    "tests/support/fixtures/vfs_large_fd.c",
                    "tests/support/fixtures/input_policy/entry.S",
                    "sys/fs/vfs_fd.c", "sys/fs/fd_redirect.c",
                    "sys/kern/kstring.c", "sys/kern/kstring_c.c",
                    "-Wl,--gc-sections", "-lc", "-lgcc", "-o", exe], check=True)
    subprocess.run([runner, exe], check=True, timeout=30)


if __name__ == "__main__":
    main(lambda config: None, verify)
