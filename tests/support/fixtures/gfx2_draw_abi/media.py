"""Create disposable boot disks for the D8 §2.1 guest checks."""
from pathlib import Path
import shutil
import struct
import subprocess
import sys
import tempfile
import zlib

from tests.support.media import Failure, ppc_pkg_series

ROOT = Path(__file__).resolve().parents[4]
sys.path.insert(0, str(ROOT / "tools"))
from mkpkg import read_pkg
from pc98_in2_image import disk as pc98_disk

SECTOR_SIZE = 512
STATIC_PROBE = "/bin/gxstatic.bin"
SHLIB_CHILD = "/bin/gxchild.bin"
GUI_ORIGINAL = "/sys/lib/libos32gui.shlib"


def unpack_root(entries, root):
    for name, _, contents in entries:
        path = Path(name.lstrip("/"))
        if not name.startswith("/") or ".." in path.parts:
            raise Failure(f"invalid root package path {name}")
        dest = root / path
        if contents is None:
            dest.mkdir(parents=True, exist_ok=True)
        else:
            dest.parent.mkdir(parents=True, exist_ok=True)
            dest.write_bytes(contents)


def add_file(root, name, binary):
    dest = root / name.lstrip("/")
    dest.parent.mkdir(parents=True, exist_ok=True)
    shutil.copyfile(binary, dest)


def check_partition(image, offset, partition, expected):
    # Read the filesystem from the finished disk, after the partition is copied.
    with image.open("rb") as stream:
        stream.seek(offset)
        partition.write_bytes(stream.read())
    for path, binary in expected.items():
        result = subprocess.run(["debugfs", "-R", f"cat {path}", partition],
                                capture_output=True, check=True)
        if binary is None:
            if result.stdout or b"File not found" not in result.stderr:
                raise Failure(f"{image.name}: expected missing {path}")
        elif result.stdout != binary.read_bytes():
            raise Failure(f"{image.name}: embedded {path} differs from build input")
    print(f"{image}: verified ext2 {', '.join(expected)}")


def pc98_media(root, probes, output, work):
    unpack_root(read_pkg(ROOT / "packages/MINIMAL.PKG")[1], root)
    # Use the resident CUI shell so the independent probe is the only GUI client.
    (root / "etc/system.cfg").write_text('{"GUI":0}\n')
    add_file(root, STATIC_PROBE, probes / "static.bin")
    add_file(root, SHLIB_CHILD, probes / "child.bin")
    original = probes / "libos32gui.bin"
    expected = {STATIC_PROBE: probes / "static.bin", SHLIB_CHILD: probes / "child.bin",
                "/boot/vmkernel.lz4": ROOT / "build/out/vmkernel.lz4"}
    add_file(root, GUI_ORIGINAL, original)
    for label, binary in (("present", original), ("missing", None)):
        if binary is None:
            (root / GUI_ORIGINAL.lstrip("/")).unlink()
        image = output / f"pc98-gfx2-{label}.nhd"
        pc98_disk(ROOT, root, image, work)
        from nhd_deploy import PARTITION_OFFSET
        check_partition(image, PARTITION_OFFSET, work / "partition.img",
                        {**expected, GUI_ORIGINAL: binary})


def apm_entry(kind, start, sectors):
    return struct.pack(">2s2xIII32x32s4xII420x", b"PM", 3, start, sectors,
                       kind, sectors, 0x33)


def powermac_media(root, probes, output, work):
    hdd = ROOT / "build/out/ppc-powermac/hdd"
    unpack_root(ppc_pkg_series(hdd, "MINIMAL"), root)
    add_file(root, STATIC_PROBE, probes / "static.bin")
    partition = work / "partition.img"
    root_sectors = 32 * 1024 * 1024 // SECTOR_SIZE
    with partition.open("wb") as stream:
        stream.truncate(root_sectors * SECTOR_SIZE)
    subprocess.run(["mke2fs", "-q", "-F", "-t", "ext2", "-b", "1024", "-I", "128",
                    "-O", "none,filetype", "-d", root, partition], check=True)

    # Use the product installer HFS and its validated, reserved plan fields.
    volume = bytearray((hdd / "BOOT.HFS").read_bytes())
    descriptor = (hdd / "PLAN.BIN").read_bytes()
    magic, size, crc, loader, kernel = struct.unpack(">5I", descriptor)
    if (magic != 0x504D4231 or size != len(volume) or size != 8 * 1024 * 1024 or
            zlib.crc32(volume, zlib.crc32(descriptor[12:])) != crc or
            any(volume[offset:offset + 20] != bytes(20) for offset in (loader, kernel))):
        raise Failure("PowerMac product boot plan descriptor")
    map_sectors = 63
    hfs_start, hfs_sectors = map_sectors + 1, size // SECTOR_SIZE
    root_start = hfs_start + hfs_sectors
    plan = struct.pack(">5I", 2, 3, root_start, root_sectors, 3)
    for offset in (loader, kernel):
        volume[offset:offset + len(plan)] = plan
    image = work / "powermac-gfx2.img"
    with image.open("wb") as stream:
        stream.write(struct.pack(">2sHI504x", b"ER", SECTOR_SIZE, root_start + root_sectors))
        stream.write(apm_entry(b"Apple_partition_map", 1, map_sectors))
        stream.write(apm_entry(b"Apple_HFS", hfs_start, hfs_sectors))
        stream.write(apm_entry(b"Apple_UNIX_SVR2", root_start, root_sectors))
        stream.seek(hfs_start * SECTOR_SIZE)
        stream.write(volume)
        with partition.open("rb") as src:
            shutil.copyfileobj(src, stream)
    # Reuse the install harness's host-side DDR/APM, ext2, HFS and ELF plan checks.
    from tests.support.ppc_hdd_install import installed
    installed(image)
    image = image.replace(output / image.name)
    check_partition(image, root_start * SECTOR_SIZE, partition,
                    {STATIC_PROBE: probes / "static.bin"})


def create_media(config, probes, output):
    output.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=output) as directory:
        work = Path(directory)
        root = work / "root"
        (powermac_media if config == "powermac" else pc98_media)(root, probes, output, work)
