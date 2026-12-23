"""Build matching PowerMac boot and minimal packages from the paired product files."""
import json
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import zlib

import lz4.block


LICENSE_FILES = {
    "/sys/licenses/powermac-bsd.lz4": Path("build/out/licenses/powermac-bsd.lz4"),
    "/sys/licenses/rust.lz4": Path("build/out/licenses/rust.lz4"),
    "/sys/licenses/newlib.lz4": Path("build/out/licenses/newlib.lz4"),
    "/sys/licenses/corejson.txt": Path("lib/corejson/LICENSE"),
    "/sys/licenses/microtar.txt": Path("lib/microtar/LICENSE"),
}


def build_commit(elf):
    symbol = elf.symbol('os32_build_commit')
    section = elf.sections[symbol['shndx']]
    start = symbol['value'] - section['addr']
    return elf.section_data(section)[start:start + symbol['size']].split(b'\0')[0]


def installer_packages(volume_path, root_iso, loader, product, dictionary, dic, con, kernel, manifest, fep_diag, sound, diag, extra_paths, cd, scratch, splash, utilities, data_files, sqlite_module, fep_files):
    # Both installers consume the same paired distribution. The ELF symbols
    # are translated to offsets in the actual HFS data forks at build time.
    sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
    from mkmod import Elf
    from mkpkg import build_pkg, read_kapi_version, split_files
    from root_pair import bind_module, wire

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
    listing = subprocess.check_output(['isoinfo', '-i', root_iso, '-f'], text=True)
    dictionaries = {'/db/fep_m.db': dictionary, '/db/kkc.dic': dic, '/db/kkc.con': con}
    files = list(dictionaries.items())
    required = {'/boot/usb.mod', '/boot/ohci.mod', '/boot/usbkbd.mod',
                '/boot/atapi.mod', '/boot/awacs.mod', '/boot/gem.mod', '/sys/shell.bin', '/sys/unicode.bin'}
    if sqlite_module:  # The C-GUI acceptance image omits SQLite.
        fep, messages = fep_files
        scratch.mkdir(parents=True, exist_ok=True)
        for module in (sqlite_module, fep):
            target = scratch / module.name
            target.write_bytes(bind_module(module.read_bytes(), pair))
            files.append(('/boot/' + module.name, target))
        files.append(('/db/messages.db', messages))
        required.update(('/boot/sqlite.mod', '/boot/fep.mod', '/boot/opna.mod'))
    members = [(path[:-2].rstrip('.').lower(), path) for path in listing.splitlines()
               if path.endswith(';1')]
    # mkroot_image.py stores each manifest key as '/' + key.strip('/').
    expected = {'/' + name.strip('/').lower() for name in json.loads(manifest.read_text())}
    expected.update('/' + path.strip('/').lower() for path in extra_paths)
    expected.add('/etc/motd')
    actual = {dest for dest, _ in members}
    if actual != expected or len(actual) != len(members):
        raise ValueError(f'root ISO inventory mismatch: missing {sorted(expected - actual)}, '
                         f'unexpected {sorted(actual - expected)}')
    if not required <= actual | {dest for dest, _ in files}:
        raise ValueError('missing required product root file')
    for dest, path in members:
        if dest in dictionaries or dest == '/sys/lib/libos32snd.shlib':
            continue
        local = scratch / dest.lstrip('/')
        local.parent.mkdir(parents=True, exist_ok=True)
        with local.open('wb') as out:
            subprocess.run(['isoinfo', '-i', root_iso, '-x', path], stdout=out, check=True)
        if dest in required and local.stat().st_size == 0:
            raise ValueError(f'empty required product root file: {dest}')
        files.append((dest, local))
    files.extend([
        ('/boot/splash.osri', splash),
        ('/sys/lib/libos32snd.shlib', sound),
        ('/usr/bin/fep_meta_test.bin', fep_diag),
        ('/usr/bin/sndl_test.bin', diag),
    ])
    files.extend(zip(('/sys/sfloat.txt', '/sys/licenses/THIRD_PARTY.md', '/etc/filetypes',
                      '/etc/settings.tsv', '/etc/settings.db'), data_files, strict=True))
    files.extend((dest, source) for dest, source in LICENSE_FILES.items() if dest not in actual)
    for path in utilities:
        dest = '/sys/licenses/' if path.suffix == '.lz4' else '/bin/'
        files.append((dest + path.name, path))
    manuals = [('/usr/man/' + page.name, page)
               for page in sorted(Path('docs/manpages').glob('*.1'))
               if '/usr/man/' + page.name not in actual]
    if len({dest.lower() for dest, _ in files + manuals}) != len(files) + len(manuals):
        raise ValueError('duplicate install package path')
    desc = cd/'PLAN.BIN'
    crc = zlib.crc32(volume, zlib.crc32(struct.pack('>2I', *offsets)))
    desc.write_bytes(struct.pack('>5I', 0x504d4231, len(volume), crc, *offsets))
    version = read_kapi_version(str(Path(__file__).resolve().parents[2]))
    (cd/'BOOT.PKG').write_bytes(build_pkg('BOOT', 1, [('/boot/plan.bin', desc),
                                 ('/boot/boot.hfs', volume_path)], False, version))
    names = ['PLAN.BIN', 'BOOT.PKG']
    for name, part in split_files('MINIMAL', files + manuals):
        (cd/f'{name}.PKG').write_bytes(build_pkg(name, 1, part, False, version))
        names.append(f'{name}.PKG')
    (cd/'packages.list').write_text('\n'.join(names) + '\n')


if __name__ == '__main__':
    if sys.argv[1:2] != ['--splash']:
        raise SystemExit('expected --splash PATH')
    volume, root, loader, product, dictionary, dic, con, kernel, manifest, fep_diag, sound, diag = map(Path, sys.argv[4:16])
    fep_start = sys.argv.index('--fep')
    data_start = sys.argv.index('--data')
    split = sys.argv.index('--')
    with tempfile.TemporaryDirectory(dir=volume.parent) as tmp:
        work = Path(tmp)
        installer_packages(volume, root, loader, product, dictionary, dic, con, kernel, manifest, fep_diag, sound, diag, sys.argv[split + 1:],
                           work, work/'root', Path(sys.argv[2]), map(Path, sys.argv[16:fep_start]),
                           map(Path, sys.argv[data_start + 1:split]), Path(sys.argv[3]) if sys.argv[3] else None,
                           map(Path, sys.argv[fep_start + 1:data_start]))
        names = (work/'packages.list').read_text().splitlines()
        for name in names:
            (work/name).replace(volume.parent/name)
        for path in volume.parent.glob('MINIMAL*.PKG'):
            if path.name not in names:
                path.unlink()
        (work/'packages.list').replace(volume.parent/'packages.list')
