"""Build a disposable PC-98 GUI disk for the D8 fullscreen exit observations."""
from pathlib import Path
import os
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[4]
sys.path.insert(0, str(ROOT))
from tests.support.fixtures.gfx2_draw_abi.media import add_file, check_partition, unpack_root
from pc98_in2_image import disk
from nhd_deploy import PARTITION_OFFSET


def create(output):
    output.mkdir(parents=True, exist_ok=True)
    image = output / "pc98-k0b.nhd"
    with tempfile.TemporaryDirectory(dir=output) as temp:
        work = Path(temp)
        root = work / "root"
        for package in ("MINIMAL", "GUI"):
            unpack_root(ROOT / f"packages/{package}.PKG", root)
        (root / "etc/system.cfg").write_text('{"GUI":1}\n')
        cross = Path(os.environ["CROSS_DIR"]) / "bin"
        obj, elf, raw, guest = (work / ("gxexit." + ext) for ext in ("o", "elf", "raw", "bin"))
        subprocess.run([cross / "i386-elf-gcc", "-m32", "-march=i386", "-Os", "-ffreestanding",
                        "-fno-pie", "-fno-stack-protector", "-Isdk/include/os32", "-Isys/include",
                        "-include", "os32_unit_stamp.h", "-c",
                        Path(__file__).with_name("gfx2_exit_guest.c"), "-o", obj], cwd=ROOT, check=True)
        subprocess.run([sys.executable, ROOT / "sdk/link_guard.py", "--target", "x86-pc98",
                        "--ar", cross / "i386-elf-ar", cross / "i386-elf-ld",
                        "-T", ROOT / "sdk/link/app.ld", obj, "-o", elf], check=True)
        subprocess.run([cross / "i386-elf-objcopy", "-O", "binary", elf, raw], check=True)
        subprocess.run([sys.executable, ROOT / "sdk/mkos32x.py", raw, guest, "--elf", elf,
                        "--api", "98", "--ring3", "--gfx"], check=True)
        add_file(root, "/bin/gxexit.bin", guest)
        disk(ROOT, root, image, work)
        check_partition(image, PARTITION_OFFSET, work / "partition.img",
                        {"/bin/gxexit.bin": guest, "/bin/gshell.bin": ROOT / "userland/gshell.bin",
                         "/boot/vmkernel.lz4": ROOT / "build/out/vmkernel.lz4"})


if __name__ == "__main__":
    create(Path(sys.argv[1]).resolve())
