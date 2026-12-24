"""期待の出所: PPC_HDD_INSTALL_DESIGN §6。CPU ごとの実導入と製品起動。"""
from pathlib import Path
import sys
import shutil

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.media import main
from tests.support.ppc_hdd_install import build_media, install_disk, verify_disk

CPU = "7400"
MACHINE = "mac99,via=pmu"
DIRECTORY = Path("evidence") / CPU / "install"
# CI preserves build outputs and clears evidence before each mutation.
BASE_DISK = Path("build/out/installed-7400.raw")


def build(config):
    build_media(config, CPU, "fd-media")
    build_media(config, CPU, "install-fixture")
    install_disk(config, CPU, MACHINE, BASE_DISK, DIRECTORY / "fd", choice="1")


def verify(config):
    DIRECTORY.mkdir(parents=True, exist_ok=True)
    disk = DIRECTORY / "hdd.raw"
    shutil.copyfile(BASE_DISK, disk)
    verify_disk(config, CPU, MACHINE, disk, DIRECTORY, minimal=True)


if __name__ == "__main__":
    main(build, verify)
