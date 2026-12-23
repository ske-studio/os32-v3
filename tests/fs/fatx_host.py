"""Run the real module VFS and diskio on sparse images passed as fd 0."""
import os
from pathlib import Path
import subprocess
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.fat_image import create
from tests.support.media import Failure, main


def verify(config):
    out = Path(os.environ["OS32_VERIFY_OUT"])
    cc = Path(os.environ["CROSS_DIR"]) / "bin/i386-elf-gcc"
    includes = (".", "sys/include", "sys/arch/x86", "sys/fs", "sys/kern",
                "sys/kern/mm", "sys/hal/block", "sys/platform/pc98", "sdk/include/os32",
                "lib", "sys/hal/time", "sys/kern/time", "sys/kern/init", "sys/kern/exec",
                "sys/fs/fat/fatfs")
    for exfat in (0, 1):
        exe = out / f"fatx-{exfat}"
        subprocess.run([cc, "-O2", "-ffreestanding", "-ffunction-sections",
                        "-fdata-sections", "-nostdlib", "-D__cdecl=", "-DOS32_FATX",
                        f"-DOS32_FATX_EXFAT={exfat}", *(["-DFF_USE_MKFS=1"] if exfat else []),
                        *["-I" + path for path in includes], "tests/support/fixtures/fatx.c",
                        "tests/support/fixtures/input_policy/entry.S", "sys/fs/fat/fatx_vfs.c",
                        "sys/fs/fat/fatx_diskio.c", "sys/fs/fat/fatfs/ff.c",
                        "sys/fs/fat/fatfs/ffunicode.c", "sys/kern/kstring.c",
                        "sys/kern/kstring_c.c", "lib/os_time.c",
                        "-Wl,--gc-sections", "-lgcc", "-o", exe], check=True)
        for bits, ss in ([(64, 512)] if exfat else [(16, 512), (16, 2048), (32, 512), (32, 2048)]):
            with (out / "fatx.img").open("w+b") as image:
                if exfat:
                    image.truncate(8 << 30)
                else:
                    root = create(image, bits, ss)
                subprocess.run(["qemu-i386", exe], stdin=image, check=True, timeout=60)
                if not exfat:
                    image.seek(root + 4 * 32)
                    entry = image.read(64)
                    if (entry[11] != 15 or entry[1:9] != "日本.T".encode("utf-16le")
                            or entry[32:43] != "日本".encode("cp932").ljust(8) + b"TXT"):
                        raise Failure("日本.TXT long entry and CP932 alias")


if __name__ == "__main__":
    main(lambda config: None, verify)
