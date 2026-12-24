"""Write the PowerMac boot package and inventory for the paired distribution."""
from pathlib import Path
import struct
import sys
import zlib

import lz4.block


def build_commit(elf):
    symbol = elf.symbol('os32_build_commit')
    section = elf.sections[symbol['shndx']]
    start = symbol['value'] - section['addr']
    return elf.section_data(section)[start:start + symbol['size']].split(b'\0')[0]


def installer_packages(volume_path, root_iso, loader, product, kernel):
    cd = volume_path.parent
    # Both installers consume the same paired distribution. The ELF symbols
    # are translated to offsets in the actual HFS data forks at build time.
    sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
    from mkmod import Elf
    from mkpkg import build_pkg, read_kapi_version
    from root_pair import wire

    kernel_data = kernel.read_bytes()
    payload, record, frame, _ = wire(kernel_data)
    pair, crc, packed, length = struct.unpack_from('<4I', kernel_data, record)
    root = lz4.block.decompress(kernel_data[frame:frame + packed], uncompressed_size=length)
    if zlib.crc32(payload) != pair or zlib.crc32(root) != crc or root != root_iso.read_bytes():
        raise ValueError('ROOT.ISO differs from product kernel')

    volume = volume_path.read_bytes()
    offsets = []
    for file, name in [(loader, 'pm_loader_plan'), (product, 'pm_expected_plan')]:
        data = file.read_bytes()
        elf = Elf(data, 'ppc-powermac')
        if file == product and elf.symbol('pm_distribution_pair')['value'] != pair:
            raise ValueError('PRODUCT.ELF distribution pair mismatch')
        if file == product:
            commit = build_commit(elf)
            if not commit or commit != build_commit(Elf(kernel_data, 'ppc-powermac')):
                raise ValueError('PRODUCT.ELF build ID mismatch')
        base = volume.find(data)
        if base < 0 or volume.find(data, base+1) >= 0:
            raise ValueError(f'{file}: expected one complete ELF in the HFS template')
        sym = elf.symbol(name)
        section = elf.sections[sym['shndx']]
        off = section['offset'] + sym['value'] - section['addr']
        if sym['size'] != 20 or data[off:off+20] != bytes(20):
            raise ValueError(f'{name}: invalid reserved plan field')
        offsets.append(base+off)
    desc = cd/'PLAN.BIN'
    crc = zlib.crc32(volume, zlib.crc32(struct.pack('>2I', *offsets)))
    desc.write_bytes(struct.pack('>5I', 0x504d4231, len(volume), crc, *offsets))
    version = read_kapi_version(str(Path(__file__).resolve().parents[2]))
    (cd/'BOOT.PKG').write_bytes(build_pkg('BOOT', 1, [('/boot/plan.bin', desc),
                                 ('/boot/boot.hfs', volume_path)], False, version))
    names = ['PLAN.BIN', *(p.name for p in sorted(cd.glob('*.PKG')))]
    (cd/'packages.list').write_text('\n'.join(names) + '\n')


if __name__ == '__main__':
    installer_packages(*map(Path, sys.argv[1:]))
