"""Independent FAT16/32 superfloppies for fatx_host (one sector per cluster)."""
import struct


def short(name, cluster, size):
    entry = bytearray(32)
    entry[:11] = name
    struct.pack_into("<HI", entry, 26, cluster, size)
    return entry


def long_name(name, alias):
    checksum = 0
    for byte in alias:
        checksum = (((checksum & 1) << 7) + (checksum >> 1) + byte) & 255
    data = (name + "\0").encode("utf-16le").ljust(26, b"\xff")
    return struct.pack("<B10sBBB12sxx4s", 0x41, data[:10], 15, 0, checksum,
                       data[10:22], data[22:])


def create(image, bits, ss):
    total = 8192 if bits == 16 else 70000
    reserved = 1 if bits == 16 else 32
    fat = (total * (bits // 8) + ss - 1) // ss
    root = (reserved + fat) * ss
    image.truncate(total * ss)
    boot = bytearray(ss)
    boot[:11] = b"\xeb\x58\x90OS32TEST"
    struct.pack_into("<HBHBHHBH", boot, 11, ss, 1, reserved, 1,
                     ss // 32 if bits == 16 else 0, total if bits == 16 else 0,
                     0xf8, fat if bits == 16 else 0)
    if bits == 32:
        struct.pack_into("<II4xIHH", boot, 32, total, fat, 2, 0xffff, 0xffff)
        boot[82:90] = b"FAT32   "
    else:
        boot[54:62] = b"FAT16   "
    boot[510:512] = b"\x55\xaa"
    image.write(boot)
    image.seek(reserved * ss)
    image.write(b"\xf8" + b"\xff" * (5 * (bits // 8) - 1))
    image.seek(root)
    alias = b"LONGNA~1TXT"
    image.write(long_name("Long Name.txt", alias))
    image.write(short(alias, 3, 4))
    image.write(short("東京".encode("cp932").ljust(8) + b"TXT", 4, 3))
    image.write(short(b"HUGE    BIN", 0, 0x80000000))
    image.seek(root + (2 if bits == 16 else 1) * ss)
    image.write(b"long")
    image.seek(ss - 4, 1)
    image.write(b"dos")
    image.flush()
    return root
