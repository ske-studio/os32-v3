"""N4 §5. Run with two complete distribution trees and an empty evidence dir."""
import argparse
from contextlib import contextmanager
from pathlib import Path
import re
import shutil
import subprocess
import sys
import time
import zlib

sys.path.insert(0, str(Path(__file__).resolve().parents[3]))
from tests.support.ppc_sndl_root import product_disk
from tests.support.ppc_hdd_install import (Elf, Failure, PROMPT, bulk, confirm_install,
    disk_drive, exit_status, guest, network, observe, peer)


def offline(output):
    """Check both entry paths without a LAN peer or an installation CD."""
    product = Path("build/out/ppc-powermac")
    kernel = product / "hdd/PRODUCT.ELF"
    crc = zlib.crc32(kernel.read_bytes())
    disk = product_disk(product, output, {"/sbin/hsync.bin": product / "user/system/hsync.bin"})
    for kind in (1, 2):
        if kind == 2:
            # debugfs may leave all-zero ELF pages sparse. Match a guest copy.
            root = output / "ext2"
            last = (kernel.stat().st_size - 1) // 1024
            for line in (f"write {kernel} /boot/vmkernel.elf",
                         f"fallocate /boot/vmkernel.elf 0 {last}"):
                subprocess.run(["debugfs", "-w", "-R", line, root], check=True)
            with disk.open("r+b") as image:
                image.seek(16448 * 512)
                image.write(root.read_bytes())
        for cpu, machine in (("7450", "mac99"), ("7400", "mac99,via=pmu")):
            deadline = time.monotonic() + 150
            with guest(None, cpu, output / f"{cpu}-{kind}", machine=machine,
                       devices=[*disk_drive(disk), "-nic", "none", "-usb", "-device", "usb-kbd"],
                       deadline=deadline, boot_device=r"hd:2,\LOADER.ELF", elf=kernel) as vm:
                vm.wait(lambda log: None if "Loading /sys/shell.bin" in log else "shell")
                if vm.word("pm_product_handoff", 12, deadline) != kind:
                    raise Failure("wrong HDD handoff")
                observe(vm, "prompt", lambda s: s.endswith(PROMPT))
                vm.keys("ver\n", deadline)
                display = observe(vm, "ver", lambda s: "PowerMac OS32" in s and s.endswith(PROMPT))
                if (f"image crc: {crc:08x}" in display.lower()) != (kind == 2):
                    raise Failure(f"unexpected ver CRC: {display}")
                print(cpu, kind, "ver OK", flush=True)


def ready(op):
    op.wait(lambda: op.operator.ready and op.operator.ready["mode"] == "cui",
            op.vm.deadline, "missing cui READY")


def run(op, line, label, *expected, fail=False):
    ready(op)
    addr, port = op.socket.listener.getsockname()
    argv = [sys.executable, "-B", "tools/rshell.py", "--endpoint", f"{addr}:{port}",
            "--transport", "lan", "--timeout", "240", "--status", "cmd", line]
    path = op.vm.directory / (label + ".stdout")
    with path.open("wb") as out, subprocess.Popen(argv, stdout=out) as proc:
        try:
            op.wait(lambda: proc.poll() is not None, op.vm.deadline, line)
        finally:
            if proc.poll() is None:
                proc.kill()
    rc, data = proc.returncode, path.read_bytes()
    print(label, line, rc, flush=True)
    if rc != int(fail) or any(s not in data for s in expected):
        raise Failure(f"{line}: rc={rc} {data!r}")
    return data


def switch(op, tree):
    op.root = tree
    op.restart()
    ready(op)


def reboot(op):
    vm = op.vm
    with (vm.directory / "qmp.log").open() as log:
        log.seek(0, 2)
        observe(vm, "foreground", lambda s: s.endswith(PROMPT), op)
        vm.keys("reboot\n", vm.deadline)
        op.wait(lambda: '"event": "RESET"' in log.read(), vm.deadline, "missing RESET")


def verify_version(op, tree):
    image = (tree / "boot/vmkernel.elf").read_bytes()
    pair = Elf(image, "ppc-powermac").symbol("pm_distribution_pair")["value"]
    log = (op.vm.directory / "boot-serial.log").read_text(errors="replace")
    if f"[gem] module rc=0 pair={pair:08x}" not in log.lower():
        raise Failure("missing matching gem module")
    commit = re.search(rb"(?m)^build=(.+)$", (tree / ".deploy/manifest.txt").read_bytes())[1]
    data = run(op, "ver", "version", b"Commit: " + commit)
    if f"image crc: {zlib.crc32(image):08x}".encode() not in data.lower():
        raise Failure(f"wrong boot image {data!r}")


def interrupt(op):
    # Drop the file service on the second distinct module open. Leave the
    # independent operator channel up so it can return the guest exit status.
    original = op.agent._on_bulk
    opened = set()

    def receive(code, flags, rid, seq, ack, payload):
        if code == bulk.S_OPEN and payload[0] == bulk.FILE_R and payload.endswith(b".mod"):
            opened.add(payload[2:])
        if len(opened) >= 2:
            op.agent.file_root = None
            return
        original(code, flags, rid, seq, ack, payload)

    op.agent._on_bulk = receive
    data = run(op, "hsync boot", "cut", b"reason=boot_incomplete", fail=True)
    if len(opened) < 2 or not re.search(rb"UPDATE /boot/[^ ]+\.mod ", data):
        raise Failure(f"did not interrupt after module publication: {data!r}")
    switch(op, op.root)


def exercise(args, cpu, machine):
    work = args.output / cpu
    work.mkdir(parents=True)
    disk = work / "hdd.raw"
    with disk.open("xb") as image:
        image.truncate(256 * 1024**2)

    @contextmanager
    def boot(label, tree, cd=False):
        options = dict(boot_file=r"PPC\LOADER.ELF", elf=args.cd_elf) if cd else dict(
            boot_device=r"hd:2,\LOADER.ELF", elf=tree / "boot/vmkernel.elf")
        with network(icount=False) as (io, devices), guest(
                args.iso if cd else None, cpu, work / label, machine=machine,
                devices=[*devices, *disk_drive(disk)], allow_reboot=True,
                deadline=time.monotonic() + 900, **options) as vm:
            vm.network = io
            with peer(vm, tree) as op:
                ready(op)
                yield op
                reboot(op)

    def install(label, replace):
        root = work / (label + "-files")
        root.mkdir()
        if replace:
            shutil.copyfile(args.iso, root / "install.iso")
        with boot(label, root, True) as op:
            if replace:
                run(op, "losetup /host/install.iso 0", "loop")
                run(op, "umount /cd0", "unmount")
                run(op, "mount /cd0 lo0 iso9660", "mount")
            run(op, "ls /cd0/PPC", "packages", b"BOOT.PKG")
            observe(op.vm, "foreground", lambda s: s.endswith(PROMPT), op)
            confirm_install(op.vm, op, replace, False, "2")  # an OS32 map is reused without ERASE
            observe(op.vm, "complete", lambda s: "=== Installation Complete ===" in s
                    and s.endswith(PROMPT), op)
            exit_status(op.vm, op, 0)

    a, b = args.a, args.b
    install("install", False)
    with boot("initial", a) as op:
        if op.vm.word("pm_product_handoff", 12, op.vm.deadline) != 1:
            raise Failure("initial boot did not select HFS")
        run(op, "ver", "hfs")
        switch(op, b)
        run(op, "hsync -n boot", "plan", b"PLAN /boot/vmkernel.elf")
        run(op, "hsync boot", "update", b"UPDATE /boot/vmkernel.elf")
        run(op, "hsync boot", "same", b"errors=0")
        switch(op, a)
        run(op, "hsync boot", "different", b"reason=boot_image_unknown", fail=True)
    with boot("updated", b) as op:
        verify_version(op, b)
        run(op, "hsync", "full", b"errors=0")
        run(op, "hsync sys", "sys", b"errors=0")
    with boot("services", b) as op:
        verify_version(op, b)
        run(op, "ver", "services", b"SERVICES_READY")
        run(op, "mem", "mem")
        switch(op, a)
        interrupt(op)
        run(op, "hsync boot", "retry", b"BACKUP ", b"errors=0")
        run(op, "hsync boot", "repeat", b"errors=0")
        switch(op, b)
        rejected = run(op, "hsync boot", "nonbooted", b"reason=not_booted_image", fail=True)
        if b"UPDATE /boot/" in rejected:
            raise Failure("published files before rejecting a nonbooted image")
    with boot("restored", a) as op:
        verify_version(op, a)
        switch(op, args.pc98)
        run(op, "hsync -n boot", "foreign", b"reason=machine_mismatch; 0 files written", fail=True)
    install("reinstall", True)
    with boot("reinstalled", a) as op:
        run(op, "ver", "hfs")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--offline", action="store_true")
    parser.add_argument("--output", type=Path, required=True)
    for name in ("iso", "a", "b", "pc98"):
        parser.add_argument("--" + name, type=Path)
    parser.add_argument("--cd-elf", type=Path,
                        default=Path("build/out/ppc-powermac-physical/PPCKERN.ELF"))
    args = parser.parse_args()
    if args.output.exists():
        parser.error("use a new output directory")
    if args.offline:
        return offline(args.output)
    if not all((args.iso, args.a, args.b, args.pc98)):
        parser.error("LAN acceptance requires --iso, --a, --b and --pc98")
    if (args.a / "boot/vmkernel.elf").read_bytes() == (args.b / "boot/vmkernel.elf").read_bytes():
        parser.error("A and B must be distinct")
    for cpu, machine in (("7450", "mac99"), ("7400", "mac99,via=pmu")):
        exercise(args, cpu, machine)


if __name__ == "__main__":
    main()
