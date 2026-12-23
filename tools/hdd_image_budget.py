"""Measure the standard 2HD contents before linking the size limit into the HDD loader."""
import sys
from pathlib import Path

import mkfat12
from mkpkg import fd_plan, load_plan


def required_files(output, boot):
    files, problems = fd_plan(load_plan('build/packages.yaml'), '.', 'boot/loader_fat_new.bin')
    if problems:
        raise ValueError(problems)
    for guest, name in files:
        if guest.upper() == '/VMKRNL.LZ4':
            continue
        path = Path(name)
        if name == 'boot/loader_hdd.bin':
            path = output / 'loader_hdd_measure.bin'
        elif path.is_relative_to('boot'):
            path = boot / path.relative_to('boot')
        elif path.is_relative_to('build/out') and not path.is_relative_to('build/out/licenses'):
            path = output / path.relative_to('build/out')
        yield guest, path


if __name__ == '__main__':
    mode, output, boot = sys.argv[1:]
    files = list(required_files(Path(output), Path(boot)))
    if mode == '--inputs':
        print(' '.join(str(path) for _, path in files))
    elif mode == '--budget':
        from mkvmkernel import DEFAULT_LIMIT_HEADER, read_max_image_size
        budget = mkfat12.measure_boot_files(files)
        size = (Path(output) / 'vmkernel.lz4').stat().st_size
        limit = min(budget, read_max_image_size(DEFAULT_LIMIT_HEADER))
        if size > limit:
            raise SystemExit(f"2hd: kernel={size} budget={budget} limit={limit} shortage={size-limit} bytes")
        print(limit)
    else:
        raise SystemExit(f'unknown mode: {mode}')
