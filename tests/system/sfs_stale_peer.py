"""Check SerialFS NIC names and AUTO priority."""
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT))
from tests.support.media import Failure, main
from tools.ops.kernel_includes import include_flags

FIXTURE = ROOT / "tests/support/fixtures/sfs_stale_peer"
SOURCES = [
    "sys/fs/serialfs/sfs_link_io.c",
    "sys/net/nic.c", "sys/kern/machcfg.c", "sys/net/nic_rx.c", "sys/net/rx_work.c",
    "sys/kern/kstring_c.c", "sys/kern/io_work.c", "sys/kern/io_policy.c",
    "sys/kern/idle_work.c", "sys/kern/irq/tick.c", "sys/kern/irq/tick_budget.c",
    "sys/hal/time/tick.c", "lib/crc32.c",
]


def build(config):
    pass


def nic_fixture(out):
    code = ""
    # Keep the product name and priority expressions, substituting only device operations.
    for device, path in [("lgy", "sys/dev/net/ne2000/lgy98_body.c"),
                         ("intel", "sys/dev/net/e82557/e82557_body.c"),
                         ("gem", "sys/platform/powermac/lan_service.c")]:
        source = Path(path).read_text()
        if device in ("intel", "lgy"):
            (name, priority), = re.findall(r"\.name\s*=\s*([^,]+),\s*\.priority\s*=\s*([^,]+),", source)
            args = f"{name}, {priority}"
        else:
            args, = re.findall(r"net_adapter_register_(?:named|caps)\s*\(([^,]+,[^,]+),", source)
        code += (f"static int register_{device}(void)\n{{\n"
                 f"    return net_adapter_register_named({args}, &model_adapter, 0);\n}}\n")
    (out / "nic_fixture.inc").write_text(code)


def verify(config):
    cross = Path(os.environ.get("CROSS_DIR", Path.home() / "opt/cross")) / "bin"
    flags = [cross / "i386-elf-gcc", "-nostdlib", "-static", "-std=gnu11", "-ffreestanding",
             "-ffunction-sections", "-fdata-sections", "-fno-pie", "-DKBOOT_LINK=1", "-O2", "-D__cdecl=",
             "-I" + str(FIXTURE), "-I.", *include_flags(ROOT)]
    with tempfile.TemporaryDirectory() as tmp:
        nic_fixture(Path(tmp))
        flags.append("-I" + tmp)
        binary = Path(tmp) / "names"
        subprocess.run([*flags, "-Wl,--gc-sections", FIXTURE / "names.c", *SOURCES,
                        "-lgcc", "-o", binary], check=True)
        cases = ("gem",) if config == "powermac" else ("lgy98", "82557")
        for name in cases:
            if subprocess.run(["qemu-i386", binary, name]).returncode:
                raise Failure("SerialFS NIC name mismatch")


if __name__ == "__main__":
    main(build, verify)
