# 期待の出所: docs/decisions/ppc/PPC_SHELL_ALIGN_X86_DESIGN.md「撤去前の検査登録」。
from pathlib import Path
import sys
from tempfile import TemporaryDirectory

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.registry import load, validate
from tests.support.media import Failure, main


def verify(config):
    try:
        rows = load(Path.cwd())
    except ValueError as exc:
        raise Failure(str(exc)) from exc

    host = next(row for row in rows if row["id"] == "test_registration")
    with TemporaryDirectory() as tmp:
        root = Path(tmp)
        body = root / "tests/infra/test_registration.py"
        body.parent.mkdir(parents=True)
        tool = "qemu" + "-x86_64"
        spec = root / host["spec"]["path"]
        spec.parent.mkdir(parents=True)
        spec.touch()
        row = dict(host, arch={"x86": ["local"]}, environment="python")
        # Direct list and a runner variable, as tests/input/input_policy_abi.py writes it.
        for text in (f'subprocess.run(["{tool}", "program"])',
                     f'runner = {tool!r}\nsubprocess.run([runner, exe])'):
            body.write_text(text)
            try:
                validate([row], root)
            except ValueError as exc:
                if str(exc) != "test_registration: environment python has no qemu; use a cross environment":
                    raise Failure(str(exc)) from exc
            else:
                raise Failure("python accepted qemu command")
        validate([dict(row, environment="linux-x86-cross")], root)

    try:
        validate([dict(host, environment="linux-cross")], Path.cwd())
    except ValueError as exc:
        if all(part in str(exc) for part in (host["id"], "linux-cross", "python, python-yaml")):
            return
        raise Failure(str(exc)) from exc
    raise Failure("host local accepted linux-cross")


if __name__ == "__main__":
    main(lambda config: None, verify)
