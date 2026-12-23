"""期待の出所: PPC_HDD_INSTALL_DESIGN §6。CPU ごとの実導入と製品起動。"""
from pathlib import Path
import struct
import sys
import zlib

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.media import main, ppc_output
from tests.support.ppc_hdd_install import build_media, install_disk, verify_disk

CPU = "7450"
MACHINE = "mac99"
DIRECTORY = Path("evidence") / CPU / "install"


def build(config):
    build_media(config, CPU, "fd-media")


def stripe(path):
    # PPC_SPLASH_DESIGN §8 A1. Alternating 40-pixel bands, white turns red at row 200.
    plane = (bytes([255])*5 + bytes(5))*8*400
    header = struct.pack("<4sHHHHBBHIIIIIIHHHHIIII", b"OSRI", 2, 64, 640, 400, 4, 1, 0,
                         128104, 64, 96, 128000, 128096, 1, 8, 0, 1, 0, 0, 0, 0, 0)
    data = bytearray(header + struct.pack("<HH28x", 0, 0xfff) + plane + bytes(96000)
                     + struct.pack("<HBBHH", 200, 1, 0, 0xf00, 0))
    struct.pack_into("<I", data, 48, zlib.crc32(data))
    path.write_bytes(data)


def verify(config):
    # Rebuild the product after the partition_view.c mutation.
    DIRECTORY.mkdir(parents=True, exist_ok=True)
    splash = DIRECTORY / "stripe.osri"
    stripe(splash)
    build_media(config, CPU, "install-fixture", f"SPLASH_OSRI={splash.resolve()}")
    disk = DIRECTORY / "hdd.raw"
    install_disk(config, CPU, MACHINE, disk, DIRECTORY / "fd")
    # HDD から起動しても、入っている CD が /cd0 に付く (docs/ppc/ata.md)。
    cd = (ppc_output(config) / "netcd/install.iso").resolve()
    verify_disk(config, CPU, MACHINE, disk, DIRECTORY, sound=True, splash=splash, cd=cd)


if __name__ == "__main__":
    main(build, verify)
