"""PPC_HIGH_RAM_DESIGN §7. Compare the shell with the OF snapshot by page."""
from pathlib import Path
import re
import sys
import time

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.media import Failure, PPC_MAKE, main, make, ppc_output
from tests.support.ppc_vm import guest, whole_lines
from tests.support.ppc_hdd_install import observe, PROMPT


def expected(log):
    ranges = {"reg": set(), "available": set()}
    physical_end = 0
    seen = set()
    for kind, lo, hi in re.findall(r"\[boot\] of-range (reg|available) (\d+) (\d+)", log):
        seen.add(kind)
        if kind == "reg":
            physical_end = max(physical_end, int(hi))
        ranges[kind].update(range(max(4096, (int(lo)+4095)//4096), min(524288, int(hi)//4096)))
    hpt = re.search(r"hpt=0x([0-9a-fA-F]+) bytes=(\d+)", log)
    # Physical CDs log the address in decimal and use the fixed 128 KiB HPT.
    fd = re.search(r"\[boot\] fd resident=\d+ frame=\d+ hpt=(\d+)", log)
    if seen != ranges.keys() or not (hpt or fd):
        raise Failure("missing OF ranges or HPT")
    first = (int(hpt[1], 16) if hpt else int(fd[1])) // 4096
    length = int(hpt[2]) if hpt else 128 * 1024
    pages = ranges["reg"] & ranges["available"]
    pages.difference_update(range(first, first + length // 4096))
    return physical_end // 1024, 15360 + len(pages) * 4


def check_size(iso, cpu, machine, size, directory):
    devices = ["-nic", "none", "-usb", "-device", "usb-kbd", "-device", "usb-mouse"]
    # OpenBIOS defaults to loading at 64 MiB, outside a 64 MiB guest.
    if size == 64:
        devices += ["-prom-env", "boot-command=setenv load-base 2000000\nboot"]
    with guest(iso, cpu, directory, devices=devices, machine=machine, memory=f"{size}M",
               deadline=time.monotonic() + 240) as vm:
        vm.wait(lambda log: None if "Loading shell..." in log else "shell")
        observe(vm, "prompt", lambda s: s.endswith(PROMPT))
        log = whole_lines((directory / "boot-serial.log").read_text(errors="replace"))
        physical, ram = expected(log)
        checked = re.search(r"\[boot\] high checked=(\d+)", log)
        if not checked or int(checked[1])*4 <= (256 if size >= 512 else 16)*1024:
            raise Failure("high page")
        vm.keys("mem\n", vm.deadline)
        display = observe(vm, "mem", lambda s: "Memory Map" in s and s.endswith(PROMPT))
        for phrase in ("usable (firmware and page-table areas excluded)",
                       "00000000-00100000 unused (not mapped)", "Kernel band"):
            if phrase not in display:
                raise Failure(f"mem missing {phrase}")
        for label, value in (("Physical", physical), ("RAM", ram)):
            if not re.search(rf"{label}\s*:\s*{value} KB", display):
                raise Failure(f"{label} expected {value}")
        print(cpu, size, physical, ram, re.search(r"free=(\d+)", display)[1], flush=True)


def verify(config):
    # Mutations run after the build phase. Relink both providers even after
    # the previous source has been restored with its original timestamp.
    make(*PPC_MAKE, "IMAGE=" + config, "KBOOT_SHELL_LAYOUT_DIAG=1",
         "-W", "sys/kapi/kapi_sysinfo.c", "-W", "sys/platform/powermac/ppc_kernel.c",
         "private-iso")
    for cpu, machine in (("7400", "mac99,via=pmu"), ("7450", "mac99")):
        for size in (64, 128, 512, 1536):
            check_size(ppc_output(config) / "boot.iso", cpu, machine, size,
                       Path("evidence") / cpu / str(size))


if __name__ == "__main__":
    if len(sys.argv) == 2:
        print(*expected(whole_lines(Path(sys.argv[1]).read_text(errors="replace"))))
    else:
        main(lambda config: None, verify)
