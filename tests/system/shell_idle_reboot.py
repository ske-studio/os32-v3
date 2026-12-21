"""SHELL_IDLE_REBOOT: the resident prompt reboots after the configured idle minutes on both ABIs."""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.input.input_shell_policy import main, run_shell_probe


def verify(config):
    run_shell_probe(config, ["-I.", "-Isys/platform/" + ("powermac" if config == "link-sh" else "pc98"),
                             "tests/support/fixtures/shell_idle_reboot/idle.c"],
                    "shell idle reboot mismatch")


if __name__ == "__main__":
    main(lambda config: None, verify)
