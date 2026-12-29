"""Append a compressed ISO root to an unchanged PC-98 VK32 image."""
import argparse
from pathlib import Path
import struct
import zlib

import lz4.block


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('kernel', type=Path)
    parser.add_argument('root', type=Path)
    parser.add_argument('output', type=Path)
    args = parser.parse_args()
    kernel = args.kernel.read_bytes()
    root = args.root.read_bytes()
    packed = lz4.block.compress(root, mode='high_compression', compression=12, store_size=False)
    record = struct.pack('<4I', zlib.crc32(kernel), zlib.crc32(root), len(packed), len(root))
    image = kernel + record + packed
    if len(image) > 1024 * 1024:
        parser.error(f'{len(image)} bytes exceeds 1 MiB boot staging area')
    args.output.write_bytes(image)


if __name__ == '__main__':
    main()
