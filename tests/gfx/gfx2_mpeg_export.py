"""Validate product GUI packaging and a distinct ILP32 slot-125 probe."""
import json
from pathlib import Path
import shutil
import struct
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT))
from tests.support.media import Failure, main, make
from tests.support.gfx2_host import run_host
from tools import mkshlib

FIXTURE = ROOT / "tests/support/fixtures/gfx2"
MPEG_SLOT = 125
MPEG_SYMBOL = "os32gui_gfx2_mpeg_block"


def package_command(tree, raw, elf, packed, *options):
    return [sys.executable, tree / "tools/mkshlib.py", raw, packed, "--elf", elf, *options]


def check_package(raw, image, elf, names, version, abi, protocol):
    header = mkshlib.H.parse_header(image)
    payload = image[header["header_size"]:]
    if (header["kapi_abi_generation"], header["memory_layout_generation"],
            header["shlib_protocol"]) != (abi, 4, protocol):
        raise Failure("MPEG export packaging generations")
    if struct.unpack_from("<II", payload, 4) != (version, len(names)):
        raise Failure("export table disagrees with packaged image")
    if struct.unpack_from("<I", payload, 24)[0] != protocol:
        raise Failure("inner shlib protocol")
    entries = struct.unpack_from(f"<{len(names)}I", payload, 32)
    if tuple(elf.symbols[name] for name in names) != entries:
        raise Failure("packed slot addresses disagree with ELF")
    if raw[32:] != payload[32:]:
        raise Failure("raw shared code or slot changed on repack")
    return entries


def reject(cmd, message, reason):
    result = subprocess.run(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    if result.returncode != 1 or not any(line.endswith(message) for line in result.stdout.splitlines()):
        raise Failure(f"{reason}\n{result.stdout.rstrip()}")


def corrupted_product_headers(work, raw, elf, version, count):
    damaged = work / "damaged-product.raw"
    cmd = package_command(ROOT, damaged, elf, work / "invalid.shlib", "--api", "51")
    for offset, invalid, message, reason in [
        (4, version + 1, f"version が違います: {version + 1} (shlib.rs の表は {version})",
         "product packer version rejection"),
        (8, count - 1, f"nfunc が違います: {count - 1} (表は {count} 本)",
         "product packer slot count rejection"),
    ]:
        data = bytearray(raw)
        struct.pack_into("<I", data, offset, invalid)
        damaged.write_bytes(data)
        reject(cmd, message, reason)


def r1_tools(work):
    tree = work / "r1"
    for source in ("tools/mkshlib.py", "sdk/os32x_hdr.py", "sdk/link_guard.py",
                   "sdk/target_profile.py", "sdk/link/shlib.ld",
                   mkshlib.SHLIB_RS, mkshlib.STUB_RS, mkshlib.PROTO_RS):
        source = ROOT / source
        dest = tree / source.relative_to(ROOT)
        dest.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(source, dest)
    spec = json.loads((ROOT / "sdk/kapi.json").read_text())
    spec["generations"].update(kapi_abi=5, shlib_protocol=3)
    source = work / "r1-kapi.json"
    source.write_text(json.dumps(spec))
    subprocess.run([sys.executable, "sdk/gen_kapi.py", source, "--out-dir", tree], check=True)
    return tree


def independent_probe(work, tree, names):
    source, obj, elf, raw = [work / ("probe." + ext) for ext in ("c", "o", "elf", "raw")]
    symbols = [*names]
    if len(symbols) == MPEG_SLOT:
        symbols.append(MPEG_SYMBOL)
    asm = ['.section .shlib_hdr,"a"', '.globl __os32_shlib_header', '__os32_shlib_header:',
           '.long 0x42494c53,4,126,0,0,0,0,0', *['.long ' + name for name in symbols], '.text']
    for i, name in enumerate(symbols):
        asm.extend([".globl " + name, name + ":"])
        if i == 0:
            asm.extend(["mov 4(%esp),%eax", "cmpl $0,4(%eax)", "setne %al",
                        "movzbl %al,%eax", "dec %eax", "ret"])
        elif i == MPEG_SLOT:
            asm.extend(["mov 4(%esp),%eax", "xor 8(%esp),%eax", "ret"])
        else:
            asm.extend([f"mov ${i},%eax", "ret"])
    asm.extend([".data", ".long 0", '.section .os32_kapi_layout,""',
                f".long {mkshlib.H.KAPI_DATA_FIELDS_OFF}"])
    source.write_text("asm(" + json.dumps("\n".join(asm) + "\n") + ");\n")
    subprocess.run(["gcc", "-m32", "-fno-pie", "-ffreestanding", "-c", "-include",
                    tree / "sdk/include/os32/os32_unit_stamp.h", source, "-o", obj], check=True)
    subprocess.run([sys.executable, tree / "sdk/link_guard.py", "--target", "x86-pc98",
                    "--ar", "ar", "ld", "-m", "elf_i386", "-T", tree / "sdk/link/shlib.ld",
                    obj, "-o", elf], check=True)
    subprocess.run(["objcopy", "-O", "binary", elf, raw], check=True)
    definition = work / "exports.json"
    definition.write_text(json.dumps(dict(version=4, entries=[
        dict(symbol=name, signature="init" if i == 0 else "call")
        for i, name in enumerate(symbols)])))
    return raw, elf, symbols, definition


def run_child(work, packed, product, version, count, symbols):
    # Match gfx2_draw_abi: the default sysroot features resolve backtrace crates.
    subprocess.run(["cargo", "build", "--offline", "--release", "-Zjson-target-spec",
                    "-Zbuild-std=core", "-Zbuild-std-features=compiler-builtins-mem",
                    "--manifest-path", FIXTURE / "Cargo.toml", "--target",
                    ROOT / "sdk/rust/i686-os32-none.json", "--target-dir", work / "target"],
                   check=True)
    binder = work / "target/i686-os32-none/release/libmpeg_bind.rlib"
    embed = work / "images.S"
    embed.write_text('.section .rodata\n' + "".join(
        f".balign 4\n.globl {start}, {end}\n{start}:\n.incbin {json.dumps(str(path))}\n{end}:\n"
        for path, start, end in [(packed, "packaged", "packaged_end"),
                                 (product, "product_image", "product_end")])
        + "".join(f".balign 4\n.globl owner_{name}\nowner_{name}: .long {symbols['gfx2_draw_' + name]}\n"
                  for name in ("enter", "screen", "close"))
        + '.section .note.GNU-stack,"",@progbits\n')
    run_host("gfx2_mpeg_child", [str(embed), str(binder)],
             {1: "MPEG child bind or slot 0 init", 2: "MPEG probe slot 125 call",
              3: "unexpected product MPEG bind outcome", 4: "slot 0 side effects",
              5: "borrow display", 6: "client during borrow", 7: "destroy borrowed screen",
              8: "default screen clip", 9: "retain borrow after NOSPC", 10: "retry detach",
              11: "owner survives detach", 12: "expired screen info", 13: "borrow during client"}, gc_sections=True,
             cflags=("-Wl,-e,child_start", f"-DPRODUCT_EXPORT_VERSION={version}",
                     f"-DPRODUCT_EXPORT_COUNT={count}"))


def verify(config):
    current = mkshlib.check_table(verbose=False)
    if current is None:
        raise Failure("product export table invalid")
    names, version, count = current
    if (version, count) == (4, 126):
        if names[MPEG_SLOT] != MPEG_SYMBOL:
            raise Failure("product slot 125 has the wrong export symbol")
    elif (version, count) != (3, 125):
        raise Failure("unexpected product export version or slot count")
    for slot, symbol in [(16, "reserved_16"), (47, "reserved_47"), (124, "shlib_borrow")]:
        if names[slot] != "os32gui_" + symbol:
            raise Failure(f"wrong product export at slot {slot}")
    # Rebuild the product after source mutations, once the table is valid.
    make("shlib")
    product = ROOT / "userland/libos32gui.shlib"
    raw_path = ROOT / "userland/libos32gui.raw"
    elf_path = ROOT / "userland/libos32gui.elf"
    raw = raw_path.read_bytes()
    actual_elf = mkshlib.Elf32(str(elf_path))
    abi = mkshlib.H.OS32_KAPI_ABI_GENERATION
    protocol = mkshlib.H.OS32_SHLIB_PROTOCOL
    check_package(raw, product.read_bytes(), actual_elf, names, version, abi, protocol)

    with tempfile.TemporaryDirectory() as tmp:
        work = Path(tmp)
        corrupted_product_headers(work, raw, elf_path, version, count)
        r1 = r1_tools(work)
        current_product = work / "product.shlib"
        subprocess.run(package_command(ROOT, raw_path, elf_path, current_product, "--api", "51"),
                       check=True)
        if current_product.read_bytes() != product.read_bytes():
            raise Failure("product repack differs from shipped shlib")
        reject(package_command(r1, raw_path, elf_path, work / "product-r1.shlib", "--api", "51"),
               "incompatible per-unit generations; rebuild", "R1 accepts old product ELF stamps")

        probe_names = names
        for tree, package_abi, package_protocol, label in [
            (ROOT, abi, protocol, "probe"), (r1, 5, 3, "probe-r1")
        ]:
            output = work / label
            output.mkdir()
            probe_raw, probe_elf, names, definition = independent_probe(output, tree, probe_names)
            elf = mkshlib.Elf32(str(probe_elf))
            packed = output / "probe.shlib"
            subprocess.run(package_command(tree, probe_raw, probe_elf, packed,
                                           "--gui-probe", definition), check=True)
            check_package(probe_raw.read_bytes(), packed.read_bytes(), elf,
                          names, 4, package_abi, package_protocol)
            if tree == ROOT:
                raw_path, elf_path = probe_raw, probe_elf
                original_elf = elf
                original_definition = definition
                raw = probe_raw.read_bytes()
            elif probe_raw.read_bytes() != raw:
                raise Failure("MPEG slot or shared text changed after R1 rebuild")
        run_child(work, work / "probe/probe.shlib", product, version, count, actual_elf.symbols)
        print("XFAIL 6a/6f: R1 product repack requires R1-stamped product ELF and real MPEG slot")

        damaged = bytearray(raw)
        wrong = original_elf.symbols[names[124]]
        want = original_elf.symbols[MPEG_SYMBOL]
        struct.pack_into("<I", damaged, 32 + MPEG_SLOT * 4, wrong)
        raw_path.write_bytes(damaged)
        reject(package_command(ROOT, raw_path, elf_path, work / "wrong-slot.shlib",
                               "--gui-probe", original_definition),
               f"#125 {MPEG_SYMBOL}: entry={wrong:#x} だがシンボルは {want:#x}",
               "wrong ELF symbol at slot 125")


if __name__ == "__main__":
    main(lambda config: None, verify)
