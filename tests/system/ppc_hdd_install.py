"""期待の出所: PPC_HDD_INSTALL_DESIGN §4・§6 F3/F4。空 HDD に導入し、その HDD 単独で起動する。"""
from pathlib import Path
import hashlib
import re
import struct
import sys
import tempfile
import time

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.infra.ppc_install_media import FD, build, extract, files
from tests.support.media import Failure, PPC_MAKE, main, make, ppc_output
from tests.support.ppc_peer import network, peer
from tests.support.ppc_vm import guest
from tests.system.ext2_format_shell import PROMPT, screen
from tests.system.ppc_product_rshell import command
from mkmod import Elf
from host_image import SFS_T_BOPEN, SFS_T_BREAD


def observe(vm, label, predicate, op=None):
    vm.record("wait", label)
    while True:
        display = screen(vm, vm.deadline)
        (vm.directory / (label + ".txt")).write_text(display)
        if "sh: input policy error" in display:
            raise Failure(f"{vm.directory}/{label}: {display.splitlines()[-1]}")
        if predicate(display):
            return display
        if label in ("prompt", "foreground") and vm.word("rshell_active", 0, vm.deadline):
            vm.key("esc", (), vm.deadline)
        if op:
            until = time.monotonic() + .5
            while time.monotonic() < until:
                op.pump()
                time.sleep(.001)
        else:
            time.sleep(.2)


def install(cpu, machine, directory, drive, iso):
    deadline = time.monotonic() + 900
    with network(icount=False) as (io, devices), guest(
            FD / "fd.iso", cpu, directory, devices=[*devices, *drive],
            machine=machine, boot_file="LOADER.ELF", allow_reboot=True, deadline=deadline) as vm:
        vm.network = io
        with peer(vm, directory, iso) as op:
            store = op.agent._sfs_backend().adapter.image
            dispatch = store.dispatch
            operations = set()

            def track(sid, opcode, payload):
                reply = dispatch(sid, opcode, payload)
                if reply[:4] == bytes(4) and opcode in (SFS_T_BOPEN, SFS_T_BREAD):
                    if opcode not in operations:
                        vm.record("netcd", "BOPEN" if opcode == SFS_T_BOPEN else "BREAD")
                    operations.add(opcode)
                return reply

            store.dispatch = track
            op.wait(lambda: op.operator.ready, deadline, "missing FD READY")
            for line, label in [("ver", "ver"), ("mount /cd0 cd0 iso9660", "mount"),
                                ("ls /cd0", "packages")]:
                rc, data = command(op, line, directory, label)
                if rc or (label == "ver" and b"FD loader)" not in data):
                    raise Failure(f"FD {line}: {data!r}")
                if label == "packages" and not {"BOOT.PKG", "MINIMAL.PKG"} <= set(data.decode().upper().split()):
                    raise Failure("missing packages on /cd0")
            if operations != {SFS_T_BOPEN, SFS_T_BREAD}:
                raise Failure("missing install alias block traffic")
            if "KBOOT FD resident=" not in (directory / "boot-serial.log").read_text(errors="replace"):
                raise Failure("missing FD loader boot")
            observe(vm, "foreground", lambda s: s.endswith(PROMPT), op)
            vm.keys("cdinst\n", deadline)
            observe(vm, "select", lambda s: s.endswith("Select [0-3]:"), op)
            vm.keys("1", deadline)
            observe(vm, "target", lambda s: "IDE 0: new APM" in s and s.endswith("Continue? [y/N]:"), op)
            vm.keys("y", deadline)
            observe(vm, "complete", lambda s: "=== Installation Complete ===" in s
                    and "Syncing filesystem... OK" in s and s.endswith(PROMPT), op)
            vm.keys("echo ", deadline)
            vm.key("4", ("shift",), deadline)
            vm.key("slash", ("shift",), deadline)
            observe(vm, "status-input", lambda s: s.endswith(PROMPT + " echo $?"), op)
            vm.keys("\n", deadline)
            observe(vm, "status", lambda s: s.endswith("echo $?\n0\n" + PROMPT), op)
            monitor = directory / "qmp.log"
            with monitor.open() as log:
                log.seek(0, 2)
                vm.keys("reboot\n", deadline)
                op.wait(lambda: '"event": "RESET"' in log.read(), deadline, "missing guest RESET")


def installed(disk, product):
    with disk.open("rb") as image:
        header = image.read(512)
        if struct.unpack_from(">2sHI", header) != (b"ER", 512, disk.stat().st_size // 512):
            raise Failure("invalid installed DDR")
        parts = []
        for kind in (b"Apple_partition_map", b"Apple_HFS", b"Apple_UNIX_SVR2"):
            block = image.read(512)
            if (block[:2] != b"PM" or block[48:80].rstrip(b"\0") != kind
                    or struct.unpack_from(">I", block, 4)[0] != 3):
                raise Failure("invalid installed APM")
            parts.append(struct.unpack_from(">II", block, 8))
        (hfs, sectors), (root, length) = parts[1:]
        if (parts[:2] != [(1, 63), (64, 16384)] or root != hfs + sectors
                or not 0 < length <= disk.stat().st_size // 512 - root):
            raise Failure("invalid installed partition extents")
        image.seek(root * 512 + 1024 + 56)
        if image.read(2) != b'\x53\xef':
            raise Failure("missing installed ext2 superblock")
        image.seek(hfs * 512)
        volume = image.read(sectors * 512)
        if volume[1024:1026] != b"BD":
            raise Failure("missing installed HFS")
        expected = struct.pack(">5I", 2, 3, root, length, 3)
        template = (product / "hdd/BOOT.HFS").read_bytes()
        offsets = {}
        for file, field in [("LOADER.ELF", 0), ("PRODUCT.ELF", 4)]:
            data = (product / "hdd" / file).read_bytes()
            elf = Elf(data, "ppc-powermac")
            sym = elf.symbol("pm_loader_plan" if field == 0 else "pm_expected_plan")
            sec = elf.sections[sym["shndx"]]
            base = template.index(data)
            offset = base + sec["offset"] + sym["value"] - sec["addr"]
            if volume[offset:offset+20] != expected:
                raise Failure(f"{file}: installed plan differs from APM")
            offsets[file] = hfs * 512 + offset + field
        return offsets


class FirmwareTimeout(Failure):
    """The graphical firmware may have stopped before the kernel enabled serial."""


def diagnose_firmware(cpu, machine, directory, drive, product):
    # A serial OF stdout exposes loader failures, but cannot provide the
    # framebuffer required by the foreground CUI. Replay only a failed boot.
    with guest(None, cpu, directory, devices=[*drive, "-nic", "none", "-nographic"],
               machine=machine, boot_device=r"hd:2,\LOADER.ELF", elf=product / "hdd/PRODUCT.ELF",
               deadline=time.monotonic() + 60) as vm:
        def stopped(serial):
            for error in ("invalid HDD plan", "HDD root partition number mismatch"):
                if error in serial:
                    raise Failure(error)
            return None if "Loading /sys/shell.bin" in serial else "OF diagnostic"
        vm.wait(stopped)


def product_shell(cpu, machine, directory, drive, product, motd):
    deadline = time.monotonic() + 150
    devices = [*drive, "-nic", "none", "-usb", "-device", "usb-kbd"]
    boot = dict(machine=machine, boot_device=r"hd:2,\LOADER.ELF", elf=product / "hdd/PRODUCT.ELF")
    with guest(None, cpu, directory, devices=devices, deadline=deadline, **boot) as vm:
        def startup(serial):
            if "ext2_mount rc=" in serial:
                raise Failure("ext2_mount rc=" + serial.split("ext2_mount rc=")[1].splitlines()[0])
            return None if "Loading /sys/shell.bin" in serial else "HDD product shell"

        try:
            vm.wait(startup)
        except TimeoutError as exc:
            raise FirmwareTimeout("HDD product shell did not start") from exc
        if vm.word("pm_product_handoff", 12, deadline) != 1 or vm.word("pm_root_unit", 0, deadline) != 0:
            raise Failure("missing HDD loader handoff to hd0 product")
        observe(vm, "prompt", lambda s: s.endswith(PROMPT))
        for line, label in [("ver", "ver"), ("ls", "ls"), ("cat /etc/motd", "motd"),
                            ("umount /hd0", "hd0")]:
            echo = PROMPT + " " + line
            vm.keys(line, deadline)
            observe(vm, label + "-input", lambda s: s.endswith(echo))
            vm.keys("\n", deadline)
            display = observe(vm, label, lambda s: echo + "\n" in s and s.endswith(PROMPT))
            output = display.rsplit(echo + "\n", 1)[1].removesuffix(PROMPT)
            if label == "ver":
                pvr = "000c" if cpu == "7400" else "8000"
                if ("FD loader" in output or "PowerMac OS32" not in output
                        or not re.search("PVR=" + pvr + "[0-9a-f]{4}", output, re.I)):
                    raise Failure("wrong HDD product version or CPU")
            if label == "ls" and not {"etc/", "db/", "sys/"} <= set(output.lower().split()):
                raise Failure("missing installed directories")
            if label == "motd" and output.encode() != motd:
                raise Failure("installed /etc/motd differs from product")
            if label == "hd0" and "umount: /hd0: not mounted" not in output:
                raise Failure("unexpected second /hd0 mount")


def verify(config):
    make(*PPC_MAKE, f"IMAGE={config}", "install-fixture")
    product = ppc_output(config)
    iso = product / "netcd/install.iso"
    for medium in (FD / "fd.iso", FD / "root.iso"):
        if any(name.endswith(".pkg") for name in files(medium)):
            raise Failure("package present on physical FD")
    root = product / "root.iso"
    motd = extract(root, files(root)["/etc/motd"])
    if not motd:
        raise Failure("empty reference /etc/motd")
    for cpu, machine in (("7400", "mac99,via=pmu"), ("7450", "mac99")):
        base = Path("evidence") / cpu
        base.mkdir(parents=True, exist_ok=True)
        directory = Path(tempfile.mkdtemp(dir=base))
        disk = directory / "hdd.raw"
        with disk.open("xb") as image:
            image.truncate(128 * 1024**2)
        drive = ["-drive", f"file={disk},format=raw,if=ide,index=0"]
        for medium in (iso, FD / "fd.iso"):
            print(cpu, medium, hashlib.sha256(medium.read_bytes()).hexdigest(), flush=True)
        install(cpu, machine, directory / "fd", drive, iso.resolve())
        plan_fields = installed(disk, product)
        print(cpu, "installed plan offsets", plan_fields, flush=True)
        try:
            product_shell(cpu, machine, directory / "hdd", drive, product, motd)
        except FirmwareTimeout:
            diagnose_firmware(cpu, machine, directory / "firmware", drive, product)
            raise


if __name__ == "__main__":
    main(build, verify)
