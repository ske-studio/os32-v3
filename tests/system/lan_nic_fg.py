"""期待の出所: SHRINK_DESIGN §3・§5 (2026-12-20)、LAN_BULK_DESIGN §5 G1 共有 BH。"""
from pathlib import Path
import sys
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT))
from tests.system.nic_dispatch import verify as verify_dispatch
from tests.support.media import Failure, main
from tools.ops.kernel_includes import include_flags


def verify(config):
    verify_dispatch(config)
    verify_link()
    verify_idle()
    with tempfile.TemporaryDirectory() as tmp:
        exe = Path(tmp) / "ne2k"
        subprocess.run(["cc", "-std=gnu11", "-ffreestanding", "-ffunction-sections",
                        "-fdata-sections", "-Wl,--gc-sections", "-O2", "-D__cdecl=",
                        "-DLGY_SHARED_FG_TEST", "-Itests/support/fixtures/pcm_route", "-I.",
                        *include_flags(ROOT), "tests/support/fixtures/lgy_irq/device.c",
                        "sys/kern/kstring_c.c", "sys/net/rx_work.c", "sys/dev/net/ne2000/ne2000_ring.c",
                        "-o", exe], check=True)
        rc = subprocess.run([exe]).returncode
        if rc:
            raise Failure(f"NE2K shared unit mismatch at observation {rc}")


FIX = Path("tests/support/fixtures")


def verify_idle():
    with tempfile.TemporaryDirectory() as tmp:
        exe = Path(tmp) / "idle-backlog"
        subprocess.run(["cc", "-std=gnu11", "-O2", "-Wall", "-Werror", "-I.", "-ffreestanding",
                        "-D__cdecl=", "-I" + str(FIX / "sfs_stale_peer"), *include_flags(ROOT),
                        FIX / "lan_idle_backlog.c", "-o", exe], check=True)
        if rc := subprocess.run([exe]).returncode:
            raise Failure(f"idle backlog mismatch at observation {rc}")


def verify_link():
    with tempfile.TemporaryDirectory() as tmp:
        exe = Path(tmp) / "link-fg"
        operator = Path(tmp) / "ready.o"
        subprocess.run(["cc", "-std=gnu11", "-O2", "-Wno-attributes", "-ffreestanding",
                        "-ffunction-sections", "-fdata-sections", "-D__cdecl=",
                        "-D__OS32_USERLAND__", "-DOS32_CRT_RESIDENT", "-I.", "-Isdk/include",
                        "-Isdk/include/os32", "-Isys/include", "-Iuserland/lib", "-Ilib",
                        "-Iuserland/shell", "-Iuserland/lib/filer", "-c",
                        FIX / "lan_link_ready.c", "-o", operator], check=True)
        subprocess.run(["cc", "-std=gnu11", "-O2", "-Wall", "-Werror", "-I.",
                        "-ffreestanding", "-ffunction-sections", "-Wl,--gc-sections",
                        "-Wno-pointer-to-int-cast", "-D__cdecl=",
                        "-I" + str(FIX / "sfs_stale_peer"), "-Isys/platform/powermac", *include_flags(ROOT),
                        "sys/net/nic_rx.c", "sys/net/link_notify.c", "sys/kern/kstring_c.c",
                        "sys/kapi/kapi_host.c", "sys/kern/dev/device_host.c",
                        FIX / "lan_link_fg_host.c", operator,
                        "-o", exe], check=True)
        if rc := subprocess.run([exe]).returncode:
            raise Failure(f"foreground link mismatch at observation {rc}")


if __name__ == "__main__":
    main(lambda config: None, verify)
