"""Run the guest command with host file operations."""
from pathlib import Path
import subprocess
import sys
import tempfile

import lz4.block
import lz4.frame

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.media import Failure, main

HOST = """
#include <stdio.h>
#define main command
#include "userland/system/lz4.c"
#undef main

static FILE *file;
static int open_file(const char *path, int mode)
{
    file = fopen(path, mode == KAPI_O_RDONLY ? "rb" : "wb");
    return file ? 1 : -1;
}
static int stat_file(int fd, OS32_Stat *st)
{
    fseek(file, 0, SEEK_END);
    st->st_size = ftell(file);
    rewind(file);
    return 0;
}
static int read_file(int fd, void *p, u32 n) { return fread(p, 1, n, file); }
static int write_file(int fd, const void *p, u32 n) { return fwrite(p, 1, n, file); }
static void close_file(int fd) { fclose(file); }
static void quiet(u8 attr, const char *fmt, ...) {}
int main(int argc, char **argv)
{
    KernelAPI api = { .sys_open = open_file, .sys_fstat = stat_file,
        .sys_read = read_file, .sys_write = write_file, .sys_close = close_file,
        .kprintf = quiet };
    return command(argc, argv, &api);
}
"""


def verify(config):
    data = Path("LICENSES/newlib.txt").read_bytes()
    with tempfile.TemporaryDirectory() as directory:
        base = Path(directory)
        exe = base / "lz4"
        subprocess.run(["gcc", "-O0", "-Wno-attributes", "-I.", "-Ilib", "-Isys/include",
                        "-Isdk/include", "-Isdk/include/os32", "-x", "c", "-", "lib/lz4.c",
                        "-o", exe], input=HOST, text=True, check=True)
        for kind, packed in (("frame", lz4.frame.compress(data, block_linked=False)),
                             ("legacy", lz4.block.compress(data))):
            source = base / kind
            output = source.with_suffix(".txt")
            source.write_bytes(packed)
            result = subprocess.run([exe, "d", source, output])
            if result.returncode or output.read_bytes() != data:
                raise Failure(f"{kind} decode failed")


if __name__ == "__main__":
    main(lambda config: None, verify)
