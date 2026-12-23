"""Package the final PowerMac ELF under its Open Firmware boot name."""
from dataclasses import dataclass
from datetime import datetime, timezone
import os
import struct
import sysconfig
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile


@dataclass(frozen=True)
class Media:
    elf: Path
    map: Path
    iso: Path

    def verify(self):
        if not self.map.is_file():
            raise FileNotFoundError(self.map)
        contents = subprocess.check_output(['isoinfo', '-i', self.iso, '-x', '/PPCKERN.ELF;1'])
        if contents != self.elf.read_bytes():
            raise ValueError(f'{self.iso}: PPCKERN.ELF differs from {self.elf}')


def package(elf, iso, *assets):
    with tempfile.TemporaryDirectory(dir=iso.parent) as tmp:
        cd = Path(tmp) / 'cd'
        cd.mkdir()
        shutil.copyfile(elf, cd / 'PPCKERN.ELF')
        for asset in assets:
            shutil.copyfile(asset, cd / asset.name)
        image = Path(tmp) / 'boot.iso'
        make_hybrid(image, cd, '-r')
        image.replace(iso)


def normalize_rock_ridge_times(disk):
    # ISO 9660 PVD root directory record. Walk the generated directories so
    # Rock Ridge timestamps stay independent of directory order and extent.
    sector = 2048
    disk.seek(16 * sector + 156)
    root = disk.read(34)
    directories = [root]
    while directories:
        directory = directories.pop()
        start = int.from_bytes(directory[2:6], 'little') * sector
        size = int.from_bytes(directory[10:14], 'little')
        disk.seek(start)
        data = bytearray(disk.read(size))
        pos = 0
        while pos < size:
            length = data[pos]
            if not length:
                pos += sector - pos % sector
                continue
            end = pos + length
            name_len = data[pos + 32]
            name = data[pos + 33:pos + 33 + name_len]
            if data[pos + 25] & 2 and name not in (b'\x00', b'\x01'):
                directories.append(data[pos:end])
            field = pos + 33 + name_len + (name_len % 2 == 0)
            while field + 4 <= end:
                field_len = data[field + 2]
                if field_len < 4 or field + field_len > end:
                    raise ValueError('invalid ISO system use entry')
                if data[field:field + 2] == b'TF':
                    # genisoimage -r emits short modify/access/attribute times.
                    if data[field + 2:field + 5] != b'\x1a\x01\x0e':
                        raise ValueError('unexpected Rock Ridge timestamp format')
                    data[field + 12:field + 26] = data[field + 5:field + 12] * 2
                field += field_len
            pos = end
        disk.seek(start)
        disk.write(data)


def hfs_partition(disk):
    disk.seek(0)
    if disk.read(4) != b'ER\x02\x00':
        raise ValueError("expected 512-byte Apple disk")
    disk.seek(516)
    count, = struct.unpack('>I', disk.read(4))
    disk.seek(512)
    matches = []
    for _ in range(count):
        entry = disk.read(512)
        if entry[:2] != b'PM':
            raise ValueError("invalid partition map")
        if entry[48:80].rstrip(b'\0') == b'Apple_HFS':
            start, sectors = struct.unpack_from('>II', entry, 8)
            matches.append((start * 512, sectors * 512))
    if len(matches) != 1:
        raise ValueError("expected one HFS partition")
    return matches[0]


def normalize_hfs_times(disk, cd, epoch):
    # stat64 can expose real ctime despite libfaketime. Use the staged mtime.
    start, _ = hfs_partition(disk)
    disk.seek(start + 1024)
    mdb = disk.read(512)
    block_size, first = struct.unpack_from('>I4xH', mdb, 20)
    size, block, count = struct.unpack_from('>IHH', mdb, 146)
    if size > count * block_size:
        raise ValueError('expected contiguous HFS catalog')
    catalog = start + first * 512 + block * block_size
    disk.seek(catalog)
    data = disk.read(size)
    # Leaf splits leave old copies of the same date pairs in unused space.
    # Restrict replacements to the catalog, which contains no file data.
    hfs_epoch = 2082844800  # seconds from 1904 to 1970
    modified = struct.pack('>I', epoch + hfs_epoch)
    for path in cd.rglob('*'):
        created = struct.pack('>I', int(path.stat().st_ctime) + hfs_epoch)
        data = data.replace(created + modified, modified * 2)
    disk.seek(catalog)
    disk.write(data)


def make_hybrid(image, cd, *options):
    epoch = int(os.environ.get('SOURCE_DATE_EPOCH', 946684800))
    for path in [*cd.rglob('*'), cd]:
        os.utime(path, (epoch, epoch))
    timestamp = datetime.fromtimestamp(epoch, timezone.utc).strftime('%Y-%m-%d %H:%M:%S')
    library = Path(os.environ.get('LIBFAKETIME', Path('/usr/lib') /
                                  sysconfig.get_config_var('MULTIARCH') / 'faketime/libfaketime.so.1'))
    if not library.is_file():
        raise FileNotFoundError(library)
    env = dict(os.environ, TZ='UTC', LC_ALL='C', LD_PRELOAD=str(library), FAKETIME=timestamp)
    subprocess.run(['genisoimage', '-quiet', '-hfs', '-part', '-no-desktop',
                    *options, '-o', image, cd], env=env, check=True)
    # genisoimage -part leaves uninitialized bytes in the unused driver
    # descriptors. This CD has no Apple drivers. Keep its geometry and
    # device identifiers, clear sbData, sbDrvrCount and the empty table.
    with image.open('r+b') as disk:
        disk.seek(12)
        disk.write(bytes(512 - 12))
        normalize_hfs_times(disk, cd, epoch)
        if '-r' in options:
            normalize_rock_ridge_times(disk)


def unified(iso, pc98, ppc):
    sources = {'PC98': sorted(pc98.glob('*.PKG')),
               'PPC': sorted([*ppc.glob('*.PKG'), ppc/'LOADER.ELF', ppc/'PPCKERN.ELF'])}
    if not {ppc/'BOOT.PKG', ppc/'MINIMAL.PKG'} <= set(sources['PPC']):
        raise ValueError('missing PPC BOOT.PKG or MINIMAL.PKG')
    if not sources['PC98']:
        raise ValueError('empty PC98 package set')
    with tempfile.TemporaryDirectory(dir=iso.parent) as temp:
        work = Path(temp).resolve()
        cd = work / 'cd'
        cd.mkdir()
        members = set()
        for machine, inputs in sources.items():
            directory = cd / machine
            directory.mkdir()
            members.add('/' + machine)
            for source in inputs:
                target = directory / source.name
                shutil.copyfile(source, target)
                members.add(f'/{machine}/{source.name};1')
        image = work / 'install.iso'
        make_hybrid(image, cd, '-r', '-V', 'OS32_INSTALL')
        listing = subprocess.check_output(['isoinfo', '-i', image, '-f'], text=True)
        if set(listing.splitlines()) != members:
            raise ValueError('incorrect unified ISO inventory')
        for machine, inputs in sources.items():
            for source in inputs:
                data = subprocess.check_output(['isoinfo', '-i', image, '-x', f'/{machine}/{source.name};1'])
                if data != source.read_bytes():
                    raise ValueError(f'ISO data differs at {machine}/{source.name}')
        # hfsutils saves the current mount in its per-user state file.
        hfs_env = dict(os.environ, HOME=str(work), LC_ALL='C')
        image.chmod(0o444)
        subprocess.run(['hmount', image], env=hfs_env, check=True)
        try:
            for directory, names in [(':', sources), (':PPC', [p.name for p in sources['PPC']])]:
                entries = subprocess.check_output(['hls', '-1', directory], env=hfs_env, text=True)
                if set(names) - set(entries.splitlines()):
                    raise ValueError(f'incorrect HFS names in {directory}')
            for source in (ppc / 'LOADER.ELF', ppc / 'PPCKERN.ELF'):
                data = subprocess.check_output(['hcopy', '-r', ':PPC:' + source.name, '-'], env=hfs_env)
                if data != source.read_bytes():
                    raise ValueError(f'HFS data differs at PPC/{source.name}')
        finally:
            subprocess.run(['humount'], env=hfs_env, check=True)
        image.chmod(0o644)
        image.replace(iso)


if __name__ == '__main__':
    if sys.argv[1] == 'unified':
        unified(*map(Path, sys.argv[2:]))
    else:
        package(*map(Path, sys.argv[1:]))
