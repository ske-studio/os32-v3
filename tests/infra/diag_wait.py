"""Check direct blocking input calls, including inactive C branches."""
from pathlib import Path
import re
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.media import Failure, main

# Path, function, allowed calls (one per entry), reason.
EXCEPTIONS = [
    ("userland/diag/x86/faulttest.c", "main", ["kbd_getchar", "kbd_getchar"], "対話選択と wait の park"),
    ("userland/diag/x86/raw_wait_test.c", "probe",
     ["kbd_getchar", "kbd_getkey", "ime_getchar", "ime_getkey", "serial_getchar"], "待ち中の終了"),
    ("userland/diag/x86/raw_wait_test.c", "parent_run", ["ime_getchar", "ime_getkey"], "終了後の IME 回収"),
    ("userland/diag/audit_test.c", "main", ["serial_getchar", "ime_getkey"], "ブロック中の監査"),
    ("userland/ppc/in2prob.c", "probe", ["kbd_getkey"], "最終待ちで STOP による回収を観測"),
]
SKIP = re.compile(r"""//[^\n]*|/\*.*?\*/|"(?:\\.|[^"\\])*"|'(?:\\.|[^'\\])*'""", re.S)
TOKEN = re.compile(r"\b((?:kbd|ime)_get(?:key|char)|serial_getchar|getchar|getch)\s*\("
                   r"|\b(\w+)\s*\([^(){};]*\)\s*\{|[{}]")


def verify(config):
    allowed = {(path, name): calls.copy() for path, name, calls, reason in EXCEPTIONS}
    for pattern in ("diag/**/*", "ppc/**/*", "system/gfxdiag*"):
        for path in Path("userland").glob(pattern):
            if path.suffix not in (".c", ".h"):
                continue
            source = SKIP.sub(" ", path.read_text())
            depth, function = 0, None
            for token in TOKEN.finditer(source):
                call, name = token.groups()
                if call:
                    calls = allowed.get((str(path), function), [])
                    if call not in calls:
                        raise Failure(f"{path}: blocking {call} in {function}")
                    calls.remove(call)
                elif token[0] == "}":
                    depth -= 1
                    if depth == 0:
                        function = None
                else:
                    if depth == 0:
                        function = name
                    depth += 1


if __name__ == "__main__":
    main(lambda config: None, verify)
