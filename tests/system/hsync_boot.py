"""N4 §4-3. Run the real gates and directory walk with a file KAPI."""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.system.hsync_samesize import Failure, main, run_probe


def check_tree(lan, kernel, *flags):
    gate, rejected, stopped, retried = run_probe("-DBOOT_PROBE", *flags).split("boot run ")
    if "reason=machine_mismatch; 0 files written" not in gate or "machine rc=1 copies=0" not in gate:
        raise Failure("machine rejection missing")
    if "errors=1 planned=0" not in rejected or "  PLAN " in rejected:
        raise Failure("boot precheck missing")
    if "reason=boot_incomplete remaining=2" not in stopped or "errors=1 planned=0" not in stopped:
        raise Failure("boot interruption missing")
    names = [line.split()[1] for line in retried.splitlines() if line.startswith(("  PLAN ", "  SAME "))]
    if names != ["/hd0/boot/" + n for n in ("sqlite.mod", lan, kernel)] or "errors=0 planned=2" not in retried:
        raise Failure(f"boot retry order: {retried}")


def verify(config):
    check_tree("e82557.mod", "vmkernel.lz4")
    check_tree("gem.mod", "vmkernel.elf", "-Isys/platform/powermac", "-Isys/arch/ppc")


if __name__ == "__main__":
    main(lambda config: None, verify)
