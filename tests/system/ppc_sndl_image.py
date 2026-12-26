"""Inspect the in-tree PowerMac USER archive and the packaged sound image."""
import json
from pathlib import Path
import re
import struct
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[2]
sys.path[:0] = [str(ROOT), str(ROOT / "sdk")]
import os32x_hdr as H
from link_guard import check_note
from tests.support.media import Failure, PPC_MAKE, main, make

OUT = Path("build/out/ppc-user")
LIB = OUT / "snd/libos32snd"
ARCHIVE = OUT / "libos32sndl.a"
LINK_BASE = 0
BASE = 0x80080000
PAGE = 4096


def require(ok, reason):
    if not ok:
        raise Failure(reason)


def build(config):
    make(*PPC_MAKE, "IMAGE=powermac", str(ARCHIVE), str(LIB.with_suffix(".shlib")))


def check_inputs(elf):
    record = json.loads(LIB.with_suffix(".inputs.json").read_text())
    source = LIB.with_suffix(".map").read_text()
    members = set(re.findall(r"^(\S+\.a\([^)\n]+\))", source, re.M))
    loads = set(re.findall(r"^LOAD (.+)$", source, re.M))
    div = LIB.parent / "divdi3.o"
    require(loads | members == set(record["selected"]) and str(div) in loads,
            "sound link inputs differ")
    require(members and all("/libc.a(" in m for m in members) and "libgcc" not in source,
            "unexpected sound archive")
    paths = {str(Path(m.split("(")[0]).resolve()) for m in members}
    require(len(paths) == 1 and paths == set(record["vendor"]) and str(div.resolve()) not in paths,
            "sound vendor exemptions")
    check_note(H.Elf32(div))
    helpers = {name for name in elf.symbols if re.fullmatch(r"__u?(div|mod)di3", name)}
    require(helpers, "no sound arithmetic helpers")
    for name in helpers:
        addr = elf.symbols[name]
        require(re.search(rf"0x0*{addr:x}\s+0x\w+ {re.escape(str(div))}\n\s+0x0*{addr:x}\s+{name}\b",
                          source), "sound helper origin " + name)
    print("sound inputs", sorted(members), div, sorted(helpers))


def verify(config):
    # Repackage after each isolated mutation of the writer.
    make(*PPC_MAKE, "IMAGE=powermac", "-W", "tools/mkshlib.py", str(LIB.with_suffix(".shlib")))
    elf = H.Elf32(LIB.with_suffix(".elf"))
    raw = LIB.with_suffix(".raw").read_bytes()
    image = LIB.with_suffix(".shlib").read_bytes()
    sym = elf.symbols
    require(struct.unpack_from(">HH", elf.data, 16) == (2, 20) and elf.endian == ">"
            and not any(s["type"] in (4, 6, 9) for s in elf.sections), "sound ELF type")
    H.check_raw_matches_elf(elf, raw)
    layout = H.read_kapi_layout(elf)
    check_inputs(elf)
    with tempfile.TemporaryDirectory() as tmp:
        obj = Path(tmp) / "stub.o"
        obj.write_bytes(subprocess.check_output(["ar", "p", ARCHIVE, "stub.o"]))
        stub = H.Elf32(obj)
        check_note(stub)
        require(stub.data[4:6] == b"\x01\x02" and stub.data[18:20] == b"\0\x14"
                and stub.symbols.get("__os32_snd_dependency") == 1, "sound stub dependency")

    data, end = sym["__shlib_data_start"], sym["__shlib_data_end"]
    code = data - LINK_BASE
    bss = elf.section(".bss")
    require(bss and bss["type"] == 8 and bss["addr"] == sym["__bss_start"]
            and bss["addr"] + bss["size"] == sym["__bss_end"], "sound BSS extent")
    zero = bss["addr"] + bss["size"] - LINK_BASE - len(raw)
    text = elf.section(".text")
    require(sym["__shlib_base"] == sym["__os32_shlib_header"] == LINK_BASE
            and text["addr"] == LINK_BASE + PAGE and text["addr"] + text["size"] <= data
            and code % PAGE == 0 and code <= len(raw)
            and LINK_BASE + len(raw) <= sym["__bss_start"] <= sym["__bss_end"]
            and end == (sym["__bss_end"] + PAGE - 1) & -PAGE and BASE + end <= H.OS32X_APP_LOAD_ADDR,
            "sound page ranges")
    protocol = H.OS32_SHLIB_PROTOCOL
    outer = struct.unpack_from("<16I", image)
    require(outer[:7] == (H.OS32X_MAGIC, 64, H.OS32X_HDR_VERSION,
                          H.OS32X_FLAG_PPC32 | H.OS32X_FLAG_SHLIB, 0, len(raw), zero)
            and outer[10:] == (LINK_BASE, layout, H.OS32_KAPI_ABI_GENERATION,
                               H.OS32_MEMORY_LAYOUT_GENERATION, protocol, code), "sound outer header")
    require(struct.unpack_from(">8I", image, 64) ==
            (0x42494C53, 1, 32, data, (end - data) // PAGE, code // PAGE, protocol, 0),
            "sound BE header")
    sdk = Path("sdk/include/os32/os32_sndl_table.h").read_text()
    names = ["sndl_" + n.lower() for n in re.findall(r"^    SNDL_E_(\w+),$", sdk, re.M)]
    entries = struct.unpack_from(">32I", image, 96)
    require(entries == tuple(sym[n] for n in names), "sound entry order")
    for name, addr in zip(names, entries):
        require(addr % 4 == 0 and LINK_BASE + PAGE <= addr < text["addr"] + text["size"], name)
        if name.startswith("sndl_reserved_"):
            require(raw[addr-LINK_BASE:addr-LINK_BASE+8] == bytes.fromhex("3860fff6 4e800020"), name)
    require(image[96:64 + len(raw)] == raw[32:], "sound payload differs")


if __name__ == "__main__":
    main(build, verify)
