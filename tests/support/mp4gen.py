"""Small sample tables for MEDIA_STAGE11_DESIGN §6, using the existing elementary streams."""
from struct import pack, unpack_from


def words(*values):
    return pack(f">{len(values)}I", *values)


def box(name, body):
    return words(8 + len(body)) + name + body


def track(video, entry, sizes, offsets, fixed=0, edit=b"", delta=1152, rate=44100, timing=None, keys=(), partial=()):
    count = len(sizes)
    scale, delta = (90000, 3000) if video else (rate, 1 if fixed else delta)
    mdhd = box(b"mdhd", words(0, 0, 0, scale, count * delta, 0))
    handler = box(b"hdlr", bytes(8) + (b"vide" if video else b"soun") + bytes(13))
    table = box(b"stsd", words(0, 1) + entry)
    table += box(b"stts", timing or (words(0, 1, count, delta) if count else words(0, 0)))
    if keys:
        table += box(b"stss", words(0, len(keys), *keys))
    if partial:
        table += box(b"stps", words(0, len(partial), *partial))
    table += box(b"stsc", words(0, 1, 1, count // len(offsets), 1) if count else words(0, 0))
    table += box(b"stsz", words(0, fixed, count) + (b"" if fixed else words(*sizes)))
    table += box(b"co64", words(0, len(offsets)) + pack(f">{len(offsets)}Q", *offsets))
    return box(b"trak", edit + box(b"mdia", mdhd + handler + box(b"minf", box(b"stbl", table))))


def scenes(fixture):
    av = (fixture / "av.mp4").read_bytes()
    yield 100, av
    yield 100, (fixture / "av.mov").read_bytes()
    bars = (fixture / "bars.m1v").read_bytes()
    vs = unpack_from(">30I", av, av.index(b"stsz") + 16)
    sizes = unpack_from(">39I", av, av.rindex(b"stsz") + 16)
    starts = unpack_from(">30I", av, av.rindex(b"stco") + 12)
    # Each audio chunk ends at the next video chunk (or the end of mdat).
    ends = (*unpack_from(">30I", av, av.index(b"stco") + 12)[1:], av.index(b"moov") - 4)
    audio = b"".join(av[a:b] for a, b in zip(starts, ends))
    assert sum(sizes) == len(audio) and sum(vs) == len(bars)
    mvhd = box(b"mvhd", words(0, 0, 0, 1000, 1019) + bytes(80))
    video = box(b"mp4v", bytes(78))
    mp2 = box(b".mp2", bytes(28))
    avc = box(b"avc1", bytes(78) + box(b"avcC", bytes.fromhex("0142001effe000")))
    aac = box(b"mp4a", bytes(28) + box(b"esds", bytes(4) +
              b"\x03\x16\0\x01\0\x04\x11\x40" + bytes(12) + b"\x05\x02\x12\x10"))
    pcm = box(b"sowt", bytes(16) + words(65552, 0, 44100 << 16))

    def movie(v, a, interleave=False, audio_first=False, sizes=sizes, edit=b"", keys=(), partial=()):
        def layout(base):
            data = bytearray()
            vo, ao = [], []
            vi = ai = 0
            for i in range(max(len(vs), len(sizes)) if interleave else 1):
                if audio_first and i < len(sizes):
                    ao.append(base + len(data))
                    data.extend(audio[ai:ai+sizes[i]])
                    ai += sizes[i]
                if i < len(vs):
                    vo.append(base + len(data))
                    n = vs[i] if interleave else len(bars)
                    data.extend(bars[vi:vi+n])
                    vi += n
                if not interleave:
                    data.extend(bytes(65536))
                if not audio_first and i < len(sizes):
                    ao.append(base + len(data))
                    n = sizes[i] if interleave else len(audio)
                    data.extend(audio[ai:ai+n])
                    ai += n
                if interleave:
                    data.extend(bytes(2200))
            tracks = track(True, v, vs, vo, keys=keys, partial=partial) + track(False, a, sizes, ao, edit=edit)
            return box(b"moov", mvhd + tracks), box(b"mdat", data)
        header, _ = layout(0)
        return b"".join(layout(len(header) + 8))

    normal = movie(video, mp2)
    yield 101, normal
    # The player requests audio first. Exercise three windows in both chunk orders.
    yield 100, movie(video, mp2, True, True)
    yield 100, movie(video, mp2, True)
    yield 101, movie(video, mp2, True, sizes=(0, *sizes))
    yield 111, movie(video, mp2, sizes=())
    pos = normal.index(b"stts") + 16
    zero_step = normal[:pos] + words(0) + normal[pos+4:]
    yield 101, zero_step
    yield 102, movie(video, aac)
    yield 103, movie(avc, aac)
    yield 104, movie(video, aac)
    yield 105, movie(avc, mp2)
    yield 110, movie(avc, mp2)
    yield 106, box(b"moov", mvhd + box(b"mvex", b""))
    yield 107, movie(video, mp2)[:-100]
    sound = box(b"mdat", bytes(88200)) + box(b"moov", mvhd + track(False, pcm, range(44100), [8], 1))
    yield 108, sound
    for key, delta in [(b"mdhd", 16), (b"stsz", 12), (b"stco", 8), (b"stsc", 16)]:
        pos = av.index(key) + delta
        yield 109, av[:pos] + words(0) + av[pos+4:]

    # av has a 10 ms empty video edit and keys at samples 1, 11 and 23.
    yield 112, av
    yield 112, (fixture / "av.mov").read_bytes()
    yield 119, movie(video, mp2, keys=(1, 23), partial=(11,))
    yield 119, movie(video, mp2, partial=(1, 11, 23))
    for version, entry in enumerate((words(500, 0xffffffff), pack(">Qq", 500, -1))):
        edit = box(b"edts", box(b"elst", words(version << 24, 1) + entry + words(65536)))
        yield 113, movie(video, mp2, edit=edit)
    # Stretch the decode clock to put the next key 12 seconds away.
    long = bytearray(av)
    # The edited length is shorter than the samples, as a trimmed movie has.
    for tag, offset, value in [(b"mvhd", 20, 5000), (b"stts", 16, 108000)]:
        i = av.index(tag) + offset
        long[i:i+4] = words(value)
    yield 114, long
    yield 115, normal
    yield 115, movie(video, mp2, True, True)
    yield 115, movie(video, mp2, True)
    yield 116, av
    yield 117, sound
    yield 118, zero_step
    i = av.index(b"stts") + 12
    yield 109, av[:i] + words(29) + av[i+4:]


def m4a(frames, config, rate=44100, channels=1, video=None, prefix=b""):
    private = bytes([5, len(config)]) + config if config else b""
    decoder = b"\x40\x15" + bytes(11) + private
    es = b"\0\1\0" + bytes([4, len(decoder)]) + decoder
    esds = box(b"esds", bytes(4) + bytes([3, len(es)]) + es)
    entry = box(b"mp4a", bytes(16) + words(channels << 16 | 16, 0, rate << 16) + esds)
    mvhd = box(b"mvhd", words(0, 0, 0, rate, 1024 * len(frames)) + bytes(80))
    sizes = list(map(len, frames))

    def header(offset):
        sound = track(False, entry, sizes, [offset], delta=1024, rate=rate)
        picture = video(offset + sum(sizes) + 8) if video else b""
        return box(b"moov", mvhd + picture + sound)

    return prefix + header(len(prefix) + len(header(0)) + 8) + box(b"mdat", b"".join(frames))


def avc(stream, audio, mov=False, case=None):
    """One AUD per picture, one SPS/PPS pair in avcC. Alternate stts runs."""
    import re
    samples = []
    for nal in re.split(b"\x00\x00+\x01", stream)[1:]:
        kind = nal[0] & 31
        if kind == 7:
            sps = nal
        elif kind == 8:
            pps = nal
        elif kind == 9:
            samples.append(b"")
        else:
            if case == "zeros":
                nal += bytes(3)
            if case == "empty" and kind in (1, 5):
                samples[-1] += words(0)
            samples[-1] += words(len(nal)) + nal
    if case == "damage":
        samples[14] = samples[14][:16] + bytes(40) + samples[14][56:]
    if case == "cut":
        samples[-1] = samples[-1][:-12]
    config = b"\1" + sps[1:4] + b"\xff\xe1" + pack(">H", len(sps)) + sps
    config += b"\1" + pack(">H", len(pps)) + pps
    entry = box(b"avc1", bytes(78) + box(b"avcC", config))
    data = b"".join(samples)

    def video(offset):
        return track(True, entry, list(map(len, samples)), [offset],
                     keys=(1, 11, 21) if case == "seek" else (),
                     timing=words(0, 2, 15, 2700, 15, 3300))

    prefix = box(b"ftyp", b"qt  " + words(0) + b"qt  ") if mov else b""
    return m4a(audio, b"\x12\x08", video=video, prefix=prefix) + box(b"mdat", data)
