"""Run the VFS adapters against a writable FAT12 image and the RAMFS heap."""
import os
from pathlib import Path
import subprocess
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.media import main


def run_probe(*flags):
    out = Path(os.environ["OS32_VERIFY_OUT"])
    exe = out / "fat-paths"
    for name, data in (("F", b"a"), ("G", b"old")):
        (out / name).write_bytes(data)
    subprocess.run([sys.executable, "tools/mkfat12.py", "-g", "144", "-o",
                    out / "fat.img", f"F={out}/F", f"G={out}/G"], check=True)
    cc = Path(os.environ["CROSS_DIR"]) / "bin/i386-elf-gcc"
    includes = (".", "sys/include", "sys/arch/x86", "sys/fs", "sys/kern",
                "sys/kern/mm", "sys/hal/block", "sys/platform/pc98", "sdk/include/os32",
                "lib", "sys/hal/time", "sys/kern/time", "sys/kern/init", "sys/kern/exec")
    subprocess.run([cc, *flags, "-O2", "-ffreestanding", "-iquote", "tests/support/fixtures/cs4231_tick_ack", "-ffunction-sections",
                    "-fdata-sections", "-nostdlib", "-D__cdecl=", f"-Wa,-I{out}",
                    *["-I" + path for path in includes], "tests/fs/fat_paths.c",
                    "tests/support/fixtures/input_policy/entry.S",
                    "tests/support/fixtures/loop_mount/fat.c",
                    "tests/support/fixtures/loop_mount/devices.S", "sys/fs/fat/fatfs/ff.c",
                    "sys/fs/ramfs/ramfs.c", "sys/kern/mm/kmalloc.c", "sys/hal/block/dev.c",
                    "sys/kern/kstring.c", "sys/kern/kstring_c.c", "lib/os_time.c",
                    "-Wl,--gc-sections", "-lc", "-lgcc", "-o", exe], check=True)
    subprocess.run(["qemu-i386", exe], check=True, timeout=30)


if __name__ == "__main__":
    main(lambda config: None, lambda config: run_probe())
