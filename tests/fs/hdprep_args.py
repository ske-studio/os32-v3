"""Exercise the stage-one argument table against the product parser."""
import ctypes
from pathlib import Path
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT))
from tests.support.media import Failure, main


def verify(config):
    with tempfile.TemporaryDirectory() as directory:
        lib = Path(directory) / "plan.so"
        subprocess.run(["cc", "-shared", "-fPIC", "-I.", "-Isys/platform/pc98",
                        "userland/shell/hdprep_plan.c", "-o", lib], cwd=ROOT, check=True)
        parse = ctypes.CDLL(str(lib)).hdprep_parse_args
        valid = [((), -1, 131072), *(((str(n),), n, 131072) for n in range(4)),
                 (("8",), -1, 8), (("256",), -1, 256), (("131072",), -1, 131072), (("032",), -1, 32),
                 (("32",), -1, 32), (("1", "32"), 1, 32), (("hd4", "32"), 4, 32),
                 (("hd12",), 12, 131072), (("hd2147483647",), 2147483647, 131072)]
        invalid = [(word,) for word in ("4", "7", "131073", "01", "lo0", "", "+8", "-8",
                   "8x", "9" * 80, "hd0", "hd3", "hd04", "hd+4", "hd4x", "hd2147483648")]
        invalid += [("32", "1"), ("1", ""), ("1", "32", "8")]
        for words, drive, size in valid + [(words, None, None) for words in invalid]:
            args = (ctypes.c_char_p * len(words))(*(word.encode() for word in words))
            requested, mb = ctypes.c_int(), ctypes.c_ulong()
            rc = parse(len(words), args, ctypes.byref(requested), ctypes.byref(mb))
            if (rc == 0) != (drive is not None) or (rc == 0 and
                    (requested.value, mb.value) != (drive, size)):
                raise Failure(f"argument table mismatch {words!r}")


if __name__ == "__main__":
    main(lambda config: None, verify)
