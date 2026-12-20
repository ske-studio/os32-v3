"""Convert a saved legacy system.cfg into a separate JSON file."""
import argparse
import json
from pathlib import Path
import re
import sys

FLAGS = {"KDEBUG", "BOOTSERIAL", "GUI", "CONSOLE_DUAL", "E82557",
         "E82557_PHYVENDOR", "USBDIAG", "SFS_LAN"}
NONZERO = {"CONSOLE_DUAL", "E82557", "E82557_PHYVENDOR"}


def convert(raw):
    result = {}
    for line in raw[:1023].split(b"\n"):
        name, sep, rhs = line.partition(b"=")
        key = name.strip(b" \t").decode("latin1")
        if not sep or key in result:
            continue
        token = re.split(rb"[ \t\r#;]", rhs.lstrip(b" \t"), maxsplit=1)[0]
        if key in FLAGS:
            match = re.match(rb"[+-]?[0-9]+", token)
            value = int(match[0]) if match else 0
            if not -2147483648 <= value <= 2147483647:
                raise ValueError(f"{key}: integer outside signed 32-bit range")
            result[key] = int(value != 0 if key in NONZERO else value == 1)
        elif key in {"GFX", "GFXDIAG", "SFS_LAN_PEER"}:
            if not re.fullmatch(rb'[\x20-\x7e]*', token) or b'"' in token or b'\\' in token:
                raise ValueError(f"{key}: expected unescaped printable ASCII")
            if key == "SFS_LAN_PEER" and token and not re.fullmatch(
                    rb"(?:[0-9A-Fa-f]{2}:){5}[0-9A-Fa-f]{2}", token):
                raise ValueError(f"{key}: expected empty value or MAC address")
            result[key] = token.decode("ascii")
    for line in raw.split(b"\n"):
        name, sep, rhs = line.partition(b"=")
        if sep and name.strip(b" \t\r\f") == b"GSERIAL_TIMEOUT":
            digits = rhs.strip(b" \t\r\f")
            seconds = int(digits) if len(raw) < 1024 and digits.isdigit() else 0
            if seconds > 21474836:
                raise ValueError("GSERIAL_TIMEOUT: seconds outside 0..21474836")
            result["GSERIAL_TIMEOUT"] = seconds
            break
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    try:
        if not args.source.exists():
            return 0
        if args.output.exists() and args.source.samefile(args.output):
            raise ValueError("use a separate output file")
        data = convert(args.source.read_bytes())
        args.output.write_text(json.dumps(data, indent=2) + "\n", encoding="utf-8")
    except (OSError, ValueError) as error:
        print(error, file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
