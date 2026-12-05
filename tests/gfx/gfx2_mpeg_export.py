"""Pack and inspect an ILP32 export-4 probe with distinct text at slot 125."""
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
from tools import mkshlib
from tests.support.gfx2_host import BACKING_SOURCES, run_host


def verify(config):
    current = mkshlib.check_table(verbose=False)
    if current is None:
        raise Failure("product export table invalid")
    names, version, count = current
    image = Path("userland/libos32gui.shlib").read_bytes()
    header = mkshlib.H.parse_header(image)
    table = header["header_size"]
    if struct.unpack_from('<II', image, table + 4) != (version, count):
        raise Failure("product table disagrees with shipped image")
    product = mkshlib.Elf32("userland/libos32gui.elf")
    entries = struct.unpack_from(f'<{count}I', image, table + 32)
    if tuple(product.symbols[name] for name in names) != entries:
        raise Failure("product ELF export addresses")
    if (version, count) in ((2, 124), (3, 125)):
        print(f"XFAIL 6a: product export {version}/{count} has no MPEG slot 125")
        names = list(names)
        if count == 124:
            names.append("borrow_init")
        names.append("gfx2_mpeg_block")
    elif version != 4 or count != 126 or names[125] != "gfx2_mpeg_block":
        raise Failure("product MPEG slot 125")

    with tempfile.TemporaryDirectory() as tmp:
        work = Path(tmp)
        first = package(work, ROOT, names, 3, 2)
        r1 = work / 'r1'
        for name in ('tools/mkshlib.py', 'sdk/link_guard.py', 'sdk/target_profile.py',
                     'sdk/os32x_hdr.py', 'sdk/link/shlib.ld'):
            dest = r1 / name
            dest.parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(ROOT / name, dest)
        spec = json.loads((ROOT / 'sdk/kapi.json').read_text())
        spec['generations'].update(kapi_abi=4, shlib_protocol=3)
        source = work / 'r1-kapi.json'
        source.write_text(json.dumps(spec))
        subprocess.run([sys.executable, 'sdk/gen_kapi.py', source, '--out-dir', r1], check=True)
        second = package(work, r1, names, 4, 3)
        if first != second:
            raise Failure("MPEG slot or shared text changed on repack")


def package(work, tree, names, abi, protocol):
    asm = ['.section .shlib_hdr,"a"', '.globl __os32_shlib_header',
           '__os32_shlib_header:', '.long 0x42494c53,4,126,0,0,0,0,0',
           *['.long ' + name for name in names], '.text']
    for i, name in enumerate(names):
        asm.extend(['.globl ' + name, name + ':'])
        if i == 125:
            # Tail call keeps both cdecl arguments and the original return address.
            asm.extend(['mov 4(%esp),%eax', 'jmp *(%eax)'])
        else:
            asm.extend([f'mov ${i},%eax', 'ret'])
    asm.extend(['.data', '.long 0', '.section .os32_kapi_layout,""',
                f'.long {mkshlib.H.KAPI_DATA_FIELDS_OFF}'])
    source, obj, elf, raw = [work / ('probe.' + ext) for ext in ('c', 'o', 'elf', 'raw')]
    source.write_text('asm(' + json.dumps('\n'.join(asm) + '\n') + ');\n')
    subprocess.run(['gcc', '-m32', '-fno-pie', '-ffreestanding', '-c',
                    '-include', tree / 'sdk/include/os32/os32_unit_stamp.h', source,
                    '-o', obj], check=True)
    subprocess.run([sys.executable, tree / 'sdk/link_guard.py', '--target', 'x86-pc98',
                    '--ar', 'ar', 'ld', '-m', 'elf_i386', '-T', tree / 'sdk/link/shlib.ld',
                    obj, '-o', elf], check=True)
    subprocess.run(['objcopy', '-O', 'binary', elf, raw], check=True)
    definition = work / 'exports.json'
    definition.write_text(json.dumps(dict(version=4, entries=[
        dict(symbol=name, signature='init' if i == 0 else 'call')
        for i, name in enumerate(names)])))
    packed = work / 'probe.shlib'
    cmd = [sys.executable, tree / 'tools/mkshlib.py', raw, packed, '--elf', elf,
           '--gui-probe', definition]
    result = subprocess.run(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    if result.returncode:
        raise Failure("export version or slot count: " + result.stdout)
    image = packed.read_bytes()
    header = mkshlib.H.OS32X_HDR_SIZE
    outer = struct.unpack_from('<3I', image, 48)
    inner_protocol = struct.unpack_from('<I', image, header + 24)[0]
    if outer != (abi, 4, protocol) or inner_protocol != protocol:
        raise Failure("MPEG export packaging generations")
    table_version, table_count = struct.unpack_from('<II', image, header + 4)
    slot = struct.unpack_from('<I', image, header + 32 + 4 * 125)[0]
    product = mkshlib.Elf32(str(elf))
    if (table_version, table_count, slot) != (4, 126, product.symbols['gfx2_mpeg_block']):
        raise Failure("packed slot 125")
    text = product.section('.text')
    offset = slot - text['addr']
    if not 0 <= offset < text['size'] or product.section_bytes(text)[offset:offset+6] != bytes.fromhex('8b442404ff20'):
        raise Failure("ELF MPEG text")
    embed = work / 'image.S'
    embed.write_text('.section .rodata\n.globl packaged, packaged_end\npackaged:\n'
                     + '.incbin ' + json.dumps(str(packed)) + '\npackaged_end:\n')
    run_host("gfx2_mpeg_child", [*BACKING_SOURCES, "sys/hal/gfx/v2/extended.c", str(embed)],
             {1: "MPEG child setup", 2: "child queue or ZERO reference"},
             gc_sections=True, cflags=("-Wl,-e,child_start",))
    # A distinct but in-text symbol must be rejected before writing the output.
    damaged = bytearray(raw.read_bytes())
    struct.pack_into('<I', damaged, 32 + 125 * 4, product.symbols[names[124]])
    raw.write_bytes(damaged)
    result = subprocess.run(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    if result.returncode != 1 or '#125 gfx2_mpeg_block: entry=' not in result.stdout:
        raise Failure("wrong ELF symbol at slot 125")

    return slot, product.section_bytes(text)


if __name__ == "__main__":
    main(lambda config: make("shlib"), verify)
