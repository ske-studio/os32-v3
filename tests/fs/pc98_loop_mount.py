"""Mount four formatted loop files on a PC-98 ext2 disk and verify persistence."""
import os
from pathlib import Path
import struct
import subprocess
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.messages import message_include
from tests.support.media import Failure, main, require

FIXTURE = Path("tests/support/fixtures/loop_mount/mount.c")


def probe(flags, *, extra_sources=(), output=None, stdin=None):
    cc = Path(os.environ["CROSS_DIR"]) / "bin/i386-elf-gcc"
    exe = (output or Path(os.environ["OS32_VERIFY_OUT"])) / "loop-mount"
    shell = exe.with_suffix(".o")
    source = "storage_shell.c" if "-DSTORAGE_PROBE" in flags else "shell.c"
    subprocess.run([cc, "-O2", "-ffunction-sections", "-fdata-sections", "-nostdlib",
                    "-D__OS32_USERLAND__", message_include(exe.parent), "-I.", "-Isdk/include", "-Isdk/include/os32",
                    "-Isys/include", "-Isys/arch/x86", "-Isys/platform/pc98", "-Isys/hal/input",
                    "-Iuserland/lib", "-Iuserland/lib/filer", "-c", FIXTURE.with_name(source),
                    "-o", shell], check=True)
    includes = (".", "sys/include", "sys/arch/x86", "sys/fs", "sys/fs/ext2",
                "sys/kern", "sys/kern/mm", "sys/hal/block", "sys/hal/input",
                "sys/platform/pc98", "sdk/include/os32", "lib")
    ext2 = ("dir", "file", "fmt", "inode", "layout", "raw", "super", "vfs")
    sources = [*[f"sys/fs/ext2/ext2_{unit}.c" for unit in ext2], "sys/fs/vfs.c", "sys/fs/vfs_fd.c",
               "sys/fs/isofs/iso9660.c", "sys/fs/isofs/iso9660_media.c",
               "sys/platform/pc98/hd_drive.c", "sys/fs/pc98pt.c", "sys/hal/block/dev.c", "sys/dev/block/loop_dev.c",
               "sys/dev/block/ext2_medium_loop.c", "sys/platform/pc98/boot_names.c",
               "sys/dev/block/ext2_medium_ide.c", "sys/platform/pc98/storage/pc98_part.c", "sys/kern/mm/kmalloc.c",
               "sys/kern/kstring.c", "sys/kern/kstring_c.c"]
    if "-DGFX2_ABI_PROBE" not in flags:  # its loader has its own page allocator
        sources.append("tests/support/fixtures/ext2_pages.c")
    if "-DISO_MEDIA_PROBE" in flags:
        sources += [FIXTURE.with_name("media.c"), "sys/dev/ata/atapi_body.c"]
        from tools.ops.kernel_includes import include_flags
        sources += ["sys/kapi/kapi_generated.c"]
        flags = [*flags, *include_flags(Path.cwd())]
    if "-DBLOCK4_PROBE" in flags:
        image = exe.parent / "loop4.img"
        subprocess.run(["mke2fs", "-qFt", "ext2", "-b", "4096", "-I", "128",
                        "-O", "none,filetype,sparse_super", "-N", "64", image, "256"], check=True)
        asm = exe.parent / "loop4.S"
        asm.write_text(f'.section .rodata\n.globl loop4\nloop4:\n.incbin "{image}"\n')
        sources.append(asm)
    if "-DFLAT_PROBE" in flags:
        directory = exe.parent
        note = directory / "NOTE.TXT"
        note.write_bytes(b"loop disc")
        iso = directory / "disc.iso"
        subprocess.run(["genisoimage", "-quiet", "-o", iso, note], check=True)
        asm = directory / "disc.S"
        asm.write_text('.section .rodata\n.globl disc\ndisc:\n.incbin "disc.iso"\n')
        sources.append(asm)
        flags = [*flags, f"-Wa,-I{directory}", f"-DDISC_SIZE={iso.stat().st_size}"]
    if "-DBACKING_PROBE" in flags:
        directory = exe.parent
        image = directory / "a.img"
        image.write_bytes(bytes(163840))
        subprocess.run([sys.executable, "tools/mkfat12.py", "-g", "144", "-o",
                        directory / "fat.img", f"A.IMG={image}"], check=True,
                       stdout=subprocess.DEVNULL)
        sources += [FIXTURE.with_name(name) for name in ("session.c", "fat.c", "devices.S")]
        sources += ["sys/fs/serialfs/" + name + ".c" for name in
                    ("sfs_session_fg", "sfs_lan_config", "serialfs", "sfs_proto")]
        sources += ["sys/fs/fat/fatfs_vfs.c", "sys/fs/fat/fatfs/ff.c", "lib/os_time.c"]
        flags = [*flags, "-Isys/kern/init", "-Isys/kern/exec", "-Isys/hal/time", "-Isys/kern/time",
                 f"-Wa,-I{directory}"]
    subprocess.run([cc, *flags, "-O2", "-ffreestanding", "-iquote", "tests/support/fixtures/cs4231_tick_ack", "-ffunction-sections", "-fdata-sections",
                    "-D__cdecl=", "-nostdlib", *["-I" + path for path in includes], FIXTURE, shell,
                    "tests/support/fixtures/input_policy/entry.S", *sources, *extra_sources,
                    "-Wl,--gc-sections", "-lc", "-lgcc", "-o", exe], check=True)
    result = subprocess.run(["qemu-i386", exe], stdin=stdin, stdout=subprocess.PIPE, timeout=30)
    rc = result.returncode
    if rc:
        raise Failure({2: "loop name resolution", 3: "loop mount count",
                       8: "loop remount content", 11: "duplicate image", 12: "backing mount",
                       13: "mounted format", 14: "mounted detach", 15: "ISO heap budget",
                       16: "low heap setup", 17: "low heap truncate",
                       40: "registered backing lookup", 33: "CD error mapping", 34: "ISO transfer bounds", 35: "CD replacement",
                       36: "initial PVD retry", 37: "FD media identity",
                       38: "pending PVD refresh", 39: "bounded media retry",
                       41: "PVD volume bounds", 43: "mounted hd0 root LBA",
                       22: "foreground session attach", 23: "foreground pinned unmount",
                       24: "stale loop I/O", 25: "foreground session reuse",
                       29: "live backing sync error", 30: "stale backing recovery",
                       26: "FAT image setup", 27: "duplicate FAT image",
                       18: "low heap write or create", 19: "low heap rename or unlink"}.get(rc, f"loop lifecycle step {rc}"))

    return result.stdout


def verify(config):
    result = probe([])
    probe(["-DBLOCK4_PROBE"])
    probe(["-DBACKING_PROBE"])
    probe(["-DISO_MEDIA_PROBE"])
    trace = probe(["-DHD_TRACE"])
    actual = [f'{"W" if write else "R"} {lba} {count}'
              for write, lba, count in struct.iter_unpack("<III", trace)]
    if actual != FIXTURE.with_name("hd-io.txt").read_text().splitlines():
        raise Failure("HD request sequence")
    probe(["-DFLAT_PROBE"])
    print(f"{len(actual)} HD requests match baseline")
    print("HD + four loop mounts + ISO free heap:", int.from_bytes(result, "little"))


if __name__ == "__main__":
    main(lambda config: require(FIXTURE), verify)
