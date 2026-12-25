"""Exercise the real ATAPI-to-VFS first-mount path on a simulated packet bus."""
import os
from pathlib import Path
import subprocess
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.media import Failure, main, require

FIXTURE = Path("tests/support/fixtures/atapi_mount")
ENTRY = Path("tests/support/fixtures/input_policy/entry.S")


def probe(regress=False):
    cc = Path(os.environ["CROSS_DIR"]) / "bin/i386-elf-gcc"
    exe = Path(os.environ["OS32_VERIFY_OUT"]) / "atapi-mount"
    includes = (FIXTURE, ".", "sys/hal/input", "sys/include", "sys/arch/x86", "sys/platform/pc98",
                "sys/fs", "sys/fs/isofs", "sys/kern", "sys/kern/mm",
                "sys/hal/block", "sys/dev/ata", "sdk/include/os32", "lib")
    sources = [FIXTURE / "mount.c", ENTRY, "sys/dev/ata/atapi.c",
               "sys/kern/kstring.c", "sys/kern/kstring_c.c"]
    if not regress:
        sources += ["sys/dev/ata/atapi_body.c", "sys/hal/block/dev.c", "sys/fs/vfs.c",
                    "sys/platform/pc98/boot_names.c", "sys/fs/vfs_fd.c",
                    "sys/fs/isofs/iso9660.c", "sys/fs/isofs/iso9660_media.c",
                    "sys/kern/mm/kmalloc.c"]
    flags = ["-DATAPI_READ_REGRESS"] if regress else []
    subprocess.run([cc, *flags, "-O2", "-ffreestanding", "-iquote", "tests/support/fixtures/cs4231_tick_ack", "-ffunction-sections",
                    "-fdata-sections", "-D__cdecl=", "-nostdlib",
                    *[f"-I{path}" for path in includes], *sources,
                    "-Wl,--gc-sections", "-lc", "-lgcc", "-o", exe], check=True)
    rc = subprocess.run(["qemu-i386", exe], timeout=10).returncode
    if rc:
        raise Failure({
            1: "ATAPI registration",
            2: "already-ready mount",
            3: "first mount after CD swap",
            4: "empty tray fast failure",
            5: "readiness poll bound",
            6: "non-transient NOT READY",
            7: "mount after previous failures",
            8: "readiness polling for NOT READY 04h/00h or 04h/01h",
            9: "first mount after transient 3Ah",
            10: "no single-sector retry for an empty tray",
            11: "first read after transient 3Ah",
        }.get(rc, f"ATAPI fixture exit {rc}"))


def verify(config):
    probe()
    print("ATAPI CD swap: first mount, empty tray and remount verified")


if __name__ == "__main__":
    main(lambda config: require(FIXTURE / "mount.c"), verify)
