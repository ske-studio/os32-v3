"""期待の出所: PPC_HDD_INSTALL_DESIGN §6。CPU ごとの実導入と製品起動。"""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.media import main
from tests.support.ppc_hdd_install import build_media, install_disk, verify_disk

CPU = "7450"
MACHINE = "mac99"
DIRECTORY = Path("evidence") / CPU / "install"


def build(config):
    build_media(config, CPU, "fd-media")


def verify(config):
    # Rebuild the product after the partition_view.c mutation.
    build_media(config, CPU, "install-fixture")
    DIRECTORY.mkdir(parents=True, exist_ok=True)
    disk = DIRECTORY / "hdd.raw"
    install_disk(config, CPU, MACHINE, disk, DIRECTORY / "fd")
    verify_disk(config, CPU, MACHINE, disk, DIRECTORY, sound=True)


if __name__ == "__main__":
    main(build, verify)
