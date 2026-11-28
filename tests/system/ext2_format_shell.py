"""Exercise the shared format transcript on a disposable mac99 IDE disk."""
import json
import os
from pathlib import Path
import shutil
import struct
import subprocess
import sys
import time
import zlib

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support import ext2_format_shell as shared
from tests.support.media import Failure, PPC_MAKE, make
from tests.support.ppc_vm import guest

ROOT_START = 64 + 16384
PROMPT = "OS32:/$"
# "gui" is out of scope until the PowerMac product root has a GUI terminal
# (ARCH_COMPAT_CONTRACT §9; os32pm 2026-11-28). PC-98 runs it in the mainline ledger.
CASES = ("short", "long", "explicit", "groups", "empty", "broken", "tiny",
         "busy", "spelling")


def create_disk(path, case, seed, *, length=None):
    if length is None:
        length = shared.LENGTH.get(case, shared.LENGTH["short"])
    capacity = ROOT_START + length + 32
    with path.open("xb") as disk:
        disk.truncate(capacity * 512)
        if case != "empty":
            disk.write(struct.pack(">2sHI", b"ER", 512, capacity))
            entries = [(1, 63, b"Apple_partition_map"), (64, 16384, b"Apple_HFS"),
                       (ROOT_START, capacity if case == "broken" else length, b"Apple_UNIX_SVR2")]
            for index, (start, count, kind) in enumerate(entries, 1):
                sector = bytearray(512)
                struct.pack_into(">2s2xIII", sector, 0, b"PM", 3, start, count)
                sector[48:48+len(kind)] = kind
                struct.pack_into(">II", sector, 84, count, 0x33)
                disk.seek(index * 512)
                disk.write(sector)
        for lba in (ROOT_START - 1, ROOT_START + length):
            disk.seek(lba * 512)
            disk.write(b'\xa5' * 512)
        if case not in ("tiny", "broken", "empty"):
            disk.seek(ROOT_START * 512)
            with seed.open("rb") as source:
                shutil.copyfileobj(source, disk)


def create_seed(folder):
    files = folder / "files"
    files.mkdir()
    (files / "old.txt").write_text(shared.OLD + "\n")
    seed = folder / "seed.ext2"
    subprocess.run(["mke2fs", "-q", "-t", "ext2", "-F", "-b", "1024", "-I", "128",
                    "-O", "none", "-d", files, seed, "1200"], check=True)
    return seed


def compare(before, after, case):
    size = before.stat().st_size
    if after.stat().st_size != size:
        raise Failure("image size changed")
    with before.open("rb") as original, after.open("rb") as disk:
        if case in shared.REJECTION or case == "spelling":
            shared.compare_region(original, disk, 0, size)
            return
        blocks = {"short": 1200, "explicit": 1200, "long": 1440,
                  "groups": shared.GROUP_LIMIT // 2}[case]
        base = ROOT_START * 512
        shared.compare_region(original, disk, 0, base)
        shared.compare_region(original, disk, base + blocks * 1024, size)
        disk.seek(base + 1024)
        sb = disk.read(1024)
        if struct.unpack_from("<I", sb, 4)[0] != blocks or sb[56:58] != b'\x53\xef':
            raise Failure(f"{case}: expected ext2 with {blocks} blocks")


def screen(vm, deadline):
    return "\n".join(row.rstrip(" \x00") for row in vm.screen(deadline).splitlines()).rstrip()


def command(vm, line, expected):
    # Observe the complete edit line before Enter, so a repeated command
    # cannot match an older echo and prompt still visible in scrollback.
    deadline = min(vm.deadline, time.monotonic() + 90)
    parts = line.split(">")
    vm.keys(parts[0], deadline)
    for part in parts[1:]:
        vm.key("dot", ("shift",), deadline)
        vm.keys(part, deadline)
    echo = PROMPT + " " + line
    while not screen(vm, deadline).endswith(echo):
        time.sleep(.1)
    vm.keys("\n", deadline)
    while True:
        display = screen(vm, deadline)
        _, found, tail = display.rpartition(echo + "\n")
        if found and tail.rstrip().endswith(PROMPT):
            break
        time.sleep(.1)
    print(display[display.rindex(echo):], flush=True)
    for token in expected:
        _, found, tail = tail.partition(token)
        if not found:
            raise Failure(f"{line}: missing {token}")


def product(folder):
    backing = folder / "loop.img"
    if not backing.exists():
        backing.write_bytes(bytes(163840))
    manifest = json.loads(Path("build/ppc-ram-root.json").read_text())
    manifest["/loop.img"] = str(backing)
    template = folder / "manifest.json"
    if not template.exists():
        template.write_text(json.dumps(manifest))
    make(*PPC_MAKE, "IMAGE=powermac", f"KB_OUT={folder}", f"ROOT_MANIFEST={template}", "iso")
    return folder / "boot.iso"


def exercise(iso, directory, case, seed):
    directory.mkdir(parents=True)
    media = seed.parent / case
    media.mkdir()
    original = media / "before.raw"
    create_disk(original, case, seed)
    disk = media / "hd0.raw"
    subprocess.run(["cp", "--sparse=always", original, disk], check=True)
    devices = ["-nic", "none", "-usb", "-device", "usb-kbd", "-drive",
               f"if=ide,index=0,format=raw,cache=writethrough,file={disk}"]
    with guest(iso, "7450", directory, devices=devices, deadline=time.monotonic()+240) as vm:
        vm.wait(lambda out: None if "Loading /sys/shell.bin" in out else "resident shell")
        while not screen(vm, vm.deadline).endswith(PROMPT):
            if vm.word("rshell_active", 0, vm.deadline):
                vm.key("esc", (), vm.deadline)
            time.sleep(.2)
        mounted = case == "long"
        if mounted or case == "busy":
            mount = next(row for row in shared.commands("short") if row[0].startswith("mount "))
            command(vm, *mount)
        for line, expected in shared.commands("short" if case == "explicit" else case,
                                              mounted=mounted, explicit=case == "explicit"):
            command(vm, line, expected)
    compare(original, disk, case)


def prepare_unit_media(folder, iso, seed):
    """Media for three scenarios waiting for unit/mountpoint in shared.commands.

    Boot CD with these disks for hd0 mounted while formatting hd1 and hd1
    mounted through an alias. Boot the second disk for root busy on unit 1
    and successful format on idle unit 0.
    """
    folder.mkdir()
    create_disk(folder / "hd0.raw", "short", seed)
    root = folder / "root"
    root.mkdir()
    root_iso = iso.parent / "root.iso"
    listing = subprocess.check_output(["isoinfo", "-i", root_iso, "-f"], text=True)
    for entry in listing.splitlines():
        if entry.endswith(";1"):
            dest = root / entry[1:-2].rstrip(".").lower()
            dest.parent.mkdir(parents=True, exist_ok=True)
            with dest.open("wb") as out:
                subprocess.run(["isoinfo", "-i", root_iso, "-x", entry], stdout=out, check=True)
    (root / "old.txt").write_text(shared.OLD + "\n")
    length = 65536
    fs = folder / "root.ext2"
    subprocess.run(["mke2fs", "-q", "-F", "-t", "ext2", "-b", "1024", "-I", "128",
                    "-O", "none", "-d", root, fs, str(length // 2)], check=True)
    disk = folder / "hd1.raw"
    create_disk(disk, "short", fs, length=length)
    hdd = iso.parent / "hdd"
    volume = bytearray((hdd / "BOOT.HFS").read_bytes())
    desc = (hdd / "PLAN.BIN").read_bytes()
    magic, size, crc, loader, kernel = struct.unpack(">5I", desc)
    if (magic != 0x504d4231 or size != len(volume) or
            zlib.crc32(volume, zlib.crc32(desc[12:])) != crc):
        raise ValueError("invalid boot plan descriptor")
    for offset in (loader, kernel):
        struct.pack_into(">5I", volume, offset, 2, 3, ROOT_START, length, 3)
    with disk.open("r+b") as target:
        target.seek(64 * 512)
        target.write(volume)


def verify():
    folder = Path(os.environ["OS32_VERIFY_OUT"]).resolve()
    # The CI driver mutates loop_boot.c between verify calls in the same tree.
    # Keep product objects so make rebuilds and repackages the changed provider.
    product_dir = Path("build/out/ext2-format-shell").resolve()
    product_dir.mkdir(parents=True, exist_ok=True)
    iso = product(product_dir)
    seed = create_seed(folder)
    prepare_unit_media(folder / "unit-media", iso, seed)
    for case in CASES:
        print(f"mac99/7450 {case}", flush=True)
        exercise(iso, Path("evidence/7450") / case, case, seed)


if __name__ == "__main__":
    if sys.argv[2] == "verify":
        try:
            verify()
        except (Failure, ValueError) as exc:
            sys.exit(str(exc))
        except (OSError, subprocess.CalledProcessError) as exc:
            print(exc)
            sys.exit(2)
