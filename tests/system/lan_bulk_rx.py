"""LAN_STREAM_DESIGN §2-4 R1–R11."""
from pathlib import Path
import os
import subprocess
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.system.lan_bulk_link import FIX, ROOT, include_flags
from tests.support.media import Failure, main


def verify(config):
    with tempfile.TemporaryDirectory() as tmp:
        exe = Path(tmp) / "pair"
        cc = Path(os.environ["CROSS_DIR"]) / "bin/i386-elf-gcc"
        subprocess.run([cc, "-nostdlib", "-std=gnu11", "-O2", "-Wall", "-Werror", "-I.",
                        "-ffreestanding", "-ffunction-sections", "-Wl,--gc-sections",
                        "-D__cdecl=", "-I" + str(FIX / "sfs_stale_peer"), "-Isys/platform/powermac",
                        *include_flags(ROOT), "sys/net/link_notify.c", "sys/kern/kstring_c.c",
                        FIX / "lan_bulk_rx_host.c", FIX / "input_policy/entry.S", "-o", exe], check=True)

        result = subprocess.run(["qemu-i386", exe], stdout=subprocess.DEVNULL)
        if result.returncode:
            raise Failure(f"bulk receiver mismatch (fixture line {result.returncode})")


if __name__ == "__main__":
    main(lambda config: None, verify)
