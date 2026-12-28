"""Run the real module VFS and diskio on sparse images passed as fd 0."""
import os
from pathlib import Path
import subprocess
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.fat_image import create
from tests.support.media import Failure, main


def check_hd(out, exe, bits, length):
    base = 20160
    with (out / "hd.img").open("w+b") as image:
        image.write(bytes([bits]))
        for sector in (base - 1, base + length):
            image.seek(sector * 512)
            image.write(b"!" * 512)
        image.flush()
        subprocess.run(["qemu-i386", exe], stdin=image, check=True, timeout=60)

        def read(sector, count=1):
            image.seek(sector * 512)
            return image.read(count * 512)

        boot = read(base)
        def field(offset, size=2):
            return int.from_bytes(boot[offset:offset+size], "little")

        if (field(24), field(26), field(28, 4)) != (63, 16, base):
            raise Failure("BPB hidden sectors and geometry")
        if any(read(s) != b"!" * 512 for s in (base - 1, base + length)):
            raise Failure("FAT written outside the partition")
        reserved, size = field(14), field(22) or field(36, 4)
        clusters = (length - reserved - 2 * size - field(17) // 16) // boot[13]
        if (field(11) != 512 or boot[16] != 2 or field(32, 4) != length or not size
                or not (4085 <= clusters < 65525 if bits == 16 else clusters >= 65525)
                or read(base + reserved, size) != read(base + reserved + size, size)
                or (bits == 32 and read(base + 6) != boot)):
            raise Failure("HD FAT layout or copies")


def verify(config):
    out = Path(os.environ["OS32_VERIFY_OUT"])
    cc = Path(os.environ["CROSS_DIR"]) / "bin/i386-elf-gcc"
    includes = (".", "sys/include", "sys/arch/x86", "sys/fs", "sys/kern",
                "sys/kern/mm", "sys/hal/block", "sys/platform/pc98", "sdk/include/os32",
                "lib", "sys/hal/time", "sys/kern/time", "sys/kern/init", "sys/kern/exec",
                "sys/fs/fat/fatfs")
    subprocess.run([sys.executable, "-B", "tools/gen_sqlite_imports.py", "--module", "fatx",
                    "--target", "x86-pc98", "--out-dir", out], check=True)
    generated = Path("sys/kapi/kapi_generated.c").read_text()
    begin = generated.index("int __cdecl wrap_fat_format(")
    (out / "format_wrapper.inc").write_text(generated[begin:generated.index("\n}", begin)+2])
    for exfat in (0, 1):
        exe = out / f"fatx-{exfat}"
        subprocess.run([cc, "-O2", "-ffreestanding", "-ffunction-sections",
                        "-fdata-sections", "-nostdlib", "-D__cdecl=", "-DOS32_FATX",
                        f"-DOS32_FATX_EXFAT={exfat}", "-I", out, "sys/fs/fat/fatx_module.c", "sys/kern/module/module_part.c",
                        *["-I" + path for path in includes], "tests/support/fixtures/fatx.c",
                        "tests/support/fixtures/input_policy/entry.S", "sys/fs/fat/fatx_vfs.c",
                        "sys/fs/fat/fatx_diskio.c", "sys/fs/fat/fatfs/ff.c",
                        "sys/fs/fat/fatfs/ffunicode.c", "sys/kern/kstring.c",
                        "sys/kern/kstring_c.c", "lib/os_time.c",
                        "-Wl,--gc-sections", "-lgcc", "-o", exe], check=True)
        if not exfat:
            for bits, length in ((16, 131072), (32, 8388608)):
                check_hd(out, exe, bits, length)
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
