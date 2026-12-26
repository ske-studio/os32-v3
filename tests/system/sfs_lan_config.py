"""期待の出所: serialfs_persistent.md §sfs_lan_config の既定値・優先順・固定 MAC。"""
from pathlib import Path
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT))
from tests.support.media import main
from tools.ops.kernel_includes import include_flags


def verify(config):
    with tempfile.TemporaryDirectory() as tmp:
        exe = Path(tmp) / "lan"
        subprocess.run(["cc", "-no-pie", "-std=gnu11", "-O2", "-I.", "-ffreestanding",
                        "-D__cdecl=", *include_flags(ROOT), "sys/kern/kstring_c.c",
                        "sys/fs/serialfs/sfs_lan_config.c", "tests/support/fixtures/sfs_lan_config.c",
                        "-o", exe], check=True)
        subprocess.run([exe], check=True, timeout=10)


if __name__ == "__main__":
    main(lambda config: None, verify)
