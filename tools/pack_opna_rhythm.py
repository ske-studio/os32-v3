"""Build an OPNA ADPCM-A rhythm pack from six mono S16 WAV files."""
import argparse
import os
from pathlib import Path
import struct
import tempfile
import wave

VOICES = ("BD", "SD", "TOP", "HH", "TOM", "RIM")
STEPS = [16 * 11**i // 10**i for i in range(49)]
INDEX = (-1, -1, -1, -1, 2, 5, 7, 9)


def encode(data):
    acc = index = 0
    out = bytearray()
    for i, (target,) in enumerate(struct.iter_unpack("<h", data)):
        best = None
        for code in range(16):
            magnitude = code & 7
            delta = (2 * magnitude + 1) * STEPS[index] // 8
            value = (acc + (-delta if code & 8 else delta) + 2048) % 4096 - 2048
            choice = (abs(target - value * 16), code, value)
            if best is None or choice < best:
                best = choice
        _, code, acc = best
        index = max(0, min(48, index + INDEX[code & 7]))
        if i % 2:
            out[-1] |= code
        else:
            out.append(code << 4)
    return out


def build(directory):
    header = bytearray(struct.pack("<4sHH", b"RPAK", 1, 6))
    payload = bytearray()
    for voice in VOICES:
        path = directory / f"2608_{voice}.WAV"
        try:
            with wave.open(str(path), "rb") as src:
                count, rate = src.getnframes(), src.getframerate()
                offset = 80 + len(payload)
                if not count or offset + (count + 1) // 2 > 262144:
                    raise ValueError("invalid sample count")
                if (src.getnchannels(), src.getsampwidth(), src.getcomptype()) != (1, 2, "NONE"):
                    raise ValueError("expected uncompressed mono S16")
                if not 4000 <= rate <= 96000:
                    raise ValueError("invalid sample rate")
                data = src.readframes(count)
                if len(data) != count * 2:
                    raise ValueError("truncated sample data")
        except (EOFError, wave.Error, ValueError) as exc:
            raise ValueError(f"{path}: {exc}") from exc
        header.extend(struct.pack("<III", offset, count, rate))
        payload.extend(encode(data))
    return header + payload


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("directory", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    try:
        data = build(args.directory)
        with tempfile.NamedTemporaryFile(dir=args.output.parent, delete=False) as tmp:
            try:
                tmp.write(data)
                tmp.close()
                os.chmod(tmp.name, 0o644)
                os.replace(tmp.name, args.output)
            finally:
                Path(tmp.name).unlink(missing_ok=True)
    except (OSError, ValueError) as exc:
        parser.exit(1, f"{exc}\n")


if __name__ == "__main__":
    main()
