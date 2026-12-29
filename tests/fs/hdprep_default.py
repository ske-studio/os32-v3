"""Check PowerMac default-drive refusal at existing command and installer boundaries."""
from pathlib import Path
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT))
from tests.support.messages import message_include
from tests.support.media import Failure, main


def verify(config):
    with tempfile.TemporaryDirectory() as directory:
        exe = Path(directory) / "hdprep"
        subprocess.run(["cc", "-Wno-attributes", "-DOS32_FEATURE_IDE=1", "-ffunction-sections", "-fdata-sections", "-Wl,--gc-sections", message_include(exe.parent), "-I.",
                        "-Iuserland/lib", "-Isdk/include/os32", "-Isys/platform/powermac", "-Isys/include",
                        "userland/system/inst_hdd.c", "userland/system/inst_disk.c", "userland/lib/msg/os32_msg.c",
                        "tests/fs/hdprep_default.c", "userland/shell/cmd_hdprep.c",
                        "userland/shell/hdprep_plan.c", "sys/platform/powermac/install_target.c",
                        "-o", exe], cwd=ROOT, check=True)
        result = subprocess.run([exe])
        if result.returncode:
            raise Failure(f"default refusal mismatch (case {result.returncode})")


if __name__ == "__main__":
    main(lambda config: None, verify)
