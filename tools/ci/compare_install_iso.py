"""Compare the ISO 9660 and classic HFS views of the unified install CD."""
import argparse
import hashlib
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile


# sys/fs/isofs/iso9660.h defines ISO_SECTOR_SIZE and ISO_PVD_LBA.
ISO_SECTOR_SIZE = 2048
ISO_PVD_LBA = 16


def digest(data):
    return hashlib.sha256(data).hexdigest()


def primary_volume_info(pvd, image_sectors):
    # Match iso9660_resource_refresh() in sys/fs/isofs/iso9660_media.c.
    # Descriptor offsets, record lengths and flags come from iso9660.h.
    volume = int.from_bytes(pvd[80:84], 'little')
    block_size = int.from_bytes(pvd[128:130], 'little')
    root = pvd[156:]
    extent = int.from_bytes(root[2:6], 'little')
    size = int.from_bytes(root[10:14], 'little')
    sectors = (size + ISO_SECTOR_SIZE - 1) // ISO_SECTOR_SIZE
    if pvd[:7] != b'\x01CD001\x01':
        raise ValueError('invalid ISO primary volume descriptor')
    if block_size != ISO_SECTOR_SIZE:
        raise ValueError(f'invalid ISO logical block size {block_size}')
    if not ISO_PVD_LBA < volume <= image_sectors:
        raise ValueError('invalid ISO volume size')
    if (root[0] < 34 or not root[25] & 2 or not size
            or extent >= volume or sectors > volume - extent):
        raise ValueError('invalid ISO root directory record')
    return volume, block_size, root[0], extent, size, root[25]


def boot_info(image):
    with image.open('rb') as disk:
        image_sectors = os.fstat(disk.fileno()).st_size // ISO_SECTOR_SIZE

        def read(offset, size):
            disk.seek(offset)
            data = disk.read(size)
            if len(data) != size:
                raise ValueError('truncated image')
            return data

        # Unified media has a 512-byte Apple partition map and no drivers.
        descriptor = read(0, 512)
        if descriptor[:4] != b'ER\x02\x00' or descriptor[16:18] != bytes(2):
            raise ValueError('unexpected Apple driver descriptor')
        result = {'boot/Apple device': descriptor[8:12]}
        count = int.from_bytes(read(516, 4), 'big')
        kinds = []
        for index in range(1, count + 1):
            entry = read(index * 512, 512)
            kind = entry[48:80].rstrip(b'\0')
            kinds.append(kind)
            if entry[:2] != b'PM':
                raise ValueError('invalid Apple partition map')
            result[f'boot/Apple partition {index} range'] = entry[8:16] + entry[80:88]
            if kind == b'Apple_HFS':
                # Resolve the partition before comparing its two boot blocks.
                start = int.from_bytes(entry[8:12], 'big') * 512
                result['boot/HFS partition'] = entry[88:136]  # flags, boot fields and processor
                result['boot/HFS blocks'] = digest(read(start, 1024))
                mdb = read(start + 1024, 162)
                if mdb[:2] != b'BD':
                    raise ValueError('missing HFS master directory block')
                result['boot/HFS Finder info'] = mdb[92:124]
        if kinds != [b'Apple_partition_map', b'Apple_HFS']:
            raise ValueError('unexpected Apple partitions')

        pvd = read(ISO_PVD_LBA * ISO_SECTOR_SIZE, ISO_SECTOR_SIZE)
        result['ISO/primary volume descriptor'] = primary_volume_info(pvd, image_sectors)
        sector = ISO_PVD_LBA + 1
        while True:
            header = read(sector * ISO_SECTOR_SIZE, 7)
            if header[1:] != b'CD001\x01':
                raise ValueError('invalid ISO volume descriptor')
            if header[0] == 0:
                raise ValueError('unexpected ISO boot record (unified CD has no El Torito)')
            if header[0] == 255:
                return result
            sector += 1


def manifest(image):
    result = boot_info(image)
    iso = ['isoinfo', '-i', image]
    for path in subprocess.check_output([*iso, '-f']).splitlines():
        name = 'ISO' + os.fsdecode(path)
        # genisoimage emits versioned file identifiers and unversioned directories.
        if path.endswith(b';1'):
            result[name] = digest(subprocess.check_output([*iso, '-x', path]))
        else:
            result[name] = 'directory'

    with tempfile.TemporaryDirectory() as tmp:
        # hfsutils maintains per-user mount state and may open volumes writable.
        volume = Path(tmp) / 'volume'
        shutil.copyfile(image, volume)
        volume.chmod(0o444)
        env = dict(os.environ, HOME=tmp, LC_ALL='C')

        def hfs(*args):
            return subprocess.check_output(args, env=env)

        hfs('hmount', volume)
        try:
            folders = [b':']
            while folders:
                folder = folders.pop()
                for item in hfs('hls', '-a1FN', folder).splitlines():
                    path = folder + item
                    key = 'HFS' + os.fsdecode(path.replace(b':', b'/'))
                    if item.endswith(b':'):
                        result[key] = 'directory'
                        folders.append(path)
                        continue
                    # -F marks applications with '*'. MacBinary preserves both forks.
                    if item.endswith(b'*'):
                        path = path[:-1]
                        key = key[:-1]
                    binary = hfs('hcopy', '-m', path, '-')
                    data = int.from_bytes(binary[83:87], 'big')
                    resource = int.from_bytes(binary[87:91], 'big')
                    offset = 128 + ((data + 127) // 128) * 128
                    if len(binary) < offset + resource:
                        raise ValueError(f'truncated MacBinary file {key}')
                    result[key] = (digest(binary[128:128 + data]),
                                   digest(binary[offset:offset + resource]))
        finally:
            hfs('humount')
    return result


def compare(first, second):
    before, after = manifest(first), manifest(second)
    differences = []
    for key in sorted(before.keys() | after.keys()):
        if key not in after:
            differences.append(f'missing {key}')
        elif key not in before:
            differences.append(f'extra {key}')
        elif before[key] != after[key]:
            differences.append(f'changed {key}')
    for difference in differences:
        print(difference)
    return bool(differences)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('original', type=Path)
    parser.add_argument('rebuilt', type=Path)
    args = parser.parse_args()
    try:
        sys.exit(compare(args.original, args.rebuilt))
    except (OSError, ValueError, subprocess.CalledProcessError) as exc:
        sys.exit(f'install CD comparison failed: {exc}')
