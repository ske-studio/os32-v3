"""Small standalone 7450 HDD for sound exec and host tests."""
import json
from pathlib import Path
import shutil
import struct
import subprocess
import sys

from tests.support.ppc_hdd_install import Elf, installed

sys.path.insert(0, str(Path("tools/ppc").resolve()))
from product_media import build_volume
from root_pair import bind_module


def sound_disk(product, directory, library, app, plain, extras=()):
    return product_disk(product, directory, {"/sys/lib/libos32snd.shlib": library,
                        "/usr/bin/sndl_test.bin": app, "/usr/bin/plain.bin": plain, **dict(extras)})


def product_disk(product, directory, extras):
    directory.mkdir(parents=True, exist_ok=True)
    for name, plan in (("LOADER.ELF", "pm_loader_plan"), ("PRODUCT.ELF", "pm_expected_plan")):
        data = bytearray((product / "hdd" / name).read_bytes())
        elf = Elf(bytes(data), "ppc-powermac")
        sym = elf.symbol(plan)
        sec = elf.sections[sym["shndx"]]
        struct.pack_into(">5I", data, sec["offset"] + sym["value"] - sec["addr"],
                         2, 3, 16448, 65536, 3)
        (directory / name).write_bytes(data)
    pair = elf.symbol("pm_distribution_pair")["value"]  # PRODUCT.ELF
    hfs = directory / "boot.hfs"
    build_volume(hfs, directory / "LOADER.ELF", directory / "PRODUCT.ELF")
    tree = directory / "root"
    files = json.loads((product / "root-manifest.json").read_text())
    files.pop("/etc/profile", None)  # The CD greeting and its PATH do not belong on an HDD.
    files.update(extras)
    for name, source in files.items():
        dest = tree / name.lstrip("/")
        dest.parent.mkdir(parents=True, exist_ok=True)
        if name.endswith(".mod"):  # Packages stamp the pair; build outputs have none.
            dest.write_bytes(bind_module(Path(source).read_bytes(), pair))
        else:
            shutil.copyfile(source, dest)
    root = directory / "ext2"
    subprocess.run(["mke2fs", "-q", "-t", "ext2", "-F", "-b", "1024", "-I", "128", "-O",
                    "none,filetype,sparse_super,large_file", "-d", tree, root, "32768"], check=True)
    disk = directory / "sound.raw"
    with disk.open("wb") as output:
        output.write(struct.pack(">2sHI504x", b"ER", 512, 16448 + 65536))
        for start, count, kind in [(1, 63, b"Apple_partition_map"), (64, 16384, b"Apple_HFS"),
                                   (16448, 65536, b"Apple_UNIX_SVR2")]:
            output.write(struct.pack(">2s2xIII32s32sIII420x", b"PM", 3, start, count,
                                     kind, kind, 0, count, 0x33))
        output.seek(64 * 512)
        output.write(hfs.read_bytes())
        output.write(root.read_bytes())
    installed(disk)
    return disk
