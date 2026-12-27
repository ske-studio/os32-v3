"""Check ext2 mount policy and inode updates on a model disk."""
import os
from pathlib import Path
import re
import struct
import subprocess
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.fs.ext2_free_run import run_disk
from tests.support.media import main


def check_image(img, stage):
    if subprocess.run(["e2fsck", "-fn", img]).returncode:
        sys.exit(f"FAIL e2fsck {stage}")


def seed(out, block):
    img = out / f"seed-{block}"
    img.unlink(missing_ok=True)
    subprocess.run(["mke2fs", "-qFt", "ext2", "-b", str(block), "-I", "128", "-O",
                    "none,filetype,sparse_super,ext_attr", img, str(4194304 // block)], check=True)
    (out / "data").write_text("sample")
    (out / "padding").write_bytes(b"x" * (64 * block))  # keep block 65 allocated

    def edit(commands):
        subprocess.run(["debugfs", "-w", "-f", "-", img], cwd=out, check=True,
                       text=True, input="\n".join(commands) + "\n")

    edit(["write padding pad", "symlink link A", "mkdir d"] +
         [f"write data {n}" for n in "abcen"] +
         [f"ea_set {n} user.t v{n}" for n in ("a", "b", "e", "d", "link")])
    stat = subprocess.check_output(["debugfs", "-R", "stat /b", img], text=True)
    acl = int(re.search(r"File ACL: (\d+)", stat).group(1))
    edit([f"sif c file_acl {acl}", f"sif c blocks {2 * block // 512}"])
    with img.open("r+b") as f:
        f.seek(acl * block + 4)
        f.write(struct.pack("<I", 2))
    check_image(img, "seed")
    return img.read_bytes()


def verify(config):
    cc = Path(os.environ["CROSS_DIR"]) / "bin/i386-elf-gcc"
    exe = Path(os.environ["OS32_VERIFY_OUT"]) / "mount-features"
    includes = (".", "sys/include", "sys/arch/x86", "sys/fs", "sys/fs/ext2",
                "sys/kern", "sys/kern/mm", "sys/hal/block", "sys/hal/input",
                "sys/platform/pc98", "sdk/include/os32", "lib")
    ext2 = ("dir", "file", "fmt", "inode", "layout", "raw", "super", "vfs")
    subprocess.run([cc, "-O2", "-ffreestanding", "-iquote", "tests/support/fixtures/cs4231_tick_ack", "-ffunction-sections", "-fdata-sections",
                    "-D__cdecl=", "-nostdlib", *["-I" + path for path in includes],
                    "tests/support/fixtures/ext2_mount_features/mount.c",
                    "tests/support/fixtures/input_policy/entry.S", "tests/support/fixtures/ext2_pages.c",
                    *[f"sys/fs/ext2/ext2_{unit}.c" for unit in ext2],
                    "sys/fs/vfs.c", "sys/fs/vfs_fd.c", "sys/platform/pc98/hd_drive.c",
                    "sys/fs/pc98pt.c", "sys/hal/block/dev.c", "sys/platform/pc98/boot_names.c",
                    "sys/dev/block/ext2_medium_ide.c", "sys/platform/pc98/storage/pc98_part.c", "sys/kern/mm/kmalloc.c",
                    "sys/kern/kstring.c", "sys/kern/kstring_c.c",
                    "-Wl,--gc-sections", "-lc", "-lgcc", "-o", exe], check=True)
    subprocess.run(["qemu-i386", exe], check=True, timeout=30)
    out = exe.parent.resolve()
    blocks = (1024, 4096)
    results = run_disk("xattr.c", inputs=(seed(out, b) for b in blocks))
    for block, result in zip(blocks, results, strict=True):
        size = 4194304
        if len(result) != 2 * size:
            sys.exit("FAIL image size")
        for i, stage in enumerate(("after rm", "after last rm")):
            img = out / f"result-{block}-{i}"
            img.write_bytes(result[i * size:(i + 1) * size])
            check_image(img, stage)


if __name__ == "__main__":
    main(lambda config: None, verify)
