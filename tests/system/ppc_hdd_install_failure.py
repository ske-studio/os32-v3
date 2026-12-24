"""PPC_HDD_INSTALL_DESIGN §6. Retry an HFS write failure in the same FD guest."""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.media import main, ppc_output
from tests.support.ppc_hdd_install import build_media, install, verify_disk

CPU = "7450"


def build(config):
    build_media(config, CPU, "fd-media")


def verify(config):
    build(config)
    build_media(config, CPU, "install-fixture")
    iso = (ppc_output(config) / "netcd/install.iso").resolve()
    directory = Path("evidence") / CPU / "failure"
    directory.mkdir(parents=True, exist_ok=True)
    disk = (directory / "hdd.raw").resolve()
    with disk.open("xb") as image:
        image.truncate(48 * 1024**2)
        # Only the first 64 sectors decide whether a disk without a map is blank.
        image.seek(32 * 512)
        image.write(b"previous filesystem")
    # The primary HFS header at LBA 66 reaches disk before this one-shot error.
    rules = (directory / "blkdebug.conf").resolve()
    rules.write_text('[inject-error]\nevent = "none"\niotype = "write"\n'
                     'sector = "67"\nerrno = "5"\nonce = "on"\n')
    drive = ["-drive", f"file=blkdebug:{rules}:{disk},format=raw,if=ide,index=0,"
             "id=install-hdd,werror=report"]
    install(CPU, "mac99", directory / "fd", drive, iso, erase=True, recovery_disk=disk)
    verify_disk(config, CPU, "mac99", disk, directory)


if __name__ == "__main__":
    main(build, verify)
