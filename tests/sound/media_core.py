"""MEDIA_DESIGN §13. Feed an in-memory 1 kHz square wave through the real player."""
from pathlib import Path
import struct
import subprocess
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.media import Failure, main, run
from tests.support.messages import message_include


def wave(bits, channels, frames, tag=1, rate=48000, tail=b""):
    width = bits // 8
    stride = channels * width
    fmt = struct.pack("<HHIIHH", tag, channels, rate, rate * stride, stride, bits)
    if tag == 0xfffe:
        fmt += struct.pack("<HHI", 22, bits, 0) + bytes.fromhex("0100000000001000800000aa00389b71")
    period = b"".join((bytes([128 + x]) if bits == 8 else
                       (x << (bits - 8)).to_bytes(width, "little", signed=True))
                      * (rate // 2000 * channels) for x in (-64, 64))
    data = period * (frames // (rate // 1000))
    body = b"WAVEJUNK\x01\0\0\0x\0fmt " + struct.pack("<I", len(fmt)) + fmt
    body += b"data" + struct.pack("<I", 0xffffffff) + data + tail + bytes(stride - 1)
    return b"RIFF" + struct.pack("<I", len(body)) + body


def verify(config):
    fixture = Path("tests/support/fixtures/media")
    with tempfile.TemporaryDirectory() as tmp:
        player = Path(tmp) / "player"
        run("cc", "-O2", "-Wno-attributes", "-I" + str(fixture), "-Isdk/include",
            "-Isdk/include/os32", "-Iuserland/lib", "-Ilib", "-Ilib/media/minimp3", message_include(tmp),
            "-ffunction-sections", "-Wl,--gc-sections", fixture / "player.c", *sorted(Path("userland/lib/media").glob("*.c")),
            "-o", player)
        for name, ch, frames in [("cbr", 2, 46080), ("vbr", 1, 46080), ("plain", 1, 23616)]:
            data = (fixture / (name + ".mp3")).read_bytes()
            pcm = subprocess.check_output([player, name, str(ch)], input=data, timeout=10)
            if len(pcm) != frames * ch * 2:
                raise Failure(f"{name} MP3 frame count")
            samples = memoryview(pcm).cast("h")[::ch]
            # Ignore near-silence in encoder delay and padding.
            crossings = sum(a <= 500 < b for a, b in zip(samples, samples[1:]))
            if abs(crossings - 1000) > 2:
                raise Failure(f"{name} MP3 rising crossings: {crossings}")
        for bits, ch, frames in [(16, 2, 4800), (16, 2, 480000), (8, 1, 4800),
                                 (24, 2, 480000), (24, 1, 4800), (16, 1, 0)]:
            data = wave(bits, ch, frames, 0xfffe if bits == 24 else 1)
            pcm = subprocess.check_output([player], input=data, timeout=10)
            if len(pcm) != frames * ch * 2:
                raise Failure("PCM frame count")
            if pcm.count(b"\x00\xc0\x00\x40") != frames // 48:
                raise Failure("PCM rising crossings")
        for bits, ch, rate in [(24, 2, 96000), (16, 1, 192000)]:
            pcm = subprocess.check_output([player], input=wave(bits, ch, rate, rate=rate), timeout=10)
            if len(pcm) != 48000 * ch * 2 or pcm.count(b"\x00\xc0\x00\x40") != 1000:
                raise Failure(f"{rate} Hz PCM")
        # Average one more group and drop the last three frames at EOF.
        tail = struct.pack("<7h", -30000, -20000, -10000, 20000, 1, 2, 3)
        data = wave(16, 1, 19200, rate=192000, tail=tail)
        pcm = subprocess.check_output([player], input=data, timeout=10)
        if len(pcm) != 4801 * 2 or pcm[-2:] != struct.pack("<h", -10000):
            raise Failure("192 kHz average and eof")
        # Groups of three span the 32 KiB read boundary.
        data = wave(16, 2, 144000, rate=144000, tail=struct.pack("<6h", 6000, -9000, 0, -3000, -3000, 0))
        pcm = subprocess.check_output([player], input=data, timeout=10)
        stereo = (struct.pack("<hh", -16384, -16384) * 24 + struct.pack("<hh", 16384, 16384) * 24) * 1000
        if pcm != stereo + struct.pack("<hh", 1000, -4000):
            raise Failure("144 kHz stereo average")
        subprocess.run([player, "192001"], input=wave(16, 1, 192, rate=192001), check=True)
        for tag, name in [(1, "PCM"), (99, "WAV")]:
            subprocess.run([player, name], input=wave(16, 3, 48, tag), check=True)


if __name__ == "__main__":
    main(lambda config: None, verify)
