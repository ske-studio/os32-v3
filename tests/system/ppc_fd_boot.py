"""Boot the delivered FD pair twice across a guest-requested PowerMac reset."""
# 期待の出所: docs/design/kernel/ime/README.md の未入力 -1 契約、PPC_FD_BOOT_DESIGN §5
# 期待の出所: 本線 sol 6add114 第 1 回 P3
# 期待の出所: 本線 sol 6add114 第 1 回 P2 netcd
from pathlib import Path
import hashlib
import os
import re
import subprocess
import sys
import time

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.infra.ppc_fd_media import FD, extract, segments
from tests.support.media import Failure, PPC_MAKE, main, make
from tests.support.ppc_peer import network, peer
from tests.support.ppc_vm import guest
from tests.system.ppc_product_rshell import command

BOOT_FILE = "LOADER.ELF"
MARKER = b"OS32 host install disc\n"
# One cp read reaches netcd_read as 128 sectors (64 BREAD round trips), past pkg's 32 KiB.
BIG = b"".join(hashlib.sha256(b"os32-netcd-%d" % i).digest() for i in range(96 * 1024 // 32))


def page_end(value):
    return (value + 4095) & ~4095


def loader_ranges(serial, kind):
    return [(int(a, 16), int(b, 16)) for a, b in re.findall(
        rf"^LOADER {kind} ([0-9a-f]{{8}}) ([0-9a-f]{{8}})\r*$", serial, re.M)]


def map_check(serial, claims):
    found = re.search(r"KBOOT FD resident=(\d+) frame=(\d+) hpt=(\d+)", serial)
    if not found:
        raise Failure("missing final KBOOT map")
    resident, frame, hpt = map(int, found.groups())
    low, high = 0x100000, 0x500000
    end, tail = page_end(resident), page_end(high + frame)

    reserved = [(a, page_end(b)) for a, b in claims]
    if reserved != [(low, end), (high, tail)] or not low < end <= high < tail <= 0xf00000:
        raise Failure("claim and reservation endpoints disagree")

    def ranges(kind):
        return [(int(a), int(b)) for a, b in re.findall(
            rf"KBOOT OF-RANGE {kind} (\d+) (\d+)", serial)]

    def covers(regions, first, last):
        for start, stop in sorted(regions):
            if start <= first < stop:
                first = stop
        return first >= last

    ram, free = ranges("reg"), ranges("available")
    for snapshot in (loader_ranges(serial, "available"), free):
        if (not covers(snapshot, end, high) or not covers(snapshot, tail, 0xf00000)
                or any(a < y and x < b for a, b in snapshot for x, y in reserved)
                or not covers(snapshot, hpt, hpt + 0x20000)):
            raise Failure("invalid available memory map")
    if (not covers(ram, low, 0xf00000) or not covers(ram, hpt, hpt + 0x20000)
            or not 0x1000000 <= hpt <= 0x2000000 - 0x20000 or hpt % 0x20000):
        raise Failure("invalid final OF memory map")


def foreground(vm):
    deadline = min(vm.deadline, time.monotonic() + 20)

    def wait_screen(pattern):
        while time.monotonic() < deadline - 1:
            screen = vm.screen(deadline)
            (vm.directory / "foreground.txt").write_text(screen)
            if "sh: input policy error" in screen:
                break
            if re.search(pattern, screen, re.M | re.S):
                return
            time.sleep(0.1)
        raise Failure("foreground ver did not return to prompt")

    vm.key("esc", (), deadline)
    wait_screen(r"\[Remote shell closed\].*^OS32:/\$ *$")
    vm.keys("ver\n", deadline)
    wait_screen(r"^ *services: MINIMAL public=0 *$.*^OS32:/\$ *$")


def foreground_boot(cpu, machine, directory):
    deadline = time.monotonic() + 70
    with guest(FD / "fd.iso", cpu, directory, devices=["-nic", "none", "-usb",
               "-device", "usb-kbd"], machine=machine, boot_file=BOOT_FILE,
               deadline=deadline) as vm:
        keyboards = 2 if cpu == "7400" else 1  # PMU also enumerates its default USB keyboard.
        vm.wait(lambda log: None if len(re.findall(
            r"USB DEV addr=(\d+) [^\n]*protocol=01\s+\[usb\] HID [^\n]*addr=\1 iface=0 rc=0", log)) >= keyboards
                else "USB keyboard enumeration")
        foreground(vm)


def exercise(cpu, machine, host_iso, loads):
    directory = Path("evidence") / cpu
    # The install CD is served on the host wall clock across several link frames.
    with network(icount=False) as (io, devices), guest(FD / "fd.iso", cpu, directory,
            devices=[*devices, "-nographic"], machine=machine, boot_file=BOOT_FILE, allow_reboot=True,
            deadline=time.monotonic()+210) as vm:
        vm.network = io
        serial = directory / "boot-serial.log"
        offset, first = 0, None
        (directory / "out").mkdir(parents=True, exist_ok=True)
        with peer(vm, directory, host_iso, allow_write=("out",)) as op:
            for epoch in range(2):
                if epoch:
                    op.wait(lambda: b">> OpenBIOS " in serial.read_bytes()[offset:],
                            time.monotonic()+45, "missing firmware restart")
                # A bad claim can stop KBOOT before the shell starts.
                op.wait(lambda: re.search(rb"LOADER available |KBOOT ROOT ",
                                          serial.read_bytes()[offset:]),
                        time.monotonic()+70, "missing CD loader to KBOOT ROOT")
                early = serial.read_bytes()[offset:].decode(errors="replace")
                if "OS32 CD loader:" not in early:
                    raise Failure("missing CD loader to KBOOT ROOT")
                claims = loader_ranges(early, "claim")
                if claims != loads:
                    raise Failure("claim length differs from LOAD")
                op.wait(lambda: op.operator.ready and op.operator.ready["mode"] == "cui"
                        and op.operator.ready["boot"] != first,
                        time.monotonic()+70, "missing new cui READY")
                first = op.operator.ready["boot"]
                boot = serial.read_bytes()[offset:].decode(errors="replace")
                if not re.search(r">> OpenBIOS .*?OS32 CD loader: [^\n]*PPCKERN\.ELF.*?"
                                 r"KBOOT ROOT rc=0 registered=1 bytes=[1-9]", boot, re.S):
                    raise Failure("missing CD loader to KBOOT ROOT")
                map_check(boot, claims)
                def run(line, label):
                    rc, data = command(op, line, directory, f"{epoch}-{label}")
                    if rc:
                        raise Failure(f"{line} CLI exit {rc}, stdout={data!r}")
                    return data

                version = run("ver", "ver")
                pvr = b"000c" if cpu == "7400" else b"8000"
                if (b"FD loader)" not in version or b"  services: MINIMAL public=0" not in version.splitlines()
                        or not re.search(rb"PVR=" + pvr + rb"[a-fA-F0-9]{4}", version, re.I)):
                    raise Failure("wrong FD profile or CPU")
                print(cpu, first, boot, version.decode(), flush=True)
                if epoch == 0:
                    if not {b"SYS/", b"SBIN/"}.issubset(run("ls", "ls").split()):
                        raise Failure("missing root directories")
                    run("mount /cd0 cd0 iso9660", "mount")
                    content = run("cat /cd0/marker.txt", "cat")
                    if content != MARKER:
                        raise Failure(f"{cpu} host CD content mismatch: received {content!r}")
                    target = directory / "out" / "big.bin"
                    target.unlink(missing_ok=True)
                    copy = run("cp /cd0/big.bin /host/out/big.bin", "cp")
                    if not target.exists():
                        raise Failure(f"{cpu} cp left no host file: cp={copy!r} "
                                      f"ls={run('ls /host/out', 'ls-out')!r} host={sorted(os.listdir(directory / 'out'))}")
                    copied = target.read_bytes()
                    if copied != BIG:
                        raise Failure(f"{cpu} host CD stream mismatch: {len(copied)} of {len(BIG)} bytes")
                    offset = serial.stat().st_size
                    # Reset may break the operator session before OUT.
                    command(op, "reboot", directory)


def build(config):
    # Keep shell.bin and its embedded root in the same make dependency graph.
    make(*PPC_MAKE, f"IMAGE={config}", f"PPC_USER_OUT={FD}/user", "fd-media")


def verify(config):
    build(config)
    root = FD / "host-disc"
    root.mkdir(exist_ok=True)
    (root / "marker.txt").write_bytes(MARKER)
    (root / "big.bin").write_bytes(BIG)
    host_iso = (FD / "install.iso").resolve()
    subprocess.run(["genisoimage", "-quiet", "-o", host_iso, root], check=True)
    loads = sorted((p[2], p[2]+p[5]) for p in
                   segments(extract(FD / "fd.iso", "PPCKERN.ELF")) if p[0] == 1)
    for cpu, machine in (("7400", "mac99,via=pmu"), ("7450", "mac99")):
        exercise(cpu, machine, host_iso, loads)
        foreground_boot(cpu, machine, Path("evidence") / cpu / "foreground")


if __name__ == "__main__":
    main(build, verify)
