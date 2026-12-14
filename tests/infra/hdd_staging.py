"""Exercise boot_main with sector-backed ext2 and real VK32 payloads under qemu-i386."""
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import zlib

ROOT = Path(__file__).resolve().parents[2]
sys.path[:0] = [str(ROOT), str(ROOT / 'tools')]
from tools.ops.kernel_includes import include_flags
from tests.support.media import Failure, main, make
from fd_reader import fat12_files
from mkfat12 import BOOT_FD_RESERVE, kernel_budget, measure_boot_files
from mkpkg import fd_plan, load_plan
from mkvmkernel import read_max_image_size


def padded(image, size, fault):
    if size < len(image):
        raise Failure(f'VK32 target {size} bytes is smaller than fixture ({len(image)} bytes)')
    header, _, count = struct.unpack_from('<III', image, 4)
    data = bytearray(image[:header]) + b'\xa5' * (size - len(image)) + image[header:]
    for i in range(count):
        pos = 16 + 16*i + 8
        offset, = struct.unpack_from('<I', data, pos)
        struct.pack_into('<I', data, pos, offset + size - len(image))
    if fault == 'range':
        raw, = struct.unpack_from('<I', data, 20)
        # End one byte beyond the actual output window.
        from gen_memmap import Macros, read_defines
        layout = Macros(read_defines('build/out/memmap_layout.h'), {})
        struct.pack_into('<I', data, 16, layout.get('LAYOUT_MEM_LAYOUT_LOAD_END') - raw + 1)
    elif fault == 'entry-crc':
        data[16 + 16*count] ^= 1
    struct.pack_into('<II', data, header-8, size, 0)
    crc = zlib.crc32(data)
    struct.pack_into('<I', data, header-4, crc)
    if fault == 'crc':
        data[-1] ^= 1
    return data, crc


def disk_image(data, short):
    # Minimal 1 KiB ext2, partition starts at LBA 2. Blocks 1-6 hold
    # superblock, descriptor, inodes and both directories. File data begins
    # at block 16. Direct, single and double indirect maps point into it.
    blocks = (len(data)+1023)//1024
    partition = bytearray((16+blocks)*1024)
    def word(block, offset, value):
        struct.pack_into('<I', partition, block*1024 + offset, value)
    struct.pack_into('<H', partition, 1024+56, 0xef53)
    word(1, 40, 32)
    word(2, 8, 3)
    for ino, blk, name in [(2, 4, b'boot'), (3, 5, b'vmkernel.lz4')]:
        word(3, (ino-1)*128+4, 1024)
        word(3, (ino-1)*128+40, blk)
        struct.pack_into('<IHBB', partition, blk*1024, ino+1, 1024, len(name), 0)
        partition[blk*1024+8:blk*1024+8+len(name)] = name
    inode = 3*128
    word(3, inode+4, len(data))
    word(3, inode+40+12*4, 6)
    word(3, inode+40+13*4, 7)
    for i in range(blocks - int(short)):
        if i < 12:
            block, offset = 3, inode+40+i*4
        elif i < 268:
            block, offset = 6, (i-12)*4
        else:
            idx, entry = divmod(i-268, 256)
            block, offset = 8+idx, entry*4
            word(7, idx*4, block)
        word(block, offset, 16+i)
    partition[16*1024:16*1024+len(data)] = data
    prefix = bytearray(1024)
    prefix[513] = 0xe2
    struct.pack_into('<H', prefix, 512+10, 2)
    struct.pack_into('<H', prefix, 512+14, len(partition)//512+1)
    return prefix + partition


def verify_media_boundary(folder, budget, cluster, old, fixture):
    required, problems = fd_plan(load_plan('build/packages.yaml'), '.', 'boot/loader_fat_new.bin')
    if problems:
        raise Failure(str(problems))
    extra = folder / 'required.bin'
    extra.write_bytes(bytes(cluster))
    if measure_boot_files(required + [('/EXTRA.BIN', extra)]) != budget - cluster:
        raise Failure('one more required cluster must reduce the kernel budget by one cluster')

    # Grow this private FD's required payload until the 2HD budget is below
    # the public limit. Exercise exact fit and both size limits via the writer.
    smaller = old - cluster
    extra.write_bytes(bytes(budget - smaller))
    dst = folder / 'private.img'
    kernel = folder / 'VMKRNL.LZ4'
    specs = [f'{guest}={kernel if guest.upper() == "/VMKRNL.LZ4" else host}'
             for guest, host in required]
    command = [sys.executable, 'tools/mkfat12.py', '-o', dst, '--boot-budget', '--tree', *specs]
    for size, filler, accepted in [(smaller, True, True), (smaller+1, True, False), (old+1, False, False)]:
        trial, _ = padded(fixture, size, '')
        kernel.write_bytes(trial)
        before = dst.read_bytes() if dst.exists() else None
        result = subprocess.run(command + ([f'/EXTRA.BIN={extra}'] if filler else []),
                                capture_output=True, text=True)
        if accepted:
            if result.returncode or fat12_files(dst)[1] != BOOT_FD_RESERVE:
                raise Failure('FD exact fit must preserve 64 KiB')
        elif (result.returncode == 0 or 'shortage=1 bytes' not in result.stderr
              or dst.read_bytes() != before):
            raise Failure('FD oversized image modified output or failed to report shortage')


def build(config):
    make('images/os32_boot.d88', 'images/os32_boot144.img')


def valid_stage2(loader, stored):
    return 0 < len(loader) <= 16*512 and stored == loader


def verify(config):
    fd = Path('images/os32_boot.img')
    files, free, _ = fat12_files(fd)
    loader = Path('boot/loader_hdd.bin').read_bytes()
    # Equal contents isolate the length check from the byte comparison.
    for size in (0, 8192, 8193):
        sample = bytes(size)
        if valid_stage2(sample, sample) != (size == 8192):
            raise Failure(f'rescue FD stage 2 length boundary {size}')
    files144, _, _ = fat12_files(Path('images/os32_boot144.img'))
    for media, content in (('2HD', files), ('1.44 MB', files144)):
        stored = content.get('/SYS/LOADER_H.BIN')
        if not valid_stage2(loader, stored):
            raise Failure(f'rescue FD stage 2 length or contents: {media}')
        print(f'{media} stage 2: {len(stored)} bytes CRC32={zlib.crc32(stored):08x}')
    image = files['/VMKRNL.LZ4']
    bps, spc = struct.unpack_from('<HB', fd.read_bytes(), 11)
    cluster = bps * spc
    budget = kernel_budget(len(image), free, cluster)
    old = read_max_image_size('boot/boot_defs.h')
    symbols = subprocess.check_output(['nm', 'boot/loader_hdd.elf'], text=True)
    limit = next(int(line.split()[0], 16) for line in symbols.splitlines()
                 if line.endswith(' hdd_image_limit'))
    if limit != budget or budget != free + ((len(image)+cluster-1)//cluster)*cluster - BOOT_FD_RESERVE:
        raise Failure('linked 2HD budget')
    with tempfile.TemporaryDirectory() as temp:
        folder = Path(temp)
        from gen_memmap import Macros, read_defines
        layout_macros = Macros(read_defines('build/out/memmap_layout.h'), {})
        raw = folder / 'small.bin'
        raw.write_bytes(b'OS32')
        vk32 = folder / 'small.lz4'
        subprocess.run([sys.executable, 'tools/mkvmkernel.py', '--kernel', raw,
                        '--kernel-addr', str(layout_macros.get('LAYOUT_KERNEL_LOAD_ADDR')),
                        '-o', vk32], check=True)
        fixture = vk32.read_bytes()
        verify_media_boundary(folder, budget, cluster, old, fixture)
        asm = folder/'loader.o'
        helper = folder/'a20.o'
        exe = folder/'hdd'
        subprocess.run(['nasm', '-f', 'elf32', 'boot/loader_hdd.asm', '-o', asm], check=True)
        subprocess.run(['objcopy', '-j', '.text.a20', asm, helper], check=True)
        kernel_symbols = subprocess.check_output(['nm', 'build/out/kernel.elf'], text=True)
        defs = {line.split()[2]: line.split()[0] for line in kernel_symbols.splitlines()
                if len(line.split()) == 3}
        layout = [f'-Wl,--defsym={name}=0x{defs[name]}' for name in
                  ('__ledger_fixed_start', '__ledger_fixed_end', '__kernel_resident_end')]
        kernel_objects = []
        flags = ['-m32', '-ffreestanding', '-ffunction-sections', '-Os', '-fno-pie',
                 '-fno-stack-protector', *include_flags(ROOT)]
        for source in ('tests/support/fixtures/hdd_staging/pool.c',
                       'sys/kern/mm/physmem.c', 'sys/kern/mm/memory_boot.c'):
            obj = folder / (Path(source).stem + '.o')
            subprocess.run(['gcc', *flags, '-c', source, '-o', obj], check=True)
            kernel_objects.append(obj)
        subprocess.run(['gcc', '-m32', '-nostdlib', '-no-pie', '-fno-pie', '-fno-stack-protector',
                        '-ffreestanding', '-Os', '-ffunction-sections', '-Wl,--gc-sections', *layout, '-I.', '-Iboot', '-Isys/fs', '-Isys/include',
                        '-Isys/platform/pc98', '-include', 'build/out/memmap_layout.h',
                        'tests/support/fixtures/hdd_staging/loader.c', 'boot/ext2_mini.c',
                        *kernel_objects, 'boot/lz4_mini.c', 'boot/vk32_boot.c', 'sys/fs/pc98pt.c', helper,
                        '-Wl,--wrap=boot_ram_units,--section-start=.low=0x10000',
                        '-Wl,--section-start=.output=0x100000,--section-start=.high=0x500000',
                        f'-Wl,--defsym=hdd_image_limit={limit}', '-o', exe], check=True)
        cases = [(size, 0x28, '') for size in (old-1, old, old+1, budget-1, budget, budget+1)]
        cases += [(old+1, ram, '') for ram in (0x27, 0x29, 0xff)]
        cases += [(budget+1, 0x27, ''), (old, 0x27, ''), *((old+1, 0x28, fault) for fault in
                                    ('short', 'crc', 'range', 'entry-crc', 'alias', 'reclose'))]
        cases.insert(0, (len(image), 0x28, 'product'))
        reference_pages = None
        for size, ram, fault in cases:
            if fault == 'product':
                data = image
                header, = struct.unpack_from('<I', image, 4)
                crc, = struct.unpack_from('<I', image, header-4)
            else:
                data, crc = padded(fixture, size, fault)
            disk = disk_image(data, fault == 'short')
            rc, copied, selected, close = 0, size, 0, 0
            if size > old and not 0x28 <= ram <= 0x70:
                rc, copied, selected = -6, 0, old
            elif size > budget:
                rc, copied, selected = -6, 0, budget
            elif fault in ('alias', 'reclose'):
                close = 1 if fault == 'alias' else (size+1023)//1024
                rc, copied, selected = -6, (close-1)*1024, old
            elif fault == 'short':
                rc, copied = -3, ((size-1)//1024)*1024
            elif fault in ('crc', 'range', 'entry-crc'):
                rc = -5
            message = {0: 0, -3: 4}.get(rc)
            if rc == -6:
                message = 1 if selected == budget else 3 if close else 2
            if rc == -5:
                message = {'crc': 5, 'range': 6, 'entry-crc': 7}[fault]
            params = struct.pack('<9I', len(disk), size, crc, ram, close, copied,
                                 rc & 0xffffffff, selected, message)
            result = subprocess.run(['qemu-i386', exe], input=params+disk, capture_output=True, timeout=30)
            if result.returncode:
                raise Failure(f'HDD boundary or copy: {size=} {ram=} {fault=} rc={result.returncode}')
            if not rc:
                pages, = struct.unpack('<I', result.stdout)
                if reference_pages is None:
                    reference_pages = pages
                if pages != reference_pages:
                    raise Failure(f'free page count differs: {size=} {pages=} {reference_pages=}')
        print(f'{reference_pages=} at 12 MiB; {len(cases)} HDD cases passed, {old=} {budget=} {free=}')


if __name__ == '__main__':
    main(build, verify)
