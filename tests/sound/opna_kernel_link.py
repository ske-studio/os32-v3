"""Inspect the actual resident OPNA sections selected by the PC-98 link."""
from bisect import bisect_right
from collections import Counter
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
ARCHIVE = (OUT / "opna/kernel/target/i386-os32-opna-kernel/release/libos32_opna.a").resolve()
MEMBER = re.compile(r"(?:os32_opna|core|compiler_builtins)(?:-[0-9a-f]+)?\.[^/()]+\.rcgu\.o")
SECTION = re.compile(r"^ (\.\S+)\s+(0x[\da-f]+)\s+(0x[\da-f]+) (\S+)$", re.M)
SYMBOL = re.compile(r"^\s*(0x[\da-f]+)\s+(\S+)\s*$", re.M)


def build(config):
    make(*(str(elf) for elf in ELFS))


def verify(config):
    build(config)
    # Compare the observed LOAD records with the configured kernel object sets.
    rules = 'opna-inputs: ; @echo $(ASM_KERNEL_OBJ) $(C_KERNEL_OBJ) $(BUILD_ID_OBJ); echo $(R1_OBJECTS)'
    rows = subprocess.check_output(["make", "-s", "--no-print-directory", "--eval=" + rules,
                                    "opna-inputs"], text=True).splitlines()
    for elf, row in zip(ELFS, rows, strict=True):
        inspect(elf, row.split())


def inspect(elf, objects):
    prefix = str(Path(os.environ["CROSS_DIR"]) / "bin/i386-elf-")
    undefined = subprocess.check_output([prefix + "nm", "-u", elf], text=True)
    if undefined.strip():
        raise Failure("unresolved kernel symbol: " + undefined.strip())
    members, link = elf.with_suffix(".map").read_text().split("Linker script and memory map", 1)
    selected = re.findall(r"^(\S+\.a)\(([^()]+)\)$", members, re.M)
    inputs = re.findall(r"^LOAD (.+)$", link, re.M)
    expected = Counter([*objects, str(ARCHIVE)])
    for path in inputs:
        if re.search(r"(?:^|/)(?:lib(?:gcc|c|m)\.a$|sdk/|userland/)", path):
            raise Failure(f"{elf}: forbidden kernel input: {path}")
    if Counter(inputs) != expected:
        raise Failure(f"{elf}: forbidden kernel input or missing input: "
                      f"{Counter(inputs) - expected}, {expected - Counter(inputs)}")
    if not selected or any(lib != str(ARCHIVE) or not MEMBER.fullmatch(member)
                           for lib, member in selected):
        raise Failure(f"{elf}: unexpected OPNA archive member")
    archive_owners = {f"{lib}({member})" for lib, member in selected}
    sections = [(int(addr, 16), int(size, 16), owner)
                for name, addr, size, owner in SECTION.findall(link)
                if name.startswith(".text") and int(size, 16)]
    symbols = {name: int(addr, 16) for addr, name in SYMBOL.findall(link)}
    obj = elf.parent / "obj"
    providers = {
        **{name: archive_owners for name in ("opna_render_span", "opna_rhythm_pack", "opna_kernel_init",
                                             "opna_kernel_read", "opna_kernel_write", "opna_kernel_render")},
        "synth_panic": {str(obj / "sys/platform/pc98/kernel.o")},
        **{name: {str(obj / "sys/kern/kstring_asm.o")} for name in ("memcpy", "memset")},
        **{name: {str(obj / "lib/divdi3.o")} for name in ("__udivdi3", "__divdi3")},
    }
    for symbol, owners in providers.items():
        address = symbols.get(symbol, -1)
        if not any(addr <= address < addr + size and owner in owners for addr, size, owner in sections):
            raise Failure(f"{elf}: wrong kernel provider for {symbol}")
    owners = set.union(*providers.values(), {str(obj / path) for path in (
        "sys/platform/pc98/legacy/v86_sound_opna.o", "sys/dev/sound/soft_opna/soft_opna.o",
        "sys/dev/sound/soft_opna/soft_opna_run.o")})
    ranges = sorted((addr, addr + size) for addr, size, owner in sections if owner in owners)
    starts = [start for start, end in ranges]
    synth_sections = {addr for addr, _, owner in sections if owner in archive_owners}
    dump = subprocess.check_output([prefix + "objdump", "-dwz", elf], text=True)
    checked = set()
    for line in dump.splitlines():
        fields = line.strip().split("\t")
        if len(fields) < 3 or not fields[0].endswith(":"):
            continue
        address = int(fields[0][:-1], 16)
        index = bisect_right(starts, address) - 1
        if index >= 0 and address < ranges[index][1]:
            checked.add(starts[index])
            if starts[index] in synth_sections:
                branch = re.match(r"(?:call|j[a-z]+)\s+([0-9a-f]+)\s+<", fields[2])
                if branch:
                    target = int(branch[1], 16)
                    dest = bisect_right(starts, target) - 1
                    if dest < 0 or target >= ranges[dest][1]:
                        raise Failure(f"{elf}: unchecked OPNA helper at {target:x}")
            if any(issues(bytes.fromhex(fields[1]), fields[2], False, True)):
                raise Failure(f"{elf}: non-integer or post-386 instruction: {fields[2]} at {address:x}")
    if checked != {start for start, _ in ranges}:
        raise Failure("incomplete OPNA disassembly")


if __name__ == "__main__":
    main(build, verify)
