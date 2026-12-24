"""Compare hsync's destination guard with VFS mkdir on each machine."""
from pathlib import Path
import os
import subprocess
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.media import Failure, main
from tests.support.product import recipes


def verify(config):
    cc, *args = next(cmd for source, cmd in recipes(config)[0].values()
                     if source == "sys/fs/vfs.c")
    flags = [arg for arg in args if arg.startswith(("-I", "-D", "-m"))]
    exe = Path(os.environ["OS32_VERIFY_OUT"]) / "vfs-mount-route"
    subprocess.run([cc, *flags, "-I.", "-D__cdecl=", "-DNDEBUG", "-O2", "-ffreestanding",
                    "-ffunction-sections", "-fdata-sections", "-nostdlib", "-static",
                    "-Wl,--gc-sections", "tests/support/fixtures/input_policy/entry.S",
                    "tests/support/fixtures/vfs_mount_route.c",
                    "sys/fs/vfs.c", "sys/kern/kstring.c", "sys/kern/kstring_c.c",
                    "-lgcc", "lib/bootjson.c", "lib/corejson/core_json.c", "-o", exe], check=True)
    runner = "qemu-i386" if config == "pc98" else "qemu-ppc"
    rc = subprocess.run([runner, exe], timeout=30).returncode
    if rc:
        raise Failure({
            1: "mount setup",
            2: "hsync hd0 destination disagrees with mkdir",
            3: "hd00 is not a registered mount",
            4: "install precheck did not protect root //",
        }.get(rc, f"mount route fixture exited with {rc}"))


if __name__ == "__main__":
    main(lambda config: None, verify)
