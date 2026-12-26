# 新CPUの期待の出所: docs/decisions/ppc/PPC_7400_DESIGN.md §6。
# 期待の出所: docs/decisions/ppc/PPC_SHELL_ALIGN_X86_DESIGN.md「製品の無入力起動」。
"""Boot the candidate ISO on a mac99 and observe the guest serial console."""
from pathlib import Path
from concurrent.futures import ThreadPoolExecutor
import hashlib
import json
import os
import re
import shutil
import subprocess
import sys
import time

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.media import Failure, ppc_output, ppc_build, require

from tests.support.ppc_vm import guest, missing_shell_marker

PVR = {"7400": 0x000c, "7410": 0x800c}
DOZE, NAP, SLEEP, DPM = 0x00800000, 0x00400000, 0x00200000, 0x00100000


READY = "KBOOT READY stage=pre-user"
HEAP = "LINK HEAP used="
TRAP = "FATAL trap vector=0x300 reason=0x2 addr=0x80000"


def boot(cpu, config, iso, metadata):
    started = time.monotonic()
    directory = Path("evidence") / cpu / config
    devices = ["-nic", "none", "-device", "sungem,mac=52:54:00:12:34:56"]
    try:
        directory.mkdir(parents=True)
        (directory / "boot.json").write_text(json.dumps(
            dict(metadata, cpu=cpu, case=config, origin=started)))
        with guest(iso, cpu, directory, devices=devices, deadline=started + 40) as vm:
            (directory / "argv.json").write_text(json.dumps(vm.process.args))
            vm.wait(lambda output: missing_marker(cpu, config, output))
        Path(cpu).mkdir(exist_ok=True)
        shutil.copyfile(directory / "boot-serial.log", Path(cpu) / "boot-serial.log")
        shutil.copyfile(directory / "argv.json", Path(cpu) / "argv.json")
        result = None
    except (OSError, Failure) as exc:
        result = type(exc)(f"{cpu}/{config}: {exc}")
    return result, time.monotonic() - started


def build(config, cpus):
    ppc_build(config)
    iso = ppc_output(config) / "boot.iso"
    require(iso)
    try:
        version = subprocess.check_output(["qemu-system-ppc", "--version"], text=True)
    except (OSError, subprocess.CalledProcessError) as exc:
        raise OSError(f"{config} ERROR: qemu-system-ppc --version: {exc}") from exc
    metadata = dict(sha=os.getenv("GITHUB_SHA"), run=os.getenv("GITHUB_RUN_ID"),
                    attempt=os.getenv("GITHUB_RUN_ATTEMPT"),
                    digest=hashlib.sha256(iso.read_bytes()).hexdigest(),
                    qemu=version)
    errors = []
    with ThreadPoolExecutor(max_workers=2) as pool:
        jobs = {cpu: pool.submit(boot, cpu, config, iso, metadata) for cpu in cpus}
        for cpu, job in jobs.items():
            error, seconds = job.result()
            status = "PASS" if error is None else "ERROR" if isinstance(error, OSError) and not isinstance(error, TimeoutError) else "FAIL"
            print(f"{cpu}/{config} {status} {seconds:.3f}s")
            if error:
                print(error)
                serial = Path("evidence") / cpu / config / "boot-serial.log"
                try:
                    with serial.open("rb") as stream:
                        stream.seek(max(0, os.fstat(stream.fileno()).st_size - 4096))
                        print(f"{cpu}/{config} serial tail:\n{stream.read(4096).decode(errors='replace')}")
                except OSError as exc:
                    print(f"{cpu}/{config} serial unavailable: {exc}")
                errors.append(error)
    if errors:
        error_type = OSError if any(isinstance(e, OSError) and not isinstance(e, TimeoutError) for e in errors) else Failure
        raise error_type("; ".join(map(str, errors)))


def missing_marker(cpu, config, output):
    if config == "neg1" and READY in output:
        raise Failure("negative boot reached READY")
    markers = {"core": [READY], "link": [READY, "LAN STATE state=5 link=1", HEAP], "neg1": [TRAP, " System halted."]}
    remaining = output
    if config in ("sh", "link-sh") and "[opna] module rc=0 pair=" not in output:
        return "[opna] module rc=0 pair="
    if config not in markers:
        missing = missing_shell_marker(output, "\x04", HEAP)
        if missing:
            return missing
    for marker in markers.get(config, []):
        if marker not in remaining:
            return marker
        remaining = remaining.split(marker, 1)[1]
    # neg1 traps before the machine configuration is applied.
    if cpu in PVR and config != "neg1":
        hid = re.search(r"^MACHCFG HID0 pvr=0x([0-9a-fA-F]+) hid0=0x([0-9a-fA-F]+) nap=\d+\r*$", output, re.M)
        if not hid:
            return "MACHCFG HID0"
        if int(hid[1], 16) >> 16 != PVR[cpu]:
            raise Failure("guest PVR mismatch")
        if int(hid[2], 16) & (DOZE | NAP | SLEEP | DPM) != (DOZE | DPM):
            raise Failure("guest HID0 power bits mismatch")
        if not re.search(r"^MACHCFG powermac cpu=0x[0-9a-fA-F]+ seed=plat [^\r\n]+ nap=0/n-a\r*$", output, re.M):
            return "MACHCFG seed=plat nap=0/n-a"
    return None


def verify(config, cpus):
    errors = []
    for cpu in cpus:
        try:
            path = Path(cpu) / "boot-serial.log"
            output = path.read_text(errors="replace")
            argv = json.loads((Path(cpu) / "argv.json").read_text())
            if argv.count("-cpu") != 1 or ("-cpu", cpu) not in zip(argv, argv[1:]):
                raise Failure("QEMU -cpu mismatch")
            missing = missing_marker(cpu, config, output)
            if missing is not None:
                raise Failure(f"boot did not reach {missing}")
        except FileNotFoundError as exc:
            item = "boot serial" if exc.filename == str(path) else "QEMU argv"
            errors.append(f"{cpu}/{config}: missing {cpu} {item}")
        except Failure as exc:
            errors.append(f"{cpu}/{config}: {exc}")
    if errors:
        raise Failure("; ".join(errors))


def main(config, phase, cpus):
    try:
        {"build": build, "verify": verify}[phase](config, cpus)
    except (Failure, subprocess.CalledProcessError) as exc:
        print(exc)
        sys.exit(1)
    except OSError as exc:
        print(exc)
        sys.exit(2)


if __name__ == "__main__":
    main(*sys.argv[1:], ("7450", "7455"))
