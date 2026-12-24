"""PPC_HDD_INSTALL_DESIGN §6. Replace foreign media."""
from pathlib import Path
import struct
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.media import main, ppc_output
from tests.support.ppc_hdd_install import build_media, disk_drive, install, verify_disk

CPU = "7450"


def build(config):
    build_media(config, CPU, "fd-media")


def verify(config):
    build(config)
    build_media(config, CPU, "install-fixture")
    iso = (ppc_output(config) / "netcd/install.iso").resolve()
    for kind in ("mbr", "tail-only"):
        replace(config, iso, kind)


def replace(config, iso, kind):
    directory = Path("evidence") / CPU / "replace" / kind
    directory.mkdir(parents=True, exist_ok=True)
    disk = directory / "hdd.raw"
    with disk.open("xb") as image:
        image.truncate(48 * 1024**2)
        if kind == "mbr":
            image.seek(446)
            image.write(struct.pack("<B3xB3xII", 0x80, 0x83, 2048, 8192))
            image.seek(510)
            image.write(b"\x55\xaa")
        image.seek(4096 * 512)
        image.write(b"previous filesystem")
    drive = disk_drive(disk)
    install(CPU, "mac99", directory / "fd", drive, iso, erase=kind == "mbr")
    verify_disk(config, CPU, "mac99", disk, directory)


if __name__ == "__main__":
    main(build, verify)
