"""PPC_HDD_INSTALL_DESIGN §6. Recover an interrupted install."""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.infra.ppc_fd_media import FD
from tests.support.media import Failure, main, ppc_output
from tests.support.ppc_hdd_install import build_media, disk_drive, install, verify_disk

CPU = "7450"


def build(config):
    build_media(config, CPU, "fd-media")
    build_media(config, CPU, "install-fixture")


def verify(config):
    if not (FD / "fd.iso").is_file():
        raise Failure("missing reinstall boot FD")
    iso = (ppc_output(config) / "netcd/install.iso").resolve()
    directory = Path("evidence") / CPU / "retry"
    directory.mkdir(parents=True, exist_ok=True)
    disk = directory / "hdd.raw"
    with disk.open("xb") as image:
        image.truncate(48 * 1024**2)
        image.seek(4096 * 512)
        image.write(b"previous filesystem")
    drive = disk_drive(disk)
    install(CPU, "mac99", directory / "interrupted", drive, iso, erase=True, interrupt=True)
    with disk.open("rb") as image:
        if image.read(2) != b"ER":
            raise Failure("interrupted cdinst did not write the new table")
        image.seek(64 * 512 + 1024)
        if image.read(2) == b"BD":
            raise Failure("cdinst passed the interruption point")
    install(CPU, "mac99", directory / "fd", drive, iso, existing=True)
    verify_disk(config, CPU, "mac99", disk, directory)


if __name__ == "__main__":
    main(build, verify)
