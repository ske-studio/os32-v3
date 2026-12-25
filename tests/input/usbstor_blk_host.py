"""Run USB BOT through the block layer, VFS, FAT and a nested loop image."""
import os
from pathlib import Path
import struct
import subprocess
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.fs.pc98_loop_mount import probe
from tests.support.media import Failure, main
from tools import mkfat12


def require(ok, message):
    if not ok:
        raise Failure(message)


def verify(config):
    out = Path(os.environ["OS32_VERIFY_OUT"])
    inner, outer = out / "inner.img", out / "outer.img"
    mkfat12.GEOMETRIES["720"] = dict(mkfat12.GEOMETRIES["144"], total=1440, spt=9,
                                     fat=5, media=0xf9, root=112)
    mkfat12.select_geometry("720")
    inner.write_bytes(mkfat12.Fat12Builder().build())
    mkfat12.select_geometry("144")
    disk = mkfat12.Fat12Builder()
    disk.add_file_flat("A.IMG", inner)
    initial = bytearray(disk.build())
    initial[38] = 0x29  # Extended BPB with a volume label for fsck.fat.
    initial[43:54] = b"NO NAME    "
    outer.write_bytes(initial)
    mo = out / "mo.img"
    mkfat12.GEOMETRIES["mo"] = dict(mkfat12.GEOMETRIES["144"], bps=2048, total=720, fat=1)
    mkfat12.select_geometry("mo")
    blank = bytearray(mkfat12.Fat12Builder().build())
    blank[510:512] = b"\x55\xaa"
    blank[38:54] = initial[38:54]
    mo.write_bytes(blank)
    mkfat12.select_geometry("144")
    asm = out / "storage.S"
    asm.write_text(f'.section .data\n.globl medium\nmedium:\n.incbin "{outer}"\n.globl mo\nmo:\n.incbin "{mo}"\n')
    halt = out / "halt.h"
    halt.write_text("#ifndef __ASSEMBLER__\nvoid _halt(void);\n#endif\n")
    large = out / "usb-large.img"
    size = 513 * 1024 * 1024 + 7 * 512
    with large.open("w+b") as disk:
        disk.truncate(size)
        raw = probe(
            [f"-DLARGE_BYTES={size}", "-DSTORAGE_PROBE", "-include", str(halt),
             "-DOS32_FATX", "-DOS32_FATX_EXFAT=0", "-Isys/fs/fat/fatfs",
             "-Isys/hal/time", "-Isys/kern/time"],
            extra_sources=[asm, "sys/dev/block/ext2_medium_usb.c", "sys/kern/sys.c",
                           "tests/support/fixtures/loop_mount/storage.c", "sys/dev/usb/usb_blkdev.c",
                           "sys/dev/usb/umass_bbb.c", "sys/dev/usb/scsi_cmd.c", "sys/fs/fat/fatx_vfs.c",
                           "sys/fs/fat/fatx_diskio.c", "sys/fs/fat/fatfs/ff.c",
                           "sys/fs/fat/fatfs/ffunicode.c", "lib/os_time.c"], stdin=disk)

    writes, syncs = struct.unpack_from("<II", raw)
    print(f"100 files: WRITE={writes} SYNC={syncs}")
    image = raw[8:8 + len(initial)]
    written = raw[8 + len(initial):8 + len(initial) + len(blank)]
    ext = out / "usb-ext2.img"
    ext.write_bytes(raw[8 + len(initial) + len(blank):-4])
    format_writes, = struct.unpack_from("<I", raw, len(raw) - 4)
    print(f"513 MiB + 7 sectors: format WRITE={format_writes}")
    with large.open("rb") as disk:
        disk.seek(1024)
        sb = disk.read(1024)
    require(struct.unpack_from("<I", sb, 24)[0] == 2, "usb_4k")
    require(struct.unpack_from("<I", sb, 4)[0] == size // 4096, "USB sector rounding")
    subprocess.run(["e2fsck", "-fn", large], check=True)
    require(subprocess.check_output(["debugfs", "-R", "cat /probe", large]) == b"hello",
            "large USB ext2 contents")
    require(struct.unpack_from("<I", ext.read_bytes(), 1024 + 24)[0] == 0, "small USB 1 KiB")
    subprocess.run(["e2fsck", "-fn", ext], check=True)
    require(subprocess.check_output(["debugfs", "-R", "cat /probe", ext]) == b"hello",
            "USB ext2 contents")
    (out / "mo-written.img").write_bytes(written)
    require(len(written) == len(blank) and written[:2048] == blank[:2048], "MO geometry")
    require(written[2048:4096] == written[4096:6144], "MO FAT copies")
    entry = written[6144:6176]
    cluster, size = struct.unpack_from("<HI", entry, 26)
    require(entry[:11] == b"MO      TXT" and size == 5 and 2 <= cluster < 716 and
            mkfat12.fat12_get(written[2048:4096], cluster) >= 0xff8, "MO directory")
    start = (6 + cluster - 2) * 2048
    require(written[start:start + size] == b"hello", "MO contents")
    (out / "written.img").write_bytes(image)
    require(len(image) == outer.stat().st_size, "image size")
    expected = {f"F{i:02}     TXT".encode(): b"abc" for i in range(2, 100)}
    expected.update({b"KEPT    TXT": b"abcdef", b"BOOT    TXT": b"boot", b"SRC     TXT": b"abc",
                     b"A       IMG": inner.read_bytes()})
    fat = image[512:512 * (1 + mkfat12.FAT_SIZE)]
    require(image[512 + len(fat):512 + 2 * len(fat)] == fat, "FAT copies")
    seen = set()
    for pos in range(512 * mkfat12.ROOT_DIR_START, 512 * mkfat12.DATA_START, 32):
        entry = image[pos:pos + 32]
        if entry[0] in (0, 0xe5) or entry[11] & 8:
            continue
        name = entry[:11]
        cluster, size = struct.unpack_from("<HI", entry, 26)
        data = bytearray()
        while cluster < 0xff8:
            require(2 <= cluster < mkfat12.TOTAL_DATA_CLUSTERS + 2 and cluster not in seen,
                    f"bad chain {name}")
            seen.add(cluster)
            start = (mkfat12.DATA_START + cluster - 2) * 512
            data.extend(image[start:start + 512])
            cluster = mkfat12.fat12_get(fat, cluster)
        require(expected.pop(name, None) == data[:size], f"contents {name}")
    require(not expected, "missing files")


if __name__ == "__main__":
    main(lambda config: None, verify)
