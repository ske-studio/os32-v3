"""Run df against a mount table and check the public layout on both targets."""
import os
from pathlib import Path
import subprocess
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.messages import message_include
from tests.support.media import Failure, main


def verify(config):
    layout = """
#include "os32api.h"
#include "os32_kapi_slots.h"
_Static_assert(sizeof(OS32_FsInfo) == 296, "size");
_Static_assert(KAPI_SLOT_SYS_FS_INFO == 348, "slot");
_Static_assert(__builtin_offsetof(KernelAPI, sys_fs_info) == 0x578, "entry");
"""
    for field, offset in zip("size block_size total_blocks free_blocks dev prefix part_start part_sectors".split(),
                             (0, 4, 8, 12, 16, 32, 288, 292)):
        layout += f'_Static_assert(__builtin_offsetof(OS32_FsInfo, {field}) == {offset}, "{field}");\n'
    ppc = config == "core"
    env, cpu = ("PPC_CROSS_DIR", "powerpc") if ppc else ("CROSS_DIR", "i386")
    cc = Path(os.environ[env]) / "bin" / (cpu + "-elf-gcc")
    subprocess.run([cc, "-Isdk/include/os32", "-D__cdecl=", "-x", "c", "-fsyntax-only", "-"],
                   input=layout, text=True, check=True)
    with tempfile.TemporaryDirectory() as tmp:
        exe = Path(tmp) / "df"
        subprocess.run(["gcc", "-I.", "-Iuserland/lib", message_include(tmp), "-D__cdecl=", "-Isdk/include/os32",
                        "tests/support/fixtures/df.c", "-o", exe], check=True)
        rows = subprocess.check_output([exe], text=True).splitlines()
        if rows[:4] != [
                "Filesystem  Size   Used   Free  Use%  Mounted on",
                "hd0         256M   247M     9M   97%  /",
                "fd0         1.2M   0.8M   0.4M   67%  /fd",
                "host           -      -      -     -  /host"]:
            raise Failure(f"wrong df table {rows}")
        if rows[6].split()[0] != "hd0p2":
            raise Failure("partition name missing from df")
        if [line.split()[1] for line in rows[4:]] != ["1023K", "1.0M", "9.9M", "10M"]:
            raise Failure("wrong df units")
        if subprocess.check_output([exe, "-k", "/file"], text=True).splitlines() != [
                "Filesystem 1K-blocks      Used      Free  Use%  Mounted on",
                "hd0           262144    252928      9216   97%  /"]:
            raise Failure("wrong df path")
        missing = subprocess.run([exe, "/missing"], text=True, stdout=subprocess.PIPE)
        if missing.returncode != 1 or missing.stdout != "df: /missing: No such file or directory\n":
            raise Failure("missing path accepted")


if __name__ == "__main__":
    main(lambda config: None, verify)
