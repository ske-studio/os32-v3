"""Check ext2 mount policy and inode updates on a model disk."""
import os
from pathlib import Path
import subprocess
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.media import main


def verify(config):
    cc = Path(os.environ["CROSS_DIR"]) / "bin/i386-elf-gcc"
    exe = Path(os.environ["OS32_VERIFY_OUT"]) / "mount-features"
    includes = (".", "sys/include", "sys/arch/x86", "sys/fs", "sys/fs/ext2",
                "sys/kern", "sys/kern/mm", "sys/hal/block", "sys/hal/input",
                "sys/platform/pc98", "sdk/include/os32", "lib")
    ext2 = ("dir", "file", "fmt", "inode", "layout", "raw", "super", "vfs")
    subprocess.run([cc, "-O2", "-ffreestanding", "-ffunction-sections", "-fdata-sections",
                    "-D__cdecl=", "-nostdlib", *["-I" + path for path in includes],
                    "tests/support/fixtures/ext2_mount_features/mount.c",
                    "tests/support/fixtures/input_policy/entry.S", "tests/support/fixtures/ext2_pages.c",
                    *[f"sys/fs/ext2/ext2_{unit}.c" for unit in ext2],
                    "sys/fs/vfs.c", "sys/fs/vfs_fd.c", "sys/platform/pc98/hd_drive.c",
                    "sys/fs/pc98pt.c", "sys/hal/block/dev.c", "sys/platform/pc98/boot_names.c",
                    "sys/platform/pc98/storage/ext2_medium_ide.c", "sys/kern/mm/kmalloc.c",
                    "sys/kern/kstring.c", "sys/kern/kstring_c.c",
                    "-Wl,--gc-sections", "-lc", "-lgcc", "-o", exe], check=True)
    subprocess.run(["qemu-i386", exe], check=True, timeout=30)


if __name__ == "__main__":
    main(lambda config: None, verify)
