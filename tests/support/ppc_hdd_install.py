"""期待の出所: PPC_HDD_INSTALL_DESIGN §3・§4・§6 F3/F4。空 HDD に導入し、その HDD 単独で起動する。"""
from pathlib import Path
import hashlib
import re
import struct
import subprocess
import sys
import tempfile
import time

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.infra.ppc_install_media import FD, build_id, extract, files
from tests.support.media import Failure, PPC_MAKE, make, ppc_output
from tests.support.ppc_peer import network, peer
from tests.support.ppc_vm import guest
from tests.system.ext2_format_shell import PROMPT, screen
from tests.system.ppc_product_rshell import command
from mkmod import Elf
import host_bulk as bulk


def elapsed(cpu, stage, start):
    now = time.monotonic()
    print(f"HDD stage {cpu} {stage}: {now - start:.2f}s", flush=True)
    return now


def observe(vm, label, predicate, op=None):
    vm.record("wait", label)
    while True:
        display = screen(vm, vm.deadline)
        (vm.directory / (label + ".txt")).write_text(display)
        if "sh: input policy error" in display:
            raise Failure(f"{vm.directory}/{label}: {display.splitlines()[-1]}")
        if label in ("sync", "writing") and "INCOMPLETE:" in display and display.endswith(PROMPT):
            raise Failure(f"cdinst interrupted before completion: {display}")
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


def confirm_install(vm, op, existing, erase, choice="3"):
    deadline = vm.deadline
    vm.keys("cdinst\n", deadline)
    observe(vm, "select", lambda s: s.endswith("Select [0-3]:"), op)
    vm.keys(choice, deadline)  # 1 Minimal, 2 Normal, 3 Full
    table = "existing APM" if existing else "new APM"
    observe(vm, "target", lambda s: "IDE 0: " + table in s and s.endswith("Continue? [y/N]:"), op)
    vm.keys("y", deadline)
    if erase:
        observe(vm, "erase", lambda s: s.endswith("Type ERASE:"), op)
        for letter in "erase":
            vm.key(letter, ("shift",), deadline)
        vm.keys("\n", deadline)


def exit_status(vm, op, expected):
    deadline = vm.deadline
    vm.keys("echo ", deadline)
    vm.key("4", ("shift",), deadline)
    vm.key("slash", ("shift",), deadline)
    observe(vm, f"status-{expected}-input", lambda s: s.endswith(PROMPT + " echo $?"), op)
    vm.keys("\n", deadline)
    observe(vm, f"status-{expected}", lambda s: s.endswith(f"echo $?\n{expected}\n" + PROMPT), op)


def install(cpu, machine, directory, drive, iso, *, existing=False, erase=False, interrupt=False,
            recovery_disk=None, choice="3"):
    start = time.monotonic()
    deadline = start + 900
    with network(icount=False) as (io, devices), guest(
            FD / "fd.iso", cpu, directory, devices=[*devices, *drive],
            machine=machine, boot_file="LOADER.ELF", allow_reboot=True, deadline=deadline) as vm:
        vm.network = io
        with peer(vm, directory, iso) as op:
            queue = op.agent._queue_bulk
            operations = set()

            def track(opcode, flags, rid, seq, ack, body):
                if op.agent.bulk.kind == bulk.IMAGE_R and opcode not in operations:
                    vm.record("netcd", str(opcode))
                    operations.add(opcode)
                queue(opcode, flags, rid, seq, ack, body)

            op.agent._queue_bulk = track
            op.wait(lambda: op.operator.ready, deadline, "missing FD READY")
            for line, label in [("ver", "ver"), ("mount /cd0 cd0 iso9660", "mount"),
                                ("ls /cd0/PPC", "packages")]:
                rc, data = command(op, line, directory, label)
                if rc or (label == "ver" and b"FD loader)" not in data):
                    raise Failure(f"FD {line}: {data!r}")
                if label == "packages" and not {"BOOT.PKG", "MINIMAL.PKG"} <= set(data.decode().upper().split()):
                    raise Failure("missing packages on /cd0/PPC")
            if not {bulk.S_OPENED, bulk.S_DATA} <= operations:
                raise Failure("missing install alias block traffic")
            if "KBOOT FD resident=" not in (directory / "boot-serial.log").read_text(errors="replace"):
                raise Failure("missing FD loader boot")
            observe(vm, "foreground", lambda s: s.endswith(PROMPT), op)
            start = elapsed(cpu, "FD boot and media", start)
            if recovery_disk is not None:
                with recovery_disk.open("rb") as image:
                    original = image.read(4 * 512)
                confirm_install(vm, op, existing, erase, choice)

                def failed(display):
                    if "=== Installation Complete ===" in display:
                        raise Failure("cdinst reported completion after HFS write error")
                    return "install: INCOMPLETE: package installation failed" in display and display.endswith(PROMPT)

                observe(vm, "failed", failed, op)
                exit_status(vm, op, 1)
                with recovery_disk.open("rb") as image:
                    if image.read(4 * 512) != original:
                        raise Failure("cdinst did not restore LBA 0-3")
                    image.seek(66 * 512)
                    if image.read(2) != b"BD":
                        raise Failure("cdinst did not reach the HFS header")
                with (directory / "qmp.log").open() as log:
                    errors = sum('"event": "BLOCK_IO_ERROR"' in line and
                                 '"device": "install-hdd"' in line and '"operation": "write"' in line
                                 for line in log)
                if errors != 1:
                    raise Failure("expected one failed HDD write")
            confirm_install(vm, op, existing, erase, choice)
            if interrupt:
                observe(vm, "writing", lambda s: "Mounted /hd0." in s and
                        "Syncing filesystem" not in s, op)
                vm.command("stop", deadline)
                return
            observe(vm, "sync", lambda s: "Syncing filesystem..." in s, op)
            start = elapsed(cpu, "cdinst to sync", start)
            observe(vm, "complete", lambda s: 0 <= s.find("Syncing filesystem... OK")
                    < s.find("=== Installation Complete ===") and s.endswith(PROMPT), op)
            exit_status(vm, op, 0)
            start = elapsed(cpu, "sync and exit status", start)
            monitor = directory / "qmp.log"
            with monitor.open() as log:
                log.seek(0, 2)
                vm.keys("reboot\n", deadline)
                op.wait(lambda: '"event": "RESET"' in log.read(), deadline, "missing guest RESET")
                elapsed(cpu, "RESET", start)


def hfs_root_files(volume):
    # The install fixture uses classic HFS with contiguous catalog and data forks.
    # Follow the catalog leaf chain and resolve file records in the root (CNID 2).
    block_size, = struct.unpack_from(">I", volume, 1024 + 20)
    first, = struct.unpack_from(">H", volume, 1024 + 28)

    def fork(extent, length):
        block, count = struct.unpack(">HH", extent)
        base = first * 512 + block * block_size
        if length > count * block_size or base + length > len(volume):
            raise Failure("invalid or fragmented HFS fixture fork")
        return base, volume[base:base + length]

    size, = struct.unpack_from(">I", volume, 1024 + 146)
    _, catalog = fork(volume[1174:1178], size)
    leaf, = struct.unpack_from(">I", catalog, 14 + 10)
    node_size, = struct.unpack_from(">H", catalog, 14 + 18)
    seen = set()
    files = {}
    while leaf:
        node = catalog[leaf * node_size:(leaf + 1) * node_size]
        if leaf in seen or len(node) != node_size or node[8] != 0xff:
            raise Failure("invalid HFS catalog leaf")
        seen.add(leaf)
        records, = struct.unpack_from(">H", node, 10)
        for i in range(records):
            key, = struct.unpack_from(">H", node, node_size - 2 * (i + 1))
            parent, = struct.unpack_from(">I", node, key + 2)
            name = node[key + 7:key + 7 + node[key + 6]]
            record = (key + 2 + node[key]) & ~1
            if parent == 2 and node[record] == 2:
                length, = struct.unpack_from(">I", node, record + 26)
                files[name] = fork(node[record + 74:record + 78], length)
        leaf, = struct.unpack_from(">I", node)
    return files


def installed(disk):
    with disk.open("rb") as image:
        header = image.read(512)
        expected_ddr = struct.pack(">2sHI504x", b"ER", 512, disk.stat().st_size // 512)
        if header != expected_ddr:
            raise Failure("invalid installed DDR at LBA 0")
        parts = []
        for kind in (b"Apple_partition_map", b"Apple_HFS", b"Apple_UNIX_SVR2"):
            block = image.read(512)
            if (block[:2] != b"PM" or block[48:80].rstrip(b"\0") != kind
                    or struct.unpack_from(">I", block, 4)[0] != 3):
                raise Failure("invalid installed APM")
            parts.append(struct.unpack_from(">II", block, 8))
        (hfs, sectors), (root, length) = parts[1:]
        expected_length = min(1 << 28, disk.stat().st_size // 512) - 16448
        if (parts[:2] != [(1, 63), (64, 16384)] or root != hfs + sectors
                or length != expected_length or length <= 0):
            raise Failure("invalid installed partition extents")
        image.seek(root * 512 + 1024 + 56)
        if image.read(2) != b'\x53\xef':
            raise Failure("missing installed ext2 superblock")
        image.seek(hfs * 512)
        volume = image.read(sectors * 512)
        if volume[1024:1026] != b"BD":
            raise Failure("missing installed HFS")
        expected = struct.pack(">5I", 2, 3, 16448, expected_length, 3)
        forks = hfs_root_files(volume)
        offsets = {}
        for file, field in [("LOADER.ELF", 0), ("PRODUCT.ELF", 4)]:
            if file.encode() not in forks:
                raise Failure(f"missing installed HFS file {file}")
            base, data = forks[file.encode()]
            elf = Elf(data, "ppc-powermac")
            sym = elf.symbol("pm_loader_plan" if field == 0 else "pm_expected_plan")
            sec = elf.sections[sym["shndx"]]
            offset = sec["offset"] + sym["value"] - sec["addr"]
            if data[offset:offset+20] != expected:
                raise Failure(f"{file}: installed plan differs from APM")
            offsets[file] = hfs * 512 + base + offset + field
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


def installed_files(disk, product, sound, splash):
    # installed() has checked the APM and the ext2 start at LBA 16448.
    with tempfile.TemporaryDirectory() as tmp:
        root = Path(tmp) / "root.ext2"
        with disk.open("rb") as image:
            image.seek(16448 * 512)
            root.write_bytes(image.read())
        expected = {}
        if sound:
            for name in ("/sys/lib/libos32snd.shlib", "/usr/bin/sndl_test.bin"):
                expected[name] = product / "user" / ("diag" if name.endswith(".bin") else "") / Path(name).name
        if splash:
            expected["/boot/splash.osri"] = splash
        for name, source in expected.items():
            data = subprocess.check_output(["debugfs", "-R", "cat " + name, root])
            if not data or data != source.read_bytes():
                raise Failure("installed file differs: " + name)


def check_stripe(image):
    # QEMU VGA may truncate the low two bits of each component.
    if image.size != (800, 600):
        raise Failure(f"splash geometry {image.size}")
    for y in (99, 100, 299, 300, 499, 500):
        for x in range(79, 721):
            color = (0, 0, 0)
            if 100 <= y < 500 and 80 <= x < 720 and (x-80)//40 % 2 == 0:
                color = (63, 63, 63) if y < 300 else (63, 0, 0)
            if tuple(v >> 2 for v in image.getpixel((x, y))) != color:
                raise Failure(f"splash stripe at {x},{y}")


def product_shell(cpu, machine, directory, drive, product, license_text, *, sound=False, splash=None, cd=None, minimal=False):
    start = time.monotonic()
    deadline = start + 150
    devices = [*drive, "-nic", "none", "-usb", "-device", "usb-kbd"]
    if cd:
        devices += ["-cdrom", str(cd)]
    boot = dict(machine=machine, boot_device=r"hd:2,\LOADER.ELF", elf=product / "hdd/PRODUCT.ELF")
    with guest(None, cpu, directory, devices=devices, deadline=deadline, **boot) as vm:
        shown = None
        sent = False

        def startup(serial):
            nonlocal shown, sent
            if "ext2_mount rc=" in serial:
                raise Failure("ext2_mount rc=" + serial.split("ext2_mount rc=")[1].splitlines()[0])
            if shown is None and "[splash] /boot/splash.osri shown" in serial:
                shown = time.monotonic()
                path = vm.directory / "splash.ppm"
                vm.command("screendump", deadline, filename=str(path.resolve()))
                if splash:
                    from PIL import Image
                    with Image.open(path) as image:
                        check_stripe(image)
            # USB enumeration starts after the logo appears.
            if "Loading /sys/shell.bin" not in serial:
                if shown is not None and not sent and re.search(r"\[usb\] HID .* iface=0 rc=0", serial):
                    vm.key("esc", (), deadline)
                    sent = True
                return "HDD product shell"
            if splash:
                if not sent or time.monotonic() - shown >= 7:
                    raise Failure("splash did not end early with Esc")
                if "[sqlite] module rc=0" not in serial:
                    raise Failure("missing SQLite startup")
            return None

        try:
            vm.wait(startup, poll=0.02 if splash else 0.1)
        except Failure:
            elapsed(cpu, "HDD boot failure", start)
            raise
        except TimeoutError as exc:
            elapsed(cpu, "HDD boot timeout", start)
            raise FirmwareTimeout("HDD product shell did not start") from exc
        if vm.word("pm_product_handoff", 12, deadline) != 1 or vm.word("pm_root_unit", 0, deadline) != 0:
            raise Failure("missing HDD loader handoff to hd0 product")
        observe(vm, "prompt", lambda s: s.endswith(PROMPT))
        if splash:
            from PIL import Image
            with Image.open(vm.directory / "screen.ppm") as image:
                # ロゴの色は文字の色と同じ組なので、色では分けられない。
                # 起動の文は 10 行までに終わる。その下にロゴが残っていないかを見る。
                text = image.convert("RGB").crop((0, 0, image.width, 160))
                rest = image.convert("RGB").crop((0, 160, image.width, image.height))
                if not text.getbbox() or rest.getbbox():
                    raise Failure("splash remains below the shell text")
                image.save(vm.directory / "shell.png")
        start = elapsed(cpu, "HDD boot", start)
        for line, label in [("ver", "ver"), ("ls", "ls"), ("cat /sys/licenses/corejson.txt", "license_text"),
                            ("cat /var/log/boot.log | grep -n Commit", "bootlog"),
                            ("umount /hd0", "hd0"), *([("ls /cd0/PPC", "cd0")] if cd else [])]:
            echo = PROMPT + " " + line
            left, pipe, right = line.partition("|")
            vm.keys(left, deadline)
            if pipe:
                vm.key("less", ("shift",), deadline)
                vm.keys(right, deadline)
            observe(vm, label + "-input", lambda s: s.endswith(echo))
            vm.keys("\n", deadline)
            display = observe(vm, label, lambda s: echo + "\n" in s and s.endswith(PROMPT))
            output = display.rsplit(echo + "\n", 1)[1].removesuffix(PROMPT)
            if label == "ver":
                pvr = "000c" if cpu == "7400" else "8000"
                if ("FD loader" in output or "PowerMac OS32" not in output
                        or not re.search("PVR=" + pvr + "[0-9a-f]{4}", output, re.I)):
                    raise Failure("wrong HDD product version or CPU")
            if label == "ls" and not ({"etc/", "sys/"} | (set() if minimal else {"db/"})) <= set(output.lower().split()):
                raise Failure("missing installed directories")
            if label == "license_text" and output.encode() != license_text:
                raise Failure("installed /sys/licenses/corejson.txt differs from product")
            if label == "bootlog":
                commit = build_id(boot["elf"].read_bytes()).decode("ascii")
                # The terminal may wrap a long header onto a second row.
                header = r"1:# OS32 boot log  Build .+  Commit " + re.escape(commit)
                header += r"  Image CRC (?:none|[0-9a-fA-F]{8} \(\d+ bytes\))  uptime-ticks \d+"
                if not commit or not re.fullmatch(header, re.split(r"\n\d+:", output, 1)[0].replace("\n", "")):
                    raise Failure(f"wrong boot.log header for {commit}: {output!r}")
            if label == "hd0" and "umount: /hd0: not mounted" not in output:
                raise Failure("unexpected second /hd0 mount")
            if label == "cd0" and "BOOT.PKG" not in output.upper().split():
                raise Failure("HDD boot cannot read the physical CD")
        if splash:
            # The Full installation includes cfg and a writable settings database.
            generation = None
            for index, (action, delta) in enumerate([
                    ("set gshell font_set int 0", 0), ("set gshell font_set int 1", 1),
                    ("set gshell font_set int 1", 1), ("export /tmp/fonts", None),
                    ("set gshell font_set int 0", 2), ("import /tmp/fonts", 3),
                    ("del gshell font_set", 4)]):
                for line in ["cfg " + action] + ([] if delta is None else ["cfg get gshell font/gen"]):
                    label = f"cfg-{index}-{line.split()[1]}"
                    echo = PROMPT + " " + line
                    # Shift + ろ on the Japanese keyboard.
                    for n, part in enumerate(line.split("_")):
                        if n:
                            vm.key("ro", ("shift",), deadline)
                        vm.keys(part, deadline)
                    observe(vm, label + "-input", lambda s: s.endswith(echo))
                    vm.keys("\n", deadline)
                    display = observe(vm, label, lambda s: echo + "\n" in s and s.endswith(PROMPT))
                    if line.startswith("cfg get"):
                        value = display.rsplit(echo + "\n", 1)[1].removesuffix(PROMPT).strip()
                        if generation is None and value.isdecimal():
                            generation = int(value)
                        if generation is None or value != str(generation + delta):
                            raise Failure(f"{action}: unexpected font/gen {value!r}")
                    else:
                        exit_status(vm, None, 0)
        if sound:
            vm.keys("sndl", deadline)
            vm.key("tab", (), deadline)
            vm.key("backspace", (), deadline)
            echo = PROMPT + " sndl_test"
            observe(vm, "sndl-input", lambda s: s.endswith(echo))
            vm.keys("\n", deadline)
            display = observe(vm, "sndl", lambda s: echo + "\n" in s and s.endswith(PROMPT))
            if display.rsplit(echo + "\n", 1)[1].removesuffix(PROMPT).strip() != "sndl_test PASS":
                raise Failure("sndl_test output: " + display[-240:])
            exit_status(vm, None, 0)
        elapsed(cpu, "ver/ls/license/bootlog/umount", start)


def build_media(config, cpu, target, *args):
    start = time.monotonic()
    make(*PPC_MAKE, f"IMAGE={config}", target, *args)
    elapsed(cpu, f"build {target}", start)


def install_disk(config, cpu, machine, disk, directory, choice="3"):
    product = ppc_output(config)
    iso = product / "netcd/install.iso"
    for medium in (FD / "fd.iso", FD / "root.iso"):
        if any(name.endswith(".pkg") for name in files(medium)):
            raise Failure("package present on physical FD")
    with disk.open("xb") as image:
        image.truncate(48 * 1024**2)
    for medium in (iso, FD / "fd.iso"):
        print(cpu, medium, hashlib.sha256(medium.read_bytes()).hexdigest(), flush=True)
    install(cpu, machine, directory, disk_drive(disk), iso.resolve(), choice=choice)


def disk_drive(disk):
    return ["-drive", f"file={disk},format=raw,if=ide,index=0"]


def verify_disk(config, cpu, machine, disk, directory, *, sound=False, splash=None, cd=None, minimal=False):
    start = time.monotonic()
    product = ppc_output(config)
    root = product / "root.iso"
    license_text = extract(root, files(root)["/sys/licenses/corejson.txt"])
    if not license_text:
        raise Failure("empty reference /sys/licenses/corejson.txt")
    plan_fields = installed(disk)
    if sound or splash:
        installed_files(disk, product, sound, splash)
    print(cpu, "installed plan offsets", plan_fields, flush=True)
    elapsed(cpu, "APM/HFS/ext2/ELF comparison", start)
    drive = disk_drive(disk)
    try:
        product_shell(cpu, machine, directory / "hdd", drive, product, license_text, sound=sound, splash=splash, cd=cd, minimal=minimal)
    except FirmwareTimeout:
        start = time.monotonic()
        try:
            diagnose_firmware(cpu, machine, directory / "firmware", drive, product)
        finally:
            elapsed(cpu, "firmware diagnostic", start)
        raise
