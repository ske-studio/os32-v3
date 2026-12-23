"""Inspect both final FEP links, including helpers selected from Rust archives."""
import os
from pathlib import Path
import re
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[2]
sys.path[:0] = [str(ROOT), str(ROOT / "tools")]
import mkmod
from tests.infra.ring3_instructions import issues
from tests.support.media import Failure, PPC_MAKE, main, make

OUT = Path("build/out")
PPC = OUT / "ppc-powermac/fep"


def build(config):
    if config == "pc98":
        make("build/out/fep.mod")
    else:
        make(*PPC_MAKE, str(PPC.parent / "fep.mod"))


def lint_rust():
    forbidden = re.compile(r"\b(?:alloc|f32|f64|static\s+mut|from_ne_bytes)\b|"
                           r"\*(?:const|mut)\s+u(?:16|32)\b|\.cast::<u(?:16|32)>")
    returns = re.compile(r'extern\s+"C"\s+fn\s*\w*\s*\([^)]*\)\s*->\s*([^{};]+)')
    for path in Path("lib/os32_kkc/src").rglob("*.rs"):
        code = re.sub(r"//[^\n]*|/\*.*?\*/", "", path.read_text(), flags=re.S)
        match = forbidden.search(code)
        if match:
            raise Failure(f"{path}: forbidden Rust construct {match[0]}")
        for ty in returns.findall(code):
            if not re.fullmatch(r"!|[iu](?:8|16|32)|\*(?:const|mut)\s+\w+", ty.strip()):
                raise Failure(f"{path}: non-scalar ABI return {ty}")


def check_relocations(elf, pc):
    kinds = set()
    for section in elf.sections:
        if section["type"] not in (4, 9):
            continue
        records = elf.section_data(section)
        for offset in range(0, len(records), section["entsize"]):
            kinds.add(records[offset + (4 if pc else 7)])
    allowed = {1, 2, 4} if pc else {1, 4, 6, 10, 26}
    if not kinds or kinds - allowed:
        raise Failure(f"unexpected relocations {kinds}")
    if pc:
        # A GOT reference cannot be treated as an internal relative call.
        rel = next(s for s in elf.sections if s["name"] == ".rel.text")
        bad = bytearray(elf.data)
        bad[rel["offset"] + 4] = 3
        changed = mkmod.Elf(bytes(bad))
        policy = mkmod.POLICIES[3]
        payload, size, _ = changed.body(policy)
        try:
            changed.relocations(payload, size, policy)
        except ValueError as exc:
            if "unsupported i386 relocation type: 3" in str(exc):
                return
            raise Failure(str(exc)) from exc
        raise Failure("accepted GOT32")


def verify(config):
    build(config)
    pc = config == "pc98"
    elf = (OUT / "fep" if pc else PPC) / "fep.elf"
    lint_rust()
    image = mkmod.Elf(elf.read_bytes(), "x86-pc98" if pc else "ppc-powermac")
    check_relocations(image, pc)
    cross = os.environ.get("CROSS_DIR" if pc else "PPC_CROSS_DIR")
    prefix = (cross + "/bin/" if cross else "") + ("i386-elf-" if pc else "powerpc-elf-")
    symbols = subprocess.check_output([prefix + "nm", "-C", elf], text=True)
    for name in ("open", "feed", "add_word", "convert", "cands", "head", "exact", "text", "work_bytes"):
        if not re.search(rf" T kkc_{name}$", symbols, re.M):
            raise Failure(f"missing kkc_{name}")
    if "core::fmt" in symbols or re.search(r"^ +U ", symbols, re.M):
        raise Failure("formatting or unresolved reference in FEP")
    listing = subprocess.check_output([prefix + "objdump", "-dwz", elf], text=True)
    count = 0
    for line in listing.splitlines():
        fields = line.split("\t", 2)
        if len(fields) != 3 or not fields[0].endswith(":"):
            continue
        code = bytes.fromhex(fields[1])
        asm = fields[2]
        count += len(code)
        if pc:
            if any(issues(code, asm, False, True)):
                raise Failure("non-integer or post-386 instruction: " + asm)
        elif code[0] >> 2 in (4, 48, 49, 50, 51, 52, 53, 54, 55, 59, 63) or re.match(
                r"(?:lfi|lfd|lfs|stf|lv|stv|v|dss|dst|mfvscr|mtvscr|\.long)", asm):
            raise Failure("floating point or AltiVec instruction: " + asm)
    if count != next(s["size"] for s in image.sections if s["name"] == ".text"):
        raise Failure("incomplete disassembly")


if __name__ == "__main__":
    main(build, verify)
