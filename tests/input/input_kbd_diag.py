"""Exercise the keyboard provider slots, IRQ delivery and 8251 port accesses."""
from pathlib import Path
import subprocess
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.input.input_shell_policy import run_shell_probe
from tests.support.messages import message_include
from tests.support.media import Failure, main
from tests.support.product import recipes


def verify(config):
    pc98 = config == "pc98"
    provider = ("sys/platform/pc98/input/kbd.c" if pc98 else
                "sys/platform/powermac/input_boot.c")
    cc, *recipe = next(args for src, args in recipes(config)[0].values() if src == provider)
    fixture = Path("tests/support/fixtures/input_policy")
    flags = [a for a in recipe if a.startswith(("-I", "-D", "-m")) and a != "-D__KERNEL_BUILD__"]
    with tempfile.TemporaryDirectory() as tmp:
        exe = Path(tmp) / "keyboard"
        for measure in (False, True):
            obj = exe.with_suffix(".o")
            compile_flags = [cc, "-Os", "-std=gnu11", "-ffreestanding", "-ffunction-sections",
                             "-fdata-sections", "-fno-pie", "-DKBD_HOST_TEST", "-I" + str(fixture),
                             "-I.", *flags, *(["-DKDEBUG_MEASURE"] if measure else [])]
            if pc98 and not measure:
                subprocess.run([cc, "-Os", *flags, "-c", provider, "-o", obj], check=True)
                disassembly = subprocess.check_output(
                    [cc.replace("gcc", "objdump"), "-dr", "--disassemble=kbd_irq_handler", obj],
                    text=True)
                if "kbd_dlog_push" in disassembly:
                    raise Failure("product IRQ records diagnostic ring")
            subprocess.run([*compile_flags, "-nostdlib", "-static", "-Wl,--gc-sections",
                            "sys/hal/input/input_service.c", "sys/hal/input/legacy_mode.c", "-Wl,--wrap=input_stop_check",
                            fixture / "kbd_diag.c", fixture / "entry.S", "sys/kern/kstring_c.c",
                            "-lgcc", "-o", exe], check=True)
            rc = subprocess.run(["qemu-i386" if pc98 else "qemu-ppc", exe], timeout=10).returncode
            if rc:
                raise Failure(f"keyboard diagnostic contract probe {rc}")

        run_shell_probe(config, ["-I.", "-Iuserland/lib", message_include(tmp),
                                 "-Isys/platform/powermac" if not pc98 else "-Isys/platform/pc98",
                                 "-Isys/kern", "-Isys/kern/mm", "-Isys/kern/module",
                                 fixture / "kbd_diag_shell.c"], "keyboard shell command mismatch")


if __name__ == "__main__":
    main(lambda config: None, verify)
