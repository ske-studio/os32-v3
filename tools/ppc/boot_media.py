"""Package the final PowerMac ELF under its Open Firmware boot name."""
from dataclasses import dataclass
from datetime import datetime, timezone
import os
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
        subprocess.run(['genisoimage', '-quiet', '-hfs', '-r', '-part', '-no-desktop',
                        '-o', image, cd], check=True)
        image.replace(iso)


def unified(iso, pc98, ppc):
    epoch = int(os.environ['SOURCE_DATE_EPOCH'])
    timestamp = datetime.fromtimestamp(epoch, timezone.utc).strftime('%Y-%m-%d %H:%M:%S')
    library = Path(os.environ.get('LIBFAKETIME', Path('/usr/lib') /
                                  sysconfig.get_config_var('MULTIARCH') / 'faketime/libfaketime.so.1'))
    if not library.is_file():
        raise FileNotFoundError(library)
    sources = {'PC98': sorted(pc98.glob('*.PKG')),
               'PPC': [ppc / name for name in ('BOOT.PKG', 'LOADER.ELF', 'MINIMAL.PKG', 'PPCKERN.ELF')]}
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
                os.utime(target, (epoch, epoch))
                members.add(f'/{machine}/{source.name};1')
            os.utime(directory, (epoch, epoch))
        os.utime(cd, (epoch, epoch))
        image = work / 'install.iso'
        env = dict(os.environ, TZ='UTC', LC_ALL='C', LD_PRELOAD=str(library), FAKETIME=timestamp)
        subprocess.run(['genisoimage', '-quiet', '-hfs', '-r', '-part', '-no-desktop',
                        '-V', 'OS32_INSTALL', '-o', image, cd], env=env, check=True)
        # genisoimage -part leaves uninitialized bytes in the unused driver
        # descriptors. This CD has no Apple drivers. Keep its geometry and
        # device identifiers, clear sbData, sbDrvrCount and the empty table.
        with image.open('r+b') as disk:
            if disk.read(4) != b'ER\x02\x00':
                raise ValueError('expected a 512-byte Apple driver descriptor block')
            disk.seek(12)
            disk.write(bytes(512 - 12))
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
