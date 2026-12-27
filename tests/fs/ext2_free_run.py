"""Observe block bitmap traffic at the PC-98 disk boundary."""
import os
from pathlib import Path
import struct
import subprocess
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.media import main


def run_disk(fixture, *, extra_sources=(), include_file=False, inputs=None):
    cc = Path(os.environ["CROSS_DIR"]) / "bin/i386-elf-gcc"
    exe = Path(os.environ["OS32_VERIFY_OUT"]) / "free-run"
    includes = (".", "sys/include", "sys/arch/x86", "sys/fs", "sys/fs/ext2",
                "sys/kern", "sys/kern/mm", "sys/hal/block", "sys/hal/input",
                "sys/platform/pc98", "sdk/include/os32", "lib")
    ext2 = ("dir", "file", "fmt", "inode", "layout", "raw", "super", "vfs")
    subprocess.run([cc, "-O2", "-ffreestanding", "-iquote", "tests/support/fixtures/cs4231_tick_ack", "-ffunction-sections", "-fdata-sections",
                    "-D__cdecl=", "-nostdlib", *["-I" + path for path in includes],
                    f"tests/support/fixtures/ext2_free_run/{fixture}",
                    "tests/support/fixtures/input_policy/entry.S", "tests/support/fixtures/ext2_pages.c",
                    *[f"sys/fs/ext2/ext2_{unit}.c" for unit in ext2 if not (include_file and unit == "file")],
                    *extra_sources,
                    "sys/fs/vfs.c", "sys/fs/vfs_fd.c", "sys/platform/pc98/hd_drive.c",
                    "sys/fs/pc98pt.c", "sys/hal/block/dev.c", "sys/platform/pc98/boot_names.c",
                    "sys/dev/block/ext2_medium_ide.c", "sys/platform/pc98/storage/pc98_part.c", "sys/kern/mm/kmalloc.c",
                    "sys/kern/kstring.c", "sys/kern/kstring_c.c",
                    "-Wl,--gc-sections", "-lc", "-lgcc", "-o", exe], check=True)
    def run(data):
        return subprocess.check_output(["qemu-i386", exe], input=data, timeout=30)

    return run(None) if inputs is None else [run(data) for data in inputs]


def verify(config):
    result = run_disk("free.c")
    for case, counts in zip(("rm", "truncate", "replace", "single"),
                            struct.iter_unpack("<III", result), strict=True):
        print(case, "bitmap reads, writes, max cleared:", *counts)


if __name__ == "__main__":
    main(lambda config: None, verify)
