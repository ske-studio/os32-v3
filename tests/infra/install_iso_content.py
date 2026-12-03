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
        iso_only = b'ISO-only data fork'
        resource = b'HFS-only resource fork'
        (cd / 'ISO.TXT').write_bytes(iso_only)
        header = bytearray(128)
        header[1:6] = b'\x04FORK'
        header[65:73] = b'TEXTttxt'
        header[83:87] = (4).to_bytes(4, 'big')
        header[87:91] = len(resource).to_bytes(4, 'big')

        def write_macbinary(fork):
            (cd / 'FORK.BIN').write_bytes(header + b'DATA' + bytes(124) + fork
                                         + bytes(128 - len(fork)))

        write_macbinary(resource)

        def build(name):
            image = root / name
            subprocess.run(['genisoimage', '-quiet', '-r', '-hfs', '-part', '-no-desktop',
                            '--macbin', '-hide-hfs', 'ISO.TXT', '-hide', 'FORK.BIN',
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

        def change_payload(name, payload):
            data = original.read_bytes()
            if data.count(payload) != 1:
                raise Failure(f'{name} fixture must contain exactly one payload')
            changed = root / name
            changed.write_bytes(data.replace(payload, b'X' + payload[1:]))
            return changed

        os.utime(loader, (946684800, 946684800))
        original = build('original')
        os.utime(loader, (978307200, 978307200))
        later = build('later')
        if original.read_bytes() == later.read_bytes():
            raise Failure('timestamp fixture did not change')
        check(later)
        bad_block_size = root / 'bad-block-size'
        bad_block_size.write_bytes(original.read_bytes())
        with bad_block_size.open('r+b') as disk:
            disk.seek(16 * 2048 + 128)
            disk.write((1024).to_bytes(2, 'little') + (1024).to_bytes(2, 'big'))
        proc = subprocess.run([sys.executable, 'tools/ci/compare_install_iso.py',
                               original, bad_block_size], capture_output=True, text=True)
        if proc.returncode != 1 or 'invalid ISO logical block size 1024' not in proc.stderr:
            raise Failure(f'{bad_block_size.name} comparison: rc={proc.returncode} {proc.stdout}{proc.stderr}')

        loader.write_bytes(b'ELF2')
        check(build('one-byte'), 'changed ISO/PPC/LOADER.ELF;1', 'changed HFS/PPC/LOADER.ELF')
        loader.write_bytes(b'ELF1')
        check(change_payload('iso-only', iso_only), 'changed ISO/ISO.TXT;1')
        write_macbinary(b'X' + resource[1:])
        check(build('resource-fork'), 'changed HFS/FORK')
        write_macbinary(resource)
        loader.rename(ppc / 'OTHER.ELF')
        check(build('renamed'), 'missing ISO/PPC/LOADER.ELF;1', 'missing HFS/PPC/LOADER.ELF',
              'extra ISO/PPC/OTHER.ELF;1', 'extra HFS/PPC/OTHER.ELF')
        partition_range = root / 'partition-range'
        partition_range.write_bytes(original.read_bytes())
        with partition_range.open('r+b') as disk:
            offset = 2 * 512 + 12  # Apple_HFS physical block count
            disk.seek(offset)
            blocks = int.from_bytes(disk.read(4), 'big')
            disk.seek(offset)
            disk.write((blocks + 1).to_bytes(4, 'big'))
        check(partition_range, 'changed boot/Apple partition 2 range')
        with later.open('r+b') as disk:
            disk.seek(1024 + 8)  # Apple_HFS partition start in the second map entry
            start = int.from_bytes(disk.read(4), 'big') * 512
            disk.seek(start + 100)
            disk.write(b'X')
        check(later, 'changed boot/HFS blocks')


if __name__ == '__main__':
    main(lambda config: None, verify)
