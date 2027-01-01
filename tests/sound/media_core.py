"""MEDIA_DESIGN §13. Feed an in-memory 1 kHz square wave through the real player."""
from pathlib import Path
import math
import struct
import subprocess
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.media import Failure, main, run
from tests.support import mkvgen, mp4gen
from tests.support.mpeg2gen import pes, stream, vob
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


def amplitude(samples, rate, hz):
    step = 2 * math.pi * hz / rate
    x = sum(v * math.cos(step * i) for i, v in enumerate(samples))
    y = sum(v * math.sin(step * i) for i, v in enumerate(samples))
    return 2 * math.hypot(x, y) / len(samples)


def aac_avi(frames, tag, config=b"\x12\x08"):
    def chunk(name, data):
        return name + struct.pack("<I", len(data)) + data + bytes(len(data) & 1)

    header = b"auds" + bytes(16) + struct.pack("<4I", 1024, 44100, 0, len(frames)) + bytes(20)
    fmt = struct.pack("<HHIIHHH", tag, 1, 44100, 10000, 1, 16, len(config)) + config
    stream = chunk(b"LIST", b"strl" + chunk(b"strh", header) + chunk(b"strf", fmt))
    movi = chunk(b"LIST", b"movi" + b"".join(chunk(b"00wb", f) for f in frames))
    return chunk(b"RIFF", b"AVI " + chunk(b"LIST", b"hdrl" + stream) + movi)


def aac_scenes(player, patent, fixture):
    # MEDIA_STAGE12_DESIGN §8. ADTS has a 13-bit length including the header.
    for name, rate, ch in (("tone", 44100, 1), ("st", 22050, 2)):
        data = (fixture / (name + ".aac")).read_bytes()
        frames = []
        while data:
            size = int.from_bytes(data[3:6], "big") >> 5 & 8191
            if not 7 < size <= len(data):
                raise Failure("AAC fixture")
            frames.append(data[:size])
            data = data[size:]
        data = b"".join(frames)
        args = [patent, "AAC", name]
        pcm = subprocess.check_output(args, input=data, timeout=10)
        if len(pcm) != len(frames) * 1024 * ch * 2:
            raise Failure("AAC frames")
        for side in range(ch):
            mid = memoryview(pcm).cast("h")[rate//4*ch+side:rate*3//4*ch:ch]
            if amplitude(mid, rate, 1000) < 2000:
                raise Failure("AAC pitch")
        if name == "tone":
            raw = [f[7:] for f in frames]
            ts = (fixture / "av264.ts").read_bytes()
            m4a = mp4gen.m4a(raw, bytes.fromhex("120856e500"))  # ffmpeg の普通の形
            m2ts = b"".join(bytes(4) + ts[i:i+188] for i in range(0, len(ts), 188))
            for kind, stream in (("M4A", m4a), ("MKA", mkvgen.mka(raw)), ("TS", ts),
                                 ("M2TS", m2ts), ("AVI", aac_avi(raw, 255)), ("AVI", aac_avi(raw, 0x706d))):
                out = subprocess.check_output([patent, "AAC", "packedtone" + kind], input=stream, timeout=10)
                if out != pcm:
                    print(f"FAIL {kind} frames")
                    raise Failure(f"{kind} frames")
                subprocess.run([player, "reject", "absent"], input=stream, check=True, timeout=10)
            movie = mp4gen.avc((fixture / "s.264").read_bytes(), raw)
            crop = mp4gen.avc((fixture / "crop.264").read_bytes(), raw, mov=True)
            mkv = (fixture / "av264.mkv").read_bytes()
            for scene, stream in enumerate((movie, crop, mkv, movie, movie), 150):
                out = subprocess.check_output([patent, "video", str(scene)], input=stream, timeout=10)
                if len(out) != (0 if scene == 153 else len(pcm)):
                    raise Failure("H264 audio frames")
            seek = (fixture / "seek.264").read_bytes()
            cases = [mp4gen.avc(seek, raw, case=c) for c in
                     ("seek", "late", "zeros", "empty", "damage", "cut")]
            cases.append((fixture / "seek.mkv").read_bytes())
            for scene, stream in enumerate(cases, 155):
                subprocess.run([patent, "video", str(scene)], input=stream, check=True, timeout=10)
            for scene, filename in enumerate(("high.264", "hd.264"), 162):
                stream = mp4gen.avc((fixture / filename).read_bytes(), raw)
                if subprocess.check_output([patent, "video", str(scene)], input=stream, timeout=10) != pcm:
                    raise Failure("H264 audio only")
            latm = ts.replace(b"\x0f\xe1\x01\xf0\0", b"\x11\xe1\x01\xf0\0")
            for why, stream in (("AAC LATM", latm), ("AAC", mp4gen.m4a(raw, b"")),
                                ("AAC", aac_avi(raw, 255, b"")), ("AAC", aac_avi(frames, 255)),
                                ("AAC Main", mp4gen.m4a(raw, b"\x0a\x08")),
                                ("AAC 5.1ch", mp4gen.m4a(raw, b"\x12\x30"))):
                subprocess.run([patent, "reject", why], input=stream, check=True, timeout=10)
        else:
            # Explicit SBR: type 5, 22050 Hz, stereo, extension 44100 Hz, LC.
            he = mp4gen.m4a([f[7:] for f in frames], bytes.fromhex("2b920800"), rate, ch)
            if subprocess.check_output([patent, "AAC", "packedHE"], input=he, timeout=10) != pcm:
                raise Failure("HE-AAC core")
        partial = subprocess.check_output([patent, "AAC", "gap" + name], input=data[7:], timeout=10)
        if len(partial) != len(pcm) - 2048 * ch:
            raise Failure("AAC partial start")
        crc = bytearray()
        for frame in frames:
            head = bytearray(frame[:7])
            head[1] &= 0xfe
            head[3:6] = (int.from_bytes(head[3:6], "big") + (2 << 5)).to_bytes(3, "big")
            crc += head + bytes(2) + frame[7:]
        if subprocess.check_output(args, input=crc, timeout=10) != pcm:
            print("FAIL ADTS crc")
            raise Failure("ADTS crc")
        after = subprocess.check_output(args + ["seek"], input=data, timeout=10)
        block = 1024 * ch * 2
        if after[:block] != bytes(block) or not any(after[block:2*block]):
            print("FAIL AAC seek")
            raise Failure("AAC seek")
        gap = bytes(100) if ch == 1 else b"\xff\0" * 18000
        dirty = b"".join(frames[:10]) + gap + b"".join(frames[10:])
        # §3-3 discards the frame immediately preceding the gap.
        recovered = subprocess.check_output([patent, "AAC", "gap" + name], input=dirty, timeout=10)
        if len(recovered) != len(pcm) - block:
            raise Failure("AAC resync")
        subprocess.run([patent, "AAC", "cut" + name], input=data[:-4], check=True, timeout=10,
                       stdout=subprocess.DEVNULL)
        multi = b"".join(f[:2] + bytes([f[2] | 1, f[3] & 63 | 128]) + f[4:] for f in frames)
        subprocess.run([patent, "multi"], input=multi, check=True, timeout=10)
        # 途中の区間だけ ch が違う録画: 無音で同じ長さになり、戻れば鳴る。
        mixed = subprocess.check_output(args, input=data[:sum(map(len, frames[:10]))] +
                                        multi[sum(map(len, frames[:10])):sum(map(len, frames[:20]))] +
                                        b"".join(frames[20:]), timeout=10)
        if len(mixed) != len(pcm) or any(mixed[10*block:20*block]) or mixed[30*block:31*block] != pcm[30*block:31*block]:
            raise Failure("AAC channel change")
        subprocess.run([player, "notbuilt"], input=data, check=True, timeout=10)


def ac3_scenes(player, fixture):
    # MEDIA_STAGE4_DESIGN §6. Frequencies and lengths follow the fixture inputs.
    st = (fixture / "st.ac3").read_bytes()
    for name, rate, ch, frames in [("st", 48000, 2, 49152), ("st44", 44100, 2, 44544),
                                   ("mono", 32000, 1, 32256), ("s51", 48000, 2, 24576),
                                   ("cut", 48000, 2, 15360)]:
        data = st[:3940] if name == "cut" else (fixture / (name + ".ac3")).read_bytes()
        args = [player, "AC-3", name]
        pcm = subprocess.check_output(args, input=data, timeout=10)
        if len(pcm) != frames * ch * 2:
            raise Failure(f"{name} AC-3 frame count")
        samples = memoryview(pcm).cast("h")
        if name in ("st", "st44"):
            left = samples[::ch]
            crossings = sum(a <= 500 < b for a, b in zip(left, left[1:]))
            if abs(crossings - 1000) > 2:
                raise Failure(f"{name} crossings {crossings}")
            after = subprocess.check_output(args + ["seek"], input=data, timeout=10)
            if len(after) != (26112 if name == "st" else 23040) * ch * 2:
                raise Failure(f"{name} AC-3 seek")
        if name in ("st", "mono"):
            mid = samples[rate*2//5*ch:rate*3//5*ch:ch]
            peak = amplitude(mid, rate, 1000)
            power = sum(v*v for v in mid) / len(mid)
            if not power or 1 - peak**2 / (2 * power) > 0.01**2:
                raise Failure(f"{name} residual")
            if name == "mono" and abs(peak - 4095) > 4095 * 0.03:
                raise Failure(f"mono amplitude {peak}")
        if name == "s51":
            for side, peaks in enumerate([(1955, 0, 1162, 977, 0, 0), (0, 1955, 1162, 0, 977, 0)]):
                mid = samples[4800*2+side:19200*2:2]
                for hz, target in zip((300, 500, 700, 1100, 1300, 60), peaks):
                    value = amplitude(mid, rate, hz)
                    if abs(value - target) > (target * 0.03 if target else 40):
                        raise Failure(f"AC-3 mix amplitude side {side} {hz} Hz {value}")
    for name, data in [("prefix", bytes(3) + st), ("E-AC-3", (fixture / "e.eac3").read_bytes())]:
        subprocess.run([player, name], input=data, check=True, timeout=10)


def ts_scenes(player, fixture, ps):
    data = (fixture / "av.ts").read_bytes()
    packets = [data[i:i+188] for i in range(0, len(data), 188)]
    # Scramble whole payloads, PES headers included. The tables stay clear.
    locked = b"".join(p if (p[1] & 31) * 256 + p[2] not in (0x100, 0x101) else
                      p[:3] + bytes([p[3] | 0x80]) +
                      p[4:(at := 5 + p[4] if p[3] & 0x20 else 4)] + bytes(b ^ 0x5a for b in p[at:])
                      for p in packets)
    split = 65*188
    reference = None
    for scene, movie in ((130, data), (130, b"".join(bytes(4) + p for p in packets)),
                         (130, b"".join(p + bytes(16) for p in packets)), (130, data[73:]),
                         (131, data[:split] + b"extra" + data[split:]),
                         (132, locked), (133, data[:-71])):
        pcm = subprocess.check_output([player, "video", str(scene)], input=movie, timeout=10)
        if reference is None:
            reference = pcm
        if scene <= 131 and pcm != reference:
            raise Failure("TS sound")

    # Reuse the S10 movie and its stale audio packets. Replace the MP2 PMT
    # entry with AC-3 and strip the four DVD substream bytes from each PES.
    pmt = packets[2].replace(b"\x03\xe1\x01", b"\x81\xe1\x01")
    movie = bytearray(packets[1] + pmt)
    broken = packets[0] + packets[1] + pmt + data[3*188:]
    for block in ps.split(b"\0\0\1\xba")[1:]:
        pos = 10  # after the pack header
        while pos < len(block):
            end = pos + 6 + int.from_bytes(block[pos+4:pos+6], "big")
            payload = block[pos:end]
            pos = end
            if payload[3] == 0xbe:
                movie += (b"\x47\x1f\xff\x10" + bytes(184)) * 11
                continue
            pid = 0x100
            if payload[3] == 0xbd:
                pid = 0x101
                payload = pes(0xbd, payload[6:14] + payload[18:])
            for j in range(0, len(payload), 184):
                part = payload[j:j+184]
                pad = 184 - len(part)
                movie += struct.pack(">BHB", 0x47, pid if j else pid | 0x4000, 0x30 if pad else 0x10)
                if pad:
                    movie += bytes([pad-1]) + bytes(pad-1)
                movie += part

    # Put private subtitles and an idle MP2 PID before the active AC-3.
    def table(entries):
        pmt = bytearray(packets[2])
        pmt[7] += len(entries) - 5
        pmt[22:22+len(entries)] = entries
        return packets[1] + pmt

    entries = bytes.fromhex("06 e103 f000 03 e102 f000 81 e101 f000")
    subtitle = pes(0xbd, b"subtitle", 0)
    private = b"\x47\x41\x03\x10" + subtitle.ljust(184, b"\xff")
    mixed = table(entries) + private + movie[376:]
    silent = table(entries[:5]) + private + movie[376:]
    for scene, data in (("34", movie), ("36", movie * 2), ("34", mixed),
                        ("134", broken), ("135", silent)):
        subprocess.run([player, "video", scene], input=data, stdout=subprocess.DEVNULL,
                       check=True, timeout=10)


def seek_scenes(player, fixture):
    pack = b"\0\0\1\xba"
    video_stream = stream(groups=30)
    blocks = vob(video_stream, 180).split(pack)[2:]
    shifted = vob(video_stream, 180, start=1000 * 90000).split(pack)[2:]
    movie = bytearray()
    unstamped = bytearray()
    silent_tail = bytearray()
    joined = bytearray()
    second = bytearray()
    previous = b""
    for i, block in enumerate(blocks):
        # Leave room for the 64 KiB tail and put a stale audio frame after each key.
        audio = block.index(b"\0\0\1\xbd")
        head = pack + block[:10] + pes(0xbe, bytes(1000))
        video = block[10:audio]
        extra = previous
        tail = block[audio:]
        previous = b""
        if i % 6 == 5 and i + 1 < len(blocks):
            previous, tail = tail, b""
        movie += head + video + extra + tail
        silent_tail += head + video + (extra + tail if i < 60 else b"")
        if i and i % 6 == 0:
            video = pes(0xe0, b"\x80\0\0" + video[14:])
        unstamped += head + video + block[audio:]
        joined += head + block[10:]
        second += head + shifted[i][10:]

    ts_scenes(player, fixture, movie)
    subprocess.run([player, "video", "98"], input=silent_tail, stdout=subprocess.DEVNULL,
                   check=True, timeout=10)
    avi = (fixture / "av.avi").read_bytes()
    end = avi.index(b"idx1")
    absolute = bytearray(avi)
    for i in range(end + 8, len(avi), 16):
        off, = struct.unpack_from("<I", avi, i + 8)
        struct.pack_into("<I", absolute, i + 8, avi.index(b"movi") + off)
    unfinished = bytearray(avi)
    struct.pack_into("<I", unfinished, avi.index(b"movi") - 4, 0)
    record = bytearray(avi)
    record[end+8:end+8] = struct.pack("<4sIII", b"rec ", 1, 0, 0)
    struct.pack_into("<I", record, end+4, len(record) - end - 8)
    struct.pack_into("<I", record, 4, len(record) - 8)
    # Stretch the audio timestamps to cover two one-second intervals.
    sound = bytearray(avi)
    struct.pack_into("<I", sound, avi.index(b"auds") + 24, 600)
    for scene, data in ((140, avi), (141, avi), (141, absolute),
                        (142, avi[:end]), (142, avi[:-1]),
                        (143, avi[:end-3000]), (144, avi), (140, unfinished),
                        (146, avi[:end]), (141, record), (145, sound)):
        subprocess.check_output([player, "video", str(scene)], input=data, timeout=10)
    cells = stream(groups=10)

    def cell(start):
        data = vob(cells, 60, start=start)
        return b"".join(pack + block[:10] + pes(0xbe, bytes(3000)) + block[10:]
                        for block in data.split(pack)[1:])

    reset = cell(0)
    jump = cell(60 * 90000)

    # Pad the GOPs so a 32 KiB read-ahead spans less than a second.
    gop = b"\0\0\1\xb8"
    raw = bytearray(stream(groups=150).replace(gop, b"\0\0\1\xb2" + bytes(8000) + gop))
    # The sequence header gives the peak in units of 400 bits/s.
    peak = round(len(raw) * 8 * 1.5 / 30 / 400)
    raw[8:12] = (peak << 14 | (int.from_bytes(raw[8:12], "big") & 0x3fff)).to_bytes(4, "big")
    header = cells[:cells.index(gop)]
    for scene, data in enumerate((movie, stream(groups=200), movie * 2, unstamped, joined + second,
                                  (reset + jump) * 5 + reset, raw, header), 34):
        subprocess.run([player, "video", str(scene)], input=data, stdout=subprocess.DEVNULL,
                       check=True, timeout=10)


def vob_scenes(player, fields):
    def play(scene, **kwargs):
        return subprocess.check_output([player, "video", str(scene)],
                                       input=vob(fields, **kwargs), timeout=10)

    left = memoryview(play(29, second=True)).cast("h")[::2]
    if len(left) != 13*1536 or amplitude(left, 48000, 1000) < 1000:
        raise Failure("FAIL VOB pitch")
    for bits, rate in ((16, 48000), (20, 48000), (24, 48000), (24, 96000)):
        pcm = play(30, bits=bits, rate=rate)
        if len(pcm) != 19200*4 or pcm.count(b"\x00\xc0\x00\x40") != 400:
            raise Failure(f"VOB LPCM {bits} bit {rate} Hz")
    play(31, bits=16, ch=6)
    play(32, mark=0)
    play(33, mark=9)
    # One picture and two audio frames: the sound must still start and finish.
    third = [i for i in range(len(fields)) if fields.startswith(b"\0\0\1\0", i)][2]
    subprocess.run([player, "video", "99"], input=vob(fields[:third] + b"\0\0\1\xb7", 1),
                   stdout=subprocess.DEVNULL, check=True, timeout=10)


def gray_mpeg1():
    # MEDIA_STAGE9E_DESIGN §7. One slice spans all three rows of a 64×48 frame.
    header = bytes.fromhex("000001b3 04003015 ffffe010 00000100 000ffff8 00000101")
    mb = "11" + "10010" * 4 + "0010" * 2
    bits = "000010" + mb * 6 + "00000001111" + mb * 6
    bits += "0" * (-len(bits) % 8)
    return header + int(bits, 2).to_bytes(len(bits) // 8, "big") + bytes.fromhex("000001b7")


def verify(config):
    fixture = Path("tests/support/fixtures/media")
    with tempfile.TemporaryDirectory() as tmp:
        player = Path(tmp) / "player"
        includes = [fixture, "sdk/include", "sdk/include/os32", "userland/lib", "lib",
                    "lib/media/minimp3", "lib/media/pl_mpeg", ".", "userland/lib/gfx/v2",
                    "sys/include", "lib/media/ac3", "lib/media/nestegg/include", "lib/dr_flac",
                    "lib/media/ogg", "lib/media/tremor"]
        flags = ["-O2", "-Wno-attributes", "-ffunction-sections", "-DHAVE_ALLOCA_H",
                 message_include(tmp), *("-I" + str(Path(p).resolve()) for p in includes)]
        gfx = Path("userland/lib/gfx/v2")
        common = [
            fixture / "player.c", Path("userland/cmds/mplay/src_media.c"),
            Path("userland/lib/msg/os32_msg.c"),
            *sorted(Path("userland/lib/media").glob("*.c")),
            *(gfx / f"mpeg_{name}.c" for name in ("block", "shape", "cpu", "idct", "words")),
            gfx / "ppc/mpeg_idct_fast.c", gfx / "ppc/mpeg_mc_fast.c",
            *sorted(Path("lib/media/ac3").glob("*.c")),
            Path("lib/media/nestegg/src/nestegg.c"), Path("lib/dr_flac/dr_flac_os32.c"),
            *sorted(Path("lib/media/ogg").glob("*.c")),
            *sorted(Path("lib/media/tremor").glob("*.c")),
        ]

        def objects(files, *extra):
            subprocess.run(["cc", *flags, *extra, "-c", *(p.resolve() for p in files)],
                           cwd=tmp, check=True)
            return [Path(tmp) / p.with_suffix(".o").name for p in files]

        link = "-Wl,--gc-sections,--wrap=gfx2_mpeg_items,--wrap=mpeg_cpu_run,--wrap=vout_show"
        base = objects(common)
        run("cc", link, *base, "-o", player)
        patent = Path(tmp) / "player_pat"
        formats = Path("userland/lib/media/formats.c")
        run("cc", *flags, "-DMEDIA_PATENT=1", "-c", formats, "-o", Path(tmp) / "formats_pat.o")
        extra = objects([*sorted(Path("lib/media/aacdec").glob("*.c")),
                         *sorted(Path("lib/media/h264bsd").glob("*.c")),
                         *sorted(Path("userland/lib/media/patent").glob("*.c"))],
                        "-I" + str(Path("lib/media/h264bsd").resolve()),
                        "-I" + str(Path("lib/media/aacdec").resolve()))
        run("cc", link, "-Wl,--wrap=h264bsdNextOutputPicture", *(p for p in base if p.name != "formats.o"),
            Path(tmp) / "formats_pat.o", *extra, "-o", patent)
        for exe in (player, patent):
            if subprocess.check_output([exe, "tiny"], timeout=10) != struct.pack("<48h", 1, *([0] * 47)) * 100:
                raise Failure("1 ms PCM samples")
            subprocess.run([exe, "fit"], check=True, timeout=10)
            subprocess.run([exe, "cue"], check=True, timeout=10)
        aac_scenes(player, patent, fixture)
        subprocess.run([player, "video", "0"], input=(fixture / "bars.m2v").read_bytes(),
                       check=True, timeout=10)
        for scene, name in (("short-pool", "bars.m2v"), ("refuse", "av.mpg")):
            subprocess.run([player, "video", scene], input=(fixture / name).read_bytes(),
                           stdout=subprocess.DEVNULL, check=True, timeout=10)
        for scene in ("1", "2", "3", "4hw", "4sw"):
            subprocess.run([player, "video", scene], input=(fixture / "bars.m1v").read_bytes(),
                           check=True, timeout=10)
        movies = ("av", "ashort", "vshort", "av", "av")
        for scene, name in enumerate(movies, start=5):
            pcm = subprocess.check_output([player, "video", str(scene)],
                                          input=(fixture / (name + ".mpg")).read_bytes(), timeout=10)
            if scene == 5:
                samples = memoryview(pcm).cast("h")
                crossings = sum(a <= 500 < b for a, b in zip(samples, samples[1:]))
                if abs(crossings - 1000) > 3:
                    raise Failure(f"PS crossings {crossings}")
        av = (fixture / "av.mpg").read_bytes()
        # Join a copy whose video PTS jump back 100 ms or forward 60 s.
        joined = []
        for ticks in (-9000, 5400000):
            second = bytearray(av)
            for at in (36, 6162):
                b = second[at:at + 5]
                pts = (b[0] >> 1 & 7) << 30 | b[1] << 22 | b[2] >> 1 << 15 | b[3] << 7 | b[4] >> 1
                pts += ticks
                second[at:at + 5] = bytes((b[0] & 0xf1 | pts >> 30 << 1, pts >> 22 & 255,
                                           pts >> 14 & 254 | 1, pts >> 7 & 255, pts << 1 & 254 | 1))
            joined.append(av + second)
        for scene, data in (*(("21", data) for data in joined), ("22", av)):
            subprocess.run([player, "video", scene], input=data, stdout=subprocess.DEVNULL,
                           check=True, timeout=10)
        # The last 1991 bytes are padding. Also cut the MP2 payload and PES header.
        for cut in (1, 1000, 2000, 2030):
            subprocess.run([player, "video", "11"], input=av[:-cut], stdout=subprocess.DEVNULL, check=True, timeout=10)
        # MEDIA_STAGE7_DESIGN §9-3, scenes 2–6 (player.c AV2 through SLOW2).
        for scene, name in enumerate(("av2.mpg", "bars.m2v", "bars.m2v", "film.m2v",
                                      "film.m2v", "field.m2v", "bars.m2v", "bars.m2v"), start=12):
            data = bytearray((fixture / name).read_bytes())
            if scene == 18:
                i = data.index(bytes.fromhex("000001b5")) + 5
                data[i] = (data[i] & ~6) | 4  # chroma_format 4:2:2
            pcm = subprocess.check_output([player, "video", str(scene)], input=data, timeout=10)
            if scene == 13:
                pts = subprocess.check_output([player, "video", "whole"], input=data, timeout=10)
                if len(pts) != 60 * 8 or pts != pcm:
                    raise Failure("MPEG-2 device timestamps")
                subprocess.run([player, "video", "whole-late"], input=data, check=True, timeout=10)
                # Keep only the opening sequence header and extension.
                seq = data[:data.index(bytes.fromhex("000001b8"))]
                single = seq + data[len(seq):].replace(seq, b"")
                assert single.count(b"\0\0\1\xb3") == 1
                subprocess.run([player, "video", "whole-seek"], input=single, check=True, timeout=10)
            if scene == 12 and not any(pcm):
                raise Failure("MPEG-2 PS silence")
        subprocess.run([player, "video", "20"], input=gray_mpeg1(), check=True, timeout=10)
        # §9-3 scene 7, frame pictures in interlaced sequences.
        for scene, name in enumerate(("ilace.m2v", "film32.m2v"), start=23):
            subprocess.run([player, "video", str(scene)], input=(fixture / name).read_bytes(),
                           check=True, timeout=10)
        subprocess.run([player, "video", "10"], input=av, check=True, timeout=10)
        fields = stream()
        for scene, data in (("25", fields), ("26", fields), ("27", stream(missing=True)),
                            ("28", stream(frames=True))):
            subprocess.run([player, "video", scene], input=data, check=True, timeout=10)
        vob_scenes(player, fields)
        ac3_scenes(player, fixture)
        seek_scenes(player, fixture)
        mkv = (fixture / "av.mkv").read_bytes()
        cues = mkv.rindex(b"\x1c\x53\xbb\x6b")
        unknown = mkv.replace(b"V_MPEG2", b"V_OTHER").replace(b"A_AC3", b"A_DTS")
        # Keep the first video BlockGroup, then a Void through the 17 MiB virtual EOF.
        group = mkv.index(bytes.fromhex("a04194a1418e81"))
        video = mkv[:group + 3 + 0x194]
        silent = video + b"\xec" + (0x10000000 + (17 << 20) - len(video) - 5).to_bytes(4, "big")
        # Replace CodecID and the adjacent type + default duration with AVC + type.
        avc = mkv.replace(b"\x87V_MPEG2\x83\x81\x01\x23\xe3\x83\x84\x02\x62\x5a\x00",
                          b"\x8fV_MPEG4/ISO/AVC\x83\x81\x01")
        for scene, data in enumerate((mkv, (fixture / "late.mkv").read_bytes(), mkv,
                                      mkv[:cues], mkv[:cues - 100], unknown, mkv, silent, avc), 120):
            subprocess.run([player, "video", str(scene)], input=data, stdout=subprocess.DEVNULL,
                           check=True, timeout=10)
        for scene, data in mp4gen.scenes(fixture):
            pcm = subprocess.check_output([player, "video", str(scene)], input=data, timeout=10)
            if scene in (100, 101):
                samples = memoryview(pcm).cast("h")
                crossings = sum(a <= 500 < b for a, b in zip(samples, samples[1:]))
                if abs(crossings - 1000) > 3:
                    raise Failure(f"MP4 crossings {crossings}")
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
        # MEDIA_STAGE3_DESIGN §6, scenes 1–8.
        tone = (fixture / "tone.flac").read_bytes()
        tagged = b"ID3" + bytes([3, 0, 0, 0, 0, 0, 100]) + bytes(100) + tone
        sine = (fixture / "sine.ogg").read_bytes()
        chain = sine + (fixture / "mono.ogg").read_bytes()
        for name, data, ch, frames, cycles in [
                ("FLAC", tone, 2, 11025, 250), ("FLAC", tagged, 2, 11025, 250),
                ("FLAC", (fixture / "hi.flac").read_bytes(), 1, 6000, 125),
                ("Vorbis", sine, 2, 88200, 2000), ("chain", chain, 2, 88200, 2000)]:
            pcm = subprocess.check_output([player, name, str(ch)], input=data, timeout=10)
            samples = memoryview(pcm).cast("h")[::ch]
            crossings = sum(a <= 500 < b for a, b in zip(samples, samples[1:]))
            if len(pcm) != frames * ch * 2 or abs(crossings - cycles) > 1:
                raise Failure(f"{name} frames {len(samples)}, crossings {crossings}")
        surround = bytearray(tone)
        surround[20] = (surround[20] & ~14) | (5 << 1)  # STREAMINFO channels - 1
        opus = b"OggS" + bytes([0, 2]) + bytes(20) + bytes([1, 8]) + b"OpusHead"
        for name, data in [("FLAC", surround), ("Opus", opus)]:
            subprocess.run([player, name], input=data, check=True, timeout=10)
        for name, ch, spb, seconds in [("IMA", 2, 1017, 1), ("MS", 1, 2036, 2)]:
            data = (fixture / (name.lower() + ".wav")).read_bytes()
            pcm = subprocess.check_output([player, name + " ADPCM", str(ch)], input=data, timeout=10)
            if len(pcm) != 11 * spb * ch * 2:
                raise Failure(f"{name} frame count")
            for c in range(ch):
                samples = memoryview(pcm).cast("h")[c:11025 * seconds * ch:ch]
                crossings = sum(a <= 0 < b for a, b in zip(samples, samples[1:]))
                amplitude = sum(map(abs, samples)) / len(samples)
                if abs(crossings - 525 * seconds) > 3 or not 9000 < amplitude < 15000:
                    raise Failure(f"{name} crossings {crossings}, amplitude {amplitude}")
        for name, ch, data, frames, mode in [
                ("PCM", 2, wave(16, 2, 96000), 48000, "seek"),
                ("PCM", 2, wave(16, 2, 96000), 48000 + 96000, "edges"),
                ("FLAC", 2, tone, 11025 - 5512, "seek"),
                ("Vorbis", 2, sine, 44100, "seek"),
                ("IMA ADPCM", 2, (fixture / "ima.wav").read_bytes(), 6 * 1017, "seek")]:
            pcm = subprocess.check_output([player, name, str(ch), mode], input=data, timeout=10)
            if len(pcm) != frames * ch * 2:
                raise Failure(f"{name} {mode} frames {len(pcm) // (2 * ch)}")
        # §6 scene 6: 20 frames remain, -8..+2 (§4 mutes frames until the reservoir refills).
        for name, ch in [("cbr", 2), ("vbr", 1)]:
            data = (fixture / (name + ".mp3")).read_bytes()
            pcm = subprocess.check_output([player, name, str(ch), "seek"], input=data, timeout=10)
            if not 12 <= len(pcm) // (1152 * 2 * ch) <= 22:
                raise Failure(f"{name} seek frames {len(pcm) // (1152 * 2 * ch)}")
        for args in [["-t", "1:60"], ["-t", "90"], ["-i", "-t", "0:01"]]:
            if subprocess.run([player, *args, "a.wav"], timeout=10).returncode != 2:
                raise Failure(f"mplay usage {args}")


if __name__ == "__main__":
    main(lambda config: None, verify)
