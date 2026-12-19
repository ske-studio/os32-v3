# 期待の出所: docs/decisions/ppc/PPC_SHELL_ALIGN_X86_DESIGN.md「撤去前の検査登録」。
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.registry import load, validate
from tests.support.media import Failure, main


def verify(config):
    try:
        rows = load(Path.cwd())
    except ValueError as exc:
        raise Failure(str(exc)) from exc

    host = next(row for row in rows if row["id"] == "test_registration")
    try:
        validate([dict(host, environment="linux-cross")], Path.cwd())
    except ValueError as exc:
        if all(part in str(exc) for part in (host["id"], "linux-cross", "python, python-yaml")):
            return
        raise Failure(str(exc)) from exc
    raise Failure("host local accepted linux-cross")


if __name__ == "__main__":
    main(lambda config: None, verify)
