"""Verify two naturally drained PC-98 captures of the MUCOM finite fixture."""

import argparse
import base64
import gzip
import json
from pathlib import Path
import struct

TAKES = 2  # ユーザー 12-03「2回ででなければそれで良いです」
RATE = 22050
FRAME_BYTES = 4
PERIOD = 256
ZERO = bytes(FRAME_BYTES)
PERIOD_RECORD = struct.Struct("<11I")
RING_FRAMES = 4096
MARGIN = 128
APPEND_PI = 1
APPEND_MARGIN = 2
PERIOD_MARGIN = 4
REFERENCE = Path(__file__).resolve().parents[3] / "tests/support/fixtures/mucom88/finite.pcm.gz"


def compare(actual, expected, frame_base=0):
    if len(actual) % FRAME_BYTES:
        return ["PCM ends in a partial stereo frame"]
    if actual == expected:
        return []
    errors = []
    if len(actual) != len(expected):
        errors.append(f"frames={len(actual)//4}, expected={len(expected)//4}")
    first = next((i for i, (a, b) in enumerate(zip(actual, expected)) if a != b),
                 min(len(actual), len(expected)))
    errors.append(f"first differing byte={first + frame_base * FRAME_BYTES} "
                  f"(frame {first // FRAME_BYTES + frame_base})")
    # Report zero runs containing at least one unexpected silent stereo frame.
    first_zero = None
    unexpected = False
    for frame, sample in enumerate(struct.iter_unpack("<4s", actual)):
        offset = frame * FRAME_BYTES
        if sample[0] == ZERO:
            if first_zero is None:
                first_zero = frame
            unexpected |= expected[offset:offset + FRAME_BYTES] != ZERO
        elif first_zero is not None:
            if unexpected:
                errors.append(f"unexpected silence [{first_zero + frame_base}, {frame + frame_base})")
            first_zero = None
            unexpected = False
    if first_zero is not None and unexpected:
        errors.append(f"unexpected silence [{first_zero + frame_base}, "
                      f"{len(actual) // FRAME_BYTES + frame_base})")
    return errors


def verify_ring(directory, expected):
    meta = json.loads((directory / "capture.json").read_text())
    required = {
        "device": "soft_opna", "rate": RATE, "period": PERIOD, "lead": 7,
        "stop": "drain", "rc": 0, "underruns": 0, "epoch": 0, "lost": 0,
        "written": len(expected) // FRAME_BYTES,
        "played": len(expected) // FRAME_BYTES,
    }
    errors = [f"{key}={meta.get(key)!r}, expected {value!r}"
              for key, value in required.items()
              if type(meta.get(key)) is not type(value) or meta[key] != value]
    for name in ("submitted.pcm", "dma.pcm"):
        actual = (directory / name).read_bytes()
        errors.extend(f"{name}: {error}" for error in compare(actual, expected))
    periods = meta.get("periods")
    data_periods = meta.get("data_periods")
    if (type(periods) is not int or type(data_periods) is not int
            or not 0 <= data_periods <= periods <= 640):
        errors.append("invalid period counts")
        return errors, 0
    period_bytes = PERIOD * FRAME_BYTES
    if data_periods * period_bytes != len(expected):
        errors.append(f"data_periods={data_periods}, expected={len(expected) // period_bytes}")
    tail = (directory / "dma-tail.pcm").read_bytes()
    if len(tail) != (periods - data_periods) * period_bytes or any(tail):
        errors.append("invalid DMA tail length or nonzero tail PCM")
    records = (directory / "periods.bin").read_bytes()
    if len(records) != periods * PERIOD_RECORD.size:
        errors.append("invalid period log length")
        return errors, 0
    last_data = 0
    played = 0
    max_pi_copy_us = 0
    margin_periods = 0
    for i, record in enumerate(PERIOD_RECORD.iter_unpack(records)):
        n, first, before, after, _, from_pi, copy_us, append_ms, last_hw, hw, flags = record
        if n > PERIOD or first != (played if n else 0xffffffff):
            errors.append(f"period {i}: invalid frame range (first={first}, count={n})")
            break
        if before >= RING_FRAMES or after >= RING_FRAMES or from_pi > 1:
            errors.append(f"period {i}: invalid DMA position or PI flag")
            break
        if (last_hw >= RING_FRAMES or hw >= RING_FRAMES
                or flags & ~(APPEND_PI | APPEND_MARGIN | PERIOD_MARGIN)
                or (not n and any((append_ms, last_hw, hw, flags)))):
            errors.append(f"period {i}: invalid append record")
            break
        if flags & APPEND_MARGIN and (
                not flags & APPEND_PI or not flags & PERIOD_MARGIN
                or hw != last_hw or hw % PERIOD < PERIOD - MARGIN):
            errors.append(f"period {i}: invalid PI margin exception")
            break
        if flags & PERIOD_MARGIN:
            margin_periods += 1
        if n:
            last_data = i + 1
        if from_pi:
            max_pi_copy_us = max(max_pi_copy_us, copy_us)
        played += n
    if (last_data, played) != (data_periods, meta.get("played")):
        errors.append("period log totals disagree with capture.json")
    if meta.get("max_pi_copy_us") != max_pi_copy_us:
        errors.append("PI copy maximum disagrees with period log")
    return errors, margin_periods


def external_pcm(directory):
    paths = sorted(directory.glob("*.json"))
    if len(paths) < 2:
        raise ValueError("need pre-playback and post-start /api/sound windows")
    pcm = bytearray()
    end = None
    for index, path in enumerate(paths):
        window = json.loads(path.read_text())
        rate = window["rate"]
        if window["ok"] is not True or type(rate) is not int:
            raise ValueError(f"{path.name}: invalid /api/sound window")
        if rate == 8000 and end is None:
            continue
        if rate != RATE:
            raise ValueError(f"{path.name}: external rate {rate}, expected {RATE} Hz")
        raw = base64.b64decode(window["pcm"], validate=True)
        frames, stop = window["frames"], window["frames_total"]
        if (type(frames) is not int or type(stop) is not int or not 0 <= frames <= stop
                or len(raw) != frames * FRAME_BYTES):
            raise ValueError(f"{path.name}: invalid /api/sound window")
        start = stop - frames
        if end is None:
            # With a pre-playback 22.05 kHz window, exclude the old samples.
            # After a boot-rate window, keep the first full 22.05 kHz window.
            end = stop if index == 0 else start
        if not start <= end <= stop:
            raise ValueError(f"{path.name}: gap or reset in external PCM windows")
        pcm.extend(raw[(end - start) * FRAME_BYTES:])
        end = stop
    return pcm


def onset(pcm):
    return next((i for i, (sample,) in enumerate(struct.iter_unpack("<4s", pcm))
                 if sample != ZERO), None)


def verify_external(directory, expected):
    actual = external_pcm(directory)
    start = onset(actual)
    if start is None:
        return ["external capture has no audible frames"]
    first = onset(expected)
    if first is None:
        raise ValueError("reference has no audible frames")
    # Align the onset once. Compare all remaining fixture frames, including
    # internal silence and DRAIN padding, without re-aligning across a gap.
    aligned = actual[start * FRAME_BYTES:(start - first) * FRAME_BYTES + len(expected)]
    return compare(aligned, expected[first * FRAME_BYTES:], first)


def show(directory, label, errors):
    print(f"{directory.name} {label}: {'FAIL' if errors else 'PASS'}")
    for error in errors:
        print(f"  {error}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("captures", type=Path)
    parser.add_argument("--external-only", action="store_true",
                        help="check /api/sound without guest files for the product image")
    args = parser.parse_args()
    expected = gzip.decompress(REFERENCE.read_bytes())
    expected += bytes(-len(expected) % (PERIOD * FRAME_BYTES))
    passed = 0
    for number in range(1, TAKES + 1):
        directory = args.captures / f"take-{number:02d}"
        ring_errors = []
        if not args.external_only:
            try:
                ring_errors, margin_periods = verify_ring(directory, expected)
                print(f"{directory.name} periods with PI margin append: {margin_periods}")
            except (OSError, ValueError, TypeError, AttributeError) as exc:
                ring_errors = [str(exc)]
            show(directory, "guest ring match", ring_errors)
        try:
            external_errors = verify_external(directory / "sound", expected)
        except (OSError, ValueError, TypeError, KeyError, AttributeError) as exc:
            external_errors = [str(exc)]
        show(directory, "external PCM", external_errors)
        if not ring_errors and not external_errors:
            passed += 1
    print(f"{passed}/{TAKES} {'external PCM' if args.external_only else 'guest ring + external PCM'} PASS")
    return int(passed != TAKES)


if __name__ == "__main__":
    raise SystemExit(main())
