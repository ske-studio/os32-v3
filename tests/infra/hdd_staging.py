"""Exercise HDD and FD loaders on the same VK32 payloads under qemu-i386."""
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


def verify_media_boundary(folder, budget, cluster, public, fixture):
    required, problems = fd_plan(load_plan('build/packages.yaml'), '.', 'boot/loader_fat_new.bin')
    if problems:
        raise Failure(str(problems))
    extra = folder / 'required.bin'
    extra.write_bytes(bytes(cluster))
    if measure_boot_files(required + [('/EXTRA.BIN', extra)]) != budget - cluster:
        raise Failure('one more required cluster must reduce the kernel budget by one cluster')

    # Exercise the measured capacity independently of the public limit.
    limit = min(budget, public)
    smaller = limit - cluster
    extra.write_bytes(bytes(budget - smaller))
    dst = folder / 'private.img'
    kernel = folder / 'VMKRNL.LZ4'
    specs = [f'{guest}={kernel if guest.upper() == "/VMKRNL.LZ4" else host}'
             for guest, host in required]
    command = [sys.executable, 'tools/mkfat12.py', '-o', dst, '--boot-budget', '--tree', *specs]
    for size, filler, accepted in [(smaller, True, True), (smaller+1, True, False),
                                   (limit, False, True), (limit+1, False, False)]:
        trial, _ = padded(fixture, size, '')
        kernel.write_bytes(trial)
        before = dst.read_bytes() if dst.exists() else None
        result = subprocess.run(command + ([f'/EXTRA.BIN={extra}'] if filler else []),
                                capture_output=True, text=True)
        if accepted:
            expected = BOOT_FD_RESERVE + (0 if filler else budget - limit)
            if result.returncode or fat12_files(dst)[1] != expected:
                raise Failure('FD exact fit must preserve 64 KiB')
        elif (result.returncode == 0 or 'shortage=1 bytes' not in result.stderr
              or dst.read_bytes() != before):
            raise Failure('FD oversized image modified output or failed to report shortage')


def verify_public_limit(folder, public, address):
    import ctypes
    import random
    import lz4.block
    from mkvmkernel import LZ4_HC_LEVEL
    from nhd_deploy import KERNEL_MAX_BYTES

    if KERNEL_MAX_BYTES != public:
        raise Failure('NHD kernel limit')
    library = folder / 'install.so'
    subprocess.run(['gcc', '-shared', '-fPIC', '-I.', '-Isys/include', '-Isys/platform/pc98',
                    'sys/platform/pc98/install_disk.c', 'sys/fs/pc98pt.c', '-o', library], check=True)
    check = ctypes.CDLL(str(library)).inst_check_boot_files
    raw = folder / 'core.bin'
    output = folder / 'vmkernel.lz4'
    source = random.Random(72).randbytes(public)
    for size in (public-1, public, public+1):
        if (check(512, 8192, size) == 0) != (size <= public):
            raise Failure(f'installer limit {size=}')
        # Adjust the input to hit the exact VK32 length including the 44-byte header.
        length = size
        for _ in range(8):
            actual = 44 + len(lz4.block.compress(source[:length], store_size=False,
                                                 mode='high_compression', compression=LZ4_HC_LEVEL))
            if actual == size:
                break
            length += size - actual
        else:
            raise Failure(f'cannot synthesize VK32 size {size}')
        raw.write_bytes(source[:length])
        result = subprocess.run([sys.executable, 'tools/mkvmkernel.py', '--kernel', raw,
                                 '--kernel-addr', str(address), '-o', output],
                                capture_output=True, text=True)
        if size <= public:
            if result.returncode or output.stat().st_size != size:
                raise Failure(f'generator rejected {size}: {result.stderr}')
        elif not result.returncode or output.exists() or '1 バイト超える' not in result.stderr:
            raise Failure('generator did not reject limit+1 and remove stale output')


def fd_objects(folder):
    # Run the production FAT routines with 32-bit addressing, just as in RM
    # with the address-size prefix. Reassemble after mutations.
    source = Path('boot/loader_fat_new.asm').read_text()
    text = source.split('section .text')[0] + '\nbits 32\n'
    for section in ('VK32', 'FAT'):
        text += source.split(f';; >>> {section}_HOST_BEGIN')[1].split(f';; <<< {section}_HOST_END')[0]
    # Keep the PM path after segment/stack setup through the VK32 call.
    # Return to the host for the next RM window or after decoding.
    entry = source.split('pm_entry32:', 1)[1].split('mov     esp, MEM_BOOT_STACK_TOP', 1)[1]
    text += """
global fat_chain_check, pm_entry32
extern var_size, var_copied, vk32_img_crc, vk32_input
pm_entry32:
        push    esi
        push    edi
""" + entry.split('add     esp, 16', 1)[0] + """
        add     esp, 16
        jmp     .done
.resume:
        mov     eax, 1
        jmp     .done
.a20_error:
        mov     eax, 2
.done:
        pop     edi
        pop     esi
        ret
"""
    text = text.replace('pm_vk32_boot:', """pm_vk32_boot:
        mov     eax, [esp+4]
        mov     [vk32_input], eax""", 1)
    asm = folder / 'fd.asm'
    asm.write_text(text)
    subprocess.run(['cpp', '-P', '-traditional-cpp', '-imacros', 'build/out/memmap_layout.h',
                    asm, folder / 'fd.i'], check=True)
    for shift in (9, 10):
        obj = folder / f'fd{shift}.o'
        subprocess.run(['nasm', '-f', 'elf32', *(['-DFD144'] if shift == 9 else []),
                        folder / 'fd.i', '-o', obj], check=True)
        yield shift, obj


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
    public = 638 * 1024  # docs/02_memory.md §2-1
    if read_max_image_size('boot/boot_defs.h') != public:
        raise Failure('PC-98 public image limit')
    symbols = subprocess.check_output(['nm', 'boot/loader_hdd.elf'], text=True)
    limit = next(int(line.split()[0], 16) for line in symbols.splitlines()
                 if line.endswith(' hdd_image_limit'))
    if limit != min(public, budget) or budget != free + ((len(image)+cluster-1)//cluster)*cluster - BOOT_FD_RESERVE:
        raise Failure('linked 2HD budget')
    for contents, sector in ((files, 1024), (files144, 512)):
        length = len(contents['/LOADER.BIN'])
        if not 0 < (length + sector - 1) // sector * sector <= 0x10000 - 0x8000:
            raise Failure('FD loader overlaps FD transfer window')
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
        verify_media_boundary(folder, budget, cluster, public, fixture)
        verify_public_limit(folder, public, layout_macros.get('LAYOUT_KERNEL_LOAD_ADDR'))
        asm = folder/'loader.o'
        helper = folder/'a20.o'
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
        executables = []
        for shift, fd_obj in fd_objects(folder):
            exe = folder / f'loader{shift}'
            executables.append(exe)
            subprocess.run(['gcc', '-m32', '-nostdlib', '-no-pie', '-fno-pie', '-fno-stack-protector',
                            '-ffreestanding', '-Os', '-ffunction-sections', '-Wl,--gc-sections', *layout, '-I.', '-Iboot', '-Isys/fs', '-Isys/include',
                            '-Isys/platform/pc98', '-include', 'build/out/memmap_layout.h',
                            'tests/support/fixtures/hdd_staging/loader.c', 'boot/ext2_mini.c',
                            *kernel_objects, 'boot/lz4_mini.c', 'boot/vk32_boot.c', 'sys/fs/pc98pt.c', helper,
                            '-Wl,--section-start=.window=0x10000',
                            '-Wl,--section-start=.output=0x100000,--section-start=.high=0x500000',
                            f'-Wl,--defsym=hdd_image_limit={limit}', fd_obj,
                            f'-DFD_SECTOR_SHIFT={shift}', '-o', exe], check=True)
        cases = [(511, ''), (1000, ''), (len(image), 'product')]
        cases += [(end + delta, '') for end in dict.fromkeys((65536, 508 * 1024, 9 * 65536, limit, public))
                  for delta in (-1, 0, 1)]
        # A fault beyond the linked limit would stop at the size gate instead.
        cases += [(size, fault) for size in (1000, min(529 * 1024, limit))
                  for fault in ('short', 'crc', 'range', 'entry-crc', 'alias', 'reclose')]
        reference_pages = None
        for size, fault in cases:
            if fault == 'product':
                data = image
                header, = struct.unpack_from('<I', image, 4)
                crc, = struct.unpack_from('<I', image, header-4)
            else:
                data, crc = padded(image if len(image) <= size else fixture, size, fault)
            disk = disk_image(data, fault == 'short')
            rc, copied, selected, close = 0, size, 0, 0
            if size > limit:
                rc, copied, selected = -6, 0, limit
            elif fault in ('alias', 'reclose'):
                close = 1 if fault == 'alias' else (size+1023)//1024
                rc, copied, selected = -6, (close-1)*1024, limit
            elif fault == 'short':
                rc, copied = -3, ((size-1)//1024)*1024
            elif fault in ('crc', 'range', 'entry-crc'):
                rc = -5
            message = {0: 0, -3: 3}.get(rc)
            if rc == -6:
                message = 2 if close else 1
            if rc == -5:
                message = {'crc': 4, 'range': 5, 'entry-crc': 6}[fault]
            params = struct.pack('<8I', len(disk), size, crc, close, copied,
                                 rc & 0xffffffff, selected, message)
            for exe in executables:
                result = subprocess.run(['qemu-i386', exe], input=params+disk, capture_output=True, timeout=30)
                if result.returncode == 25:
                    raise Failure(f'FD VK32 input outside staging: {exe.name} {size=}')
                if result.returncode == 26:
                    raise Failure(f'HDD RAM gate rejected valid image at 0x401=0x78: {size=}')
                if result.returncode:
                    raise Failure(f'HDD boundary or copy: {exe.name} {size=} {fault=} rc={result.returncode}')
                if not rc:
                    pages, = struct.unpack('<I', result.stdout)
                    if reference_pages is None:
                        reference_pages = pages
                    if pages != reference_pages:
                        raise Failure(f'free page count differs: {size=} {pages=} {reference_pages=}')
        print(f'{reference_pages=} at 12 MiB; {len(cases)} HDD and FD (2HD, 144) cases passed, {budget=} {free=}')


if __name__ == '__main__':
    main(build, verify)
