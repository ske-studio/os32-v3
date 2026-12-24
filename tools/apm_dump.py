"""Read 512-byte Apple maps using FreeBSD sys/sys/apm.h struct apm_ent."""
import struct
import sys


def entries(image):
    count = struct.unpack_from(">I", image, 516)[0]
    if not count:
        raise ValueError("empty map")
    for i in range(1, count + 1):
        sig, n, start, length, name, kind = struct.unpack_from(
            ">H2xIII32s32s", image, i * 512)
        if sig != 0x504d or n != count:
            raise ValueError(f"bad entry {i}")
        yield start, length, kind.split(b"\0")[0].decode("ascii"), name.split(b"\0")[0]


if __name__ == "__main__":
    with open(sys.argv[1], "rb") as disk:
        for number, row in enumerate(entries(disk.read(512 * 64)), 1):
            print(number, *row)
