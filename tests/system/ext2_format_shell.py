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
from tests.support.ppc_fixture import shell_root
from tests.support.media import Failure, PPC_MAKE, make
from tests.support.ppc_vm import guest

ROOT_START = 64 + 16384
PROMPT = "OS32:/$"
# ppc_gui_product runs shared.commands("gui") against a second disposable
# disk from the installed desktop and uses compare() below on the entire image.
MORE_CASES = ("long", "empty", "broken", "tiny", "busy", "spelling")


def create_disk(path, case, seed, *, length=None):
    if length is None:
        length = shared.LENGTH.get(case, shared.LENGTH["short"])
    capacity = ROOT_START + length + 32
    with path.open("xb") as disk:
        disk.truncate(capacity * 512)
        disk.write(struct.pack(">2sHI", b"ER", 512, capacity))
        entries = [(1, 63, b"Apple_partition_map"), (64, 16384, b"Apple_HFS"),
                   (ROOT_START, capacity if case == "broken" else length, b"Apple_UNIX_SVR2")]
        if case == "empty":
            entries.pop()  # Valid APM without an approved root partition.
        for index, (start, count, kind) in enumerate(entries, 1):
            sector = bytearray(512)
            struct.pack_into(">2s2xIII", sector, 0, b"PM", len(entries), start, count)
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


def create_seed(folder, program=None):
    files = folder / "files"
    files.mkdir()
    if program is not None:
        (files / program.name).write_bytes(program.read_bytes())
    (files / "old.txt").write_text(shared.OLD + "\n")
    seed = folder / "seed.ext2"
    subprocess.run(["mke2fs", "-q", "-t", "ext2", "-F", "-b", "1024", "-I", "128",
                    "-O", "none,filetype", "-d", files, seed, "1200"], check=True)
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


def command(vm, line, expected, *, confirm=None):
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
    if confirm:
        while confirm not in screen(vm, deadline):
            time.sleep(.1)
        vm.keys("yes\n", deadline)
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
    manifest = shell_root()
    manifest["/loop.img"] = str(backing)
    template = folder / "manifest.json"
    if not template.exists():
        template.write_text(json.dumps(manifest))
    # The mutation driver restores the source and its original timestamp.
    # Recompile both providers, including the restored one, on every pass.
    make(*PPC_MAKE, "-W", "sys/fs/ext2/ext2_fmt.c",
         "-W", "sys/platform/powermac/loop_boot.c", "IMAGE=powermac", f"KB_OUT={folder}", f"ROOT_MANIFEST={template}", "private-iso")
    return folder / "boot.iso"


def wait_shell(vm):
    vm.wait(lambda out: None if "Loading /sys/shell.bin" in out else "resident shell")
    while not screen(vm, vm.deadline).endswith(PROMPT):
        if vm.word("rshell_active", 0, vm.deadline):
            vm.key("esc", (), vm.deadline)
        time.sleep(.2)


def prepare_mounted(vm, unit, mountpoint):
    for row in shared.commands("prepare-mounted", unit=unit, mountpoint=mountpoint):
        command(vm, *row)


def snapshot(disk, destination):
    subprocess.run(["cp", "--sparse=always", disk, destination], check=True)


def exercise(iso, directory, case, seed):
    directory.mkdir(parents=True)
    media = seed.parent / case
    media.mkdir()
    original = media / "before.raw"
    create_disk(original, case, seed)
    disk = media / "hd0.raw"
    subprocess.run(["cp", "--sparse=always", original, disk], check=True)
    devices = ["-icount", "shift=auto", "-nic", "none", "-usb", "-device", "usb-kbd", "-drive",
               f"if=ide,index=0,format=raw,cache=writethrough,file={disk}"]
    if case == "spelling":
        # Keep the input echo and the synopsis visible after format prints its full manual.
        devices.extend(["-g", "1280x1024x8"])
    with guest(iso, "7450", directory, devices=devices, deadline=time.monotonic()+240) as vm:
        wait_shell(vm)
        if case not in ("tiny", "broken", "empty", "spelling"):
            command(vm, "umount /hd0", ())
        mounted = case == "long"
        if mounted or case == "busy":
            prepare_mounted(vm, 0, "/hd0")
            if case == "busy":
                snapshot(disk, original)
        for line, expected in shared.commands("short" if case == "explicit" else case,
                                              mounted=mounted, explicit=case == "explicit"):
            command(vm, line, expected)
    compare(original, disk, case)


def prepare_unit_media(folder, iso, seed):
    """Prepare pristine drives, including a bootable product root on hd1."""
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
                    "-O", "none,filetype", "-d", root, fs, str(length // 2)], check=True)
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


def exercise_units(iso, media, scenario):
    directory = Path("evidence/7450") / scenario
    devices = ["-icount", "shift=auto", "-nic", "none", "-usb", "-device", "usb-kbd"]
    disks = []
    for unit in range(2):
        original = media / f"hd{unit}.raw"
        disk = media.parent / f"{scenario}-hd{unit}.raw"
        subprocess.run(["cp", "--sparse=always", original, disk], check=True)
        disks.append((original, disk))
        devices.extend(["-drive", f"if=ide,index={unit},format=raw,cache=writethrough,file={disk}"])
    boot_hd1 = scenario == "hd1-root"
    if boot_hd1:
        devices.extend(["-prom-env", r"boot-device=/pci@f2000000/mac-io@c/ata-3@20000/disk@1:2,\LOADER.ELF"])
    with guest(iso, "7450", directory, devices=devices, deadline=time.monotonic()+240) as vm:
        if boot_hd1:
            vm.elf = iso.parent / "hdd/PRODUCT.ELF"
        wait_shell(vm)
        if scenario == "hd0-mounted":
            command(vm, "umount /hd1", ())
            original = media.parent / "hd0-mounted-before.raw"
            snapshot(disks[0][1], original)
            disks[0] = (original, disks[0][1])
            for row in shared.commands("busy"):
                command(vm, *row)
            rows = shared.commands("short", unit=1, mountpoint="/hd1")
        elif scenario == "hd1-alias":
            command(vm, "umount /hd1", ())
            prepare_mounted(vm, 1, "/alias")
            original = media.parent / "alias-before.raw"
            snapshot(disks[1][1], original)
            disks[1] = (original, disks[1][1])
            rows = shared.commands("busy", unit=1, mountpoint="/alias")
        else:
            # The HDD boot has saved /var/log/boot.log on its own root.
            original = media.parent / "hd1-root-before.raw"
            snapshot(disks[1][1], original)
            disks[1] = (original, disks[1][1])
            for row in shared.commands("busy", unit=1, mountpoint="/"):
                command(vm, *row)
            command(vm, "umount /hd0", ())
            rows = shared.commands("short")
        for row in rows:
            command(vm, *row)
    compare(*disks[0], "short" if boot_hd1 else "busy")
    compare(*disks[1], "long" if scenario == "hd0-mounted" else "busy")


def verify(more):
    folder = Path(os.environ["OS32_VERIFY_OUT"]).resolve()
    product_dir = Path("build/out/ext2-format-shell").resolve()
    product_dir.mkdir(parents=True, exist_ok=True)
    iso = product(product_dir)
    seed = create_seed(folder)
    if more:
        verify_more(folder, iso, seed)
        return
    # Both default and explicit requests exceed this root. Record both outcomes
    # so a broken cap cannot hide the explicit 4000-sector observation.
    failures = []
    for case in ("short", "explicit"):
        print(f"mac99/7450 {case}", flush=True)
        try:
            exercise(iso, Path("evidence/7450") / case, case, seed)
        except (Failure, ValueError) as exc:
            failures.append(f"{case}: {exc}")
    if failures:
        raise Failure("\n".join(failures))
    print("mac99/7450 groups", flush=True)
    exercise(iso, Path("evidence/7450/groups"), "groups", seed)


def verify_more(folder, iso, seed):
    prepare_unit_media(folder / "unit-media", iso, seed)
    for case in MORE_CASES:
        print(f"mac99/7450 {case}", flush=True)
        exercise(iso, Path("evidence/7450") / case, case, seed)
    for scenario in ("hd0-mounted", "hd1-alias", "hd1-root"):
        print(f"mac99/7450 {scenario}", flush=True)
        exercise_units(iso, folder / "unit-media", scenario)


def main(*, more=False):
    if sys.argv[2] == "verify":
        try:
            verify(more)
        except (Failure, ValueError) as exc:
            sys.exit(str(exc))
        except (OSError, subprocess.CalledProcessError) as exc:
            print(exc)
            sys.exit(2)


if __name__ == "__main__":
    main()
