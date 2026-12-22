"""LAN_BULK 8b resident scope and first reconnect."""
import os
from pathlib import Path
import subprocess
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.system.lan_bulk_link import FIX, ROOT, include_flags
from tests.support.media import Failure, main


def verify(config):
    with tempfile.TemporaryDirectory() as tmp:
        exe = Path(tmp) / "scope"
        cc = Path(os.environ["CROSS_DIR"]) / "bin/i386-elf-gcc"
        subprocess.run([cc, "-nostdlib", "-std=gnu11", "-O2", "-I.", "-ffreestanding",
                        "-ffunction-sections", "-fdata-sections", "-Wl,--gc-sections",
                        "-D__cdecl=", "-I" + str(FIX / "sfs_stale_peer"), "-Isys/platform/powermac",
                        "-include", "sys/platform/pc98/platform_install_management.h",
                        *include_flags(ROOT), "sys/net/link_notify.c", "sys/kern/kstring_c.c",
                        "sys/net/bulk_rx.c", "sys/net/bulk_tx.c", "sys/fs/vfs.c",
                        "sys/kern/dev/device_host.c", "lib/crc32.c",
                        *["sys/fs/serialfs/" + name + ".c" for name in
                          ("sfs_session_fg", "sfs_link_io", "sfs_client", "sfs_proto",
                           "serialfs", "serialfs_persistent")],
                        FIX / "sfs_link_scope.c", "-o", exe], check=True)
        for args in ([], ["netcd"]):
            rc = subprocess.run(["qemu-i386", exe, *args], timeout=10).returncode
            if rc:
                raise Failure(f"scope mismatch {rc}")


if __name__ == "__main__":
    main(lambda config: None, verify)
