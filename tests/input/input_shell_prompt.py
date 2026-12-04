"""YIELD-HLT / PPC-IDLE: the resident prompt reaches the foreground sleep step on PowerMac."""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.input.input_shell_policy import main, run_shell_probe


def verify(config):
    ppc_sources = ["-DPPC_CPU_HOST_TEST", "-Isys/arch/ppc", "-Isys/kern", "-Isys/kern/irq",
                   "sys/arch/ppc/exec_kapi.c", "sys/kern/idle_work.c", "sys/arch/ppc/kernel_dec.c"]
    run_shell_probe(config, ["-I.", *(ppc_sources if config == "link-sh" else []),
                             "-Itests/support/fixtures/input_policy", "-Isys/hal/input",
                             "-Isys/platform/" + ("powermac" if config == "link-sh" else "pc98"),
                             "sys/input/input_context.c", "sys/input/input_delivery.c", "sys/hal/input/legacy_ring.c",
                             "userland/shell/ui.c", "tests/support/fixtures/input_policy/prompt.c"],
                    "shell prompt mismatch")


if __name__ == "__main__":
    main(lambda config: None, verify)
