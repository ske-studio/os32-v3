"""Inspect both resident links and the final VA0 synthesis module."""
from collections import Counter
import json
import os
from pathlib import Path
import re
import subprocess
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.infra.ring3_instructions import issues
from tests.support.media import Failure, main, make

OUT = Path("build/out")
ELFS = (OUT / "kernel.elf", OUT / "r1/kernel.elf")
MODULE = OUT / "opna/opna.elf"


def build(config):
    make(*(str(elf) for elf in (*ELFS, MODULE)))


def verify(config):
    build(config)
    rules = 'opna-inputs: ; @echo $(ASM_KERNEL_OBJ) $(C_KERNEL_OBJ) $(BUILD_ID_OBJ); echo $(R1_OBJECTS)'
    rows = subprocess.check_output(["make", "-s", "--no-print-directory", "--eval=" + rules,
                                    "opna-inputs"], text=True).splitlines()
    for elf, row in zip(ELFS, rows, strict=True):
        link = elf.with_suffix(".map").read_text()
        inputs = re.findall(r"^LOAD (.+)$", link, re.M)
        if "libos32_opna.a(" in link or Counter(inputs) != Counter(row.split()):
            raise Failure(f"{elf}: forbidden kernel input or missing input")

    prefix = str(Path(os.environ["CROSS_DIR"]) / "bin/i386-elf-")
    link = MODULE.with_suffix(".map").read_text()
    if re.search(r"^LOAD .*lib(?:gcc|c|m)\.a$", link, re.M):
        raise Failure("forbidden kernel input in opna.elf")
    # The four imports resolve to generated tail jumps in the final ELF.
    imports = json.loads(MODULE.with_name("opna_imports.json").read_text())["imports"]
    if sorted(row["symbol"] for row in imports) != ["kmemcpy", "kmemset", "memcmp", "synth_panic"]:
        raise Failure("unexpected OPNA imports")
    undefined = subprocess.check_output([prefix + "nm", "-u", MODULE], text=True)
    if undefined.strip():
        raise Failure("unresolved kernel symbol: " + undefined.strip())
    dump = subprocess.check_output([prefix + "objdump", "-dwz", MODULE], text=True)
    checked = 0
    for line in dump.splitlines():
        fields = line.strip().split("\t")
        if len(fields) < 3 or not fields[0].endswith(":"):
            continue
        if any(issues(bytes.fromhex(fields[1]), fields[2], False, True)):
            raise Failure(f"{MODULE}: non-integer or post-386 instruction: {fields[2]} at {fields[0]}")
        checked += 1
    if not checked:
        raise Failure("empty OPNA disassembly")


if __name__ == "__main__":
    main(build, verify)
