# 期待の出所: ci_v2.md「§0 最小 workflow と仮の関門」の公開 CD 再生成。
import os
from pathlib import Path
import subprocess
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.media import Failure, main


def verify(config):
    with tempfile.TemporaryDirectory() as temp:
        root = Path(temp)
        cd = root / 'cd'
        ppc = cd / 'PPC'
        ppc.mkdir(parents=True)
        loader = ppc / 'LOADER.ELF'
        loader.write_bytes(b'ELF1')

        def build(name):
            image = root / name
            subprocess.run(['genisoimage', '-quiet', '-r', '-hfs', '-part', '-no-desktop',
                            '-o', image, cd], check=True)
            with image.open('r+b') as disk:
                disk.seek(12)
                disk.write(bytes(500))  # same unused driver fields as unified()
            return image

        def check(other, *expected):
            proc = subprocess.run([sys.executable, 'tools/ci/compare_install_iso.py', original,
                                   other], capture_output=True, text=True)
            if proc.returncode != bool(expected) or set(proc.stdout.splitlines()) != set(expected):
                raise Failure(f'{other.name} comparison: rc={proc.returncode} {proc.stdout}{proc.stderr}')

        os.utime(loader, (946684800, 946684800))
        original = build('original')
        os.utime(loader, (978307200, 978307200))
        later = build('later')
        if original.read_bytes() == later.read_bytes():
            raise Failure('timestamp fixture did not change')
        check(later)
        loader.write_bytes(b'ELF2')
        check(build('one-byte'), 'changed ISO/PPC/LOADER.ELF;1', 'changed HFS/PPC/LOADER.ELF')
        loader.rename(ppc / 'OTHER.ELF')
        check(build('renamed'), 'missing ISO/PPC/LOADER.ELF;1', 'missing HFS/PPC/LOADER.ELF',
              'extra ISO/PPC/OTHER.ELF;1', 'extra HFS/PPC/OTHER.ELF')
        with later.open('r+b') as disk:
            disk.seek(1024 + 8)  # Apple_HFS partition start in the second map entry
            start = int.from_bytes(disk.read(4), 'big') * 512
            disk.seek(start + 100)
            disk.write(b'X')
        check(later, 'changed boot/HFS blocks')


if __name__ == '__main__':
    main(lambda config: None, verify)
