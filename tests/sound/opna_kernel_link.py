"""Inspect the actual resident OPNA sections selected by the PC-98 link."""
import os
from pathlib import Path
import re
import subprocess
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.infra.ring3_instructions import issues
from tests.support.media import Failure, main, make

ELF = Path("build/out/kernel.elf")
SECTION = re.compile(r"^ (\.\S+)\s+(0x[\da-f]+)\s+(0x[\da-f]+) (\S+)$", re.M)
SYMBOL = re.compile(r"^\s*(0x[\da-f]+)\s+(\S+)\s*$", re.M)


def verify(config):
    make(str(ELF))
    prefix = str(Path(os.environ["CROSS_DIR"]) / "bin/i386-elf-")
    undefined = subprocess.check_output([prefix + "nm", "-u", ELF], text=True)
    if undefined.strip():
        raise Failure("unresolved kernel symbol: " + undefined.strip())
    link = ELF.with_suffix(".map").read_text().split("Linker script and memory map", 1)[1]
    inputs = re.findall(r"^LOAD (.+)$", link, re.M)
    for path in inputs:
        if re.search(r"(?:^|/)(?:lib(?:gcc|c|m)\.a|sdk/|userland/)", path):
            raise Failure("forbidden kernel input: " + path)
    archive, = [p for p in inputs if "/opna/kernel/" in p and p.endswith("/libos32_opna.a")]
    sections = [(int(addr, 16), int(size, 16), owner)
                for name, addr, size, owner in SECTION.findall(link)
                if name.startswith(".text") and int(size, 16)]
    symbols = {name: int(addr, 16) for addr, name in SYMBOL.findall(link)}
    ranges = [(addr, addr + size) for addr, size, owner in sections
              if owner.startswith(archive + "(")]
    for symbol, expected in (("opna_render_span", archive + "("), ("synth_panic", "/pc98/kernel.o"),
                             ("memcpy", "/kstring_asm.o"), ("memset", "/kstring_asm.o"),
                             ("__udivdi3", "/divdi3.o"), ("__divdi3", "/divdi3.o")):
        address = symbols.get(symbol, -1)
        if not any(addr <= address < addr + size and expected in owner
                   for addr, size, owner in sections):
            raise Failure(f"wrong kernel provider for {symbol}")
    # Include the existing integer runtime objects used by the synthesis code.
    ranges.extend((addr, addr + size) for addr, size, owner in sections
                  if owner.endswith(("/divdi3.o", "/kstring_asm.o")))
    dump = subprocess.check_output([prefix + "objdump", "-dw", ELF], text=True)
    checked = set()
    for line in dump.splitlines():
        fields = line.strip().split("\t")
        if len(fields) < 3 or not fields[0].endswith(":"):
            continue
        address = int(fields[0][:-1], 16)
        for start, end in ranges:
            if start <= address < end:
                checked.add(start)
                if list(issues(bytes.fromhex(fields[1]), fields[2], False, True)):
                    raise Failure(f"non-integer or post-386 instruction at {address:x}: {fields[2]}")
                break
    if checked != {start for start, _ in ranges}:
        raise Failure("incomplete OPNA disassembly")


if __name__ == "__main__":
    main(lambda config: make(str(ELF)), verify)
