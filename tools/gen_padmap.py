"""Compile the USB subset in PADMAP_P0_DESIGN §§2–4 to PMAP v1."""
import argparse
from pathlib import Path
import re
import struct
import sys
import tempfile

PLATFORMS = ("Linux", "Windows", "Mac OS X")
BUTTONS = ("dpup", "dpdown", "dpleft", "dpright", "start", "back",
           "leftstick", "rightstick", "leftshoulder", "rightshoulder",
           None, None, "a", "b", "x", "y")
STICKS = ("leftx", "lefty", "rightx", "righty")
OUTPUTS = BUTTONS + STICKS + ("lefttrigger", "righttrigger")
IGNORED = ("guide", "misc1", "paddle1", "paddle2", "paddle3", "paddle4", "touchpad")


def usb_key(guid):
    if not re.fullmatch(r"03000000([0-9A-Fa-f]{4}0000){3}", guid):
        raise ValueError(f"invalid USB GUID {guid}")
    key = struct.unpack_from("<H2xH2xH", bytes.fromhex(guid), 4)
    if not key[0] or not key[1]:
        raise ValueError("zero VID or PID")
    return key


def encode(output, source):
    axis = re.fullmatch(r"([+-]?)a0*([0-7])(~?)", source)
    if axis:
        sign, number, invert = axis.groups()
        if sign and output in STICKS:
            raise ValueError("half axis on stick")
        if not sign and output in BUTTONS:
            raise ValueError("full axis on button")
        base = {"": 0x60, "+": 0x68, "-": 0x70}[sign]
        return (base + int(number)) | (0x80 if invert else 0)
    if output in STICKS:
        raise ValueError("stick requires full axis")
    button = re.fullmatch(r"b0*([0-9]|[12][0-9]|3[01])", source)
    if button:
        return 0x20 + int(button[1])
    match = re.fullmatch(r"h0*([01])\.0*([1248])", source)
    if match:
        hat, mask = map(int, match.groups())
        return 0x40 + 16 * hat + mask
    raise ValueError(f"invalid source {source!r}")


def parse(line):
    fields = [field.strip() for field in line.split(",")]
    if not fields[-1]:
        fields.pop()
    if len(fields) < 2 or not fields[1]:
        raise ValueError("missing controller name")
    key = usb_key(fields[0])
    seen = set()
    platform = None
    values = {}
    for field in fields[2:]:
        output, _, source = field.partition(":")
        if output in seen:
            raise ValueError(f"duplicate {output}")
        seen.add(output)
        if output == "platform":
            if source not in PLATFORMS:
                raise ValueError(f"unsupported platform {source!r}")
            platform = source
        elif output in OUTPUTS:
            values[output] = encode(output, source)
        elif output in IGNORED:
            encode(output, source)
        else:
            raise ValueError(f"unknown field {field!r}")
    if platform is None or not values:
        raise ValueError("platform and mapping required")
    record = struct.pack("<3H2x", *key) + bytes(values.get(k, 0) for k in OUTPUTS)
    return key, platform, record + bytes(34)


def compile_table(lines, candidates):
    groups = {}
    for number, raw in enumerate(lines, 1):
        line = raw.strip()
        if not line or line.startswith("#"):
            continue
        try:
            key, platform, record = parse(line)
        except ValueError as exc:
            raise ValueError(f"line {number}: {exc}") from exc
        group = groups.setdefault(key, {})
        previous, first = group.setdefault(platform, (record, number))
        if previous != record:
            raise ValueError(f"line {number}: conflicts with line {first} ({platform})")
        if candidates and first != number:
            print(f"line {number}: duplicate of line {first}", file=sys.stderr)

    if len(groups) > 64:
        raise ValueError("more than 64 keys")
    data = bytearray(struct.pack("<4sHHI", b"PMAP", 1, 64, len(groups)))
    for key in sorted(groups):
        group = groups[key]
        chosen = min(group, key=PLATFORMS.index) if candidates else next(iter(group))
        record, first = group[chosen]
        for platform, (other, number) in group.items():
            if platform == chosen:
                continue
            if not candidates and record != other:
                raise ValueError(f"line {number}: conflicts with line {first}")
            if candidates:
                print(f"line {number}: dropped {platform} for {chosen}", file=sys.stderr)
        data.extend(record)
    return data


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--candidates", action="store_true", help="rank test candidates only")
    parser.add_argument("input", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    try:
        with args.input.open(encoding="utf-8") as lines:
            data = compile_table(lines, args.candidates)
        args.output.parent.mkdir(parents=True, exist_ok=True)
        with tempfile.TemporaryDirectory(dir=args.output.parent) as tmp:
            path = Path(tmp) / "padmap.bin"
            path.write_bytes(data)
            path.replace(args.output)
    except (OSError, ValueError) as exc:
        parser.error(str(exc))


if __name__ == "__main__":
    main()
