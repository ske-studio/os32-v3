"""Run USB BOT through the block layer, VFS, FAT and a nested loop image."""
import os
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.fs.pc98_loop_mount import probe
from tests.support.media import main
from tools import mkfat12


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
    outer.write_bytes(disk.build())
    asm = out / "storage.S"
    asm.write_text(f'.section .rodata\n.globl medium\nmedium:\n.incbin "{outer}"\n')
    probe(["-DSTORAGE_PROBE", "-DOS32_FATX", "-DOS32_FATX_EXFAT=0",
           "-Isys/fs/fat/fatfs", "-Isys/hal/time", "-Isys/kern/time"],
          extra_sources=[asm, "tests/support/fixtures/loop_mount/storage.c",
                         "sys/dev/usb/usb_blkdev.c", "sys/dev/usb/umass_bbb.c",
                         "sys/dev/usb/scsi_cmd.c", "sys/fs/fat/fatx_vfs.c",
                         "sys/fs/fat/fatx_diskio.c", "sys/fs/fat/fatfs/ff.c",
                         "sys/fs/fat/fatfs/ffunicode.c", "lib/os_time.c"])


if __name__ == "__main__":
    main(lambda config: None, verify)
