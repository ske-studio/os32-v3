"""期待の出所: LAN_BULK_DESIGN §2・§3、追記 2026-12-19"""
import os
from pathlib import Path
import subprocess
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.media import Failure, main


def verify(config):
    if config == "powermac":
        root = os.environ.get("PPC_CROSS_DIR", "/home/hight/opt/cross-ppc")
        compiler = Path(root) / "bin/powerpc-elf-gcc"
    else:
        root = os.environ.get("CROSS_DIR", "/home/hight/opt/cross")
        compiler = Path(root) / "bin/i386-elf-gcc"
    result = subprocess.run([compiler, "-std=gnu11", "-Werror", "-ffreestanding",
                             "-I.", "-Isys/include", "-fsyntax-only",
                             "tests/support/fixtures/lan_link_contract.c"])
    if result.returncode:
        raise Failure("link declaration mismatch")


if __name__ == "__main__":
    main(lambda config: None, verify)
