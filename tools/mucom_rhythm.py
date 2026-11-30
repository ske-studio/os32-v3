"""Generate OS32's six MIT-licensed placeholder rhythm recordings."""
import argparse
from pathlib import Path
import struct
import wave

RATE = 22050
# Name, duration in samples, oscillator Hz, tonal and noise gains.
DRUMS = (
    ("BD", 5512, 62, 26000, 0),
    ("SD", 3308, 180, 7000, 18500),
    ("TOP", 9922, 0, 0, 16000),
    ("HH", 1213, 0, 0, 17000),
    ("TOM", 4630, 145, 24000, 0),
    ("RIM", 310, 1200, 15000, 9000),
)


def sine(phase):
    # Bhaskara I approximation on a half cycle.
    half = RATE // 2
    x = phase % half
    product = x * (half - x)
    return (1 if phase < half else -1) * 16 * product * 32767 // (5 * half * half - 4 * product)


def generate(directory):
    directory.mkdir(parents=True, exist_ok=True)
    for name, length, hz, tone, noise in DRUMS:
        state, previous, phase = 0xACE1, 0, 0
        data = bytearray()
        for i in range(length):
            state = (state >> 1) ^ (0xB400 if state & 1 else 0)
            white = state - 32768
            high = (white - previous) // 2
            previous = white
            phase = (phase + hz + (hz * (length-i) ** 3 // length**3)) % RATE
            value = (tone * sine(phase) + noise * (high if name in ("HH", "TOP") else white)) // 32768
            data.extend(struct.pack("<h", value * (length-i)**3 // length**3))
        with wave.open(str(directory / f"2608_{name}.WAV"), "wb") as wav:
            wav.setparams((1, 2, RATE, 0, "NONE", "not compressed"))
            wav.writeframes(data)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("directory", type=Path)
    generate(parser.parse_args().directory)
