"""Boot the delivered FD pair twice across a guest-requested PowerMac reset."""
from pathlib import Path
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


def page_end(value):
    return (value + 4095) & ~4095


def map_check(serial, loads):
    found = re.search(r"KBOOT FD resident=(\d+) frame=(\d+) hpt=(\d+)", serial)
    if not found:
        raise Failure("missing final KBOOT map")
    resident, frame, hpt = map(int, found.groups())
    low, high = 0x100000, 0x500000
    end, tail = page_end(resident), page_end(high + frame)
    if loads != [(low, end), (high, tail)] or not low < end <= high < tail <= 0xf00000:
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
    if (not covers(ram, low, 0xf00000) or not covers(free, end, high)
            or not covers(free, tail, 0xf00000)
            or any(a < y and x < b for a, b in free for x, y in loads)
            or not 0x1000000 <= hpt <= 0x2000000 - 0x20000 or hpt % 0x20000
            or not all(covers(r, hpt, hpt + 0x20000) for r in (ram, free))):
        raise Failure("invalid final OF memory map")


def exercise(cpu, machine, host_iso, loads):
    directory = Path("evidence") / cpu
    with network() as (io, devices), guest(FD / "fd.iso", cpu, directory,
            devices=[*devices, "-nographic"], machine=machine, boot_file=BOOT_FILE, allow_reboot=True,
            deadline=time.monotonic()+210) as vm:
        vm.network = io
        serial = directory / "boot-serial.log"
        offset, first = 0, None
        with peer(vm, directory, host_iso) as op:
            for epoch in range(2):
                if epoch:
                    op.wait(lambda: b">> OpenBIOS " in serial.read_bytes()[offset:],
                            time.monotonic()+45, "missing firmware restart")
                op.wait(lambda: op.operator.ready and op.operator.ready["mode"] == "cui"
                        and op.operator.ready["boot"] != first,
                        time.monotonic()+70, "missing new cui READY")
                first = op.operator.ready["boot"]
                boot = serial.read_bytes()[offset:].decode(errors="replace")
                if not re.search(r">> OpenBIOS .*?OS32 CD loader: [^\n]*PPCKERN\.ELF.*?"
                                 r"KBOOT ROOT rc=0 registered=1 bytes=[1-9]", boot, re.S):
                    raise Failure("missing CD loader to KBOOT ROOT")
                map_check(boot, loads)
                def run(line, label):
                    rc, data = command(op, line, directory, f"{epoch}-{label}")
                    if rc:
                        raise Failure(f"{line} CLI exit {rc}")
                    return data

                version = run("ver", "ver")
                pvr = b"000c" if cpu == "7400" else b"8000"
                if (b"FD loader)" not in version or b"services: MINIMAL public=0" not in version
                        or not re.search(rb"PVR=" + pvr + rb"[a-fA-F0-9]{4}", version, re.I)):
                    raise Failure("wrong FD profile or CPU")
                print(cpu, first, boot, version.decode(), flush=True)
                if epoch == 0:
                    if not {b"SYS/", b"SBIN/"}.issubset(run("ls", "ls").split()):
                        raise Failure("missing root directories")
                    run("mount /cd0 cd0 iso9660", "mount")
                    if run("cat /cd0/marker.txt", "cat") != MARKER:
                        raise Failure("host CD content mismatch")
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
    host_iso = (FD / "install.iso").resolve()
    subprocess.run(["genisoimage", "-quiet", "-o", host_iso, root], check=True)
    loads = sorted((p[2], page_end(p[2]+p[5])) for p in
                   segments(extract(FD / "fd.iso", "PPCKERN.ELF")) if p[0] == 1)
    for cpu, machine in (("7400", "mac99,via=pmu"), ("7450", "mac99")):
        exercise(cpu, machine, host_iso, loads)


if __name__ == "__main__":
    main(build, verify)
