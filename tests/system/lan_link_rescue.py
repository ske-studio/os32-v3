"""期待の出所: LAN_BULK_DESIGN §3・追記 2026-12-19 (E0・N3)・確定 (E0a)"""
import os
from pathlib import Path
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT))
from tests.support.media import Failure, main
from tools.ops.kernel_includes import include_flags

FIX = Path("tests/support/fixtures")


def verify(config):
    ppc = config == "powermac"
    cross = Path(os.environ.get("PPC_CROSS_DIR", "/home/hight/opt/cross-ppc")
                 if ppc else os.environ["CROSS_DIR"])
    compiler = cross / "bin" / ("powerpc-elf-gcc" if ppc else "i386-elf-gcc")
    platform = "-Isys/platform/" + config
    arch = ["-D__PPC__", "-mcpu=750"] if ppc else []
    subprocess.run([compiler, *arch, "-std=gnu11", "-ffreestanding", "-Werror",
                    "-D__cdecl=", "-I.", platform, *include_flags(ROOT),
                    "-fsyntax-only", "sys/net/link.c"], check=True)
    with tempfile.TemporaryDirectory() as tmp:
        exe = Path(tmp) / "rescue"
        subprocess.run(["cc", "-std=gnu11", "-O2", "-Wall", "-Werror", "-I.",
                        "-ffreestanding", "-ffunction-sections", "-Wl,--gc-sections",
                        "-D__cdecl=", "-I" + str(FIX / "sfs_stale_peer"), "-Isys/platform/powermac", *include_flags(ROOT),
                        "sys/net/nic_rx.c", "sys/net/link_notify.c", "sys/kern/kstring_c.c",
                        FIX / "lan_link_rescue_host.c",
                        "-o", exe], check=True)
        if subprocess.run([exe]).returncode:
            raise Failure("link rescue mismatch")


if __name__ == "__main__":
    main(lambda config: None, verify)
