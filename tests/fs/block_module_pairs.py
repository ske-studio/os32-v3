"""Check the resident header decision on shipped normal and R1 CD/LAN pairs."""
import json
import os
from pathlib import Path
import subprocess
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.media import Failure, main, make
from tools.ops.kernel_includes import include_flags
sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools"))
from tools.mkmod import pair_crc
from tools.module_schema import CONSTANTS, POLICIES

OUT = Path("build/out")
# Previous contracts: CD before the ISO9660 split, LAN before NIC S1.
COMPONENTS = (("atapi", 20, 0xCE23FA5D), ("e82557", 9, 0xFB011436))


def build(config):
    make(*(str(directory / (name + ".mod")) for directory in (OUT, OUT / "r1")
           for name, _, _ in COMPONENTS))


def verify(config):
    build(config)
    rows = []
    for directory, other in ((OUT, OUT / "r1"), (OUT / "r1", OUT)):
        pair, other_pair = [pair_crc((d / "vmkernel.lz4").read_bytes()) for d in (directory, other)]
        for name, module_id, previous in COMPONENTS:
            metadata = json.loads((OUT / name / (name + "_imports.json")).read_text())
            image = (directory / (name + ".mod")).read_bytes()
            header = image[:CONSTANTS["HEADER_SIZE"]]
            abi = metadata["module_abi_gen"]
            contracts = json.loads(Path(f"tools/prototypes/{name}_imports.def").read_text())["contracts"]
            if ("sys/hal/block/dev.h" in contracts) != (name == "atapi") or abi == previous:
                raise Failure("Device contract generation")
            fields = (module_id, len(image), abi, previous, pair, other_pair,
                      POLICIES[module_id]["ops_version"], len(metadata["imports"]))
            rows.append("{" + ", ".join(f"{n}u" for n in fields) +
                        ", {" + ", ".join(str(b) for b in header) + "}}")
    work = Path(os.environ["OS32_VERIFY_OUT"])
    (work / "matrix.h").write_text(
        "static struct test_case { u32 id, size, abi, previous, pair, other_pair, ops, imports;"
        " u8 header[MODULE_HEADER_SIZE]; } cases[] = {\n" + ",\n".join(rows) + "\n};\n")
    cc = Path(os.environ["CROSS_DIR"]) / "bin/i386-elf-gcc"
    exe = work / "check"
    subprocess.run([cc, "-O2", "-ffreestanding", "-ffunction-sections", "-nostdlib",
                    "-D__cdecl=", *include_flags(Path.cwd()), "-I" + str(work),
                    "tests/support/fixtures/block_modules/header.c", "sys/kern/module/module_image.c",
                    "tests/support/fixtures/input_policy/entry.S", "-Wl,--gc-sections", "-o", exe],
                   check=True)
    rc = subprocess.run(["qemu-i386", exe]).returncode
    if rc:
        raise Failure({1: "matching pair", 2: "wrong resident pair",
                       3: "previous module generation"}.get(rc, f"unexpected status {rc}"))


if __name__ == "__main__":
    main(build, verify)
