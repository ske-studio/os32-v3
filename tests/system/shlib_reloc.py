"""GUI_LIBS_DESIGN §7, stages 1 and 2. Compare the loader with a fixed-address link."""
import os
from pathlib import Path
import struct
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT))
from tests.support.media import Failure, main, make
from tests.support.product import commands, flags
from tools.gen_memmap import Macros, read_defines
from tools.ops.kernel_includes import include_flags

FIX = Path("tests/support/fixtures")
PAGE = 4096


def products(ppc):
    for kind, directory in (("gui", "gui-shlib"), ("snd", "snd"), ("gui2", "gui2-shlib")):
        root = Path("build/out/ppc-powermac/user") / directory if ppc else Path("userland")
        yield root / ("libos32" + kind + ".shlib"), {"gui": 0, "snd": 1, "gui2": 2}[kind]


def build(config):
    ppc = config == "powermac"
    make(*flags(config), *(str(p) for p, _ in products(ppc)))


def fixed_link(config, product, base, work, objcopy):
    # Reuse the production link command, including its object and archive order.
    elf = str(product.with_suffix(".elf"))
    command = dict(commands(config, (elf,)))[elf]
    command.insert(command.index("-T"), f"--defsym=__os32_shlib_base={base}")
    output = work / "fixed.elf"
    command[command.index("-o") + 1] = output
    command = [f"-Map={work}/fixed.map" if str(arg).startswith("-Map=") else arg for arg in command]
    subprocess.run(command, check=True)
    subprocess.run([objcopy, "-O", "binary", output, work / "fixed.raw"], check=True)
    return bytearray((work / "fixed.raw").read_bytes())


def reference(config, product, image, top, work, objcopy):
    text, bss = struct.unpack_from("<II", image, 20)
    base = (top - text - bss) & -65536
    expected = fixed_link(config, product, base, work, objcopy)
    if len(expected) != text:
        raise Failure("fixed link length")
    expected[24:28] = image[64 + 24:64 + 28]
    expected.extend(bytes((text + bss + PAGE - 1) // PAGE * PAGE - text))
    return base, expected


def exercise(ppc, snd, image, other, expected, work, compiler):
    (work / "other").write_bytes(other)
    (work / "image").write_bytes(image)
    (work / "reference").write_bytes(expected)
    asm = work / "data.S"
    asm.write_text("".join(f'.section .rodata\n.global {name}, {name}_end\n'
                           f'{name}:\n.incbin "{work / path}"\n{name}_end:\n'
                           for name, path in (("other", "other"), ("file", "image"),
                                              ("first_ref", "first"), ("expected", "reference"))))
    exe = work / "probe"
    subprocess.run([*compiler, "-O2", "-ffreestanding", "-nostdlib", "-static",
                    "-ffunction-sections", "-Wl,--gc-sections", "-I.", *include_flags(ROOT),
                    f"-DSOUND={int(snd)}", FIX / "shlib_reloc.c",
                    "sys/kern/exec/os32x_hdr.c", FIX / "input_policy/entry.S", asm, "-o", exe], check=True)
    subprocess.run(["qemu-ppc" if ppc else "qemu-i386", exe], check=True, timeout=10)


def verify(config):
    memory = Macros(read_defines("sys/include/memmap.h"), {})
    ppc = config == "powermac"
    prefix = Path(os.environ["PPC_CROSS_DIR" if ppc else "CROSS_DIR"]) / "bin"
    tool = str(prefix / ("powerpc-elf-" if ppc else "i386-elf-"))
    compiler = [tool + "gcc", "-D__cdecl="]
    if ppc:
        compiler.extend(["-D__PPC__", "-mcpu=750", "-msdata=none", "-Isys/arch/ppc",
                         "-Isys/platform/powermac"])
    with tempfile.TemporaryDirectory() as tmp:
        work = Path(tmp)
        for product, snd in products(ppc):
            image = bytearray(product.read_bytes())
            other_path = next(p for p, s in products(ppc) if s != snd)
            other = other_path.read_bytes()
            top, first = reference(config, other_path, other, memory.get("MEM_APP_STACK_TOP"),
                                   work, tool + "objcopy")
            (work / "first").write_bytes(first)
            base, expected = reference(config, product, image, top, work, tool + "objcopy")
            if snd == 2:
                trailer = 64 + struct.unpack_from("<I", image, 20)[0]
                magic, count, _, name, version, off = struct.unpack_from("<4sII24sII", image, trailer)
                if (magic, count, name.rstrip(b"\0"), version) != (b"OSLK", 1, b"libos32gui", 3):
                    raise Failure("GUI import")
                expected[off:off+4] = top.to_bytes(4, "big" if ppc else "little")
            exercise(ppc, snd, image, other, expected, work, compiler)
            if snd == 1:
                # A high half straddling two frames. Both bytes change at the sound base.
                trailer = 64 + struct.unpack_from("<I", image, 20)[0]
                count, = struct.unpack_from("<I", image, trailer + 8)
                offsets = struct.unpack_from(f"<{count}I", image, trailer + 12)
                image[trailer + 8:] = struct.pack(f"<{count + 2}I", count + 1,
                                                  *sorted((*offsets, PAGE - 1)))
                image[64 + PAGE - 1:64 + PAGE + 1] = bytes(2)
                expected[PAGE - 1:PAGE + 1] = (base >> 16).to_bytes(2, "big" if ppc else "little")
                exercise(ppc, snd, image, other, expected, work, compiler)


if __name__ == "__main__":
    main(build, verify)
