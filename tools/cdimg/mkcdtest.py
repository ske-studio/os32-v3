"""Build original CD fixtures for the OS32 guest. Usage: mkcdtest.py DIRECTORY."""
import argparse
from pathlib import Path
import shutil
import struct
import subprocess
import tempfile
import wave


def msf(n):
    return f"{n // 4500:02}:{n // 75 % 60:02}:{n % 75:02}"


def raw(data, stride=2352, mode=1, start=0):
    result = bytearray()
    for offset in range(0, len(data), 2048):
        time = msf(start + offset // 2048 + 150)
        header = b"\0" + b"\xff" * 10 + b"\0" + bytes.fromhex(time.replace(":", ""))
        sector = header + bytes([mode]) + bytes(8 if mode == 2 else 0)
        result.extend((sector + data[offset:offset + 2048]).ljust(stride, b"\0"))
    return result


def tone(hz, order="<"):
    pair = [struct.pack(order + "hh", v, v) for v in (6000, -6000)]
    period = b"".join(pair[(i * hz * 2 // 44100) % 2] for i in range(44100))
    return period * 5


def iso(out):
    with tempfile.TemporaryDirectory() as temp:
        root = Path(temp)
        (root / "HELLO.TXT").write_bytes(b"Hello from OS32!\n")
        (root / "OLD.TXT").write_bytes(b"first session\n")
        first = out / "t.iso"
        cmd = ["genisoimage", "-quiet", "-no-pad", "-V", "OS32"]
        subprocess.run([*cmd, "-o", first, root], check=True)
        data = first.read_bytes()
        data = data.ljust(64 * 2048, b"\0")
        first.write_bytes(data)
        (root / "OLD.TXT").unlink()
        (root / "NEW.TXT").write_bytes(b"last session\n")

        def session(start, merge=True):
            args = ["-M", first] if merge else []
            result = bytearray(subprocess.check_output([*cmd, *args, "-C", f"0,{start}", root]))
            # OS32 uses absolute LBAs including the space between sessions.
            total = start + len(result) // 2048
            struct.pack_into("<I", result, 16 * 2048 + 80, total)
            struct.pack_into(">I", result, 16 * 2048 + 84, total)
            return result

        sectors = len(data) // 2048
        return data, session(sectors), session(sectors + 750 + 11400), session(45000, False)


def ccd(path, sessions):
    lines = ["[CloneCD]", "Version=3", "[Disc]", f"Sessions={len(sessions)}",
             "DataTracksScrambled=0"]
    entries = 0
    for session, tracks in enumerate(sessions, 1):
        _, start, _, count = tracks[-1]
        for point, lba, _, _ in [*tracks, (0xa2, start + count, 0, 0)]:
            lines.extend([f"[Entry {entries}]", f"Session={session}",
                          f"Point=0x{point:02x}", f"PLBA={lba}"])
            entries += 1
    for tracks in sessions:
        for n, start, mode, _ in tracks:
            lines.extend([f"[TRACK {n}]", f"MODE={mode}", f"INDEX 1={start}"])
    path.write_text("\n".join(lines) + "\n")


def mds(out, name, sessions):
    at = 88 + 24 * len(sessions)
    footer = at + sum(map(len, sessions)) * 88
    buf = bytearray(footer + 16)
    struct.pack_into("<16sBBHH", buf, 0, b"MEDIA DESCRIPTOR", 1, 0, 0, len(sessions))
    struct.pack_into("<I", buf, 80, 88)
    struct.pack_into("<I", buf, footer, len(buf))
    buf.extend(b"*.mdf\0")
    off = 0
    for i, tracks in enumerate(sessions):
        n, start, _, count = tracks[-1]
        struct.pack_into("<iiHBBHH4xI", buf, 88 + i * 24, tracks[0][1] - 150,
                         start + count, i + 1, len(tracks), 0, tracks[0][0], n, at)
        extra = at + 80 * len(tracks)
        for n, start, mode, count in tracks:
            struct.pack_into("<BxBxB7xIH", buf, at, 0xa9 + mode, 0x10 + 4 * mode,
                             n, extra, 2352)
            struct.pack_into("<IQII", buf, at + 36, start, off, 1, footer)
            struct.pack_into("<II", buf, extra, 0, count)
            off += count * 2352
            at += 80
            extra += 8
        at = extra
    (out / f"{name}.mds").write_bytes(buf)


def nrg(out, name, sessions, payload, old=False):
    def chunk(tag, data):
        return tag + struct.pack(">I", len(data)) + data

    desc = bytearray()
    off = 0
    for tracks in sessions:
        cue = bytearray()
        dao = bytearray(22)
        dao[20:22] = bytes([tracks[0][0], tracks[-1][0]])
        for n, start, mode, count in tracks:
            cue.extend(struct.pack(">BBBxI", 1 + 64 * mode, n, 1, start))
            end = off + count * 2352
            dao.extend(struct.pack(">12xHB3x" + ("III" if old else "QQQ"),
                                   2352, 5 if mode else 7, off, off, end))
            off = end
        struct.pack_into(">I", dao, 0, len(dao))
        if not old:
            cue.extend(struct.pack(">BBBxI", 1, 0xaa, 1, start + count))
            desc.extend(chunk(b"CUEX", cue))
        desc.extend(chunk(b"DAOI" if old else b"DAOX", dao))
        desc.extend(chunk(b"SINF", struct.pack(">I", len(tracks))))
    desc.extend(chunk(b"END!", b""))
    desc.extend(struct.pack(">4sI" if old else ">4sQ", b"NERO" if old else b"NER5", off))
    (out / f"{name}.nrg").write_bytes(payload + desc)


def cdi(out, name, sessions, payload):
    header = bytes(15) + bytes([sum(map(len, sessions))]) + bytes(30) + b"\x98\0"
    desc = bytearray([len(sessions)])
    image = bytearray()
    off = 0
    for i, tracks in enumerate(sessions):
        desc.extend(struct.pack("<xB13x", len(tracks)))
        for j, (_, start, mode, count) in enumerate(tracks):
            gap = 0 if j else 150
            image.extend(bytes(gap * 2352))
            image.extend(payload[off:off + count * 2352])
            off += count * 2352
            desc.extend(header + struct.pack("<HIII", 2, gap, count, 0))
            rec = bytearray(174)
            rec[2] = mode
            struct.pack_into("<IIII", rec, 10, i, j, start + 150 - gap, count + gap)
            struct.pack_into("<IIxI", rec, 42, 2, mode * 4, count + gap)
            rec[168] = int(j + 1 < len(tracks))
            desc.extend(rec)
    desc.extend(bytes(15) + header + struct.pack("<I", start + count + 150) + bytes(43))
    desc.extend(struct.pack("<I", len(desc) + 4))
    (out / f"{name}.cdi").write_bytes(image + desc)


def descriptors(out, sectors, payload, later, high):
    tracks = [(1, 0, 1, sectors), (2, sectors, 0, 375), (3, sectors + 375, 0, 375)]
    for name, swap in (("t", "SWAP "), ("motor", "")):
        (out / f"{name}.toc").write_text("CD_ROM\n" + "".join(
            f'TRACK {"MODE1_RAW" if mode else "AUDIO"}\n'
            f'FILE "{name}.bin" {"" if mode else swap}{msf(start)} {msf(count)}\n'
            for _, start, mode, count in tracks))
    (out / "silence.toc").write_text('CD_DA\nTRACK AUDIO\nSILENCE 00:02:00\n'
                                     'FILE "2.bin" SWAP 0\nSTART 00:02:00\n')
    (out / "start.toc").write_text(f'CD_DA\nTRACK AUDIO\nFILE "t.bin" SWAP {msf(sectors + 375)}\n')
    ccd(out / "upper.CCD", [tracks])
    (out / "upper.IMG").write_bytes(payload)
    (out / "high.bin").write_bytes(high)
    (out / "t.gdi").write_text(f'4\n1 0 4 2048 t.iso 0\n2 {sectors} 0 2352 "2.bin" 0\n'
                               '3 45000 4 2048 high.bin 0\n'
                               f'4 {45000 + len(high) // 2048} 0 2352 3.bin 0\n')
    nrg(out, "old", [tracks], payload, old=True)
    for name in ("t", "multi"):
        sessions = [tracks]
        image = payload
        if name == "multi":
            sessions.append([(4, sectors + 750 + 11400, 1, len(later) // 2048)])
            image = payload + raw(later, start=sessions[1][0][1])
        (out / f"{name}.mdf").write_bytes(image)
        with (out / f"{name}.img").open("wb") as stream:
            stream.write(payload)
            if name == "multi":
                stream.seek(sessions[1][0][1] * 2352)
                stream.write(image[len(payload):])
        ccd(out / f"{name}.ccd", sessions)
        mds(out, name, sessions)
        nrg(out, name, sessions, image)
        cdi(out, name, sessions, image)


def build(out):
    out.mkdir(parents=True, exist_ok=True)
    data, second, later, high = iso(out)
    sectors = len(data) // 2048
    audio = [tone(440), tone(880)]
    disc = raw(data)
    payload = disc + b"".join(audio)
    (out / "t.bin").write_bytes(payload)
    descriptors(out, sectors, payload, later, high)
    (out / "sub.img").write_bytes(raw(data, 2448))
    (out / "mode2.mdf").write_bytes(raw(data, mode=2))
    (out / "t.cdr").write_bytes(data)
    (out / "t.toast").write_bytes(data)

    def cue(name, text, encoding="utf-8"):
        (out / (name + ".cue")).write_bytes(text.encode(encoding))

    def track(number, kind, at=0):
        return f"  TRACK {number:02} {kind}\n    INDEX 01 {msf(at)}\n"

    def file(name, kind="BINARY"):
        return f'FILE "{name}" {kind}\n'

    songs = track(2, "AUDIO", sectors) + track(3, "AUDIO", sectors + 375)
    cue("t", file("t.bin") + track(1, "MODE1/2352") + songs)
    (out / "mixed.bin").write_bytes(data + b"".join(audio))
    cue("mixed", file("mixed.bin") + track(1, "MODE1/2048") + songs)
    (out / "motor.bin").write_bytes(disc + tone(440, ">") + tone(880, ">"))
    cue("motor", file("motor.bin", "MOTOROLA") + track(1, "MODE1/2352") + songs)
    name = "音 楽～－ｶﾅ.bin"
    (out / name).write_bytes(disc + b"".join(audio))
    cue("sjis", file(name) + track(1, "MODE1/2352") + songs, "cp932")

    first = file("t.iso") + track(1, "MODE1/2048")
    for i, pcm in enumerate(audio, 2):
        (out / f"{i}.bin").write_bytes(pcm)
        wav = out / f"{i}.wav"
        with wave.open(str(wav), "wb") as stream:
            stream.setparams((2, 2, 44100, 0, "NONE", ""))
            stream.writeframes(pcm)
        dest = out / f"{i}.flac"
        if shutil.which("flac"):
            cmd = ["flac", "-sf", "-o", dest, wav]
        else:
            cmd = ["ffmpeg", "-loglevel", "error", "-y", "-i", wav, "-c:a", "flac", dest]
        subprocess.run(cmd, check=True)
    for suffix, kind in [("bin", "BINARY"), ("wav", "WAVE"), ("flac", "FLAC")]:
        cue(kind.lower(), first + "".join(file(f"{i}.{suffix}", kind) + track(i, "AUDIO")
                                          for i in (2, 3)))

    subprocess.run(["ffmpeg", "-loglevel", "error", "-y", "-i", out / "3.wav",
                    "-ar", "48000", "-c:a", "libvorbis", out / "3.ogg"], check=True)
    cue("ext", first + file("2.bin") + track(2, "AUDIO")
        + file("3.ogg", "OGG") + track(3, "AUDIO"))

    cue("sessions", "REM SESSION 01\n" + file("2.bin") + track(1, "AUDIO")
        + "REM SESSION 02\n" + file("t.iso") + track(2, "MODE1/2048"))
    cue("cross", first + file("2.bin") + track(2, "AUDIO")
        + "  TRACK 03 AUDIO\n    INDEX 00 00:03:00\n"
        + file("3.bin") + "    INDEX 01 00:00:00\n")

    (out / "multi.bin").write_bytes(data + second)
    cue("multi", "REM SESSION 01\n" + file("multi.bin") + track(1, "MODE1/2048")
        + "REM SESSION 02\n" + track(2, "MODE1/2048", sectors))
    for i, part in enumerate((data[:32768], data[32768:])):
        (out / f"part{i}.bin").write_bytes(part)
    cue("split", "".join(file(f"part{i}.bin") + track(i + 1, "MODE1/2048")
                         for i in (0, 1)))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("directory", type=Path)
    build(parser.parse_args().directory)
